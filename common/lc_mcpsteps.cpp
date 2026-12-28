#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_mcptask.h"
#include "lc_application.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_stepsuggestion.h"
#include "piece.h"
#include "project.h"

lcMcpToolResult lcMcpCommands::Select(const QJsonObject& Arguments)
{
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	const lcResult<std::vector<lcPiece*>> Pieces = lcMcpPieceLookup(Model).FindPieces(Arguments.value(QLatin1String("pieces")).toArray());

	if (!Pieces)
		return lcMcpToolResult::Error(QString::fromLatin1("Could not select the pieces: %1.").arg(Pieces.error()));

	const std::vector<lcObject*> Objects(Pieces.value().begin(), Pieces.value().end());

	if (Objects.empty())
		Model->ClearSelectionAction();
	else
		Model->SetSelectionAndFocusAction(Objects, Objects.size() == 1 ? Objects.front() : nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	lcMcpModelChanged(Model);

	QJsonArray Ids;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		if (Piece->IsSelected())
			Ids.append(static_cast<double>(static_cast<uint32_t>(Piece->GetId())));

	return lcMcpToolResult::Success(QString::fromLatin1("%1 pieces are selected in %2\n").arg(QString::number(Ids.size()), Model->GetFileName()), QJsonObject{ { "selected", Ids } });
}

static lcMcpToolResult lcMcpMakeStepResult(const QString& Text, const lcModel* Model)
{
	return lcMcpToolResult::Success(Text + QString::fromLatin1(" %1 shows step %2 of %3.\n").arg(Model->GetFileName(), QString::number(Model->GetCurrentStep()), QString::number(Model->GetStepCount())),
		QJsonObject{ { "current_step", static_cast<double>(Model->GetCurrentStep()) }, { "steps", static_cast<double>(Model->GetStepCount()) } });
}

static lcMcpToolResult lcMcpMakeChangedStepResult(const QString& Text, const lcModel* Model, size_t PreviousRotationCount)
{
	lcMcpToolResult Result = lcMcpMakeStepResult(Text, Model);
	QJsonObject Data = Result.Data.toObject();
	QStringList Warnings;

	lcMcpAddRemovedRotations(Model, PreviousRotationCount, Warnings, Data);
	lcMcpAddWarnings(Warnings, Result.Text, Data);
	Result.Data = Data;

	return Result;
}

lcMcpToolResult lcMcpCommands::SetStep(const QJsonObject& Arguments)
{
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble());
	const QString Error = lcMcpCheckStep(Model, Step);

	if (!Error.isEmpty())
		return lcMcpToolResult::Error(Error);

	Model->SetCurrentStep(Step, true);
	lcMcpModelChanged(Model);

	return lcMcpMakeStepResult(QLatin1String("Changed the current step."), Model);
}

lcMcpToolResult lcMcpCommands::InsertStep(const QJsonObject& Arguments)
{
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble(Model->GetCurrentStep()));
	const QString Error = lcMcpCheckStep(Model, Step);

	if (!Error.isEmpty())
		return lcMcpToolResult::Error(Error);

	const size_t PreviousRotationCount = Model->GetStepRotationCount();

	Model->InsertStepAction(Step);
	lcMcpModelChanged(Model);

	return lcMcpMakeChangedStepResult(QString::fromLatin1("Inserted step %1.").arg(Step), Model, PreviousRotationCount);
}

lcMcpToolResult lcMcpCommands::RemoveStep(const QJsonObject& Arguments)
{
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble(Model->GetCurrentStep()));

	if (Step > Model->GetStepCount())
		return lcMcpToolResult::Error(QString::fromLatin1("There is no step %1, the last step is %2.").arg(QString::number(Step), QString::number(Model->GetStepCount())));

	if (Step > Model->GetLastStep())
		return lcMcpToolResult::Error(QString::fromLatin1("There is nothing to remove, step %1 is an empty one at the end.").arg(Step));

	const size_t PreviousRotationCount = Model->GetStepRotationCount();

	Model->RemoveStepAction(Step);
	lcMcpModelChanged(Model);

	return lcMcpMakeChangedStepResult(QString::fromLatin1("Removed step %1.").arg(Step), Model, PreviousRotationCount);
}

static QJsonArray lcMcpGetPieceIds(const std::vector<double>& Ids, const std::vector<uint32_t>& Pieces, QString& Text)
{
	QJsonArray Array;
	QStringList List;

	for (size_t Index = 0; Index < Pieces.size() && Index < static_cast<size_t>(LC_MCP_STEPS_MAX_NOTES); Index++)
	{
		Array.append(Ids[Pieces[Index]]);
		List.append(QString::number(Ids[Pieces[Index]], 'f', 0));
	}

	if (Pieces.size() > static_cast<size_t>(LC_MCP_STEPS_MAX_NOTES))
		List.append(QLatin1String("..."));

	Text += List.isEmpty() ? QLatin1String("none") : List.join(QLatin1Char(' '));
	Text += QLatin1Char('\n');

	return Array;
}

static double lcMcpCountFilledSteps(const lcStepReport& Report)
{
	return static_cast<double>(std::count_if(Report.StepSizes.begin(), Report.StepSizes.end(), [](size_t Size) { return Size != 0; }));
}

static void lcMcpAddRemovedInstructions(const lcInstructionsRemovedData& Removed, bool Changed, QStringList& Warnings, QJsonObject& Data)
{
	QStringList Items;

	const auto AddItem = [&Items, &Data](const char* Key, const char* Text, int Count)
	{
		Data.insert(QLatin1String(Key), Count);

		if (Count)
			Items.append(QString::fromLatin1("%1: %2").arg(QLatin1String(Text), QString::number(Count)));
	};

	AddItem("removed_callouts", "callouts", Removed.Callouts);
	AddItem("removed_places", "moved items", Removed.Rects);
	AddItem("removed_views", "views", Removed.Views);
	AddItem("removed_page_breaks", "page breaks", Removed.PageBreaks);
	AddItem("removed_hidden_steps", "hidden steps", Removed.HiddenSteps);
	AddItem("removed_lines", "lines of a later version", Removed.UnknownLines);

	if (!Items.isEmpty())
		Warnings.append(QString::fromLatin1("what was set for the old steps in the instructions %1: %2").arg(QLatin1String(Changed ? "was removed, undo brings it back" : "is removed if these steps are applied"), Items.join(QLatin1String(", "))));
}

// Everything that the user can change is checked again before the steps are applied, because the user can go on while they are computed.
lcMcpStartedTool lcMcpCommands::SuggestSteps(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpStartedTool{ lcMcpToolResult::Error(ModelResult.error()), nullptr };

	struct lcWork
	{
		std::unique_ptr<lcStepSuggestion> Suggestion;
		QString Error;
	};

	lcModel* const Model = ModelResult.value();
	const std::shared_ptr<lcWork> SharedWork = std::make_shared<lcWork>();
	lcStepSuggestionOptions Options;
	lcMcpModelWork Work;

	Options.MaxPieces = static_cast<size_t>(Arguments.value(QLatin1String("max_per_step")).toInt(static_cast<int>(Options.MaxPieces)));
	Options.UseConnections = Arguments.value(QLatin1String("use_connections")).toBool(Options.UseConnections);
	Work.AnyChange = true;

	Work.Read = [Model, Options, SharedWork](const std::shared_ptr<const std::atomic<bool>>& Cancel) -> std::function<void()>
	{
		lcStepSuggestionOptions ReadOptions = Options;

		ReadOptions.Cancel = Cancel;

		lcResult<std::unique_ptr<lcStepSuggestion>> Suggestion = lcStepSuggestion::Read(Model, ReadOptions);

		if (!Suggestion)
		{
			SharedWork->Error = Suggestion.error();

			return []() {};
		}

		SharedWork->Suggestion = std::move(Suggestion.value());

		return [SharedWork]()
		{
			if (const lcResult<void> Result = SharedWork->Suggestion->Compute(); !Result)
				SharedWork->Error = Result.error();
		};
	};

	Work.GetResult = [Model, Arguments, SharedWork]()
	{
		if (!SharedWork->Error.isEmpty())
			return lcMcpToolResult::Error(SharedWork->Error);

		if (Arguments.value(QLatin1String("apply")).toBool())
		{
			if (const std::optional<lcMcpBusyState> State = GetBusyState())
				return lcMcpToolResult::Error(State->Message + QLatin1String(" The suggested steps weren't applied, nothing was changed."));

			EndUnchangedEdits();
		}

		return MakeSuggestionResult(Model, *SharedWork->Suggestion, Arguments);
	};

	const lcMcpAccess Access = Arguments.value(QLatin1String("apply")).toBool() ? lcMcpAccess::Change : lcMcpAccess::Read;

	return lcMcpStartedTool{ lcMcpToolResult(), StartModelTask(QLatin1String("suggest_steps"), Access, Model, std::move(Work)) };
}

lcMcpToolResult lcMcpCommands::MakeSuggestionResult(lcModel* Model, const lcStepSuggestion& Suggestion, const QJsonObject& Arguments)
{
	const bool Apply = Arguments.value(QLatin1String("apply")).toBool();
	const size_t FirstStep = static_cast<size_t>(Arguments.value(QLatin1String("first_step")).toDouble(1));
	const size_t Limit = static_cast<size_t>(Arguments.value(QLatin1String("limit")).toInt(LC_MCP_STEPS_DEFAULT_LIMIT));
	const size_t MaxPieces = static_cast<size_t>(Arguments.value(QLatin1String("max_per_step")).toInt(static_cast<int>(lcStepSuggestionOptions().MaxPieces)));
	const std::vector<lcStep>& Steps = Suggestion.GetSteps();
	const lcStepReport& Report = Suggestion.GetReport();
	const lcStepReport& Previous = Suggestion.GetPreviousReport();
	const size_t StepCount = Report.StepSizes.size();

	// Applying the steps changes the order of the pieces.
	std::vector<double> Ids;
	std::set<const lcModel*> Submodels;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		Ids.push_back(static_cast<double>(static_cast<uint32_t>(Piece->GetId())));

		if (Piece->mPieceData->IsModel())
			Submodels.insert(Piece->mPieceData->GetModel());
	}

	if (FirstStep > StepCount)
		return lcMcpToolResult::Error(QString::fromLatin1("There is no step %1, the suggestion has %2 steps.").arg(QString::number(FirstStep), QString::number(StepCount)));

	const size_t RemovedRotations = Model->GetRemovedStepRotations(Steps);
	const lcInstructionsRemovedData RemovedInstructions = Model->GetRemovedInstructions(Steps);
	const bool Changed = Apply && Model->SetSuggestedStepsAction(Steps);

	if (Changed)
		lcMcpModelChanged(Model);

	QString Text = QString::fromLatin1("Model: %1\n%2\nSteps with pieces: %3, before: %4\n").arg(Model->GetFileName(),
		Changed ? QLatin1String("The pieces were put into the suggested steps.") : Apply ? QLatin1String("The model already has the suggested steps.") : QLatin1String("Nothing was changed, use apply to put the pieces into these steps."),
		QString::number(StepCount), QString::number(lcMcpCountFilledSteps(Previous), 'f', 0));

	Text += QString::fromLatin1("Pieces that are placed below or into others that are already there: %1 (before: %2), %3 of them hang on these: ").arg(QString::number(Report.Blocked.size()), QString::number(Previous.Blocked.size()), QString::number(Report.HangingCount));
	const QJsonArray Blocked = lcMcpGetPieceIds(Ids, Report.Blocked, Text);
	Text += QString::fromLatin1("Pieces that nothing holds in their step: %1 (before: %2): ").arg(QString::number(Report.Floating.size()), QString::number(Previous.Floating.size()));
	const QJsonArray Floating = lcMcpGetPieceIds(Ids, Report.Floating, Text);

	std::vector<QJsonArray> StepIds(FirstStep <= StepCount ? std::min(Limit, StepCount - FirstStep + 1) : 0);

	for (size_t PieceIndex = 0; PieceIndex < Steps.size(); PieceIndex++)
		if (Steps[PieceIndex] >= FirstStep && Steps[PieceIndex] - FirstStep < StepIds.size())
			StepIds[Steps[PieceIndex] - FirstStep].append(Ids[PieceIndex]);

	QJsonArray StepArray;

	for (size_t Index = 0; Index < StepIds.size(); Index++)
	{
		QStringList List;

		for (const QJsonValue& Id : StepIds[Index])
			List.append(QString::number(Id.toDouble(), 'f', 0));

		Text += QString::fromLatin1("Step %1: %2\n").arg(QString::number(FirstStep + Index), List.join(QLatin1Char(' ')));
		StepArray.append(QJsonObject{ { "step", static_cast<double>(FirstStep + Index) }, { "pieces", StepIds[Index] } });
	}

	QStringList SubmodelNames;

	for (const lcModel* const Submodel : Submodels)
		if (!Submodel->IsInlinePart() && Submodel->GetPieces().size() > MaxPieces && Submodel->GetPieces().back()->GetStepShow() == 1)
			SubmodelNames.append(Submodel->GetFileName());

	SubmodelNames.sort();

	QStringList Warnings;

	if (!SubmodelNames.isEmpty())
	{
		SubmodelNames = SubmodelNames.mid(0, LC_MCP_STEPS_MAX_NOTES);
		Warnings.append(QString::fromLatin1("these submodels have all of their pieces in one step, call suggest_steps for them: %1").arg(SubmodelNames.join(QLatin1String(", "))));
	}

	if (Suggestion.GetUncheckedCount())
		Warnings.append(QString::fromLatin1("the connections of %1 pieces aren't known, so they count as held by the pieces that they touch").arg(Suggestion.GetUncheckedCount()));

	if (RemovedRotations)
		Warnings.append(QString::fromLatin1(Changed ? "%1 rotation steps (ROTSTEP) of the old steps were removed" : "%1 rotation steps (ROTSTEP) of the old steps are removed if these are applied").arg(RemovedRotations));

	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "applied", Changed },
		{ "step_count", static_cast<double>(StepCount) },
		{ "steps", StepArray },
		{ "blocked", Blocked },
		{ "blocked_count", static_cast<double>(Report.Blocked.size()) },
		{ "hanging_count", static_cast<double>(Report.HangingCount) },
		{ "floating", Floating },
		{ "floating_count", static_cast<double>(Report.Floating.size()) },
		{ "removed_rotations", static_cast<double>(RemovedRotations) },
		{ "unchecked", static_cast<double>(Suggestion.GetUncheckedCount()) },
		{ "before", QJsonObject{ { "step_count", lcMcpCountFilledSteps(Previous) }, { "blocked_count", static_cast<double>(Previous.Blocked.size()) }, { "floating_count", static_cast<double>(Previous.Floating.size()) } } },
		{ "submodels_without_steps", QJsonArray::fromStringList(SubmodelNames) }
	};

	lcMcpAddRemovedInstructions(RemovedInstructions, Changed, Warnings, Data);

	if (FirstStep + StepIds.size() <= StepCount)
	{
		Data.insert(QLatin1String("next_step"), static_cast<double>(FirstStep + StepIds.size()));
		Text += QString::fromLatin1("There are more steps, use first_step %1 to list them.\n").arg(FirstStep + StepIds.size());
	}

	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

static QStringList lcMcpGetUnrestoredWarnings(const QStringList& Submodels)
{
	if (Submodels.isEmpty())
		return QStringList();

	return QStringList(QString::fromLatin1("these submodels were left out, because the project was changed since then and the model would contain itself or have too many levels of submodels: %1").arg(Submodels.join(QLatin1String(", "))));
}

lcMcpToolResult lcMcpCommands::Undo(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> Model = GetModelArgument(Arguments);

	if (!Model)
		return lcMcpToolResult::Error(Model.error());

	if (!Model.value()->CanUndo())
		return lcMcpToolResult::Error(QString::fromLatin1("There is nothing to undo in %1.").arg(Model.value()->GetFileName()));

	const QString Description = Model.value()->GetUndoDescription();

	const QStringList Unrestored = Model.value()->UndoAction();
	lcMcpModelChanged(Model.value());

	QString Text = QString::fromLatin1("Undone in %1: %2\n").arg(Model.value()->GetFileName(), Description);
	QJsonObject Data{ { "undone", Description } };

	lcMcpAddWarnings(lcMcpGetUnrestoredWarnings(Unrestored), Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpToolResult lcMcpCommands::Redo(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> Model = GetModelArgument(Arguments);

	if (!Model)
		return lcMcpToolResult::Error(Model.error());

	if (!Model.value()->CanRedo())
		return lcMcpToolResult::Error(QString::fromLatin1("There is nothing to redo in %1.").arg(Model.value()->GetFileName()));

	const QString Description = Model.value()->GetRedoDescription();

	const QStringList Unrestored = Model.value()->RedoAction();
	lcMcpModelChanged(Model.value());

	QString Text = QString::fromLatin1("Repeated in %1: %2\n").arg(Model.value()->GetFileName(), Description);
	QJsonObject Data{ { "redone", Description } };

	lcMcpAddWarnings(lcMcpGetUnrestoredWarnings(Unrestored), Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
