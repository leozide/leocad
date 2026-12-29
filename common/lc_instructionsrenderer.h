#pragma once

#include "lc_instructions.h"
#include "lc_result.h"

class lcExportFolder;

constexpr int lcInstructionsMinDpi = 72;
constexpr int lcInstructionsMaxDpi = 600;
constexpr int lcInstructionsPrintDpi = 300; // Of the pictures.

struct lcInstructionsExportOptions
{
	int FirstPage = 1;
	int LastPage = 0; // 0 for all.
	int Dpi = 300;
	qint64 MaxTime = 0; // Milliseconds for drawing the pages, 0 for no limit.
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
	friend class lcInstructionsExport;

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
	lcResult<void> UpdateProgress(const lcInstructionsExportOptions& Options, qint64 UsedTime, int Done, int Count) const;

	const lcInstructions& mInstructions;
	std::map<lcPartImageKey, QImage> mPartImages;
	size_t mPartImagesSize = 0;

	// The size of the complete model from the last direction.
	const lcModel* mFitModel = nullptr;
	std::vector<lcVector3> mFitPoints;
};

// Writes pages to files, one page at a time, so that something else can be done in between. The project must not change until it's finished.
// The files are complete or not there at all, also if this is deleted in the middle.
class lcInstructionsExport
{
public:
	enum class lcFormat
	{
		Pdf,
		Png
	};

	// The renderer is borrowed.
	lcInstructionsExport(lcInstructionsRenderer& Renderer, lcFormat Format, const QString& FileName, const lcInstructionsExportOptions& Options);
	~lcInstructionsExport();

	lcInstructionsExport(const lcInstructionsExport&) = delete;
	lcInstructionsExport& operator=(const lcInstructionsExport&) = delete;

	// Must be called first. The export can't go on after an error.
	lcResult<void> Start();

	// Draws the next page, or puts the files in their place if there are no more.
	lcResult<void> Continue();

	// Does everything at once.
	lcResult<void> Run();

	bool IsFinished() const
	{
		return mFinished;
	}

	int GetDoneCount() const
	{
		return mDoneCount;
	}

	int GetPageCount() const
	{
		return mLastPage - mFirstPage + 1;
	}

	const QStringList& GetFileNames() const
	{
		return mFileNames;
	}

protected:
	lcResult<void> StartPdf();
	lcResult<void> StartPng();
	lcResult<void> DrawPdfPage();
	lcResult<void> DrawPngPage();
	lcResult<void> Finish();
	lcResult<void> GetWriteError() const;

	lcInstructionsRenderer& mRenderer;
	const lcFormat mFormat;
	const QString mFileName;
	const lcInstructionsExportOptions mOptions;
	QStringList mFileNames;
	qint64 mUsedTime = 0; // Milliseconds, without the time between two pages.
	int mFirstPage = 1;
	int mLastPage = 0;
	int mDoneCount = 0;
	bool mFinished = false;
	std::unique_ptr<lcExportFolder> mFolder; // The pictures are made in a folder next to them.
#ifndef QT_NO_PDF
	std::unique_ptr<QSaveFile> mFile; // Replaces the file only if everything was written.
	std::unique_ptr<QPdfWriter> mWriter;
	std::unique_ptr<QPainter> mPainter;
#endif
};
