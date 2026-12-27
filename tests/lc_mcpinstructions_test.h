#pragma once

#include "lc_instructionspages_test.h"

// Integration tests for the MCP tools for the building instructions, run by the model instance test executable.
class lcMcpInstructionsTests : public lcInstructionsPagesTests
{
	Q_OBJECT

private slots:
	void McpGetInstructions();
	void McpGetInstructionsWarnings();
	void McpEditInstructions();
	void McpInstructionsIgnoredLines();
	void McpInstructionsCallouts();
	void McpInstructionsMoveItems();
	void McpEditInstructionsErrors_data();
	void McpEditInstructionsErrors();
	void McpInstructionsWindowIsOpen();
	void McpInstructionsErrors();
	void McpGetInstructionsPage();
	void McpExportInstructions();
};
