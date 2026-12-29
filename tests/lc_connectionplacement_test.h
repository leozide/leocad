#pragma once

#include "lc_problems_test.h"

// Integration tests for seating pieces at the connections of other ones, run by the model instance test executable.
class lcConnectionPlacementTests : public lcProblemsTests
{
	Q_OBJECT

private slots:
	void PlacementSnap_data();
	void PlacementSnap();
	void PlacementInsertGrid_data();
	void PlacementInsertGrid();
	void PlacementDrag_data();
	void PlacementDrag();
	void PlacementPinInTwoParts();
	void PlacementInsertJoint();
	void SeatPairs_data();
	void SeatPairs();
	void SeatOrder();
	void SeatOccupied();
	void SeatOverlap();
	void SeatAngle();
	void SeatTurnedTarget();
	void SeatSubmodels();
	void SeatLargeSubmodels_data();
	void SeatLargeSubmodels();
	void SeatTime();
	void McpListConnectors();
	void McpAttach();
	void McpAttachSeats();
	void McpAttachLevels();
	void McpAttachMove();
	void McpAttachConnected();
	void McpAttachConnectedHinge();
	void McpAttachFolded();
	void CheckStackedShapes();
	void McpAttachNear();
	void McpAttachRotation();
	void McpAttachBallAngle();
	void McpAttachErrors();
	void McpAttachWithoutData();
	void PivotTurned();
	void PivotTurnsPiece();
	void PivotToConnection();
	void PivotToConnectionOrder();
	void PivotToConnectionBall();
	void PivotToConnectionNone();
	void PivotToConnectionOptions_data();
	void PivotToConnectionOptions();
	void PlacementLibrary();
	void JointLibrary();
};
