#pragma once

#include "lc_mcplarge_test.h"

// Integration tests for the connections between the pieces of a model and for the check of a model, run by the model instance test executable.
class lcModelCheckTests : public lcMcpLargeTests
{
	Q_OBJECT

private slots:
	void BoxGrid();
	void ConnectedPiecesRandom_data();
	void ConnectedPiecesRandom();
	void ConnectedPiecesVisibility();
	void ConnectedPiecesInOnePlace();
	void ConnectionReach();
	void CheckModel_data();
	void CheckModel();
	void CheckModelSubmodels();
	void CheckModelPath();
	void CheckModelBrokenCopy();
	void CheckModelInlinePart();
	void CheckModelResults();
	void CheckModelPartLimit();
	void CheckModelCrowded();
	void CheckModelTimeLimit();
	void CheckModelConnectionLibrary();
};
