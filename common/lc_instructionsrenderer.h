#pragma once

#include "lc_instructions.h"
#include "lc_result.h"

constexpr int lcInstructionsMinDpi = 72;
constexpr int lcInstructionsMaxDpi = 600;
constexpr int lcInstructionsPrintDpi = 300; // Of the pictures.

struct lcInstructionsExportOptions
{
	int FirstPage = 1;
	int LastPage = 0; // 0 for all.
	int Dpi = 300;
	qint64 MaxTime = 0; // Milliseconds, 0 for no limit.
	bool Overwrite = false;
	std::function<bool(int Page, int Count)> Progress; // Called before each page, returns false to cancel. Can be empty.
};

// Draws the pages of the building instructions. The window, the printer, the files and the MCP server use the same function, so that a page is the same in all of them.
class lcInstructionsRenderer
{
	Q_DECLARE_TR_FUNCTIONS(lcInstructionsRenderer)

public:
	explicit lcInstructionsRenderer(const lcInstructions& Instructions);

	lcInstructionsRenderer(const lcInstructionsRenderer&) = delete;
	lcInstructionsRenderer& operator=(const lcInstructionsRenderer&) = delete;

	// Draws a page with the size of the instructions in points at the origin of the painter. Pictures are made for this many dots per inch.
	lcResult<void> DrawPage(QPainter& Painter, size_t PageIndex, double Dpi);

	lcResult<QImage> RenderPage(size_t PageIndex, int Width);

	// The files are complete or not there at all.
	lcResult<void> ExportPdf(const QString& FileName, const lcInstructionsExportOptions& Options);
	lcResult<QStringList> ExportPng(const QString& FileName, const lcInstructionsExportOptions& Options);

#ifndef QT_NO_PRINTER
	// Selects the paper that the pages are made for.
	void SetupPrinter(QPrinter& Printer) const;

	// Draws the pages that the printer asks for, scaled to its paper. Pages that were already sent can be printed if it's canceled.
	lcResult<void> Print(QPrinter* Printer, int MaxDpi, const std::function<bool(int Page, int Count)>& Progress, bool Preview);
#endif

	// Returns the names of the pictures of these pages, such as "house-001.png".
	static QStringList GetPngFileNames(const QString& FileName, int FirstPage, int LastPage);

	// Drawing changed since the pictures of the parts were made.
	void ClearPartImages();

protected:
	struct lcPartImageKey
	{
		const lcPieceData* PieceData;
		int ColorIndex;
		int Width;
		int Height;

		bool operator<(const lcPartImageKey& Other) const
		{
			return std::tie(PieceData, ColorIndex, Width, Height) < std::tie(Other.PieceData, Other.ColorIndex, Other.Width, Other.Height);
		}
	};

	lcResult<QImage> GetPartImage(const lcInstructionsItem& Item, double Dpi);
	lcResult<void> DrawStepImage(QPainter& Painter, const lcInstructionsStep& Step, double Dpi);
	static void DrawText(QPainter& Painter, const lcInstructionsItem& Item);
	lcResult<void> GetPageRange(const lcInstructionsExportOptions& Options, int& FirstPage, int& LastPage) const;
	lcResult<void> UpdateProgress(const lcInstructionsExportOptions& Options, const QElapsedTimer& Timer, int Done, int Count) const;

	const lcInstructions& mInstructions;
	std::map<lcPartImageKey, QImage> mPartImages;
	size_t mPartImagesSize = 0;

	// The size of the complete model from the last direction.
	const lcModel* mFitModel = nullptr;
	std::vector<lcVector3> mFitPoints;
};
