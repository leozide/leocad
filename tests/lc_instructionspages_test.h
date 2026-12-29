#pragma once

#include "lc_instructions_test.h"

// Integration tests for the contents of the pages of the building instructions, their files and their window, run by the model instance test executable.
class lcInstructionsPagesTests : public lcInstructionsTests
{
	Q_OBJECT

private slots:
	void PagesHiddenSteps();
	void PagesSubmodels();
	void PagesOfManyParts();
	void PagesStayInMargins_data();
	void PagesStayInMargins();
	void PagesShowAllOfTheModel();
	void PagesLargeModelColors();
	void PagesDontChange();
	void PagesOutlineNewPieces();
	void PagesExportPdf();
	void PagesExportImages();
	void PagesExportCanceled();
	void HtmlExportOrder_data();
	void HtmlExportOrder();
	void HtmlExportNames();
	void PagesFileNames();
	void PagesMultipliers();
	void PagesMissingPage();
	void PagesWindowDuringExport();
	void PagesExportSignal();
	void PagesOldExportFolders();
	void PagesRestoreFiles();
	void PagesRestoreFilesMcp();
	void PagesPdfTools();
	void PagesPreviewCanceled();
	void PagesWindowControls();
	void PagesWindowMouse();
	void PagesWindowEmptyModel();
	void PagesCallouts();
	void PagesCalloutMarks();
	void PagesCalloutFallback_data();
	void PagesCalloutFallback();
	void PagesNestedCallouts();
	void PagesCalloutsStayInMargins_data();
	void PagesCalloutsStayInMargins();
	void PagesCalloutPicture();
	void PagesWindowCallouts();
	void PagesMovedItems();
	void PagesMovedItemsLimits_data();
	void PagesMovedItemsLimits();
	void PagesMovedCallout();
	void PagesMovedItemsOverlap();
	void PagesMovedPicture();
	void PagesWindowMoveItems();
};
