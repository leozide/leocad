#pragma once

#include "lc_pieceorder_test.h"

// Integration tests for the pictures of models, run by the model instance test executable. They need a native display.
class lcRenderTests : public lcPieceOrderTests
{
	Q_OBJECT

protected:
	void CheckSceneChanges(bool LargeModel);

private slots:
	void RenderProblems();
	void RenderScenes_data();
	void RenderScenes();
	void RenderSceneChanges();
	void RenderLargeModel_data();
	void RenderLargeModel();
	void RenderLargeModelChanges();
	void RenderLargeModelHiddenPieces();
	void RenderLargeModelStates();
	void RenderLargeModelTranslucent();
	void RenderLargeModelShortIndices();
	void RenderLargeModelImages();
	void RenderRepeatedModels_data();
	void RenderRepeatedModels();
	void RenderRepeatedModelsLimit();
	void RenderLimitedWheel_data();
	void RenderLimitedWheel();
	void LeftOutNotice();
	void TooManyPiecesError();
	void EditedCopies();
	void RayTestCopies();
	void EditedPiecesLimit();
	void LargeFlatSnapshot();
	void LimitedCopies();
	void LimitedOrder();
	void McpSnapshotDetail();
	void RenderLargeModelBuffers();
	void LargeModelAssetState();
	void LargeModelBounds();
	void DirectGeometryBounds();
};
