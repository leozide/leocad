#pragma once

#include "lc_renderdialog_test.h"

// Integration tests for the building steps of a model and what is saved for them, run by the model instance test executable.
class lcStepsTests : public lcRenderDialogTests
{
	Q_OBJECT

private slots:
	void StepsSaveFewer_data();
	void StepsSaveFewer();
	void StepsSaveEmpty_data();
	void StepsSaveEmpty();
	void StepsSaveReplacedModel();
	void CameraSaveHidden_data();
	void CameraSaveHidden();
	void CameraLoadHidden();
	void RotationSteps_data();
	void RotationSteps();
	void RotationStepsKept_data();
	void RotationStepsKept();
	void RotationStepsChanges();
	void InsertStepMovesKeys_data();
	void InsertStepMovesKeys();
	void RemoveStepMovesKeys_data();
	void RemoveStepMovesKeys();
};
