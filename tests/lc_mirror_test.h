#pragma once

#include "lc_modelcheck_test.h"

// Integration tests for copies and mirror images of pieces, run by the model instance test executable.
class lcMirrorTests : public lcModelCheckTests
{
	Q_OBJECT

private slots:
	void DuplicateKeepsOrderStepsAndProperties();
	void DuplicateCopiesNestedGroups();
	void DuplicateIsOneUndoStep();
	void DuplicateSelectsCopies();
};
