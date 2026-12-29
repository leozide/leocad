#pragma once

#include "lc_exchange_test.h"

// Integration tests for the dialogs that start POV-Ray, Blender and eyesight-ng, run by the model instance test executable.
class lcRenderDialogTests : public lcExchangeTests
{
	Q_OBJECT

private slots:
	void RenderPovArguments_data();
	void RenderPovArguments();
	void RenderPovLibraries();
	void RenderPovModelName();
	void RenderPovFailure_data();
	void RenderPovFailure();
	void RenderPovMissing();
	void RenderCancel();
	void RenderWhileModelChanges();
	void RenderBlenderArguments_data();
	void RenderBlenderArguments();
	void RenderBlenderFailure();
	void RenderOpenInBlender();
	void RenderOpenInBlenderFolder();
	void RenderBlenderModelFile();
	void RenderOpenInBlenderMessages();
	void RenderBlenderModelNames_data();
	void RenderBlenderModelNames();
	void RenderBlenderFolders_data();
	void RenderBlenderFolders();
	void RenderBlenderCheck();
	void RenderWindowsCommandLine();
	void RenderDeviceNames();
	void RenderBatchFiles();
	void RenderJson();
	void RenderBlenderMissing_data();
	void RenderBlenderMissing();
	void RenderBlenderSettings();
	void RenderExistingFile_data();
	void RenderExistingFile();
	void RenderFileOfOtherProgram();
	void RenderEyesight_data();
	void RenderEyesight();
	void RenderEyesightFailure();
	void RenderAllCameras_data();
	void RenderAllCameras();
	void RenderCamerasModelChanges();
};
