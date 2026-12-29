#include "lc_global.h"
#include "lc_stepsuggestiondialog.h"
#include "ui_lc_stepsuggestiondialog.h"
#include "lc_model.h"
#include "lc_qutils.h"
#include "lc_stepsuggestion.h"
#include "piece.h"

lcStepSuggestionDialog::lcOptions lcStepSuggestionDialog::mOptions;

lcStepSuggestionDialog::lcStepSuggestionDialog(QWidget* Parent, const lcModel* Model)
	: QDialog(Parent), mModel(Model), ui(new Ui::lcStepSuggestionDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("&Apply"));
	ui->maxPieces->setValue(mOptions.MaxPieces);
	ui->useConnections->setChecked(mOptions.UseConnections);
	ui->steps->setHeaderLabels({ tr("Step"), tr("Pieces"), tr("Parts"), tr("Notes") });
	ui->steps->setAccessibleName(tr("Suggested steps"));

	UpdateSteps();

	connect(ui->maxPieces, qOverload<int>(&QSpinBox::valueChanged), this, &lcStepSuggestionDialog::UpdateSteps);
	connect(ui->useConnections, &QCheckBox::toggled, this, &lcStepSuggestionDialog::UpdateSteps);
}

lcStepSuggestionDialog::~lcStepSuggestionDialog()
{
	delete ui;
}

const std::vector<lcStep>& lcStepSuggestionDialog::GetSteps() const
{
	return mSuggestion->GetSteps();
}

void lcStepSuggestionDialog::UpdateSteps()
{
	lcStepSuggestionOptions Options;

	Options.MaxPieces = static_cast<size_t>(ui->maxPieces->value());
	Options.UseConnections = ui->useConnections->isChecked();

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(mModel, Options);
	QGuiApplication::restoreOverrideCursor();

	if (!Result)
	{
		QMessageBox::information(isVisible() ? this : parentWidget(), windowTitle(), Result.error());

		// The list still has the steps of the last options.
		if (mSuggestion)
		{
			const QSignalBlocker MaxPiecesBlocker(ui->maxPieces);
			const QSignalBlocker UseConnectionsBlocker(ui->useConnections);

			ui->maxPieces->setValue(mOptions.MaxPieces);
			ui->useConnections->setChecked(mOptions.UseConnections);
		}

		return;
	}

	mSuggestion = std::move(Result.value());
	mOptions.MaxPieces = ui->maxPieces->value();
	mOptions.UseConnections = ui->useConnections->isChecked();

	UpdateList();
	ui->report->setText(GetReportText());
}

void lcStepSuggestionDialog::UpdateList()
{
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = mModel->GetPieces();
	const std::vector<lcStep>& Steps = mSuggestion->GetSteps();
	const lcStepReport& Report = mSuggestion->GetReport();
	std::vector<std::vector<QString>> Parts(Report.StepSizes.size());
	std::vector<int> Blocked(Report.StepSizes.size(), 0);
	std::vector<int> Floating(Report.StepSizes.size(), 0);

	for (size_t PieceIndex = 0; PieceIndex < Steps.size(); PieceIndex++)
		Parts[Steps[PieceIndex] - 1].push_back(tr("%1 %2").arg(gColorList[Pieces[PieceIndex]->GetColorIndex()].Name, Pieces[PieceIndex]->GetName()));

	for (uint32_t PieceIndex : Report.Blocked)
		Blocked[Steps[PieceIndex] - 1]++;

	for (uint32_t PieceIndex : Report.Floating)
		Floating[Steps[PieceIndex] - 1]++;

	QList<QTreeWidgetItem*> Items;

	for (size_t StepIndex = 0; StepIndex < Parts.size(); StepIndex++)
	{
		QStringList Names;
		QStringList Notes;
		std::map<QString, int> Counts;

		for (const QString& Name : Parts[StepIndex])
			Counts[Name]++;

		for (const auto& [Name, Count] : Counts)
			Names.append(tr("%1x %2").arg(QString::number(Count), Name));

		if (Blocked[StepIndex])
			Notes.append(tr("%n below other pieces", nullptr, Blocked[StepIndex]));

		if (Floating[StepIndex])
			Notes.append(tr("%n not held", nullptr, Floating[StepIndex]));

		QTreeWidgetItem* const Item = new QTreeWidgetItem({ QString::number(StepIndex + 1), QString::number(Report.StepSizes[StepIndex]), Names.join(tr(", ")), Notes.join(tr(", ")) });

		Item->setToolTip(2, Names.join(QLatin1Char('\n')));
		Items.append(Item);
	}

	ui->steps->clear();
	ui->steps->addTopLevelItems(Items);
	ui->steps->resizeColumnToContents(0);
	ui->steps->resizeColumnToContents(1);
	ui->steps->setColumnWidth(2, 340);
}

QString lcStepSuggestionDialog::GetReportText() const
{
	const lcStepReport& Report = mSuggestion->GetReport();
	const lcStepReport& Previous = mSuggestion->GetPreviousReport();
	const size_t PreviousStepCount = static_cast<size_t>(std::count_if(Previous.StepSizes.begin(), Previous.StepSizes.end(), [](size_t Size) { return Size != 0; }));
	QStringList Lines;

	Lines.append(tr("%1 pieces in %2 steps. The model has %3 steps with pieces now, and %4 pieces in the largest one.").arg(QString::number(mSuggestion->GetSteps().size()), QString::number(Report.StepSizes.size()),
		QString::number(PreviousStepCount), QString::number(*std::max_element(Previous.StepSizes.begin(), Previous.StepSizes.end()))));

	if (!Report.Blocked.empty())
		Lines.append(tr("%1 pieces go below or into others that are already there, %2 of them hang on these (now: %3).").arg(QString::number(Report.Blocked.size()), QString::number(Report.HangingCount), QString::number(Previous.Blocked.size())));

	if (!Report.Floating.empty())
		Lines.append(tr("%1 pieces aren't held by others in their step (now: %2).").arg(QString::number(Report.Floating.size()), QString::number(Previous.Floating.size())));

	if (Report.Blocked.empty() && Report.Floating.empty())
		Lines.append(tr("No pieces go below others that are already there, and all are held in their step."));

	if (mSuggestion->GetUncheckedCount())
		Lines.append(tr("The connections of %1 pieces aren't known, so they count as held by the pieces that they touch.").arg(mSuggestion->GetUncheckedCount()));

	const size_t RemovedRotations = mModel->GetRemovedStepRotations(mSuggestion->GetSteps());

	if (RemovedRotations)
		Lines.append(tr("%1 rotation steps of the old steps are removed from the file.").arg(RemovedRotations));

	const lcInstructionsRemovedData Removed = mModel->GetRemovedInstructions(mSuggestion->GetSteps());

	if (!Removed.IsEmpty())
	{
		QStringList Items;

		const auto AddItem = [&Items](const QString& Text, int Count)
		{
			if (Count)
				Items.append(Text.arg(Count));
		};

		AddItem(tr("callouts: %1"), Removed.Callouts);
		AddItem(tr("moved items: %1"), Removed.Rects);
		AddItem(tr("views: %1"), Removed.Views);
		AddItem(tr("page breaks: %1"), Removed.PageBreaks);
		AddItem(tr("hidden steps: %1"), Removed.HiddenSteps);
		AddItem(tr("lines of a later version: %1"), Removed.UnknownLines);
		Lines.append(tr("What was set for the old steps in the instructions is removed: %1.").arg(Items.join(tr(", "))));
	}

	return Lines.join(QLatin1Char('\n'));
}
