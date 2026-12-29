#pragma once

#include "lc_instructionswindow_test.h"

// Integration tests for the MCP tools that go on while other messages are handled, run by the model instance test executable.
class lcMcpLongToolsTests : public lcInstructionsWindowTests
{
	Q_OBJECT

private slots:
	void McpLongCheckModel();
	void McpLongCheckModelCancel();
	void McpLongCheckModelChanges_data();
	void McpLongCheckModelChanges();
	void McpLongCheckModelTwice();
	void McpLongToolInWindow();
	void McpLongToolLoading();
	void McpLongToolThreads();
	void McpLongSuggestSteps();
	void McpLongSuggestStepsCancel();
	void McpLongSuggestStepsChanges_data();
	void McpLongSuggestStepsChanges();
	void McpLongLoad_data();
	void McpLongLoad();
	void McpLongLoadCancel_data();
	void McpLongLoadCancel();
	void McpLongExport_data();
	void McpLongExport();
	void McpLongExportCancel_data();
	void McpLongExportCancel();
	void McpLongExportChanges_data();
	void McpLongExportChanges();
	void McpLongExportAnswers_data();
	void McpLongExportAnswers();
	void McpLongExportTime();
	void McpQuestionAnswers_data();
	void McpQuestionAnswers();
};
