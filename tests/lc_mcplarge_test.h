#pragma once

#include "lc_mcpcommands_test.h"

// Integration tests for the MCP tools that work with large projects, run by the model instance test executable.
class lcMcpLargeTests : public lcMcpCommandsTests
{
	Q_OBJECT

private slots:
	void McpLongComments();
	void McpOtherComments();
	void McpInlineParts();
	void McpImportModels();
	void McpImportReplace();
	void McpImportErrors_data();
	void McpImportErrors();
	void McpImportTextures();
	void McpImportPaths();
	void McpImportOrder();
	void McpNestedModels();
	void McpNestedModelsEdit();
	void NestedModelsWindow();
	void McpRepeatedModels_data();
	void McpRepeatedModels();
	void McpRepeatedModelsEdit();
	void RepeatedModelsWindow();
	void McpRepeatedModelsExport();
	void McpRepeatedModelsCancel();
	void McpOpenErrors_data();
	void McpOpenErrors();
	void McpPieceLines_data();
	void McpPieceLines();
	void SavedDescriptions_data();
	void SavedDescriptions();
	void McpDescriptionCommands();
	void SavedNames();
	void McpOpenActiveModel();
	void McpFileChangedReason();
	void ColorIndices();
	void McpManyColors();
	void McpManyDrawnParts();
	void McpNestedModelsCrash_data();
	void McpNestedModelsCrash();
	void McpOutOfMemory();
	void McpModelTabs();
};
