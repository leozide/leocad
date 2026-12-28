#pragma once

#include "lc_mirror_test.h"

// Tests for finding the problems of a model in the background, and for showing them in the window.
class lcProblemsTests : public lcMirrorTests
{
	Q_OBJECT

private slots:
	void CheckModelTextOfFixedModel();
	void CheckModelMirroredSubmodel();
	void SnapshotWithoutModel();
	void SnapshotShapeCache();
	void CheckProblemsOfParts();
	void CheckCanceled();
	void CheckCanceledEarly();
	void CheckerDelay();
	void CheckerFindsParts();
	void CheckerDropsOldResults();
	void CheckerModelReplaced();
	void CheckerDeletedDuringCheck();
	void CheckerLimit();
	void CheckerDisabled();
	void SceneProblemStates();
	void HighlightCommand();
	void ProblemsList();
};
