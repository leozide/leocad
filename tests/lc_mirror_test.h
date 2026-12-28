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
	void PartMirrorSymmetry_data();
	void PartMirrorSymmetry();
	void PartMirrorTwins();
	void PartMirrorMovedRedirect();
	void PartMirrorPrints();
	void PartMirrorPrintedTwins();
	void PartMirrorStudStyle();
	void PartMirrorTwinDescription();
	void PartMirrorTwinTable();
	void PartMirrorLibrary();
	void MirrorInPlaceAndUndo();
	void MirrorSelectionWithCopies();
	void MirrorAnyDirection();
	void MirrorPiecesWithoutMirrorImage();
	void MirrorSubmodels();
	void MirrorNestedSubmodels_data();
	void MirrorNestedSubmodels();
	void MirrorSubmodelCopies_data();
	void MirrorSubmodelCopies();
	void MirrorSubmodelWithRedirects();
	void MirrorRemembersParts();
	void McpMirrorOp();
	void McpMirrorErrors();
	void McpMirrorDecoratedParts();
	void MirrorWaitsForParts();
	void MirrorCommand();
	void MirrorCommandShowsProblems();
};
