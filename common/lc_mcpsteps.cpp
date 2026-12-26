#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_model.h"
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
	return lcMcpToolResult::Success(Text + QString::fromLatin1(" %1 shows step %2 of %3.\n").arg(Model->GetFileName(), QString::number(Model->GetCurrentStep()), QString::number(Model->GetLastStep())),
		QJsonObject{ { "current_step", static_cast<double>(Model->GetCurrentStep()) }, { "steps", static_cast<double>(Model->GetLastStep()) } });
}

lcMcpToolResult lcMcpCommands::SetStep(const QJsonObject& Arguments)
{
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble());
	const QString Error = lcMcpCheckStep(Model, Step);

	if (!Error.isEmpty())
		return lcMcpToolResult::Error(Error);

	Model->SetCurrentStep(Step);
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

	Model->InsertStepAction(Step);
	lcMcpModelChanged(Model);

	return lcMcpMakeStepResult(QString::fromLatin1("Inserted step %1.").arg(Step), Model);
}

lcMcpToolResult lcMcpCommands::RemoveStep(const QJsonObject& Arguments)
{
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble(Model->GetCurrentStep()));

	if (Step > Model->GetLastStep())
		return lcMcpToolResult::Error(QString::fromLatin1("There is no step %1, the last step is %2.").arg(QString::number(Step), QString::number(Model->GetLastStep())));

	Model->RemoveStepAction(Step);
	lcMcpModelChanged(Model);

	return lcMcpMakeStepResult(QString::fromLatin1("Removed step %1.").arg(Step), Model);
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
