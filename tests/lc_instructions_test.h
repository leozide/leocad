#pragma once

#include "lc_instructionsdata_test.h"

// Integration tests for the pages of the building instructions, run by the model instance test executable.
class lcInstructionsTests : public lcInstructionsDataTests
{
	Q_OBJECT

private slots:
	void InstructionsPageOrder();
	void InstructionsPageOrderInStep();
	void InstructionsPageGrid_data();
	void InstructionsPageGrid();
	void InstructionsPartsListImage_data();
	void InstructionsPartsListImage();
	void InstructionsDialogPage();
	void InstructionsPrint();
	void InstructionsRenderOptions();
	void InstructionsMeshOrder();
};
