#pragma once

#include "lc_steps_test.h"

// Integration tests for the building steps that LeoCAD suggests, run by the model instance test executable.
class lcStepSuggestionTests : public lcStepsTests
{
	Q_OBJECT

private slots:
	void SuggestStepsTower();
	void SuggestStepsHanging();
	void SuggestStepsWaiting();
	void SuggestStepsGroups();
	void SuggestStepsLooseParts();
	void SuggestStepsWithoutData();
	void SuggestStepsOnlyStuds();
	void SuggestStepsThinParts();
	void SuggestStepsSubmodels();
	void SuggestStepsWithoutConnections();
	void SuggestStepsReport();
	void SuggestStepsRandom_data();
	void SuggestStepsRandom();
	void SuggestStepsErrors();
	void SuggestStepsLarge();
	void SuggestStepsApply();
	void SuggestStepsDialog();
	void SuggestStepsInstructions();
	void McpSuggestSteps();
	void McpSuggestStepsRotations();
	void McpSuggestStepsPages();
	void SuggestStepsCrowded_data();
	void SuggestStepsCrowded();
	void SuggestStepsMemory();
	void SuggestStepsLooseStack();
	void SuggestStepsSamples();
};
