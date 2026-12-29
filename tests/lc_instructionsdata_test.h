#pragma once

#include "lc_stepsuggestion_test.h"

// Integration tests for what is saved for the building instructions, run by the model instance test executable.
class lcInstructionsDataTests : public lcStepSuggestionTests
{
	Q_OBJECT

private slots:
	void InstructionsRoundTrip();
	void InstructionsLines_data();
	void InstructionsLines();
	void InstructionsChangeSteps_data();
	void InstructionsChangeSteps();
	void InstructionsUndo();
	void InstructionsRandomChanges();
	void InstructionsReplacedModel();
	void InstructionsManySteps();
	void InstructionsAfterLastStep();
	void InstructionsOfLaterVersions();
	void InstructionsManyUnknownLines();
	void InstructionsMirroredModel_data();
	void InstructionsMirroredModel();
	void InstructionsCallouts();
	void InstructionsCalloutLimits();
	void InstructionsCalloutsRemoveStep_data();
	void InstructionsCalloutsRemoveStep();
	void InstructionsNewLinesInOldVersion();
	void InstructionsRenamedCallouts();
	void InstructionsDeletedCallouts();
	void InstructionsMergedCallouts();
	void InstructionsMirroredCallouts_data();
	void InstructionsMirroredCallouts();
	void InstructionsRects();
	void InstructionsRectNumbers_data();
	void InstructionsRectNumbers();
	void InstructionsRectNames();
};
