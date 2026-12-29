#include "lc_global.h"
#include "lc_instructionsdialog.h"
#include "lc_application.h"
#include "lc_exportfolder.h"
#include "lc_mainwindow.h"
#include "lc_mcpruntime.h"
#include "lc_model.h"
#include "lc_view.h"
#include "lc_profile.h"
#include "camera.h"
#include "piece.h"
#include "project.h"

constexpr int lcInstructionsThumbnailSize = 120;
constexpr int lcInstructionsMaxThumbnailTime = 1000; // Milliseconds.
constexpr int lcInstructionsMinRefreshTime = 100; // Milliseconds between a change and the new pages.
constexpr int lcInstructionsMaxRefreshTime = 3000; // For models that take long to draw.
constexpr int lcInstructionsThumbnailDelay = 500; // Milliseconds after a change.
constexpr int lcInstructionsUseTime = 5000; // Milliseconds after the last input, until it goes to other pages by itself.
constexpr int lcInstructionsMessageTime = 8000;
constexpr double lcInstructionsMillimetersPerInch = 25.4;
constexpr double lcInstructionsItemBorder = 6.0; // Pixels around the edges of an item that change its size.
constexpr double lcInstructionsSnapDistance = 6.0; // Pixels.
constexpr double lcInstructionsMinItemSize = 6.0; // Points.

struct lcInstructionsPaper
{
	const char* Name;
	float Width; // Millimeters.
	float Height;
};

static const std::array<lcInstructionsPaper, 5> gInstructionsPapers =
{{
	{ "A4", 210.0f, 297.0f },
	{ "A5", 148.0f, 210.0f },
	{ "A3", 297.0f, 420.0f },
	{ "Letter", 215.9f, 279.4f },
	{ "Legal", 215.9f, 355.6f }
}};

lcInstructionsPageView::lcInstructionsPageView(QWidget* Parent)
	: QWidget(Parent)
{
	setMinimumSize(200, 200);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void lcInstructionsPageView::SetPage(const QImage& Image, const std::vector<QRectF>& Steps, int CurrentStep, const QSizeF& PageSize)
{
	mImage = Image;
	mMessage.clear();
	mSteps = Steps;
	mCurrentStep = CurrentStep;
	mPageSize = PageSize;

	if (!mMoveItems)
		setCursor(Steps.empty() ? Qt::ArrowCursor : Qt::OpenHandCursor);

	update();
}

void lcInstructionsPageView::SetItems(const std::vector<QRectF>& Items, const std::vector<QRectF>& Frames, const QRectF& MoveArea, int CurrentItem)
{
	// The items can move while one of them is dragged, but not go away. The page is also drawn again while the model is turned.
	if (mMoveItems && CurrentItem < 0)
		StopDragging();

	mItems = Items;
	mFrames = Frames;
	mMoveArea = MoveArea;
	mCurrentItem = CurrentItem;

	update();
}

void lcInstructionsPageView::SetMoveItems(bool MoveItems)
{
	StopDragging();

	mMoveItems = MoveItems;

	setMouseTracking(MoveItems);
	setFocusPolicy(MoveItems ? Qt::ClickFocus : Qt::NoFocus);
	setCursor(mSteps.empty() || MoveItems ? Qt::ArrowCursor : Qt::OpenHandCursor);
	update();
}

void lcInstructionsPageView::SetMessage(const QString& Message)
{
	SetPage(QImage(), std::vector<QRectF>(), -1, QSizeF());
	mMessage = Message;
}

QSize lcInstructionsPageView::GetImageSize(const QSizeF& PageSize) const
{
	const QSizeF Available(qMax(width() - 16, 16), qMax(height() - 16, 16));

	return (PageSize.scaled(Available, Qt::KeepAspectRatio) * devicePixelRatioF()).toSize().expandedTo(QSize(1, 1));
}

QRectF lcInstructionsPageView::GetPageRect() const
{
	QRectF Rect(QPointF(0.0, 0.0), QSizeF(mImage.size()) / devicePixelRatioF());

	Rect.moveTopLeft(QPointF(qRound((width() - Rect.width()) / 2.0), qRound((height() - Rect.height()) / 2.0)));

	return Rect;
}

double lcInstructionsPageView::GetScale() const
{
	return GetPageRect().width() / mPageSize.width();
}

QPointF lcInstructionsPageView::GetPagePoint(const QPointF& Position) const
{
	return (Position - GetPageRect().topLeft()) / GetScale();
}

// Returns the smallest one, since the others are behind it.
int lcInstructionsPageView::FindItem(const QPointF& Point) const
{
	const double Border = lcInstructionsItemBorder / GetScale();
	int FoundItem = -1;

	// The edges of the current one can be outside of it.
	if (mCurrentItem >= 0 && mCurrentItem < static_cast<int>(mItems.size()) && GetItemEdges(mItems[mCurrentItem], Point))
		return mCurrentItem;

	for (size_t ItemIndex = 0; ItemIndex < mItems.size(); ItemIndex++)
	{
		const QRectF& Item = mItems[ItemIndex];

		if (Item.adjusted(-Border, -Border, Border, Border).contains(Point) && (FoundItem < 0 || Item.width() * Item.height() < mItems[FoundItem].width() * mItems[FoundItem].height()))
			FoundItem = static_cast<int>(ItemIndex);
	}

	return FoundItem;
}

Qt::Edges lcInstructionsPageView::GetItemEdges(const QRectF& Item, const QPointF& Point) const
{
	const double Border = lcInstructionsItemBorder / GetScale();
	Qt::Edges Edges;

	if (!Item.adjusted(-Border, -Border, Border, Border).contains(Point))
		return Edges;

	// Small items need some room in the middle to move them.
	const double HorizontalBorder = qMin(Border, Item.width() / 4.0);
	const double VerticalBorder = qMin(Border, Item.height() / 4.0);

	if (Point.x() > Item.right() - HorizontalBorder)
		Edges |= Qt::RightEdge;
	else if (Point.x() < Item.left() + HorizontalBorder)
		Edges |= Qt::LeftEdge;

	if (Point.y() > Item.bottom() - VerticalBorder)
		Edges |= Qt::BottomEdge;
	else if (Point.y() < Item.top() + VerticalBorder)
		Edges |= Qt::TopEdge;

	return Edges;
}

void lcInstructionsPageView::DragItem(const QPointF& Point, bool Snap)
{
	const QPointF Distance = Point - GetPagePoint(mDragStart);
	const QRectF& Item = mItems[mCurrentItem];

	mDragRect = Item;

	if (!mDragEdges)
		mDragRect.translate(Distance);
	else
	{
		if (mDragEdges & Qt::LeftEdge)
			mDragRect.setLeft(qMin(Item.left() + Distance.x(), Item.right() - lcInstructionsMinItemSize));

		if (mDragEdges & Qt::RightEdge)
			mDragRect.setRight(qMax(Item.right() + Distance.x(), Item.left() + lcInstructionsMinItemSize));

		if (mDragEdges & Qt::TopEdge)
			mDragRect.setTop(qMin(Item.top() + Distance.y(), Item.bottom() - lcInstructionsMinItemSize));

		if (mDragEdges & Qt::BottomEdge)
			mDragRect.setBottom(qMax(Item.bottom() + Distance.y(), Item.top() + lcInstructionsMinItemSize));
	}

	if (Snap)
	{
		std::vector<double> VerticalLines, HorizontalLines;
		const auto AddLines = [&](const QRectF& Rect)
		{
			VerticalLines.insert(VerticalLines.end(), { Rect.left(), Rect.right() });
			HorizontalLines.insert(HorizontalLines.end(), { Rect.top(), Rect.bottom() });
		};

		for (const QRectF& Frame : mFrames)
			AddLines(Frame);

		for (size_t ItemIndex = 0; ItemIndex < mItems.size(); ItemIndex++)
			if (static_cast<int>(ItemIndex) != mCurrentItem)
				AddLines(mItems[ItemIndex]);

		mDragRect = lcSnapInstructionsRect(mDragRect, mDragEdges, VerticalLines, HorizontalLines, lcInstructionsSnapDistance / GetScale());
	}

	if (mDragEdges)
		mDragRect &= mMoveArea;
	else
		mDragRect = lcPlaceInstructionsRect(QRectF(0.0, 0.0, 1.0, 1.0), mDragRect, mMoveArea, QSizeF());

	update();
}

void lcInstructionsPageView::UpdateItemCursor(const QPointF& Position)
{
	const QPointF Point = mImage.isNull() ? QPointF() : GetPagePoint(Position);
	const int Item = mImage.isNull() ? -1 : FindItem(Point);

	if (Item < 0)
	{
		setCursor(Qt::ArrowCursor);
		return;
	}

	const Qt::Edges Edges = GetItemEdges(mItems[Item], Point);

	if (!Edges)
		setCursor(Qt::SizeAllCursor);
	else if (Edges == Qt::LeftEdge || Edges == Qt::RightEdge)
		setCursor(Qt::SizeHorCursor);
	else if (Edges == Qt::TopEdge || Edges == Qt::BottomEdge)
		setCursor(Qt::SizeVerCursor);
	else if (Edges == (Qt::LeftEdge | Qt::TopEdge) || Edges == (Qt::RightEdge | Qt::BottomEdge))
		setCursor(Qt::SizeFDiagCursor);
	else
		setCursor(Qt::SizeBDiagCursor);
}

void lcInstructionsPageView::StopDragging()
{
	mDragging = false;
	mMoved = false;
	update();
}

void lcInstructionsPageView::keyPressEvent(QKeyEvent* Event)
{
	if (mMoveItems && mDragging && Event->key() == Qt::Key_Escape)
		StopDragging();
	else
		QWidget::keyPressEvent(Event);
}

int lcInstructionsPageView::FindStep(const QPointF& Position) const
{
	if (mImage.isNull())
		return -1;

	const QPointF Point = GetPagePoint(Position);

	int FoundStep = -1;

	// The steps of a callout are inside of the step that they belong to, and come after it.
	for (size_t StepIndex = 0; StepIndex < mSteps.size(); StepIndex++)
		if (mSteps[StepIndex].contains(Point))
			FoundStep = static_cast<int>(StepIndex);

	return FoundStep;
}

void lcInstructionsPageView::paintEvent(QPaintEvent* Event)
{
	Q_UNUSED(Event);

	QPainter Painter(this);

	Painter.fillRect(rect(), palette().color(QPalette::Dark));

	if (mImage.isNull())
	{
		Painter.setPen(palette().color(QPalette::BrightText));
		Painter.drawText(rect().adjusted(8, 8, -8, -8), static_cast<int>(Qt::AlignCenter) | Qt::TextWordWrap, mMessage);
		return;
	}

	const QRectF PageRect = GetPageRect();

	Painter.drawImage(PageRect, mImage);

	if (mMoveItems)
	{
		const double Scale = GetScale();
		const auto DrawFrame = [&](const QRectF& Rect, Qt::PenStyle Style, double Width)
		{
			Painter.setPen(QPen(palette().color(QPalette::Highlight), Width, Style));
			Painter.drawRect(QRectF(PageRect.topLeft() + Rect.topLeft() * Scale, Rect.size() * Scale));
		};

		Painter.setRenderHint(QPainter::Antialiasing);

		for (size_t ItemIndex = 0; ItemIndex < mItems.size(); ItemIndex++)
			DrawFrame(mItems[ItemIndex], static_cast<int>(ItemIndex) == mCurrentItem ? Qt::SolidLine : Qt::DotLine, static_cast<int>(ItemIndex) == mCurrentItem ? 2.0 : 1.0);

		if (mDragging && mMoved)
			DrawFrame(mDragRect, Qt::DashLine, 2.0);

		return;
	}

	// Shows which step the controls belong to.
	if (mSteps.size() > 1 && mCurrentStep >= 0 && mCurrentStep < static_cast<int>(mSteps.size()))
	{
		const double Scale = PageRect.width() / mPageSize.width();
		const QRectF& Step = mSteps[mCurrentStep];

		Painter.setRenderHint(QPainter::Antialiasing);
		Painter.setPen(QPen(palette().color(QPalette::Highlight), 2.0));
		Painter.drawRect(QRectF(PageRect.topLeft() + Step.topLeft() * Scale, Step.size() * Scale).adjusted(-3.0, -3.0, 3.0, 3.0));
	}
}

void lcInstructionsPageView::mousePressEvent(QMouseEvent* Event)
{
	emit Used();

	if (mMoveItems)
	{
		const int Item = mImage.isNull() || Event->button() != Qt::LeftButton ? -1 : FindItem(GetPagePoint(Event->pos()));

		if (Item < 0)
			return;

		emit ItemClicked(Item);

		mCurrentItem = Item;
		mDragStart = Event->pos();
		mDragEdges = GetItemEdges(mItems[Item], GetPagePoint(mDragStart));
		mDragging = true;
		mMoved = false;
		update();
		return;
	}

	const int Step = FindStep(Event->pos());

	if (Event->button() != Qt::LeftButton || Step < 0)
		return;

	emit StepClicked(Step);

	mDragStart = Event->pos();
	mDragging = true;
	mMoved = false;
	setCursor(Qt::ClosedHandCursor);
}

void lcInstructionsPageView::mouseMoveEvent(QMouseEvent* Event)
{
	if (!mDragging)
	{
		if (mMoveItems)
			UpdateItemCursor(Event->pos());

		return;
	}

	const QPoint Distance = Event->pos() - mDragStart;

	if (!mMoved && Distance.manhattanLength() < QApplication::startDragDistance())
		return;

	mMoved = true;

	if (mMoveItems)
		DragItem(GetPagePoint(Event->pos()), !(Event->modifiers() & Qt::ShiftModifier));
	else
		emit Turned(Distance, false);
}

void lcInstructionsPageView::mouseReleaseEvent(QMouseEvent* Event)
{
	if (!mDragging || Event->button() != Qt::LeftButton)
		return;

	emit Used();

	// The step could be gone.
	if (!mDragging)
		return;

	mDragging = false;

	if (mMoveItems)
	{
		update();

		if (mMoved)
			emit ItemMoved(mCurrentItem, mDragRect);

		return;
	}

	setCursor(Qt::OpenHandCursor);

	if (mMoved)
		emit Turned(Event->pos() - mDragStart, true);
}

void lcInstructionsPageView::wheelEvent(QWheelEvent* Event)
{
	emit Used();

	if (!mSteps.empty() && !mDragging && !mMoveItems && Event->angleDelta().y())
		emit Zoomed(Event->angleDelta().y());

	Event->accept();
}

void lcInstructionsPageView::resizeEvent(QResizeEvent* Event)
{
	QWidget::resizeEvent(Event);

	emit Resized();
}

lcInstructionsProgress::lcInstructionsProgress(QWidget* Parent, const QString& Title)
	: mDialog(std::make_shared<QProgressDialog>(Parent)), mProjectUse(std::make_shared<lcMcpProjectUse>(Title))
{
	mDialog->setWindowTitle(Title);
	mDialog->setWindowModality(Qt::ApplicationModal);
	mDialog->setMinimumDuration(0);
	mDialog->setAutoClose(false);
	mDialog->setAutoReset(false);

	// The pages must not change while they are drawn, so nothing else gets input from now on.
	mDialog->show();
}

bool lcInstructionsProgress::operator()(int Page, int Count)
{
	mDialog->setMaximum(Count);
	mDialog->setLabelText(lcInstructionsDialog::tr("Page %1 of %2").arg(Page + 1).arg(Count));
	mDialog->setValue(Page);
	mProjectUse->SetStatus(mDialog->labelText());
	QApplication::processEvents();

	return !mDialog->wasCanceled() && !lcMcpIsQuitRequested();
}

lcInstructionsDialog::lcInstructionsDialog(QWidget* Parent, Project* Project)
	: QMainWindow(Parent), mProject(Project), mInstructions(Project), mRenderer(mInstructions)
{
	setWindowTitle(tr("Instructions"));

	mInches = locale().measurementSystem() == QLocale::ImperialUSSystem;

	mPageList = new QListWidget(this);
	mPageList->setIconSize(QSize(lcInstructionsThumbnailSize, lcInstructionsThumbnailSize));
	mPageList->setSpacing(3);
	mPageList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	mPageList->setAccessibleName(tr("Pages"));
	mPageList->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

	mPageView = new lcInstructionsPageView(this);

	QWidget* const Controls = new QWidget(this);
	QVBoxLayout* const ControlsLayout = new QVBoxLayout(Controls);

	CreatePageControls(ControlsLayout);
	CreateStepControls(ControlsLayout);
	ControlsLayout->addStretch();

	QScrollArea* const ControlsArea = new QScrollArea(this);
	ControlsArea->setWidget(Controls);
	ControlsArea->setWidgetResizable(true);
	ControlsArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	ControlsArea->setMinimumWidth(Controls->sizeHint().width() + 24);

	mSplitter = new QSplitter(this);
	mSplitter->addWidget(mPageList);
	mSplitter->addWidget(mPageView);
	mSplitter->addWidget(ControlsArea);
	mSplitter->setStretchFactor(1, 1);
	mSplitter->setSizes({ lcInstructionsThumbnailSize + 90, 700, ControlsArea->minimumWidth() });
	mSplitter->setChildrenCollapsible(false);
	setCentralWidget(mSplitter);

	// Shows the hint again after a message.
	connect(statusBar(), &QStatusBar::messageChanged, this, [this](const QString& Message)
	{
		if (Message.isEmpty() && !mHint.isEmpty())
			statusBar()->showMessage(mHint);
	});

	CreateToolBar();
	SetMoveItems(false);

	mThumbnailTimer.setSingleShot(true);
	mThumbnailTimer.setInterval(0);
	mPageTimer.setSingleShot(true);
	mPageTimer.setInterval(0);
	mZoomTimer.setSingleShot(true);
	mZoomTimer.setInterval(600);
	mRefreshTimer.setSingleShot(true);

	connect(&mThumbnailTimer, &QTimer::timeout, this, &lcInstructionsDialog::UpdateNextThumbnail);
	connect(&mPageTimer, &QTimer::timeout, this, &lcInstructionsDialog::UpdatePageImage);
	connect(&mZoomTimer, &QTimer::timeout, this, &lcInstructionsDialog::FinishZoom);
	connect(mPageList, &QListWidget::currentRowChanged, this, &lcInstructionsDialog::CurrentPageChanged);
	connect(mPageView, &lcInstructionsPageView::StepClicked, this, &lcInstructionsDialog::StepClicked);
	connect(mPageView, &lcInstructionsPageView::Turned, this, &lcInstructionsDialog::PageTurned);
	connect(mPageView, &lcInstructionsPageView::Zoomed, this, &lcInstructionsDialog::PageZoomed);
	connect(mPageView, &lcInstructionsPageView::ItemClicked, this, &lcInstructionsDialog::ItemClicked);
	connect(mPageView, &lcInstructionsPageView::ItemMoved, this, &lcInstructionsDialog::ItemMoved);
	connect(mPageView, &lcInstructionsPageView::Resized, &mPageTimer, qOverload<>(&QTimer::start));
	connect(mPageView, &lcInstructionsPageView::Used, this, &lcInstructionsDialog::ShowChanges);
	connect(&mRefreshTimer, &QTimer::timeout, this, &lcInstructionsDialog::UpdatePageImage);

	// Only the thumbnails that can be seen are drawn.
	connect(mPageList->verticalScrollBar(), &QScrollBar::rangeChanged, this, &lcInstructionsDialog::StartThumbnails);
	connect(mPageList->verticalScrollBar(), &QScrollBar::valueChanged, this, &lcInstructionsDialog::StartThumbnails);

	const lcProjectNotifier* const Notifier = gApplication->GetProjectNotifier();

	connect(Notifier, &lcProjectNotifier::ModelChanged, this, &lcInstructionsDialog::ModelChanged);
	connect(Notifier, &lcProjectNotifier::ModelsChanged, this, &lcInstructionsDialog::ModelsChanged);
	connect(Notifier, &lcProjectNotifier::ProjectClosing, this, &lcInstructionsDialog::ProjectClosing);
	connect(Notifier, &lcProjectNotifier::ProjectOpened, this, &lcInstructionsDialog::ProjectOpened);
	connect(Notifier, &lcProjectNotifier::AppearanceChanged, this, &lcInstructionsDialog::AppearanceChanged);

	resize(1180, 820);

	QSettings Settings;
	Settings.beginGroup("InstructionsWindow");
	restoreGeometry(Settings.value("Geometry").toByteArray());
	mSplitter->restoreState(Settings.value("Splitter").toByteArray());
	Settings.endGroup();

	UpdateInstructions(nullptr, 1);
	UpdateModelStates();
	mPageList->setFocus();
	qApp->installEventFilter(this);
}

lcInstructionsDialog::~lcInstructionsDialog()
{
}

void lcInstructionsDialog::closeEvent(QCloseEvent* Event)
{
	// It's deleted when it's closed, so the export has to end first.
	if (mProgress)
	{
		mCloseAfterExport = true;
		mProgress->Cancel();
		Event->ignore();
		return;
	}

	FinishZoom();

	QSettings Settings;
	Settings.beginGroup("InstructionsWindow");
	Settings.setValue("Geometry", saveGeometry());
	Settings.setValue("Splitter", mSplitter->saveState());
	Settings.endGroup();

	QMainWindow::closeEvent(Event);
}

void lcInstructionsDialog::changeEvent(QEvent* Event)
{
	QMainWindow::changeEvent(Event);

	// Nothing is drawn while it's minimized.
	if (Event->type() == QEvent::WindowStateChange && !isMinimized() && mOutdated)
		StartRefresh();
}

bool lcInstructionsDialog::event(QEvent* Event)
{
	// What the user does next in the main window comes after it, also for undo.
	if (Event->type() == QEvent::WindowDeactivate)
		FinishChanges();

	return QMainWindow::event(Event);
}

bool lcInstructionsDialog::eventFilter(QObject* Object, QEvent* Event)
{
	switch (Event->type())
	{
	case QEvent::MouseMove:
	case QEvent::MouseButtonPress:
	case QEvent::MouseButtonRelease:
	case QEvent::Wheel:
	case QEvent::KeyPress:
	case QEvent::ShortcutOverride:
		if (Event->type() != QEvent::MouseMove || static_cast<const QMouseEvent*>(Event)->buttons())
			if (const QWidget* const Widget = qobject_cast<const QWidget*>(Object); Widget && Widget->window() == this)
				mLastUse.start();
		break;

	default:
		break;
	}

	return QMainWindow::eventFilter(Object, Event);
}

// Returns true if the text of a field was changed, but isn't used yet.
static bool lcHasNewText(const QDoubleSpinBox* Spin)
{
	return Spin->text() != Spin->prefix() + Spin->textFromValue(Spin->value()) + Spin->suffix();
}

static bool lcHasNewText(const QSpinBox* Spin)
{
	return Spin->text() != Spin->prefix() + Spin->locale().toString(Spin->value()) + Spin->suffix();
}

bool lcInstructionsDialog::IsInUse() const
{
	const QList<QDoubleSpinBox*> DoubleSpins = findChildren<QDoubleSpinBox*>();
	const QList<QSpinBox*> Spins = findChildren<QSpinBox*>();

	const auto HasNewText = [](const auto* Spin) { return lcHasNewText(Spin); };

	return (mLastUse.isValid() && !mLastUse.hasExpired(lcInstructionsUseTime)) || mStartView || mPageView->IsDragging() || std::any_of(DoubleSpins.begin(), DoubleSpins.end(), HasNewText) || std::any_of(Spins.begin(), Spins.end(), HasNewText);
}

// Removes the text from fields that wasn't used yet, when the step or the project that it was meant for is gone. Returns false if there was none.
bool lcInstructionsDialog::RemoveTexts(bool PageControls)
{
	const QScopedValueRollback<bool> Updating(mUpdating, true);
	bool Removed = false;
	const auto Reset = [&Removed](auto* Spin)
	{
		Removed |= lcHasNewText(Spin);
		Spin->setValue(Spin->value());
	};

	for (QDoubleSpinBox* const Spin : { mLatitudeSpin, mLongitudeSpin, mRollSpin, mZoomSpin })
		Reset(Spin);

	if (!PageControls)
		return Removed;

	for (QDoubleSpinBox* const Spin : { mWidthSpin, mHeightSpin, mMarginSpins[0], mMarginSpins[1], mMarginSpins[2], mMarginSpins[3] })
		Reset(Spin);

	for (QSpinBox* const Spin : { mRowsSpin, mColumnsSpin })
		Reset(Spin);

	return Removed;
}

void lcInstructionsDialog::ShowMessage(const QString& Message)
{
	statusBar()->showMessage(Message, lcInstructionsMessageTime);
}

lcInstructionsModelState::lcInstructionsModelState(const lcModel* Model)
	: Steps(Model->GetInstructionsData().GetSteps())
{
	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		if (Piece->IsHidden())
			continue;

		const lcStep Step = Piece->GetStepShow();
		const lcMatrix44 Matrix = Piece->GetWorldMatrixAtStep(Step);
		std::array<quint32, 20> Words{};

		static_assert(sizeof(Matrix) == 16 * sizeof(quint32));
		memcpy(Words.data(), &Matrix, sizeof(Matrix));
		Words[16] = static_cast<quint32>(Piece->GetColorIndex());
		Words[17] = Piece->GetStepHide();

		const quint64 PieceData = reinterpret_cast<quintptr>(Piece->mPieceData.Get());
		memcpy(&Words[18], &PieceData, sizeof(PieceData));

		quint64 Hash = 14695981039346656037ull;

		for (const quint32 Word : Words)
			Hash = (Hash ^ Word) * 1099511628211ull;

		// The order of the pieces in a step doesn't matter.
		Pieces[Step] += Hash;
	}
}

std::optional<lcStep> lcInstructionsModelState::GetFirstChange(const lcInstructionsModelState& Other) const
{
	std::optional<lcStep> FirstChange;
	const auto Compare = [&FirstChange](const auto& Map, const auto& OtherMap)
	{
		for (const auto& [Step, Value] : Map)
		{
			if (FirstChange && Step >= *FirstChange)
				break;

			const auto OtherValue = OtherMap.find(Step);

			if (OtherValue == OtherMap.end() || !(OtherValue->second == Value))
				FirstChange = Step;
		}
	};

	Compare(Pieces, Other.Pieces);
	Compare(Other.Pieces, Pieces);
	Compare(Steps, Other.Steps);
	Compare(Other.Steps, Steps);

	return FirstChange;
}

// Returns the first step with a change of each model that was changed since the last time.
std::vector<std::pair<const lcModel*, lcStep>> lcInstructionsDialog::UpdateModelStates()
{
	std::vector<std::pair<const lcModel*, lcStep>> Changes;
	const bool First = mModelStates.empty();

	if (!mProject)
		return Changes;

	for (const std::unique_ptr<lcModel>& Model : mProject->GetModels())
	{
		const auto Existing = mModelStates.find(Model.get());

		if (Existing != mModelStates.end() && !mModelsChanged && mChangedModels.find(Model.get()) == mChangedModels.end())
			continue;

		lcInstructionsModelState State(Model.get());

		if (Existing == mModelStates.end())
		{
			if (!First)
				Changes.emplace_back(Model.get(), 1);

			mModelStates.emplace(Model.get(), std::move(State));
			continue;
		}

		if (const std::optional<lcStep> Step = State.GetFirstChange(Existing->second))
			Changes.emplace_back(Model.get(), *Step);

		Existing->second = std::move(State);
	}

	mChangedModels.clear();
	mModelsChanged = false;

	return Changes;
}

void lcInstructionsDialog::SetOutdated(bool PicturesOutdated)
{
	mOutdated = true;
	mPicturesOutdated |= PicturesOutdated;

	// It isn't started again by the next change, so that the user sees something while there are many of them.
	if (!mRefreshTimer.isActive())
		StartRefresh();
}

// Leaves most of the time to the one who changes the models, if there are many changes. The first one after a while is shown at once.
void lcInstructionsDialog::StartRefresh()
{
	const int Pause = mLastRefresh.isValid() ? qMin(mRefreshTime * 3, lcInstructionsMaxRefreshTime) - static_cast<int>(qMin<qint64>(mLastRefresh.elapsed(), lcInstructionsMaxRefreshTime)) : 0;

	mRefreshTimer.start(qMax(Pause, lcInstructionsMinRefreshTime));
}

void lcInstructionsDialog::ModelChanged(const lcModel* Model, lcModelChange Change)
{
	if (mChangingModel || !mProject || Model->GetProject() != mProject)
		return;

	mChangedModels.insert(Model);
	SetOutdated(Change == lcModelChange::Pieces);
	UpdateActions();
}

void lcInstructionsDialog::ModelsChanged(const Project* CurrentProject)
{
	if (!mProject || CurrentProject != mProject)
		return;

	std::set<const lcModel*> Models;

	for (const std::unique_ptr<lcModel>& Model : mProject->GetModels())
		Models.insert(Model.get());

	const auto IsGone = [&Models](const lcModel* Model) { return Models.find(Model) == Models.end(); };

	if (const lcInstructionsStep* const Step = GetCurrentStep(); Step && mStartView)
		mUnfinishedView = Step->View;

	if (mPlace.Model && IsGone(mPlace.Model))
		mPlace.Model = nullptr;

	mInstructions.Clear();
	mRenderer.ClearPartImages();
	mChanges.erase(std::remove_if(mChanges.begin(), mChanges.end(), [&IsGone](const lcInstructionsChange& Change) { return IsGone(Change.Model); }), mChanges.end());

	for (auto State = mModelStates.begin(); State != mModelStates.end();)
		State = IsGone(State->first) ? mModelStates.erase(State) : std::next(State);

	mChangedModels.clear();
	mModelsChanged = true;
	SetOutdated(true);
	UpdateActions();
}

void lcInstructionsDialog::ProjectClosing()
{
	if (mProgress)
		mProgress->Cancel();

	for (QTimer* const Timer : { &mRefreshTimer, &mPageTimer, &mThumbnailTimer, &mZoomTimer })
		Timer->stop();

	mProject = nullptr;
	mInstructions.SetProject(nullptr);
	mRenderer.ClearPartImages();
	mThumbnails.clear();
	mChanges.clear();
	mChangedModels.clear();
	mModelStates.clear();
	mStartView.reset();
	mUnfinishedView.reset();
	mRequestedPage.reset();
	mCurrentItem.reset();
	mPlace = lcInstructionsPlace();
	mCurrentPage = 0;
	mCurrentStep = 0;
	mSlow = false;
	mOutdated = false;

	{
		const QSignalBlocker Blocker(mPageList);
		mPageList->clear();
	}

	mPageView->StopDragging();
	mPageView->SetMessage(QString());
	RemoveTexts(true);
	UpdateControls();
	UpdateActions();
}

void lcInstructionsDialog::ProjectOpened(Project* NewProject)
{
	mProject = NewProject;
	mInstructions.SetProject(NewProject);
	SetOutdated(true);
	mRefreshTimer.start(0);
}

void lcInstructionsDialog::AppearanceChanged()
{
	SetOutdated(true);
}

void lcInstructionsDialog::CreateToolBar()
{
	QToolBar* const ToolBar = addToolBar(tr("Toolbar"));

	ToolBar->setObjectName("Toolbar");
	ToolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
	ToolBar->setMovable(false);

	mPdfAction = ToolBar->addAction(tr("Export PDF..."), this, &lcInstructionsDialog::ExportPdf);
	mImagesAction = ToolBar->addAction(tr("Export Images..."), this, &lcInstructionsDialog::ExportImages);
	mPrintAction = ToolBar->addAction(tr("Print..."), this, &lcInstructionsDialog::ShowPrintDialog);
	mPrintAction->setShortcut(QKeySequence::Print);

	ToolBar->addSeparator();

	mUndoAction = ToolBar->addAction(tr("Undo"), this, &lcInstructionsDialog::Undo);
	mUndoAction->setShortcut(QKeySequence::Undo);
	mRedoAction = ToolBar->addAction(tr("Redo"), this, &lcInstructionsDialog::Redo);
	mRedoAction->setShortcut(QKeySequence::Redo);

	ToolBar->addSeparator();

	mMoveItemsAction = ToolBar->addAction(tr("Move Items"));
	mMoveItemsAction->setCheckable(true);
	mMoveItemsAction->setToolTip(tr("Changes the places and sizes of the things on a page with the mouse, instead of the view of the model."));
	connect(mMoveItemsAction, &QAction::toggled, this, &lcInstructionsDialog::SetMoveItems);

	mFollowAction = ToolBar->addAction(tr("Follow Changes"));
	mFollowAction->setObjectName("FollowChanges");
	mFollowAction->setCheckable(true);
	mFollowAction->setChecked(lcGetProfileInt(LC_PROFILE_INSTRUCTIONS_FOLLOW_CHANGES));
	mFollowAction->setToolTip(tr("Goes to the page that is changed by an AI assistant or in the main window, unless you are using this window."));
	connect(mFollowAction, &QAction::toggled, this, [](bool Checked) { lcSetProfileInt(LC_PROFILE_INSTRUCTIONS_FOLLOW_CHANGES, Checked); });
}

void lcInstructionsDialog::CreatePageControls(QVBoxLayout* Layout)
{
	QGroupBox* const Group = new QGroupBox(tr("Pages"), this);
	QFormLayout* const Form = new QFormLayout(Group);
	const auto AddLength = [this](double Max)
	{
		QDoubleSpinBox* const Spin = new QDoubleSpinBox(this);

		Spin->setDecimals(mInches ? 3 : 1);
		Spin->setSingleStep(mInches ? 0.125 : 1.0);
		Spin->setMaximum(mInches ? Max / lcInstructionsMillimetersPerInch : Max);
		Spin->setSuffix(mInches ? tr(" in") : tr(" mm"));
		Spin->setKeyboardTracking(false);

		return Spin;
	};

	mSizeCombo = new QComboBox(this);
	mSizeCombo->setObjectName("PageSize");

	for (const lcInstructionsPaper& Paper : gInstructionsPapers)
		mSizeCombo->addItem(QString::fromLatin1(Paper.Name));

	mSizeCombo->addItem(tr("Custom"));
	Form->addRow(tr("Size:"), mSizeCombo);

	mOrientationCombo = new QComboBox(this);
	mOrientationCombo->addItems({ tr("Portrait"), tr("Landscape") });
	Form->addRow(tr("Orientation:"), mOrientationCombo);

	mWidthSpin = AddLength(lcInstructionsMaxPageSize);
	mHeightSpin = AddLength(lcInstructionsMaxPageSize);

	for (QDoubleSpinBox* Spin : { mWidthSpin, mHeightSpin })
		Spin->setMinimum(mInches ? lcInstructionsMinPageSize / lcInstructionsMillimetersPerInch : lcInstructionsMinPageSize);

	Form->addRow(tr("Width:"), mWidthSpin);
	Form->addRow(tr("Height:"), mHeightSpin);

	const std::array<QString, 4> MarginNames = { tr("Left margin:"), tr("Top margin:"), tr("Right margin:"), tr("Bottom margin:") };

	for (size_t Index = 0; Index < mMarginSpins.size(); Index++)
	{
		mMarginSpins[Index] = AddLength(lcInstructionsMaxPageSize);
		Form->addRow(MarginNames[Index], mMarginSpins[Index]);
	}

	mRowsSpin = new QSpinBox(this);
	mRowsSpin->setObjectName("Rows");
	mColumnsSpin = new QSpinBox(this);
	mColumnsSpin->setObjectName("Columns");

	for (QSpinBox* Spin : { mRowsSpin, mColumnsSpin })
	{
		Spin->setRange(1, lcInstructionsMaxRows);
		Spin->setKeyboardTracking(false);
	}

	Form->addRow(tr("Rows of steps:"), mRowsSpin);
	Form->addRow(tr("Columns of steps:"), mColumnsSpin);

	mDirectionCombo = new QComboBox(this);
	mDirectionCombo->addItems({ tr("Across, then down"), tr("Down, then across") });
	Form->addRow(tr("Order:"), mDirectionCombo);

	mStepNumberCheck = new QCheckBox(tr("Step numbers"), this);
	mPartsListCheck = new QCheckBox(tr("Parts of each step"), this);
	mBillOfMaterialsCheck = new QCheckBox(tr("List of all parts at the end"), this);
	mBillOfMaterialsCheck->setObjectName("BillOfMaterials");
	mHighlightCheck = new QCheckBox(tr("Outline new pieces"), this);

	for (QCheckBox* Check : { mStepNumberCheck, mPartsListCheck, mBillOfMaterialsCheck, mHighlightCheck })
	{
		Form->addRow(Check);
		connect(Check, &QCheckBox::clicked, this, &lcInstructionsDialog::PageSettingsChanged);
	}

	for (QComboBox* Combo : { mSizeCombo, mOrientationCombo })
		connect(Combo, qOverload<int>(&QComboBox::activated), this, &lcInstructionsDialog::PageSizeChanged);

	connect(mDirectionCombo, qOverload<int>(&QComboBox::activated), this, &lcInstructionsDialog::PageSettingsChanged);

	for (QDoubleSpinBox* Spin : { mWidthSpin, mHeightSpin, mMarginSpins[0], mMarginSpins[1], mMarginSpins[2], mMarginSpins[3] })
		connect(Spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &lcInstructionsDialog::PageSettingsChanged);

	for (QSpinBox* Spin : { mRowsSpin, mColumnsSpin })
		connect(Spin, qOverload<int>(&QSpinBox::valueChanged), this, &lcInstructionsDialog::PageSettingsChanged);

	Layout->addWidget(Group);
}

void lcInstructionsDialog::CreateStepControls(QVBoxLayout* Layout)
{
	mStepGroup = new QGroupBox(this);

	QFormLayout* const Form = new QFormLayout(mStepGroup);
	const auto AddNumber = [this](double Min, double Max, const QString& Suffix)
	{
		QDoubleSpinBox* const Spin = new QDoubleSpinBox(this);

		Spin->setDecimals(1);
		Spin->setRange(Min, Max);
		Spin->setSuffix(Suffix);
		Spin->setSingleStep(5.0);
		Spin->setKeyboardTracking(false);
		connect(Spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &lcInstructionsDialog::StepSettingsChanged);

		return Spin;
	};
	const QString Degrees = QChar(0x00b0);

	mLatitudeSpin = AddNumber(-lcInstructionsMaxLatitude, lcInstructionsMaxLatitude, Degrees);
	mLatitudeSpin->setObjectName("Latitude");
	mLongitudeSpin = AddNumber(-lcInstructionsMaxAngle, lcInstructionsMaxAngle, Degrees);
	mLongitudeSpin->setObjectName("Longitude");
	mRollSpin = AddNumber(-lcInstructionsMaxAngle, lcInstructionsMaxAngle, Degrees);
	mZoomSpin = AddNumber(lcInstructionsMinZoom * 100.0, lcInstructionsMaxZoom * 100.0, QLatin1String("%"));
	mZoomSpin->setObjectName("Zoom");

	Form->addRow(tr("From above:"), mLatitudeSpin);
	Form->addRow(tr("Around:"), mLongitudeSpin);
	Form->addRow(tr("Roll:"), mRollSpin);
	Form->addRow(tr("Zoom:"), mZoomSpin);

	QPushButton* const MainWindowButton = new QPushButton(tr("Use View of Main Window"), this);
	connect(MainWindowButton, &QPushButton::clicked, this, &lcInstructionsDialog::UseMainWindowView);
	Form->addRow(MainWindowButton);

	mResetViewButton = new QPushButton(tr("Use View of Earlier Steps"), this);
	mResetViewButton->setObjectName("ResetView");
	connect(mResetViewButton, &QPushButton::clicked, this, &lcInstructionsDialog::ResetView);
	Form->addRow(mResetViewButton);

	mThisStepOnlyCheck = new QCheckBox(tr("View for this step only"), this);
	mThisStepOnlyCheck->setToolTip(tr("Otherwise the next steps have the same view, until one with a view of its own."));
	mPageBreakCheck = new QCheckBox(tr("Start a new page"), this);
	mPageBreakCheck->setObjectName("PageBreak");
	mHiddenCheck = new QCheckBox(tr("Show with the next step"), this);
	mHiddenCheck->setObjectName("Hidden");

	for (QCheckBox* Check : { mThisStepOnlyCheck, mPageBreakCheck, mHiddenCheck })
	{
		Form->addRow(Check);
		connect(Check, &QCheckBox::clicked, this, &lcInstructionsDialog::StepSettingsChanged);
	}

	mShowHiddenButton = new QPushButton(this);
	mShowHiddenButton->setObjectName("ShowHidden");
	connect(mShowHiddenButton, &QPushButton::clicked, this, &lcInstructionsDialog::ShowHiddenSteps);
	Form->addRow(mShowHiddenButton);

	mResetItemButton = new QPushButton(tr("Reset Item"), this);
	mResetItemButton->setObjectName("ResetItem");
	mResetItemButton->setToolTip(tr("Makes the place of the selected item automatic again."));
	connect(mResetItemButton, &QPushButton::clicked, this, &lcInstructionsDialog::ResetItem);
	Form->addRow(mResetItemButton);

	mResetAllItemsButton = new QPushButton(tr("Reset All Items"), this);
	mResetAllItemsButton->setObjectName("ResetAllItems");
	mResetAllItemsButton->setToolTip(tr("Makes the places of all items of this step automatic again."));
	connect(mResetAllItemsButton, &QPushButton::clicked, this, &lcInstructionsDialog::ResetAllItems);
	Form->addRow(mResetAllItemsButton);

	Layout->addWidget(mStepGroup);

	mCalloutGroup = new QGroupBox(tr("Callouts"), this);
	mCalloutLayout = new QVBoxLayout(mCalloutGroup);

	mAllUsesCheck = new QCheckBox(tr("In all steps of this model"), this);
	mAllUsesCheck->setObjectName("AllUses");
	mAllUsesCheck->setChecked(true);
	mAllUsesCheck->setToolTip(tr("Changes the callouts of a submodel in all steps that use it, not only in this one."));
	mCalloutLayout->addWidget(mAllUsesCheck);

	mIssueLabel = new QLabel(this);
	mIssueLabel->setObjectName("Issues");
	mIssueLabel->setWordWrap(true);
	mIssueLabel->setTextFormat(Qt::PlainText);

	Layout->addWidget(mCalloutGroup);
	Layout->addWidget(mIssueLabel);
}

const lcInstructionsStep* lcInstructionsDialog::GetCurrentStep() const
{
	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

	if (mCurrentPage >= Pages.size() || mCurrentStep >= Pages[mCurrentPage].Steps.size())
		return nullptr;

	return &Pages[mCurrentPage].Steps[mCurrentStep];
}

// Returns the page with a step. A submodel can be a callout on several pages, so this is the one that is the nearest to the current page.
size_t lcInstructionsDialog::FindStepPage(const lcModel* Model, lcStep Step) const
{
	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();
	std::optional<size_t> NearestPage;
	const auto GetDistance = [this](size_t PageIndex)
	{
		return PageIndex > mCurrentPage ? PageIndex - mCurrentPage : mCurrentPage - PageIndex;
	};

	for (size_t PageIndex = 0; PageIndex < Pages.size(); PageIndex++)
	{
		const std::vector<lcInstructionsStep>& Steps = Pages[PageIndex].Steps;
		const bool HasStep = std::any_of(Steps.begin(), Steps.end(), [Model, Step](const lcInstructionsStep& PageStep) { return PageStep.Model == Model && PageStep.Step == Step; });

		if (HasStep && (!NearestPage || GetDistance(PageIndex) < GetDistance(*NearestPage)))
			NearestPage = PageIndex;
	}

	return NearestPage ? *NearestPage : mInstructions.FindPage(Model, Step);
}

// Makes the pages again, and stays at the page with this step.
void lcInstructionsDialog::UpdateInstructions(const lcModel* Model, lcStep Step)
{
	mInstructions.Update();
	SelectStep(Model, Step);

	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

	{
		const QSignalBlocker Blocker(mPageList);

		while (mPageList->count() > static_cast<int>(Pages.size()))
			delete mPageList->takeItem(mPageList->count() - 1);

		while (mPageList->count() < static_cast<int>(Pages.size()))
			mPageList->addItem(QString::number(mPageList->count() + 1));
	}

	// The items already have the size that they have with a thumbnail, or the list would scroll to the wrong place.
	const double PixelRatio = devicePixelRatioF();
	const QSize ThumbnailSize = (mInstructions.GetPageSize().scaled(lcInstructionsThumbnailSize, lcInstructionsThumbnailSize, Qt::KeepAspectRatio) * PixelRatio).toSize().expandedTo(QSize(1, 1));
	QPixmap EmptyThumbnail(ThumbnailSize);

	EmptyThumbnail.setDevicePixelRatio(PixelRatio);
	EmptyThumbnail.fill(Qt::white);

	const QIcon EmptyIcon(EmptyThumbnail);
	const bool PageSizeChanged = ThumbnailSize != mThumbnailSize;
	mThumbnailSize = ThumbnailSize;

	// Thumbnails of pages that are the same as before are used again.
	std::map<QByteArray, QImage> Thumbnails;

	for (size_t PageIndex = 0; PageIndex < Pages.size(); PageIndex++)
	{
		const QByteArray Key = mInstructions.GetPageKey(PageIndex);
		const auto Thumbnail = mThumbnails.find(Key);
		QListWidgetItem* const Item = mPageList->item(static_cast<int>(PageIndex));

		if (Thumbnail != mThumbnails.end())
		{
			Item->setIcon(QPixmap::fromImage(Thumbnail->second));
			Item->setData(Qt::UserRole, true);
			Thumbnails.emplace(*Thumbnail);
		}
		else
		{
			Item->setData(Qt::UserRole, false);

			// The old one stays until there is a new one, unless there won't be one.
			if (mSlow)
				Item->setIcon(QIcon());
			else if (Item->icon().isNull() || PageSizeChanged)
				Item->setIcon(EmptyIcon);
		}
	}

	mThumbnails = std::move(Thumbnails);
	ShowCurrentPage();
	StartThumbnails();
	mPageTimer.start();
	UpdateControls();
	UpdateActions();
}

void lcInstructionsDialog::StartThumbnails()
{
	if (!mSlow)
		mThumbnailTimer.start();
}

// Shows the page and the step that are the current ones in the list and in the view.
void lcInstructionsDialog::ShowCurrentPage()
{
	const QSignalBlocker Blocker(mPageList);

	mPageList->setCurrentRow(mInstructions.GetPages().empty() ? -1 : static_cast<int>(mCurrentPage));
	mPageTimer.start();
}

// Makes a step the current one, or the one that is next to it. Without a model the page stays the same.
void lcInstructionsDialog::SelectStep(const lcModel* Model, lcStep Step)
{
	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

	if (Model && !mInstructions.HasSteps(Model))
		Model = nullptr;

	mCurrentPage = Model ? FindStepPage(Model, Step) : qMin(mCurrentPage, Pages.empty() ? 0 : Pages.size() - 1);
	mCurrentStep = 0;

	if (Model && mCurrentPage < Pages.size())
	{
		const std::vector<lcInstructionsStep>& Steps = Pages[mCurrentPage].Steps;

		// The last one of the model if the step isn't there any more.
		for (size_t StepIndex = 0; StepIndex < Steps.size(); StepIndex++)
		{
			if (Steps[StepIndex].Model != Model)
				continue;

			mCurrentStep = StepIndex;

			if (Steps[StepIndex].Step >= Step)
				break;
		}
	}

	UpdatePlace();
}

void lcInstructionsDialog::UpdatePlace()
{
	const lcInstructionsStep* const Step = GetCurrentStep();

	mPlace = lcInstructionsPlace();

	if (!Step)
		return;

	mPlace.Model = Step->Model;
	mPlace.ModelName = Step->Model->GetFileName();
	mPlace.Step = Step->Step;

	for (const std::unique_ptr<lcPiece>& Piece : Step->Model->GetPieces())
		if (Piece->GetStepShow() == Step->Step)
			mPlace.Pieces.push_back(static_cast<uint32_t>(Piece->GetId()));
}

// Returns the step that has most of the pieces of the current one now. Returns nothing if all of them are gone.
std::optional<lcStep> lcInstructionsDialog::FindPlace(const lcModel* Model) const
{
	std::map<lcStep, size_t> Counts;
	std::optional<lcStep> Found;

	if (mPlace.Pieces.empty())
		return mPlace.Step;

	for (const uint32_t Id : mPlace.Pieces)
		if (const lcPiece* const Piece = Model->GetPieceList().Find(Id))
			Counts[Piece->GetStepShow()]++;

	for (const auto& [Step, Count] : Counts)
		if (!Found || Count > Counts[*Found] || (Count == Counts[*Found] && Step == mPlace.Step))
			Found = Step;

	return Found;
}

// Shows the models as they are now. Returns false if the current step is gone, then the next one is the current one.
bool lcInstructionsDialog::Refresh(bool Follow)
{
	mRefreshTimer.stop();

	if (!mOutdated || !mProject || mProgress)
		return true;

	QElapsedTimer Timer;
	Timer.start();

	if (const lcInstructionsStep* const Step = GetCurrentStep(); Step && mStartView)
		mUnfinishedView = Step->View;

	if (mPicturesOutdated)
	{
		mRenderer.ClearPartImages();
		mThumbnails.clear();
	}

	mOutdated = false;
	mPicturesOutdated = false;

	const lcModel* const Model = mPlace.Model || mPlace.ModelName.isEmpty() ? mPlace.Model : mProject->GetModel(mPlace.ModelName);
	const std::optional<lcStep> Place = Model ? FindPlace(Model) : std::nullopt;
	const bool HadStep = !mPlace.ModelName.isEmpty();

	UpdateInstructions(Model, Place ? *Place : mPlace.Step);

	const lcInstructionsStep* const Step = GetCurrentStep();
	const bool Kept = !HadStep || (Place && Step && Step->Model == Model && Step->Step == *Place);

	if (!Kept)
	{
		if (RemoveTexts(false) || mStartView)
			ShowMessage(tr("The step was removed meanwhile, so nothing was changed."));

		mStartView.reset();
		mZoomTimer.stop();
		mCurrentItem.reset();
		mPageView->StopDragging();
	}
	else if (mUnfinishedView && mStartView && Step)
		mInstructions.SetStepView(mCurrentPage, mCurrentStep, *mUnfinishedView);

	mUnfinishedView.reset();

	const std::vector<std::pair<const lcModel*, lcStep>> Changes = UpdateModelStates();
	const bool PageRequested = mRequestedPage.has_value();

	if (mRequestedPage)
	{
		const size_t PageCount = mInstructions.GetPages().size();
		const size_t Page = qMin(static_cast<size_t>(*mRequestedPage), PageCount ? PageCount - 1 : 0);

		mRequestedPage.reset();
		FinishZoom();
		mCurrentPage = Page;
		mCurrentStep = 0;
		mCurrentItem.reset();
		UpdatePlace();
		ShowCurrentPage();
	}
	else if (Follow && mFollowAction->isChecked() && !IsInUse())
		FollowChanges(Changes);

	UpdateControls();
	mPageTimer.stop();
	UpdatePageImage();

	// The thumbnails wait until the last change of several ones.
	if (mThumbnailTimer.isActive())
		mThumbnailTimer.start(lcInstructionsThumbnailDelay);

	mRefreshTime = static_cast<int>(Timer.elapsed());
	mLastRefresh.start();

	return Kept && !PageRequested;
}

// Goes to the first page with a step that was changed. Changes of models that aren't used have no page.
void lcInstructionsDialog::FollowChanges(const std::vector<std::pair<const lcModel*, lcStep>>& Changes)
{
	const std::pair<const lcModel*, lcStep>* FirstChange = nullptr;
	size_t FirstPage = 0;

	for (const std::pair<const lcModel*, lcStep>& Change : Changes)
	{
		if (!mInstructions.HasSteps(Change.first))
			continue;

		const size_t Page = FindStepPage(Change.first, Change.second);

		if (FirstChange && Page >= FirstPage)
			continue;

		FirstChange = &Change;
		FirstPage = Page;
	}

	if (!FirstChange || FirstPage == mCurrentPage)
		return;

	mCurrentItem.reset();
	SelectStep(FirstChange->first, FirstChange->second);
	ShowCurrentPage();
}

// Has to be called before something is done with the current step, because it could have moved or be gone. Returns false in the second case.
bool lcInstructionsDialog::ShowChanges()
{
	return mOutdated ? Refresh(false) : true;
}

// The same for a control that belongs to the step, which keeps its new value until it's used. Without the step, the value isn't used and the user is told.
bool lcInstructionsDialog::PrepareChange(const QObject* Control)
{
	{
		const QScopedValueRollback<const QObject*> KeptControl(mKeptControl, Control);

		if (ShowChanges())
		{
			FinishZoom();
			return GetCurrentStep() != nullptr;
		}
	}

	UpdateControls();
	ShowMessage(tr("The step was removed meanwhile, so nothing was changed."));

	return false;
}

// The same for the setup of the pages, which doesn't need a step.
void lcInstructionsDialog::PreparePageChange(const QObject* Control)
{
	const QScopedValueRollback<const QObject*> KeptControl(mKeptControl, Control);

	ShowChanges();
	FinishZoom();
}

void lcInstructionsDialog::FinishChanges()
{
	if (mZoomTimer.isActive())
		FinishZoom();
}

void lcInstructionsDialog::UpdateNextThumbnail()
{
	// The page comes first, and nothing is done in between if it's being changed.
	if (mPageTimer.isActive() || mStartView)
	{
		mThumbnailTimer.start(50);
		return;
	}

	mThumbnailTimer.setInterval(0);

	// Starts again after the pages are updated.
	if (mOutdated || mProgress)
		return;

	// The other ones are drawn when the user scrolls to them.
	for (int Index = qMax(mPageList->indexAt(QPoint(5, 5)).row(), 0); Index < mPageList->count(); Index++)
	{
		QListWidgetItem* const Item = mPageList->item(Index);

		if (mPageList->visualItemRect(Item).top() > mPageList->viewport()->height())
			return;

		if (Item->data(Qt::UserRole).toBool())
			continue;

		QElapsedTimer Timer;
		Timer.start();

		const QSizeF PageSize = mInstructions.GetPageSize();
		const double PixelRatio = devicePixelRatioF();
		const lcResult<QImage> Rendered = mRenderer.RenderPage(Index, qMax(qRound(PageSize.scaled(lcInstructionsThumbnailSize, lcInstructionsThumbnailSize, Qt::KeepAspectRatio).width() * PixelRatio), 1));

		// Models with very many pieces need too long for all pages, they only have numbers.
		mSlow = !Rendered || Timer.elapsed() > lcInstructionsMaxThumbnailTime;

		if (Rendered)
		{
			QImage Image = Rendered.value();

			Image.setDevicePixelRatio(PixelRatio);
			Item->setIcon(QPixmap::fromImage(Image));
			mThumbnails[mInstructions.GetPageKey(Index)] = Image;
		}

		Item->setData(Qt::UserRole, true);

		if (!mSlow)
		{
			mThumbnailTimer.start();
			return;
		}

		for (int Row = 0; Row < mPageList->count(); Row++)
			if (QListWidgetItem* const Other = mPageList->item(Row); !Other->data(Qt::UserRole).toBool())
				Other->setIcon(QIcon());

		mPageList->scrollToItem(mPageList->currentItem());

		return;
	}
}

void lcInstructionsDialog::UpdatePageImage()
{
	if (mOutdated)
	{
		// It's done when the window can be seen again.
		if (!isMinimized())
			Refresh();

		return;
	}

	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

	if (mCurrentPage >= Pages.size())
	{
		mPageView->SetMessage(tr("The model has no pieces, so there are no pages."));
		return;
	}

	const QSizeF PageSize = mInstructions.GetPageSize();
	const lcResult<QImage> Image = mRenderer.RenderPage(mCurrentPage, mPageView->GetImageSize(PageSize).width());

	if (!Image)
	{
		mPageView->SetMessage(Image.error());
		return;
	}

	std::vector<QRectF> Steps;

	for (const lcInstructionsStep& Step : Pages[mCurrentPage].Steps)
		Steps.push_back(Step.Rect);

	mPageView->SetPage(Image.value(), Steps, static_cast<int>(mCurrentStep), PageSize);
	UpdateItems();
}

const lcInstructionsElement* lcInstructionsDialog::GetCurrentItem() const
{
	if (!GetCurrentStep() || !mCurrentItem)
		return nullptr;

	const std::vector<lcInstructionsElement>& Elements = mInstructions.GetPages()[mCurrentPage].Elements;
	const auto Element = std::find_if(Elements.begin(), Elements.end(), [this](const lcInstructionsElement& Candidate) { return Candidate.StepIndex == mCurrentStep && Candidate.Id == *mCurrentItem; });

	return Element != Elements.end() ? &*Element : nullptr;
}

void lcInstructionsDialog::UpdateItems()
{
	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

	if (mCurrentPage >= Pages.size())
		return;

	const lcInstructionsPage& Page = Pages[mCurrentPage];
	const lcInstructionsElement* const CurrentItem = GetCurrentItem();
	std::vector<QRectF> Items, Frames{ mInstructions.GetPageArea() };

	for (const lcInstructionsElement& Element : Page.Elements)
		Items.push_back(Element.Rect);

	for (const lcInstructionsStep& Step : Page.Steps)
		if (!Step.Parent)
			Frames.push_back(Step.Rect);

	mPageView->SetItems(Items, Frames, mInstructions.GetMoveArea(), CurrentItem ? static_cast<int>(CurrentItem - Page.Elements.data()) : -1);
}

void lcInstructionsDialog::UpdateControls()
{
	const QScopedValueRollback<bool> Updating(mUpdating, true);
	const lcInstructionsSettings& Settings = mInstructions.GetSettings();
	const double Scale = mInches ? 1.0 / lcInstructionsMillimetersPerInch : 1.0;
	const bool Landscape = Settings.Width > Settings.Height;
	int PaperIndex = 0;

	while (PaperIndex < static_cast<int>(gInstructionsPapers.size()))
	{
		const lcInstructionsPaper& Paper = gInstructionsPapers[PaperIndex];

		if (qAbs(qMin(Settings.Width, Settings.Height) - Paper.Width) < 0.05f && qAbs(qMax(Settings.Width, Settings.Height) - Paper.Height) < 0.05f)
			break;

		PaperIndex++;
	}

	const auto SetIndex = [this](QComboBox* Combo, int Index)
	{
		if (Combo != mKeptControl)
			Combo->setCurrentIndex(Index);
	};
	const auto SetNumber = [this](auto* Spin, auto Value)
	{
		// The user is typing in it.
		if (Spin != mKeptControl && !lcHasNewText(Spin))
			Spin->setValue(Value);
	};
	const auto SetChecked = [this](QCheckBox* Check, bool Checked)
	{
		if (Check != mKeptControl)
			Check->setChecked(Checked);
	};

	SetIndex(mSizeCombo, PaperIndex);
	SetIndex(mOrientationCombo, Landscape ? 1 : 0);
	SetNumber(mWidthSpin, Settings.Width * Scale);
	SetNumber(mHeightSpin, Settings.Height * Scale);
	SetNumber(mMarginSpins[0], Settings.MarginLeft * Scale);
	SetNumber(mMarginSpins[1], Settings.MarginTop * Scale);
	SetNumber(mMarginSpins[2], Settings.MarginRight * Scale);
	SetNumber(mMarginSpins[3], Settings.MarginBottom * Scale);
	SetNumber(mRowsSpin, Settings.Rows);
	SetNumber(mColumnsSpin, Settings.Columns);
	SetIndex(mDirectionCombo, Settings.Vertical ? 1 : 0);
	SetChecked(mStepNumberCheck, Settings.StepNumber);
	SetChecked(mPartsListCheck, Settings.PartsList);
	SetChecked(mBillOfMaterialsCheck, Settings.BillOfMaterials);
	SetChecked(mHighlightCheck, Settings.Highlight);

	const lcInstructionsStep* const Step = GetCurrentStep();

	mStepGroup->setEnabled(Step != nullptr);
	UpdateCalloutControls(Step);

	const lcInstructionsElement* const CurrentItem = GetCurrentItem();

	mResetItemButton->setEnabled(CurrentItem && CurrentItem->Moved);
	mResetAllItemsButton->setEnabled(Step && !Step->Parent && !Step->Model->GetInstructionsData().GetStep(Step->Step).Rects.empty());

	for (QPushButton* const Button : { mResetItemButton, mResetAllItemsButton })
		Button->setVisible(mMoveItemsAction->isChecked() || mResetAllItemsButton->isEnabled());

	if (!Step)
	{
		mStepGroup->setTitle(tr("No step"));
		mShowHiddenButton->hide();
		return;
	}

	const lcInstructionsModelData& Data = Step->Model->GetInstructionsData();
	const lcInstructionsStepData StepData = Data.GetStep(Step->Step);
	int HiddenCount = 0;

	for (auto StepIt = Data.GetSteps().lower_bound(Step->FirstStep); StepIt != Data.GetSteps().end() && StepIt->first <= Step->Step; ++StepIt)
		HiddenCount += StepIt->second.Hidden ? 1 : 0;

	mStepGroup->setTitle(tr("Step %1 of %2").arg(QString::number(Step->Step), Step->Model->GetFileName()));
	SetNumber(mLatitudeSpin, Step->View.Latitude);
	SetNumber(mLongitudeSpin, Step->View.Longitude);
	SetNumber(mRollSpin, Step->View.Roll);
	SetNumber(mZoomSpin, Step->View.Zoom * 100.0);
	SetChecked(mThisStepOnlyCheck, StepData.View && StepData.View->ThisStepOnly);
	mResetViewButton->setEnabled(StepData.View.has_value());
	SetChecked(mPageBreakCheck, StepData.PageBreak);
	SetChecked(mHiddenCheck, StepData.Hidden);
	mShowHiddenButton->setVisible(HiddenCount > 0);
	mShowHiddenButton->setText(tr("Show %n Hidden Step(s)", "", HiddenCount));
}

void lcInstructionsDialog::UpdateCalloutControls(const lcInstructionsStep* Step)
{
	const size_t Count = Step && !Step->Parent ? Step->SubModels.size() : 0;
	QStringList Issues;

	while (mCalloutChecks.size() > Count)
	{
		// It can be the one that was just clicked.
		mCalloutChecks.back()->hide();
		mCalloutChecks.back()->deleteLater();
		mCalloutChecks.pop_back();
	}

	while (mCalloutChecks.size() < Count)
	{
		QCheckBox* const Check = new QCheckBox(this);

		Check->setToolTip(tr("Shows the steps of this submodel in a box next to the step, instead of on pages of its own."));
		connect(Check, &QCheckBox::clicked, this, &lcInstructionsDialog::CalloutClicked);
		mCalloutLayout->insertWidget(static_cast<int>(mCalloutChecks.size()), Check);
		mCalloutChecks.push_back(Check);
	}

	if (Step)
	{
		const std::map<lcStep, lcInstructionsStepData>& Steps = Step->Model->GetInstructionsData().GetSteps();

		for (size_t Index = 0; Index < Count; Index++)
		{
			const lcInstructionsSubModel& SubModel = Step->SubModels[Index];
			const QString Name = SubModel.Model->GetFileName();
			bool Callout = false;

			for (auto StepIt = Steps.lower_bound(Step->FirstStep); StepIt != Steps.end() && StepIt->first <= Step->Step; ++StepIt)
				Callout |= StepIt->second.HasCallout(Name);

			mCalloutChecks[Index]->setProperty("SubModel", Name);
			mCalloutChecks[Index]->setText(QString("%1%2 %3").arg(QString::number(SubModel.Count), QChar(0x00d7), Name).replace(QLatin1Char('&'), QLatin1String("&&")));
			mCalloutChecks[Index]->setChecked(Callout);
		}

		for (const lcInstructionsIssue& Issue : mInstructions.GetIssues())
			if (Issue.Model == Step->Model && Issue.Step >= Step->FirstStep && Issue.Step <= Step->Step)
				Issues.append(Issue.Text);
	}

	mCalloutGroup->setVisible(Count > 0);
	mIssueLabel->setText(Issues.join(QLatin1Char('\n')));
	mIssueLabel->setVisible(!Issues.isEmpty());
}

void lcInstructionsDialog::UpdateActions()
{
	const bool HasPages = !mInstructions.GetPages().empty();

	RemoveLostChanges();

	const lcInstructionsChange* const UndoChange = GetUndoChange();
	const lcInstructionsChange* const RedoChange = GetRedoChange();

	const auto SetAction = [](QAction* Action, const lcInstructionsChange* Change, bool Enabled, const QString& Text, const QString& OtherText)
	{
		Action->setEnabled(Enabled);
		Action->setToolTip(!Change ? Action->text() : (Enabled ? Text.arg(Change->Model->GetFileName(), Change->Description) : OtherText.arg(Change->Model->GetFileName())));
	};

	// Never takes back a change that was made somewhere else.
	SetAction(mUndoAction, UndoChange, UndoChange && UndoChange->Model->GetCurrentHistoryRevision() == UndoChange->Revision, tr("Undo in %1: %2"), tr("%1 was changed somewhere else since then. Use Undo in the main window."));
	SetAction(mRedoAction, RedoChange, RedoChange && RedoChange->Model->GetNextRedoRevision() == RedoChange->Revision, tr("Redo in %1: %2"), tr("%1 was changed somewhere else since then. Use Redo in the main window."));

	// The pages are only gone for a moment.
	if (mOutdated)
		return;

	mPdfAction->setEnabled(HasPages);
	mImagesAction->setEnabled(HasPages);
	mPrintAction->setEnabled(HasPages);
}

// The history of a model doesn't have a change any more if there was another one after it was undone.
void lcInstructionsDialog::RemoveLostChanges()
{
	mChanges.erase(std::remove_if(mChanges.begin(), mChanges.end(), [](const lcInstructionsChange& Change)
	{
		return !Change.Model->HasUndoRevision(Change.Revision) && !Change.Model->HasRedoRevision(Change.Revision);
	}), mChanges.end());
}

// Returns the last change that isn't undone.
const lcInstructionsChange* lcInstructionsDialog::GetUndoChange() const
{
	const auto Change = std::find_if(mChanges.rbegin(), mChanges.rend(), [](const lcInstructionsChange& Candidate) { return Candidate.Model->HasUndoRevision(Candidate.Revision); });

	return Change != mChanges.rend() ? &*Change : nullptr;
}

// Returns the first one that is undone after that.
const lcInstructionsChange* lcInstructionsDialog::GetRedoChange() const
{
	const lcInstructionsChange* const UndoChange = GetUndoChange();
	const size_t Index = UndoChange ? UndoChange - mChanges.data() + 1 : 0;

	return Index < mChanges.size() ? &mChanges[Index] : nullptr;
}

void lcInstructionsDialog::SetCurrentPage(int Page)
{
	mPageList->setCurrentRow(Page);
}

void lcInstructionsDialog::CurrentPageChanged(int Page)
{
	if (Page < 0)
		return;

	// The list can't get other pages now, it's still using the current one.
	if (mOutdated)
	{
		mRequestedPage = Page;
		mRefreshTimer.start(0);
		return;
	}

	if (mStartView)
	{
		FinishZoom();

		// It went back to the page that was changed.
		const QSignalBlocker Blocker(mPageList);
		mPageList->setCurrentRow(Page);
	}

	mCurrentPage = Page;
	mCurrentStep = 0;
	mCurrentItem.reset();
	UpdatePlace();
	mPageTimer.start();
	UpdateControls();
}

void lcInstructionsDialog::StepClicked(int StepIndex)
{
	if (static_cast<size_t>(StepIndex) == mCurrentStep)
		return;

	FinishZoom();

	mCurrentStep = StepIndex;
	UpdatePlace();
	mPageTimer.start();
	UpdateControls();
}

// The window doesn't follow its own changes.
void lcInstructionsDialog::UpdateModelSteps(const lcModel* Model)
{
	const auto State = mModelStates.find(Model);

	if (State != mModelStates.end())
		State->second.Steps = Model->GetInstructionsData().GetSteps();
}

void lcInstructionsDialog::ChangeData(lcModel* Model, const lcInstructionsModelData& Data, const QString& Description)
{
	if (Data == Model->GetInstructionsData())
		return;

	{
		const QScopedValueRollback<bool> ChangingModel(mChangingModel, true);
		Model->SetInstructionsDataAction(Data, Description);
	}

	UpdateModelSteps(Model);
	mChanges.erase(std::remove_if(mChanges.begin(), mChanges.end(), [](const lcInstructionsChange& Change) { return !Change.Model->HasUndoRevision(Change.Revision); }), mChanges.end());
	mChanges.push_back(lcInstructionsChange{ Model, Model->GetCurrentHistoryRevision(), Description });
}

void lcInstructionsDialog::ChangeStep(const std::function<void(lcInstructionsStepData&)>& Change, const QString& Description)
{
	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!Step)
		return;

	lcModel* const Model = Step->Model;
	const lcStep StepNumber = Step->Step;
	lcInstructionsModelData Data = Model->GetInstructionsData();
	lcInstructionsStepData StepData = Data.GetStep(StepNumber);

	Change(StepData);
	Data.SetStep(StepNumber, StepData);
	ChangeData(Model, Data, Description);
	UpdateInstructions(Model, StepNumber);
}

void lcInstructionsDialog::ChangeView(const lcInstructionsStepData::lcStepView& View, const QString& Description)
{
	ChangeStep([&View](lcInstructionsStepData& Data)
	{
		Data.View = View;
	}, Description);
}

void lcInstructionsDialog::PageSizeChanged()
{
	PreparePageChange(sender());

	const int PaperIndex = mSizeCombo->currentIndex();

	if (PaperIndex < static_cast<int>(gInstructionsPapers.size()))
	{
		const lcInstructionsPaper& Paper = gInstructionsPapers[PaperIndex];
		const bool Landscape = mOrientationCombo->currentIndex() == 1;
		const double Scale = mInches ? 1.0 / lcInstructionsMillimetersPerInch : 1.0;
		const QScopedValueRollback<bool> Updating(mUpdating, true);

		mWidthSpin->setValue((Landscape ? Paper.Height : Paper.Width) * Scale);
		mHeightSpin->setValue((Landscape ? Paper.Width : Paper.Height) * Scale);
	}
	else if ((mWidthSpin->value() > mHeightSpin->value()) != (mOrientationCombo->currentIndex() == 1))
	{
		const QScopedValueRollback<bool> Updating(mUpdating, true);
		const double Width = mWidthSpin->value();

		mWidthSpin->setValue(mHeightSpin->value());
		mHeightSpin->setValue(Width);
	}

	ApplyPageSettings();
}

void lcInstructionsDialog::PageSettingsChanged()
{
	if (mUpdating)
		return;

	PreparePageChange(sender());
	ApplyPageSettings();
}

void lcInstructionsDialog::ApplyPageSettings()
{
	lcModel* const Model = mProject ? mProject->GetMainModel() : nullptr;

	if (!Model)
		return;

	lcInstructionsModelData Data = Model->GetInstructionsData();
	const lcInstructionsSettings Old = Data.mSettings;
	const double Scale = mInches ? lcInstructionsMillimetersPerInch : 1.0;
	const auto SetLength = [Scale](float& Value, const QDoubleSpinBox* Spin)
	{
		// The control has fewer digits, which is not a change.
		if (qAbs(Value / Scale - Spin->value()) > std::pow(0.1, Spin->decimals()) * 0.51)
			Value = static_cast<float>(Spin->value() * Scale);
	};

	SetLength(Data.mSettings.Width, mWidthSpin);
	SetLength(Data.mSettings.Height, mHeightSpin);

	// The size of a paper isn't a whole number of the digits that are shown.
	for (const lcInstructionsPaper& Paper : gInstructionsPapers)
	{
		if (qAbs(Data.mSettings.Width - Paper.Width) < 0.02f && qAbs(Data.mSettings.Height - Paper.Height) < 0.02f)
			std::tie(Data.mSettings.Width, Data.mSettings.Height) = std::make_pair(Paper.Width, Paper.Height);
		else if (qAbs(Data.mSettings.Width - Paper.Height) < 0.02f && qAbs(Data.mSettings.Height - Paper.Width) < 0.02f)
			std::tie(Data.mSettings.Width, Data.mSettings.Height) = std::make_pair(Paper.Height, Paper.Width);
	}

	SetLength(Data.mSettings.MarginLeft, mMarginSpins[0]);
	SetLength(Data.mSettings.MarginTop, mMarginSpins[1]);
	SetLength(Data.mSettings.MarginRight, mMarginSpins[2]);
	SetLength(Data.mSettings.MarginBottom, mMarginSpins[3]);
	Data.mSettings.Rows = mRowsSpin->value();
	Data.mSettings.Columns = mColumnsSpin->value();
	Data.mSettings.Vertical = mDirectionCombo->currentIndex() == 1;
	Data.mSettings.StepNumber = mStepNumberCheck->isChecked();
	Data.mSettings.PartsList = mPartsListCheck->isChecked();
	Data.mSettings.BillOfMaterials = mBillOfMaterialsCheck->isChecked();
	Data.mSettings.Highlight = mHighlightCheck->isChecked();

	const QString Error = Data.mSettings.GetError();

	if (!Error.isEmpty())
	{
		ShowMessage(Error);
		QApplication::beep();
		UpdateControls();
		return;
	}

	if (Data.mSettings == Old)
	{
		UpdateControls();
		return;
	}

	ChangeData(Model, Data, tr("Instructions Page Setup"));

	if (const lcInstructionsStep* const Step = GetCurrentStep())
		UpdateInstructions(Step->Model, Step->Step);
	else
		UpdateInstructions(nullptr, 1);
}

void lcInstructionsDialog::StepSettingsChanged()
{
	if (mUpdating || !PrepareChange(sender()))
		return;

	const lcInstructionsStep* const Step = GetCurrentStep();

	lcInstructionsStepData::lcStepView View = Step->View;
	bool ViewChanged = false;
	const auto SetNumber = [&ViewChanged](float& Value, const QDoubleSpinBox* Spin, float Scale)
	{
		if (qAbs(Value * Scale - Spin->value()) < 0.051)
			return;

		Value = static_cast<float>(Spin->value()) / Scale;
		ViewChanged = true;
	};

	SetNumber(View.Latitude, mLatitudeSpin, 1.0f);
	SetNumber(View.Longitude, mLongitudeSpin, 1.0f);
	SetNumber(View.Roll, mRollSpin, 1.0f);
	SetNumber(View.Zoom, mZoomSpin, 100.0f);

	const bool ThisStepOnly = mThisStepOnlyCheck->isChecked();
	const bool PageBreak = mPageBreakCheck->isChecked();
	const bool Hidden = mHiddenCheck->isChecked();

	ChangeStep([&](lcInstructionsStepData& Data)
	{
		if (ViewChanged || ThisStepOnly || Data.View)
		{
			Data.View = View;
			Data.View->ThisStepOnly = ThisStepOnly;
		}

		Data.PageBreak = PageBreak;
		Data.Hidden = Hidden;
	}, ViewChanged ? tr("Instructions View") : tr("Instructions Step"));
}

void lcInstructionsDialog::UseMainWindowView()
{
	const lcView* const ActiveView = gMainWindow ? gMainWindow->GetActiveView() : nullptr;

	if (!ActiveView || !PrepareChange(nullptr))
		return;

	const lcInstructionsStep* const Step = GetCurrentStep();

	const lcVector3 Front = lcNormalize(ActiveView->GetWorldCameraDirection() * -1.0f);
	lcInstructionsStepData::lcStepView View = Step->View;

	View.Latitude = asinf(qBound(-1.0f, Front.z, 1.0f)) * LC_RTOD;
	View.Roll = 0.0f;

	// From straight above there is no direction, it's in the way up.
	if (qAbs(Front.z) < 0.9999f)
		View.Longitude = atan2f(Front.x, -Front.y) * LC_RTOD;

	ChangeView(View, tr("Instructions View"));
}

void lcInstructionsDialog::ResetView()
{
	if (!PrepareChange(nullptr))
		return;

	ChangeStep([](lcInstructionsStepData& Data)
	{
		Data.View.reset();
	}, tr("Instructions View"));
}

void lcInstructionsDialog::ShowHiddenSteps()
{
	if (!PrepareChange(nullptr))
		return;

	const lcInstructionsStep* const Step = GetCurrentStep();
	lcModel* const Model = Step->Model;
	const lcStep FirstStep = Step->FirstStep;
	lcInstructionsModelData Data = Model->GetInstructionsData();

	for (const auto& [HiddenStep, HiddenData] : Model->GetInstructionsData().GetSteps())
	{
		if (HiddenStep < FirstStep || HiddenStep > Step->Step || !HiddenData.Hidden)
			continue;

		lcInstructionsStepData StepData = HiddenData;

		StepData.Hidden = false;
		Data.SetStep(HiddenStep, StepData);
	}

	ChangeData(Model, Data, tr("Instructions Step"));
	UpdateInstructions(Model, FirstStep);
}

void lcInstructionsDialog::SetMoveItems(bool MoveItems)
{
	FinishZoom();
	mCurrentItem.reset();
	mPageView->SetMoveItems(MoveItems);
	mHint = MoveItems ? tr("Drag an item to move it, or its edges to change its size. Hold Shift to place it freely, press Escape while dragging to cancel.") : tr("Drag the model to turn it, use the mouse wheel to change its size.");
	statusBar()->showMessage(mHint);
	UpdateItems();
	UpdateControls();
}

void lcInstructionsDialog::ItemClicked(int ItemIndex)
{
	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

	if (mCurrentPage >= Pages.size() || ItemIndex >= static_cast<int>(Pages[mCurrentPage].Elements.size()))
		return;

	mCurrentItem = Pages[mCurrentPage].Elements[ItemIndex].Id;
	mCurrentStep = Pages[mCurrentPage].Elements[ItemIndex].StepIndex;
	UpdatePlace();
	UpdateControls();
}

void lcInstructionsDialog::ItemMoved(int ItemIndex, const QRectF& Rect)
{
	ItemClicked(ItemIndex);

	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!GetCurrentItem() || !Step)
		return;

	const QRectF Relative = lcGetInstructionsRelativeRect(Rect, Step->Rect);
	const lcInstructionsElementId Item = *mCurrentItem;

	ChangeStep([&](lcInstructionsStepData& Data)
	{
		Data.SetRect(Item, lcInstructionsRect{ static_cast<float>(Relative.left()), static_cast<float>(Relative.top()), static_cast<float>(Relative.width()), static_cast<float>(Relative.height()) });
	}, tr("Move Instructions Item"));
}

void lcInstructionsDialog::ResetItem()
{
	if (!PrepareChange(nullptr))
		return;

	if (!GetCurrentItem())
		return;

	const lcInstructionsElementId Item = *mCurrentItem;

	ChangeStep([&Item](lcInstructionsStepData& Data)
	{
		Data.SetRect(Item, std::nullopt);
	}, tr("Reset Instructions Item"));
}

void lcInstructionsDialog::ResetAllItems()
{
	if (!PrepareChange(nullptr))
		return;

	ChangeStep([](lcInstructionsStepData& Data)
	{
		Data.Rects.clear();
	}, tr("Reset Instructions Items"));
}

void lcInstructionsDialog::CalloutClicked()
{
	const auto Check = std::find(mCalloutChecks.begin(), mCalloutChecks.end(), sender());

	if (Check == mCalloutChecks.end())
		return;

	const QString Name = (*Check)->property("SubModel").toString();
	const bool Callout = (*Check)->isChecked();

	if (!PrepareChange(nullptr))
		return;

	const lcInstructionsStep* const Step = GetCurrentStep();
	const auto StepSubModel = std::find_if(Step->SubModels.begin(), Step->SubModels.end(), [&Name](const lcInstructionsSubModel& Candidate) { return Candidate.Model->GetFileName() == Name; });

	if (StepSubModel == Step->SubModels.end())
	{
		UpdateControls();
		ShowMessage(tr("The step doesn't use this submodel any more, so nothing was changed."));
		return;
	}

	lcModel* const Model = Step->Model;
	const lcStep StepNumber = Step->Step;
	const lcModel* const SubModel = StepSubModel->Model;
	lcInstructionsModelData Data = Model->GetInstructionsData();

	for (const lcStep SubModelStep : lcInstructions::GetSubModelSteps(Model, SubModel))
	{
		if (!mAllUsesCheck->isChecked() && (SubModelStep < Step->FirstStep || SubModelStep > StepNumber))
			continue;

		lcInstructionsStepData StepData = Data.GetStep(SubModelStep);

		if (StepData.Callouts.size() < lcInstructionsMaxCallouts || !Callout)
			StepData.SetCallout(SubModel->GetFileName(), Callout);

		Data.SetStep(SubModelStep, StepData);
	}

	ChangeData(Model, Data, tr("Instructions Callout"));
	UpdateInstructions(Model, StepNumber);
}

void lcInstructionsDialog::PageTurned(const QPoint& Distance, bool Finished)
{
	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!Step)
		return;

	if (!mStartView || mZoomTimer.isActive())
	{
		FinishZoom();
		mStartView = GetCurrentStep()->View;
	}

	lcInstructionsStepData::lcStepView View = *mStartView;

	View.Latitude = qBound(-lcInstructionsMaxLatitude, View.Latitude + Distance.y() * 0.5f, lcInstructionsMaxLatitude);
	View.Longitude = std::remainder(View.Longitude - Distance.x() * 0.5f, 360.0f);

	if (Finished)
	{
		mStartView.reset();
		ChangeView(View, tr("Instructions View"));
		return;
	}

	mInstructions.SetStepView(mCurrentPage, mCurrentStep, View);
	mPageTimer.start();
	UpdateControls();
}

void lcInstructionsDialog::PageZoomed(int Delta)
{
	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!Step)
		return;

	if (!mStartView)
		mStartView = Step->View;

	lcInstructionsStepData::lcStepView View = Step->View;

	View.Zoom = qBound(lcInstructionsMinZoom, View.Zoom * std::pow(1.1f, Delta / 120.0f), lcInstructionsMaxZoom);

	mInstructions.SetStepView(mCurrentPage, mCurrentStep, View);
	mPageTimer.start();
	mZoomTimer.start();
	UpdateControls();
}

// All turns of the wheel that follow each other are one change.
void lcInstructionsDialog::FinishZoom()
{
	mZoomTimer.stop();

	if (!mStartView)
		return;

	// The view is dropped if its step is gone.
	ShowChanges();

	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!mStartView || !Step)
		return;

	const lcInstructionsStepData::lcStepView View = Step->View;

	mStartView.reset();
	ChangeView(View, tr("Instructions View"));
}

void lcInstructionsDialog::Undo()
{
	ShowChanges();
	FinishZoom();

	const lcInstructionsChange* const Change = GetUndoChange();

	if (!Change || Change->Model->GetCurrentHistoryRevision() != Change->Revision)
		return;

	lcModel* const Model = Change->Model;
	const quint64 Revision = Change->Revision;
	const QString Description = Change->Description;
	const lcInstructionsStep* const Step = GetCurrentStep();
	const lcStep StepNumber = Step && Step->Model == Model ? Step->Step : 1;
	const lcModel* const StepModel = Step ? Step->Model : nullptr;

	lcResult<void> Result;

	{
		const QScopedValueRollback<bool> ChangingModel(mChangingModel, true);

		// Something else can be selected since then.
		while (Result && Model->GetCurrentHistoryRevision() == Revision)
			Result = Model->Undo();
	}

	if (!Result)
	{
		ShowResult(Result, tr("Undo"));
		return;
	}

	UpdateModelSteps(Model);
	ShowMessage(tr("Undone in %1: %2").arg(Model->GetFileName(), Description));
	UpdateInstructions(StepModel, StepModel == Model ? StepNumber : Step ? Step->Step : 1);
}

void lcInstructionsDialog::Redo()
{
	ShowChanges();
	FinishZoom();

	const lcInstructionsChange* const Change = GetRedoChange();

	if (!Change || Change->Model->GetNextRedoRevision() != Change->Revision)
		return;

	lcModel* const Model = Change->Model;
	const quint64 Revision = Change->Revision;
	const QString Description = Change->Description;
	const lcInstructionsStep* const Step = GetCurrentStep();
	const lcModel* const StepModel = Step ? Step->Model : nullptr;
	const lcStep StepNumber = Step ? Step->Step : 1;

	lcResult<void> Result;

	{
		const QScopedValueRollback<bool> ChangingModel(mChangingModel, true);

		while (Result && Model->GetCurrentHistoryRevision() != Revision && Model->CanRedo())
			Result = Model->Redo();
	}

	if (!Result)
	{
		ShowResult(Result, tr("Redo"));
		return;
	}

	UpdateModelSteps(Model);
	ShowMessage(tr("Repeated in %1: %2").arg(Model->GetFileName(), Description));
	UpdateInstructions(StepModel, StepNumber);
}

void lcInstructionsDialog::ShowResult(const lcResult<void>& Result, const QString& Title)
{
	if (!Result)
		QMessageBox::warning(this, Title, Result.error());
}

bool lcInstructionsDialog::GetExportOptions(const QString& Title, lcInstructionsExportOptions& Options)
{
	const int PageCount = static_cast<int>(mInstructions.GetPages().size());
	QDialog Dialog(this);
	QFormLayout* const Form = new QFormLayout(&Dialog);
	QSpinBox* const FromSpin = new QSpinBox(&Dialog);
	QSpinBox* const ToSpin = new QSpinBox(&Dialog);
	QSpinBox* const DpiSpin = new QSpinBox(&Dialog);
	QDialogButtonBox* const Buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &Dialog);

	Dialog.setWindowTitle(Title);
	FromSpin->setRange(1, PageCount);
	ToSpin->setRange(1, PageCount);
	ToSpin->setValue(PageCount);
	DpiSpin->setRange(lcInstructionsMinDpi, lcInstructionsMaxDpi);
	DpiSpin->setValue(Options.Dpi);
	DpiSpin->setSingleStep(50);
	DpiSpin->setSuffix(tr(" dpi"));

	Form->addRow(tr("First page:"), FromSpin);
	Form->addRow(tr("Last page:"), ToSpin);
	Form->addRow(tr("Resolution of the pictures:"), DpiSpin);
	Form->addRow(Buttons);

	connect(FromSpin, qOverload<int>(&QSpinBox::valueChanged), ToSpin, &QSpinBox::setMinimum);
	connect(Buttons, &QDialogButtonBox::accepted, &Dialog, &QDialog::accept);
	connect(Buttons, &QDialogButtonBox::rejected, &Dialog, &QDialog::reject);

	if (Dialog.exec() != QDialog::Accepted)
		return false;

	Options.FirstPage = FromSpin->value();
	Options.LastPage = ToSpin->value();
	Options.Dpi = DpiSpin->value();

	return true;
}

QString lcInstructionsDialog::GetExportFileName(const QString& Suffix) const
{
	const QString FileName = mProject->GetFileName();

	if (FileName.isEmpty())
		return tr("Instructions") + Suffix;

	const QFileInfo Info(FileName);

	return Info.dir().filePath(Info.completeBaseName() + Suffix);
}

// Shows the progress of a function that draws the pages. Returns false if the user canceled it.
bool lcInstructionsDialog::RunExport(const QString& Title, const std::function<void(const std::function<bool(int, int)>&)>& Export)
{
	bool Canceled = false;

	// All pages have to be from the same state of the models. Nobody can change them until the end, because the progress blocks the windows and the tools.
	ShowChanges();

	{
		lcInstructionsProgress Progress(this, Title);
		const QScopedValueRollback<lcInstructionsProgress*> CurrentProgress(mProgress, &Progress);

		Export([this, &Progress, &Canceled](int Page, int Count)
		{
			Canceled = !Progress(Page, Count) || mOutdated || !mProject;

			return !Canceled;
		});
	}

	if (mOutdated)
	{
		StartRefresh();
		ShowMessage(tr("The model was changed meanwhile, so nothing was exported."));
	}

	StartThumbnails();

	if (mCloseAfterExport)
		QTimer::singleShot(0, this, &QWidget::close);

	return !Canceled;
}

void lcInstructionsDialog::ExportPdf()
{
	ShowChanges();
	FinishZoom();

	if (mInstructions.GetPages().empty())
		return;

	lcInstructionsExportOptions Options;

	if (!GetExportOptions(tr("Export PDF"), Options))
		return;

	QString FileName = QFileDialog::getSaveFileName(this, tr("Export PDF"), GetExportFileName(".pdf"), tr("PDF Files (*.pdf)"));

	if (FileName.isEmpty())
		return;

	Options.Overwrite = true;

	// The dialog didn't ask if this file can be replaced.
	if (QFileInfo(FileName).suffix().isEmpty())
	{
		FileName += QLatin1String(".pdf");
		Options.Overwrite = !QFile::exists(FileName);
	}

	lcResult<void> Result;

	const bool Finished = RunExport(tr("Export PDF"), [&](const std::function<bool(int, int)>& Progress)
	{
		Options.Progress = Progress;
		Result = mRenderer.ExportPdf(FileName, Options);
	});

	if (Finished)
		ShowResult(Result, tr("Export PDF"));
}

void lcInstructionsDialog::ExportImages()
{
	ShowChanges();
	FinishZoom();

	if (mInstructions.GetPages().empty())
		return;

	lcInstructionsExportOptions Options;

	Options.Dpi = 150;

	if (!GetExportOptions(tr("Export Images"), Options))
		return;

	QString FileName = QFileDialog::getSaveFileName(this, tr("Export Images"), GetExportFileName(".png"), tr("PNG Files (*.png)"), nullptr, QFileDialog::DontConfirmOverwrite);

	if (FileName.isEmpty())
		return;

	if (QFileInfo(FileName).suffix().isEmpty())
		FileName += QLatin1String(".png");

	lcShowExportLeftovers(this, tr("Export Images"), lcExportFolder::RestoreFiles(QFileInfo(FileName).dir()));

	QStringList Existing;

	for (const QString& PageFileName : lcInstructionsRenderer::GetPngFileNames(FileName, Options.FirstPage, Options.LastPage))
		if (QFile::exists(PageFileName))
			Existing.append(QFileInfo(PageFileName).fileName());

	if (!Existing.isEmpty())
	{
		const QString Text = tr("%n file(s) already exist, the first one is '%1'. Do you want to replace them?", "", static_cast<int>(Existing.size())).arg(Existing.front());

		if (QMessageBox::question(this, tr("Export Images"), Text) != QMessageBox::Yes)
			return;

		Options.Overwrite = true;
	}

	QString Error;

	const bool Finished = RunExport(tr("Export Images"), [&](const std::function<bool(int, int)>& Progress)
	{
		Options.Progress = Progress;

		if (const lcResult<QStringList> Result = mRenderer.ExportPng(FileName, Options); !Result)
			Error = Result.error();
	});

	if (Finished && !Error.isEmpty())
		QMessageBox::warning(this, tr("Export Images"), Error);
}

void lcInstructionsDialog::ShowPrintDialog()
{
#ifndef QT_NO_PRINTER
	ShowChanges();
	FinishZoom();

	if (mInstructions.GetPages().empty())
		return;

	QPrinter Printer(QPrinter::HighResolution);

	mRenderer.SetupPrinter(Printer);

	QPrintDialog PrintDialog(&Printer, this);

	PrintDialog.setOption(QAbstractPrintDialog::PrintPageRange);
	PrintDialog.setMinMax(1, static_cast<int>(mInstructions.GetPages().size()));

	if (PrintDialog.exec() != QDialog::Accepted)
		return;

	lcResult<void> Result;

	RunExport(tr("Print"), [&](const std::function<bool(int, int)>& Progress)
	{
		Result = mRenderer.Print(&Printer, lcInstructionsPrintDpi, Progress, false);
	});

	ShowResult(Result, tr("Print"));
#endif
}
