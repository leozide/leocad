#pragma once

#include "lc_pieceorder_test.h"

// Integration tests for the pictures of models, run by the model instance test executable. They need a native display.
class lcRenderTests : public lcPieceOrderTests
{
	Q_OBJECT

private slots:
	void RenderScenes_data();
	void RenderScenes();
	void RenderSceneChanges();
};
