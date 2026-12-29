#pragma once

#include "lc_renderdialog_test.h"

// Integration tests for the scene that LeoCAD writes for POV-Ray, run by the model instance test executable.
class lcPovRayTests : public lcRenderDialogTests
{
	Q_OBJECT

private slots:
	void PovSceneNumbers();
	void PovSceneLongName();
	void PovSceneOptions();
	void PovSceneIncludes_data();
	void PovSceneIncludes();
	void PovSceneLights();
	void PovSceneUserLights();
	void PovSceneMaterials();
	void PovSceneMeshes();
	void PovScenePrints();
	void PovScenePrintsUnreadable();
	void PovScenePrintsMcp();
	void PovScenePicturesMissing();
	void PovScenePrintsFailed();
	void PovScenePrintsNames();
	void PovScenePrintsWindow();
	void PovSceneLgeo();
	void PovSceneEmpty();
	void PovSceneReference();
	void PovOptionsSaved();
};
