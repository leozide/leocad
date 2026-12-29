#pragma once

#include "lc_mcpinstructions_test.h"

// Integration tests for the MCP tools while the user is in the middle of something, run by the model instance test executable.
class lcMcpBusyTests : public lcMcpInstructionsTests
{
	Q_OBJECT

private slots:
	void McpToolHints();
	void McpBusyMessages();
	void McpSnapshotWhileEditing_data();
	void McpSnapshotWhileEditing();
	void McpPropertyEditHistory();
	void McpPropertyFieldHistory();
	void MinifigWithoutParts();
	void PropertyFieldAfterReturn();
	void PropertyFieldWithoutFocus();
	void McpPropertyFieldFocus();
	void McpPropertyTextField_data();
	void McpPropertyTextField();
	void PropertyFieldWheel();
	void McpDialogs_data();
	void McpDialogs();
	void McpReplaceProjectInDialog_data();
	void McpReplaceProjectInDialog();
	void McpIndependentDialogs();
	void McpFindSetsFromMenu();
	void McpAcceptPreferences();
	void McpBrickLinkChanged();
	void McpStress_data();
	void McpStress();
	void McpNestedDialogs();
	void McpRenderSettings_data();
	void McpRenderSettings();
	void McpDialogMessages();
	void McpMenuState();
	void McpProjectState();
	void McpToolInTool();
	void McpFileChanged();
	void McpFileChangedAnswers();
	void McpFileChangedUnsaved();
	void McpFileChangedInDialog();
	void McpRecoveryQuestion();
	void QuestionHandlerRunsEvents();
};
