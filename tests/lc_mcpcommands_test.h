#pragma once

#include "lc_pieceorder_test.h"

// Integration tests for the MCP tools, run by the model instance test executable.
class lcMcpCommandsTests : public lcPieceOrderTests
{
	Q_OBJECT

private slots:
	void McpTransforms_data();
	void McpTransforms();
	void McpColorParsing();
	void McpToolDefinitions();
	void McpSearchParts();
	void McpGetPart();
	void McpListColors();
	void McpProjectAndModels();
	void McpModelMatchesLDraw();
	void McpModelPaging();
	void McpModelSteps();
	void McpModelSummary();
	void McpGetLDraw();
	void McpPartsList();
	void McpPieceIds();
	void McpArgumentErrors();
	void McpNoProject();
	void McpModalDialog();
	void McpDirectColors();
	void McpConfiguredDirectColor();
	void McpEditPieces();
	void McpEditTransforms();
	void McpEditGroups();
	void McpEditFailure();
	void McpEditUndo();
	void McpEditErrors_data();
	void McpEditErrors();
	void McpEditInactiveModel();
	void McpEditPositionLimit();
	void McpEditStepOrder();
	void McpPutModel();
	void McpPutModelErrors_data();
	void McpPutModelErrors();
	void McpPutModelMatrices();
	void McpExternalFiles();
	void McpProjectFiles();
	void McpProjectPaths();
	void McpLinks();
	void McpModels();
	void McpStepsAndSelection();
	void McpStepLimits();
	void McpManySteps();
	void McpTimelineLimit();
	void McpBusy();
	void McpLostMouseRelease();
	void McpMouseGrab();
	void McpNoWindow();
	void McpInstructionsExample();
	void McpExport();
	void McpSnapshotErrors();
	void McpSnapshot();
	void McpSnapshotEdges();
	void McpDocumentation();
	void McpPreferences();
	void McpPreferencesDialog();
	void McpRecovery();
};
