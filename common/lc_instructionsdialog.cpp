#include "lc_global.h"
#include "lc_instructionsdialog.h"
#include "lc_exportfolder.h"
#include "lc_mainwindow.h"
#include "lc_mcpruntime.h"
#include "lc_model.h"
#include "lc_view.h"
#include "camera.h"
#include "project.h"

constexpr int lcInstructionsThumbnailSize = 120;
constexpr int lcInstructionsMaxThumbnailTime = 1000; // Milliseconds.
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
	// The page is also drawn again while the model is turned.
	if (mMoveItems)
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

	QSplitter* const Splitter = new QSplitter(this);
	Splitter->addWidget(mPageList);
	Splitter->addWidget(mPageView);
	Splitter->addWidget(ControlsArea);
	Splitter->setStretchFactor(1, 1);
	Splitter->setSizes({ lcInstructionsThumbnailSize + 90, 700, ControlsArea->minimumWidth() });
	Splitter->setChildrenCollapsible(false);
	setCentralWidget(Splitter);

	CreateToolBar();
	SetMoveItems(false);

	mThumbnailTimer.setSingleShot(true);
	mThumbnailTimer.setInterval(0);
	mPageTimer.setSingleShot(true);
	mPageTimer.setInterval(0);
	mZoomTimer.setSingleShot(true);
	mZoomTimer.setInterval(600);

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

	resize(1180, 820);
	UpdateInstructions(nullptr, 1);
	mPageList->setFocus();
}

lcInstructionsDialog::~lcInstructionsDialog()
{
}

void lcInstructionsDialog::closeEvent(QCloseEvent* Event)
{
	FinishZoom();
	QMainWindow::closeEvent(Event);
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

	const std::vector<lcInstructionsPage>& Pages = mInstructions.GetPages();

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

	{
		const QSignalBlocker Blocker(mPageList);

		while (mPageList->count() > static_cast<int>(Pages.size()))
			delete mPageList->takeItem(mPageList->count() - 1);

		while (mPageList->count() < static_cast<int>(Pages.size()))
			mPageList->addItem(QString::number(mPageList->count() + 1));

		mPageList->setCurrentRow(Pages.empty() ? -1 : static_cast<int>(mCurrentPage));
	}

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
			Item->setData(Qt::UserRole, false);
	}

	mThumbnails = std::move(Thumbnails);

	if (!mSlow)
		mThumbnailTimer.start();

	mPageTimer.start();
	UpdateControls();
	UpdateActions();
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

	for (int Row = 0; Row < mPageList->count(); Row++)
	{
		// Starts with the ones that are visible.
		const int Index = (Row + qMax(mPageList->indexAt(QPoint(5, 5)).row(), 0)) % mPageList->count();
		QListWidgetItem* const Item = mPageList->item(Index);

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
			mThumbnailTimer.start();

		return;
	}
}

void lcInstructionsDialog::UpdatePageImage()
{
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
		if (Spin != mKeptControl)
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

	mUndoAction->setEnabled(UndoChange && UndoChange->Model->GetCurrentHistoryRevision() == UndoChange->Revision);
	mRedoAction->setEnabled(RedoChange && RedoChange->Model->GetNextRedoRevision() == RedoChange->Revision);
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
	mPageTimer.start();
	UpdateControls();
}

void lcInstructionsDialog::StepClicked(int StepIndex)
{
	if (static_cast<size_t>(StepIndex) == mCurrentStep)
		return;

	FinishZoom();

	mCurrentStep = StepIndex;
	mPageTimer.start();
	UpdateControls();
}

void lcInstructionsDialog::ChangeData(lcModel* Model, const lcInstructionsModelData& Data, const QString& Description)
{
	if (Data == Model->GetInstructionsData())
		return;

	Model->SetInstructionsDataAction(Data, Description);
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
	FinishZoomFor(sender());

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

	PageSettingsChanged();
}

void lcInstructionsDialog::PageSettingsChanged()
{
	if (mUpdating)
		return;

	FinishZoomFor(sender());

	lcModel* const Model = mProject->GetMainModel();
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
		statusBar()->showMessage(Error, 10000);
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
	if (mUpdating)
		return;

	FinishZoomFor(sender());

	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!Step)
		return;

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
	const lcInstructionsStep* const Step = GetCurrentStep();
	const lcView* const ActiveView = gMainWindow ? gMainWindow->GetActiveView() : nullptr;

	if (!Step || !ActiveView)
		return;

	FinishZoom();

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
	FinishZoom();

	ChangeStep([](lcInstructionsStepData& Data)
	{
		Data.View.reset();
	}, tr("Instructions View"));
}

void lcInstructionsDialog::ShowHiddenSteps()
{
	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!Step)
		return;

	FinishZoom();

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
	statusBar()->showMessage(MoveItems ? tr("Drag an item to move it, or its edges to change its size. Hold Shift to place it freely, press Escape while dragging to cancel.") : tr("Drag the model to turn it, use the mouse wheel to change its size."));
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
	ChangeStep([](lcInstructionsStepData& Data)
	{
		Data.Rects.clear();
	}, tr("Reset Instructions Items"));
}

void lcInstructionsDialog::CalloutClicked()
{
	const auto Check = std::find(mCalloutChecks.begin(), mCalloutChecks.end(), sender());

	if (!GetCurrentStep() || Check == mCalloutChecks.end())
		return;

	const size_t Index = Check - mCalloutChecks.begin();
	const bool Callout = (*Check)->isChecked();

	FinishZoom();

	const lcInstructionsStep* const Step = GetCurrentStep();

	if (!Step || Index >= Step->SubModels.size())
		return;

	lcModel* const Model = Step->Model;
	const lcStep StepNumber = Step->Step;
	const lcModel* const SubModel = Step->SubModels[Index].Model;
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
	const lcInstructionsStep* const Step = GetCurrentStep();

	mZoomTimer.stop();

	if (!mStartView || !Step)
		return;

	const lcInstructionsStepData::lcStepView View = Step->View;

	mStartView.reset();
	ChangeView(View, tr("Instructions View"));
}

// The same when a control is used, which keeps its new value.
void lcInstructionsDialog::FinishZoomFor(const QObject* Control)
{
	const QScopedValueRollback<const QObject*> KeptControl(mKeptControl, Control);

	FinishZoom();
}

void lcInstructionsDialog::Undo()
{
	FinishZoom();

	const lcInstructionsChange* const Change = GetUndoChange();

	if (!Change || Change->Model->GetCurrentHistoryRevision() != Change->Revision)
		return;

	lcModel* const Model = Change->Model;
	const quint64 Revision = Change->Revision;
	const lcInstructionsStep* const Step = GetCurrentStep();
	const lcStep StepNumber = Step && Step->Model == Model ? Step->Step : 1;
	const lcModel* const StepModel = Step ? Step->Model : nullptr;

	// Something else can be selected since then.
	while (Model->GetCurrentHistoryRevision() == Revision)
		Model->UndoAction();

	UpdateInstructions(StepModel, StepModel == Model ? StepNumber : Step ? Step->Step : 1);
}

void lcInstructionsDialog::Redo()
{
	FinishZoom();

	const lcInstructionsChange* const Change = GetRedoChange();

	if (!Change || Change->Model->GetNextRedoRevision() != Change->Revision)
		return;

	lcModel* const Model = Change->Model;
	const quint64 Revision = Change->Revision;
	const lcInstructionsStep* const Step = GetCurrentStep();
	const lcModel* const StepModel = Step ? Step->Model : nullptr;
	const lcStep StepNumber = Step ? Step->Step : 1;

	while (Model->GetCurrentHistoryRevision() != Revision && Model->CanRedo())
		Model->RedoAction();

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
	lcInstructionsProgress Progress(this, Title);
	bool Canceled = false;

	Export([&Progress, &Canceled](int Page, int Count)
	{
		Canceled = !Progress(Page, Count);

		return !Canceled;
	});

	return !Canceled;
}

void lcInstructionsDialog::ExportPdf()
{
	FinishZoom();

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
	FinishZoom();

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
	FinishZoom();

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
