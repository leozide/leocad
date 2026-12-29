#pragma once

#include "lc_connectionplacement_test.h"

// Integration tests for the exchange with BrickLink and other programs, run by the model instance test executable.
class lcExchangeTests : public lcConnectionPlacementTests
{
	Q_OBJECT

private slots:
	void BrickLinkExportParts();
	void BrickLinkNumbers_data();
	void BrickLinkNumbers();
	void BrickLinkColors();
	void BrickLinkStickerSheets();
	void BrickLinkXmlText();
	void BrickLinkExportOwnTable();
	void BrickLinkCheck();
	void BrickLinkCheckSubmodels();
	void BrickLinkCheckColors();
	void BrickLinkCheckLegs();
	void BrickLinkCheckOrdinaryModel();
	void BrickLinkTools();
	void BrickLinkExportTool();
	void BrickLinkToolsLimits();
	void BrickLinkDialog();
	void BrickLinkExportEmpty();
	void ZipFileCount();
	void ZipFile64();
	void ZipFileCheck_data();
	void ZipFileCheck();
	void ZipFileEncrypted_data();
	void ZipFileEncrypted();
	void ZipFileWrongPassword();
	void ZipFileEncryptedInfoZip();
	void StudioDocument();
	void StudioNames();
	void StudioModelNames();
	void StudioEmptyModels();
	void StudioCommands();
	void StudioNamesCase();
	void StudioLostPieces();
	void StudioNamesUnicode();
	void StudioNamesSame();
	void StudioNamesFiles();
	void StudioUnknownParts();
	void StudioSamples();
	void StudioCustomParts();
	void StudioUntrustedLines();
	void StudioEncrypted();
	void StudioErrors_data();
	void StudioErrors();
	void StudioLimits();
	void StudioLimitLines_data();
	void StudioLimitLines();
	void StudioSharedShapes();
	void StudioEmptyLines();
	void MemoryFile();
	void ZipFileMemory();
	void StudioMemory();
	void StudioImport();
	void StudioImportBlocksFiles();
	void StudioTools();
	void FindSets();
	void FindSetsDialog();
	void BrickLinkExportError();
	void BrickLinkLibrary();
	void BrickLinkLibraryModels();
	void LibraryKeywords();
	void KeywordsLibrary();
};
