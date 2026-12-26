#include "lc_global.h"
#include "lc_problemswidget.h"
#include "lc_application.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_problemchecker.h"
#include "lc_view.h"
#include "piece.h"

lcProblemsWidget::lcProblemsWidget(QWidget* Parent, lcProblemChecker* Checker)
	: QWidget(Parent), mChecker(Checker)
{
	QVBoxLayout* const Layout = new QVBoxLayout(this);

	mSummary = new QLabel(this);
	mSummary->setObjectName("summary");
	mSummary->setWordWrap(true);
	Layout->addWidget(mSummary);

	mTree = new QTreeWidget(this);
	mTree->setRootIsDecorated(false);
	mTree->setUniformRowHeights(true);
	mTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	mTree->setHeaderLabels({ tr("Problem"), tr("Pieces"), tr("Step"), tr("Submodel") });
	mTree->setAccessibleName(tr("Problems"));
	mTree->setWhatsThis(tr("<p>Select a row to select its pieces and zoom in on them. If a piece is in a submodel, the submodel is selected in the model.</p>"));
	Layout->addWidget(mTree);

	mDescription = new QLabel(this);
	mDescription->setObjectName("description");
	mDescription->setWordWrap(true);
	Layout->addWidget(mDescription);

	QHBoxLayout* const ButtonLayout = new QHBoxLayout();
	Layout->addLayout(ButtonLayout);

	mSelectButton = new QPushButton(tr("Select All"), this);
	mSelectButton->setToolTip(tr("Select the pieces of all problems, but not more than %1.").arg(mMaxSelectedPieces));
	mSelectButton->setEnabled(false);
	ButtonLayout->addWidget(mSelectButton);

	mCheckButton = new QPushButton(tr("Check Now"), this);
	mCheckButton->setToolTip(tr("Check the model, also if it is too large to do it after each change."));
	ButtonLayout->addWidget(mCheckButton);
	ButtonLayout->addStretch();

	connect(mTree, &QTreeWidget::itemSelectionChanged, this, &lcProblemsWidget::SelectPieces);
	connect(mTree, &QTreeWidget::itemDoubleClicked, this, &lcProblemsWidget::SelectPieces);
	connect(mSelectButton, &QPushButton::clicked, mTree, &QTreeWidget::selectAll);
	connect(mCheckButton, &QPushButton::clicked, this, &lcProblemsWidget::CheckNow);
	connect(mChecker, &lcProblemChecker::ProblemsChanged, this, &lcProblemsWidget::Update);
}

void lcProblemsWidget::showEvent(QShowEvent* ShowEvent)
{
	QWidget::showEvent(ShowEvent);

	Update();
}

void lcProblemsWidget::CheckNow()
{
	if (mChecker->GetState() == lcProblemChecker::lcState::Disabled)
		gMainWindow->mActions[LC_VIEW_HIGHLIGHT_PROBLEMS]->trigger();

	mChecker->CheckNow();
}

void lcProblemsWidget::Update()
{
	if (!isVisible())
		return;

	const lcProblemChecker::lcState State = mChecker->GetState();

	mSummary->setText(gMainWindow->GetProblemsSummary());
	mDescription->setText(gMainWindow->GetProblemsDescription());
	mDescription->setVisible(!mDescription->text().isEmpty());
	mCheckButton->setEnabled(State == lcProblemChecker::lcState::Disabled || State == lcProblemChecker::lcState::TooLarge);

	// Keep the list and its selection until there are new results.
	const std::shared_ptr<const lcProblemSet> Problems = mChecker->GetSharedProblems();

	if (Problems == mProblems)
		return;

	const QSignalBlocker Blocker(mTree);

	mTree->clear();
	mProblems = Problems;

	if (const lcModel* const Model = gMainWindow->GetCurrentTabModel(); Model && mProblems && mProblems->Model == Model)
	{
		for (const lcProblem& Problem : mProblems->Problems)
			AddProblem(Problem, Model);

		for (int Column = 0; Column < mTree->columnCount(); Column++)
			mTree->resizeColumnToContents(Column);
	}

	mSelectButton->setEnabled(mTree->topLevelItemCount() != 0);
}

void lcProblemsWidget::AddProblem(const lcProblem& Problem, const lcModel* Model)
{
	const auto GetName = [](const lcPiece* Piece)
	{
		return QString::fromLatin1(Piece->mPieceData->m_strDescription).simplified();
	};

	const std::vector<const lcPiece*> Path = lcModelCheckSnapshot::FindPieces(Model, Problem.Parts.front());

	if (Path.empty())
		return;

	const lcPreferences& Preferences = lcGetPreferences();
	QTreeWidgetItem* const Item = new QTreeWidgetItem(mTree);
	QString Pieces = GetName(Path.back());
	QString Files = Path.back()->GetID();
	lcStep Step = Path.front()->GetStepShow();
	QColor Color;

	if (Problem.Type == lcProblemType::Overlap)
	{
		const std::vector<const lcPiece*> OtherPath = lcModelCheckSnapshot::FindPieces(Model, Problem.Parts.back());

		if (!OtherPath.empty())
		{
			Pieces = tr("%1 and %2").arg(Pieces, GetName(OtherPath.back()));
			Files += QLatin1String(", ") + OtherPath.back()->GetID();
			Step = std::max(Step, OtherPath.front()->GetStepShow());
		}

		Color = lcQColorFromRGBA(Preferences.mProblemOverlapColor);
		Item->setText(0, tr("Overlap"));
		Item->setToolTip(0, tr("These pieces are in the same place."));
	}
	else
	{
		if (Problem.PartCount > 1)
			Pieces = tr("%1 and connected parts: %2").arg(Pieces, QString::number(Problem.PartCount - 1));

		Color = lcQColorFromRGBA(Preferences.mProblemLooseColor);
		Item->setText(0, tr("Loose"));
		Item->setToolTip(0, Problem.TouchesOthers ? tr("Touches other parts, but isn't connected to them.") : tr("Floats, no other part touches it."));
	}

	QStringList Submodels;

	for (size_t Index = 0; Index + 1 < Path.size(); Index++)
		Submodels.append(Path[Index]->GetID());

	QPixmap Pixmap(12, 12);
	Pixmap.fill(Color);

	Item->setIcon(0, QIcon(Pixmap));
	Item->setText(1, Pieces);
	Item->setToolTip(1, tr("%1 (%2)").arg(Pieces, Files));
	Item->setText(2, QString::number(Step));
	Item->setText(3, Submodels.join(QLatin1String(" > ")));
	Item->setData(0, Qt::UserRole, QVariant::fromValue(static_cast<qulonglong>(&Problem - mProblems->Problems.data())));
}

void lcProblemsWidget::SelectPieces()
{
	lcModel* const Model = gMainWindow->GetCurrentTabModel();
	lcView* const View = gMainWindow->GetActiveView();
	const QList<QTreeWidgetItem*> Items = mTree->selectedItems();

	if (!Model || !View || !mProblems || mProblems->Model != Model || Items.isEmpty())
		return;

	std::vector<lcObject*> Objects;
	std::unordered_set<const lcPiece*> Added;
	lcStep Step = Model->GetCurrentStep();

	for (const QTreeWidgetItem* Item : Items)
	{
		const lcProblem& Problem = mProblems->Problems[Item->data(0, Qt::UserRole).toULongLong()];

		for (const std::vector<lcObjectId>& Path : Problem.Parts)
		{
			lcPiece* const Piece = Model->GetPieceList().Find(static_cast<uint32_t>(Path.front()));

			if (!Piece || Objects.size() == mMaxSelectedPieces || !Added.insert(Piece).second)
				continue;

			Objects.push_back(Piece);
			Step = std::max(Step, Piece->GetStepShow());
		}
	}

	if (Objects.empty())
		return;

	// The pieces can be in the model of the tab while one of its submodels is edited, or in a later step.
	View->SetTopSubmodelActive();

	if (Step != Model->GetCurrentStep())
		Model->SetCurrentStep(Step);

	Model->SetSelectionAndFocusAction(Objects, nullptr, 0, lcSelectionMode::Single);
	View->ZoomSelection();
}
