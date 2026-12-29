#pragma once

#include "lc_povray_test.h"

// Integration tests for pictures in models and for decorated parts, run by the model instance test executable.
class lcDecorateTests : public lcPovRayTests
{
	Q_OBJECT

private slots:
	void LibraryTexturesDecode();
	void ImageReaderFiles_data();
	void ImageReaderFiles();
	void ImageReaderDamagedFiles_data();
	void ImageReaderDamagedFiles();
	void ImageReaderDevices();
	void ImageReaderOrientation();
	void EmbeddedPictureLimits();
	void EmbeddedPicturesMany();
	void EmbeddedPictureErrors();
	void EmbeddedPictureWarnings();
	void EmbeddedPicturesShared();
	void TextureFolders();
	void TextureFolderLinks();
	void TextureLongNames();
	void TextureLibraryLinks();
	void PartsListInlineParts();
	void PartsListNames();
	void DecoratorFaces_data();
	void DecoratorFaces();
	void DecoratorLibraryParts();
	void DecoratorHiddenFaces();
	void DecoratorPictures();
	void DecoratorErrors();
	void DecoratorPhotos();
	void DecoratorTitles_data();
	void DecoratorTitles();
	void DecoratorReadBack();
	void DecoratorParts_data();
	void DecoratorParts();
	void DecoratorReplaceParts();
	void DecoratorUnusedParts();
	void BasePartLines_data();
	void BasePartLines();
	void BasePartConnections();
	void McpListPartFaces();
	void McpDecoratePart();
	void McpDecoratePartErrors_data();
	void McpDecoratePartErrors();
	void McpDecoratePartTexts();
	void McpDecoratePartUnused();
	void McpDecoratePartLimit();
	void McpRemoveDecoratedPart();
	void McpPutModelTextures();
	void McpDecoratedPartSnapshots_data();
	void McpDecoratedPartSnapshots();
	void DecorateDialog();
};
