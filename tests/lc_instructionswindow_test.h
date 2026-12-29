#pragma once

#include "lc_mcpbusy_test.h"

// Integration tests for the window of the building instructions while other parts of LeoCAD change the models, run by the model instance test executable.
class lcInstructionsWindowTests : public lcMcpBusyTests
{
	Q_OBJECT

private slots:
	void InstructionsWindowUndoOrder();
	void InstructionsWindowUndoPosition();
	void ProjectChangeSignals();
	void ProjectChangeSignalsOfModels();
	void InstructionsWindowClickAfterZoom();
	void InstructionsWindowExportRefusesTools();
	void InstructionsWindowTurnWithMouse();
	void InstructionsWindowKeepsTools();
	void InstructionsWindowKeepsStep();
	void InstructionsWindowPendingText();
	void InstructionsWindowPendingView();
	void InstructionsWindowPendingClicks();
	void InstructionsWindowInterleavedUndo();
	void InstructionsWindowNewProject();
	void InstructionsWindowModels();
	void InstructionsWindowFollowsChanges();
	void InstructionsWindowClosing();
	void InstructionsWindowExportState();
	void InstructionsWindowPictures();
	void InstructionsWindowScrollsToPage();
	void InstructionsWindowStress();
};
