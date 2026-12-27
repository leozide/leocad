#include "lc_global.h"
#include "lc_instructionsrenderer.h"
#include "lc_application.h"
#include "lc_background.h"
#include "lc_mcpruntime.h"
#include "lc_model.h"
#include "lc_partimages.h"
#include "lc_renderoptions.h"
#include "camera.h"
#include "piece.h"

constexpr double lcInstructionsLineWidth = 0.4; // Points.
constexpr double lcInstructionsMaxLineStuds = 0.1; // The edge lines of large models are thinner.
constexpr double lcInstructionsMinStudPixels = 3.0; // Without edge lines below that, they would cover the pieces.
constexpr double lcInstructionsMaxStepPixels = 64.0e6;
constexpr double lcInstructionsMaxPagePixels = 128.0e6;
constexpr double lcInstructionsMinSampleDpi = 300.0; // Pictures for less are made twice as large first.
constexpr size_t lcInstructionsMaxPartImagesSize = 128 * 1024 * 1024;
static const QLatin1String lcInstructionsExportMarker("leocad-export");
static const QColor lcInstructionsOutlineColor(255, 80, 0);

lcInstructionsRenderer::lcInstructionsRenderer(const lcInstructions& Instructions)
	: mInstructions(Instructions)
{
}

void lcInstructionsRenderer::ClearPartImages()
{
	mPartImages.clear();
	mPartImagesSize = 0;
	mFitModel = nullptr;
	mFitPoints.clear();
}

static lcRenderOptions lcGetInstructionsRenderOptions(double PixelsPerPoint)
{
	lcRenderOptions Options;

	// A manual looks the same with any preferences.
	Options.ShadingMode = lcShadingMode::DefaultLights;
	Options.DrawEdgeLines = true;
	Options.DrawConditionalLines = true;
	Options.HighlightNewParts = false;
	Options.FadeSteps = false;
	Options.LineWidth = static_cast<float>(qMax(lcInstructionsLineWidth * PixelsPerPoint, 1.0));
	Options.Multisample = false;
	Options.ShowSelectedPieces = false;
	Options.Simplify = true;

	return Options;
}

static int lcGetSampleScale(double Dpi)
{
	return Dpi < lcInstructionsMinSampleDpi ? 2 : 1;
}

lcResult<QImage> lcInstructionsRenderer::GetPartImage(const lcInstructionsItem& Item, double Dpi)
{
	const QSize Size(qMax(qRound(Item.Rect.width() * Dpi / 72.0), 1), qMax(qRound(Item.Rect.height() * Dpi / 72.0), 1));
	const lcPartImageKey Key{ Item.PieceData, Item.ColorIndex, Size.width(), Size.height() };
	const auto ImageIt = mPartImages.find(Key);

	if (ImageIt != mPartImages.end())
		return ImageIt->second;

	const int SampleScale = lcGetSampleScale(Dpi);
	const lcResult<QImage> Rendered = lcRenderPartImage(Item.PieceData, Item.ColorIndex, Size * SampleScale, lcGetInstructionsRenderOptions(Dpi / 72.0 * SampleScale));

	if (!Rendered)
		return Rendered;

	const QImage Image = SampleScale > 1 ? Rendered.value().scaled(Size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : Rendered.value();
	const size_t ImageSize = static_cast<size_t>(Image.bytesPerLine()) * Image.height();

	if (mPartImagesSize + ImageSize > lcInstructionsMaxPartImagesSize)
	{
		mPartImages.clear();
		mPartImagesSize = 0;
	}

	mPartImages.emplace(Key, Image);
	mPartImagesSize += ImageSize;

	return Image;
}

// Draws a line around the pixels that are set in the mask.
static void lcDrawInstructionsOutline(QImage& Image, const QImage& Mask, double OutlineWidth)
{
	const int Width = Image.width();
	const int Height = Image.height();
	const int Radius = qMax(qRound(OutlineWidth), 1);
	const int Far = Radius + 1;
	std::vector<quint8> Rows(static_cast<size_t>(Width) * Height); // Distance to the next pixel of the mask in the same row.

	for (int y = 0; y < Height; y++)
	{
		const QRgb* const MaskLine = reinterpret_cast<const QRgb*>(Mask.constScanLine(y));
		quint8* const Row = &Rows[static_cast<size_t>(y) * Width];
		int Distance = Far;

		for (int x = 0; x < Width; x++)
		{
			Distance = qBlue(MaskLine[x]) > 127 ? 0 : qMin(Distance + 1, Far);
			Row[x] = static_cast<quint8>(Distance);
		}

		Distance = Far;

		for (int x = Width - 1; x >= 0; x--)
		{
			Distance = Row[x] ? qMin(Distance + 1, Far) : 0;
			Row[x] = static_cast<quint8>(qMin<int>(Row[x], Distance));
		}
	}

	const QRgb Color = lcInstructionsOutlineColor.rgb();
	const int MaxDistance = Radius * Radius + 1;

	for (int y = 0; y < Height; y++)
	{
		QRgb* const Line = reinterpret_cast<QRgb*>(Image.scanLine(y));

		for (int x = 0; x < Width; x++)
		{
			if (!Rows[static_cast<size_t>(y) * Width + x])
				continue;

			for (int Offset = qMax(-Radius, -y); Offset <= qMin(Radius, Height - 1 - y); Offset++)
			{
				const int Distance = Rows[static_cast<size_t>(y + Offset) * Width + x];

				if (Distance <= Radius && Distance * Distance + Offset * Offset <= MaxDistance)
				{
					Line[x] = Color;
					break;
				}
			}
		}
	}
}

lcResult<void> lcInstructionsRenderer::DrawStepImage(QPainter& Painter, const lcInstructionsStep& Step, double Dpi)
{
	// Very large pages have pictures with a lower resolution, their texts are always sharp.
	const double MaxPointScale = std::sqrt(lcInstructionsMaxStepPixels / qMax(Step.ImageRect.width() * Step.ImageRect.height(), 1.0));

	Dpi = qMin(Dpi, MaxPointScale * 72.0 / 2.0);

	const double PointScale = Dpi / 72.0;
	const int SampleScale = lcGetSampleScale(Dpi);
	const double PixelsPerPoint = PointScale * SampleScale;

	if (mFitModel != Step.Model)
	{
		mFitModel = Step.Model;
		mFitPoints = Step.Model->GetStepBoundingBoxPoints(LC_STEP_MAX);
	}

	const lcInstructionsStepFit Fit = lcInstructions::GetStepFit(Step, mFitPoints);
	const lcInstructionsExtents& Extents = Fit.Extents;

	if (!Extents.IsValid())
		return lcResult<void>();

	lcRenderOptions Options = lcGetInstructionsRenderOptions(PixelsPerPoint);
	const double StudPixels = 20.0 * Fit.Scale * PixelsPerPoint;

	Options.LineWidth = static_cast<float>(qMax(qMin(lcInstructionsLineWidth * PixelsPerPoint, lcInstructionsMaxLineStuds * StudPixels), 1.0));
	Options.DrawEdgeLines = StudPixels >= lcInstructionsMinStudPixels;

	// Only the part of the page with the model is rendered. The place is a whole number of pixels, so that pictures aren't blurred.
	const QPointF Center = Step.ImageRect.center();
	const QRect PixelRect(QPoint(qCeil((Center.x() - Fit.Size.width() / 2.0) * PointScale), qCeil((Center.y() - Fit.Size.height() / 2.0) * PointScale)),
		QSize(qMax(qFloor(Fit.Size.width() * PointScale), 1), qMax(qFloor(Fit.Size.height() * PointScale), 1)));
	const QSize ImageSize = PixelRect.size() * SampleScale;

	const float Depth = Extents.MaxZ - Extents.MinZ + 100.0f;
	const lcVector3 Side = lcNormalize(lcCross(Fit.Up, Fit.Front));
	const lcVector3 UpDirection = lcNormalize(lcCross(Fit.Front, Side));
	const lcVector3 Target = Side * ((Extents.MinX + Extents.MaxX) / 2.0f) + UpDirection * ((Extents.MinY + Extents.MaxY) / 2.0f) + Fit.Front * ((Extents.MinZ + Extents.MaxZ) / 2.0f);

	lcCamera Camera(true);

	Camera.SetProjection(lcCameraProjection::Orthographic);
	Camera.SetViewpoint(Target + Fit.Front * Depth, Target, UpDirection);
	Camera.SetNearPlane(Depth * 0.25f);
	Camera.SetFarPlane(Depth * 0.5f); // Four times as far for this projection.
	Camera.SetFOV(static_cast<float>(ImageSize.height() / (Fit.Scale * PixelsPerPoint) / Depth * LC_RTOD));

	lcBackgroundOptions Background;
	Background.Mode = lcBackgroundMode::CustomColor;
	Background.Color = LC_RGBA(255, 255, 255, 255);

	lcResult<QImage> Rendered = Step.Model->RenderStepImage(false, ImageSize.width(), ImageSize.height(), Step.Step, &Camera, Background, Options, nullptr);

	if (!Rendered)
		return lcUnexpected(Rendered.error());

	QImage Image = std::move(Rendered).value().convertToFormat(QImage::Format_RGB32);

	// Everything is new in the first step.
	if (mInstructions.GetSettings().Highlight && !Step.FirstOfModel)
	{
		lcRenderOptions MaskOptions = Options;

		MaskOptions.HighlightMask = true;
		MaskOptions.HighlightNewParts = true;
		MaskOptions.HighlightFirstStep = Step.FirstStep;
		Background.Color = LC_RGBA(0, 0, 0, 255);

		lcResult<QImage> Mask = Step.Model->RenderStepImage(false, ImageSize.width(), ImageSize.height(), Step.Step, &Camera, Background, MaskOptions, nullptr);

		if (!Mask)
			return lcUnexpected(Mask.error());

		lcDrawInstructionsOutline(Image, std::move(Mask).value().convertToFormat(QImage::Format_RGB32), lcInstructionsOutlineWidth * PixelsPerPoint);
	}

	if (SampleScale > 1)
		Image = Image.scaled(PixelRect.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	if (Image.isNull())
		return lcUnexpected(tr("There is not enough memory for the picture of a step."));

	Painter.drawImage(QRectF(QPointF(PixelRect.topLeft()) / PointScale, QSizeF(PixelRect.size()) / PointScale), Image);

	return lcResult<void>();
}

void lcInstructionsRenderer::DrawText(QPainter& Painter, const lcInstructionsItem& Item)
{
	const QFont Font = lcInstructions::GetFont(Item.FontSize, Item.Bold);
	const QFontMetricsF Metrics(Font);
	const QString Text = Metrics.elidedText(Item.Text, Qt::ElideRight, Item.Rect.width() + 0.5);

	Painter.setFont(Font);
	Painter.setPen(Item.Gray ? QColor(96, 96, 96) : QColor(Qt::black));
	Painter.drawText(Item.Rect, static_cast<int>(Item.Alignment) | Qt::TextSingleLine | Qt::TextDontClip, Text);
}

lcResult<void> lcInstructionsRenderer::DrawPage(QPainter& Painter, size_t PageIndex, double Dpi)
{
	if (PageIndex >= mInstructions.GetPages().size())
		return lcUnexpected(tr("There are only pages from 1 to %1.").arg(mInstructions.GetPages().size()));

	const lcInstructionsPage& Page = mInstructions.GetPages()[PageIndex];

	Painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
	Painter.fillRect(QRectF(QPointF(0.0, 0.0), mInstructions.GetPageSize()), Qt::white);

	for (const lcInstructionsItem& Item : Page.Items)
	{
		switch (Item.Type)
		{
		case lcInstructionsItemType::Box:
			Painter.setPen(QPen(QColor(128, 160, 184), 0.75));
			Painter.setBrush(QColor(232, 241, 247));
			Painter.drawRoundedRect(Item.Rect, 4.0, 4.0);
			Painter.setBrush(Qt::NoBrush);
			break;

		case lcInstructionsItemType::CalloutBox:
			Painter.setPen(QPen(QColor(96, 96, 96), 1.25));
			Painter.setBrush(Qt::white);
			Painter.drawRoundedRect(Item.Rect, 4.0, 4.0);
			Painter.setBrush(Qt::NoBrush);
			break;

		case lcInstructionsItemType::StepImage:
			if (lcResult<void> Drawn = DrawStepImage(Painter, Page.Steps[Item.StepIndex], Dpi); !Drawn)
				return Drawn;
			break;

		case lcInstructionsItemType::Part:
			if (const lcResult<QImage> Image = GetPartImage(Item, Dpi))
				Painter.drawImage(Item.Rect, Image.value());
			else
				return lcUnexpected(Image.error());
			break;

		case lcInstructionsItemType::Text:
			DrawText(Painter, Item);
			break;
		}
	}

	return lcResult<void>();
}

lcResult<QImage> lcInstructionsRenderer::RenderPage(size_t PageIndex, int Width)
{
	const QSizeF PageSize = mInstructions.GetPageSize();
	const double Scale = Width / PageSize.width();
	QImage Image(Width, qMax(qRound(PageSize.height() * Scale), 1), QImage::Format_RGB32);

	if (Image.isNull())
		return lcUnexpected(tr("There is not enough memory for the picture of a page."));

	Image.fill(Qt::white);

	QPainter Painter(&Image);

	Painter.scale(Scale, Scale);

	if (const lcResult<void> Drawn = DrawPage(Painter, PageIndex, Scale * 72.0); !Drawn)
		return lcUnexpected(Drawn.error());

	Painter.end();

	return Image;
}

lcResult<void> lcInstructionsRenderer::GetPageRange(const lcInstructionsExportOptions& Options, int& FirstPage, int& LastPage) const
{
	const int PageCount = static_cast<int>(mInstructions.GetPages().size());

	if (!PageCount)
		return lcUnexpected(tr("The model has no pieces, so there are no pages."));

	FirstPage = Options.FirstPage;
	LastPage = Options.LastPage ? Options.LastPage : PageCount;

	if (FirstPage < 1 || LastPage > PageCount || FirstPage > LastPage)
		return lcUnexpected(tr("There are only pages from 1 to %1.").arg(PageCount));

	return lcResult<void>();
}

lcResult<void> lcInstructionsRenderer::UpdateProgress(const lcInstructionsExportOptions& Options, const QElapsedTimer& Timer, int Done, int Count) const
{
	// The program can only end after this returns.
	if ((Options.Progress && !Options.Progress(Done, Count)) || lcMcpIsQuitRequested())
		return lcUnexpected(tr("The export was canceled, there is no file."));

	if (Options.MaxTime && Timer.elapsed() > Options.MaxTime)
		return lcUnexpected(tr("Stopped after %1 seconds and %2 of %3 pages, there is no file. Export fewer pages at a time or use a lower resolution.").arg(Options.MaxTime / 1000).arg(Done).arg(Count));

	return lcResult<void>();
}

lcResult<void> lcInstructionsRenderer::ExportPdf(const QString& FileName, const lcInstructionsExportOptions& Options)
{
#ifndef QT_NO_PDF
	int FirstPage, LastPage;
	const lcResult<void> Range = GetPageRange(Options, FirstPage, LastPage);

	if (!Range)
		return Range;

	if (!Options.Overwrite && QFile::exists(FileName))
		return lcUnexpected(tr("The file '%1' already exists.").arg(FileName));

	// Replaces the file only if everything was written.
	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly))
		return lcUnexpected(tr("Error writing file '%1': %2").arg(FileName, File.errorString()));

	QElapsedTimer Timer;
	Timer.start();

	{
		constexpr int Resolution = 1200;
		const lcInstructionsSettings& Settings = mInstructions.GetSettings();
		QPdfWriter Writer(&File);

		Writer.setResolution(Resolution);
		Writer.setPageLayout(QPageLayout(QPageSize(QSizeF(Settings.Width, Settings.Height), QPageSize::Millimeter, QString(), QPageSize::ExactMatch), QPageLayout::Portrait, QMarginsF(0.0, 0.0, 0.0, 0.0)));
		Writer.setTitle(QFileInfo(FileName).completeBaseName());
		Writer.setCreator(QLatin1String("LeoCAD"));

		QPainter Painter;

		if (!Painter.begin(&Writer))
			return lcUnexpected(tr("Error writing file '%1': %2").arg(FileName, File.errorString()));

#if QT_VERSION >= QT_VERSION_CHECK(5, 13, 0)
		Painter.setRenderHint(QPainter::LosslessImageRendering);
#endif
		Painter.scale(Resolution / 72.0, Resolution / 72.0);

		for (int Page = FirstPage; Page <= LastPage; Page++)
		{
			lcResult<void> Result = UpdateProgress(Options, Timer, Page - FirstPage, LastPage - FirstPage + 1);

			if (Result && Page != FirstPage && !Writer.newPage())
				Result = lcUnexpected(tr("Error writing file '%1': %2").arg(FileName, File.errorString()));

			if (Result)
				Result = DrawPage(Painter, Page - 1, Options.Dpi);

			if (!Result)
			{
				Painter.end();
				File.cancelWriting();
				return Result;
			}
		}

		if (!Painter.end())
		{
			File.cancelWriting();
			return lcUnexpected(tr("Error writing file '%1': %2").arg(FileName, File.errorString()));
		}
	}

	if (!File.commit())
		return lcUnexpected(tr("Error writing file '%1': %2").arg(FileName, File.errorString()));

	return lcResult<void>();
#else
	Q_UNUSED(FileName);
	Q_UNUSED(Options);

	return lcUnexpected(tr("This version of LeoCAD can't write PDF files."));
#endif
}

QStringList lcInstructionsRenderer::GetPngFileNames(const QString& FileName, int FirstPage, int LastPage)
{
	const QFileInfo Info(FileName);
	const int Digits = qMax(3, static_cast<int>(QString::number(LastPage).size()));
	QStringList FileNames;

	for (int Page = FirstPage; Page <= LastPage; Page++)
		FileNames.append(Info.dir().filePath(Info.completeBaseName() + QLatin1Char('-') + QString::number(Page).rightJustified(Digits, QLatin1Char('0')) + QLatin1String(".png")));

	return FileNames;
}

constexpr int lcInstructionsExportFolderDays = 1;

static QString lcGetInstructionsExportOwner()
{
	const qint64 ProcessId = QCoreApplication::applicationPid();

	return QString::fromLatin1("%1 %2\n").arg(QString::number(ProcessId), QString::number(lcMcpGetProcessStartTime(ProcessId)));
}

// Removes the folders of exports that didn't end because the program was killed. Leaves everything alone that isn't known.
static void lcRemoveOldInstructionsFolders(const QDir& Directory)
{
	const QDateTime OldTime = QDateTime::currentDateTime().addDays(-lcInstructionsExportFolderDays);
	const QRegularExpression PageName(QLatin1String("^new-[0-9]+$"));

	for (const QFileInfo& Info : Directory.entryInfoList({ QLatin1String(".leocad-??????") }, QDir::Dirs | QDir::Hidden | QDir::NoSymLinks))
	{
		const QDir Folder(Info.filePath());
		const QFileInfo MarkerInfo(Folder.filePath(lcInstructionsExportMarker));

		// Another computer can use the same folder, so it must be old.
		if (!MarkerInfo.isFile() || MarkerInfo.isSymLink() || MarkerInfo.size() > 100 || MarkerInfo.lastModified() > OldTime)
			continue;

		QFile Marker(MarkerInfo.filePath());

		if (!Marker.open(QIODevice::ReadOnly))
			continue;

		const QStringList Owner = QString::fromLatin1(Marker.readAll()).trimmed().split(QLatin1Char(' '));
		const qint64 StartTime = lcMcpGetProcessStartTime(Owner.front().toLongLong());

		Marker.close();

		if (Owner.size() != 2 || (StartTime && StartTime == Owner.back().toLongLong()))
			continue;

		QStringList FileNames = Folder.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);

		FileNames.removeOne(lcInstructionsExportMarker);

		// The others can be files of the user that were there before the export.
		if (std::any_of(FileNames.begin(), FileNames.end(), [&](const QString& FileName) { return !PageName.match(FileName).hasMatch() || !QFileInfo(Folder.filePath(FileName)).isFile(); }))
			continue;

		for (const QString& FileName : FileNames)
			QFile::remove(Folder.filePath(FileName));

		QFile::remove(Marker.fileName());
		Directory.rmdir(Info.fileName());
	}
}

// Moves all files to their places, or none of them.
static lcResult<void> lcPlaceInstructionsFiles(const QDir& Directory, const QStringList& FileNames)
{
	QString ErrorFileName;
	int Moved = 0;

	for (; Moved < FileNames.size() && ErrorFileName.isEmpty(); Moved++)
	{
		const QString& FileName = FileNames[Moved];
		const QString Old = Directory.filePath(QString("old-%1").arg(Moved));

		if (QFile::exists(FileName) && !QFile::rename(FileName, Old))
		{
			ErrorFileName = FileName;
			break;
		}

		if (!QFile::rename(Directory.filePath(QString("new-%1").arg(Moved)), FileName))
		{
			if (QFile::exists(Old))
				QFile::rename(Old, FileName);

			ErrorFileName = FileName;
			break;
		}
	}

	if (ErrorFileName.isEmpty())
		return lcResult<void>();

	while (Moved--)
	{
		QFile::remove(FileNames[Moved]);

		const QString Old = Directory.filePath(QString("old-%1").arg(Moved));

		if (QFile::exists(Old))
			QFile::rename(Old, FileNames[Moved]);
	}

	return lcUnexpected(lcInstructions::tr("Error writing file '%1'.").arg(ErrorFileName));
}

lcResult<QStringList> lcInstructionsRenderer::ExportPng(const QString& FileName, const lcInstructionsExportOptions& Options)
{
	int FirstPage, LastPage;

	if (const lcResult<void> Range = GetPageRange(Options, FirstPage, LastPage); !Range)
		return lcUnexpected(Range.error());

	const QStringList FileNames = GetPngFileNames(FileName, FirstPage, LastPage);

	for (const QString& PageFileName : FileNames)
	{
		if (QFileInfo(PageFileName).isDir())
			return lcUnexpected(tr("'%1' is a folder.").arg(PageFileName));

		if (!Options.Overwrite && QFile::exists(PageFileName))
			return lcUnexpected(tr("The file '%1' already exists.").arg(PageFileName));
	}

	const QSizeF PageSize = mInstructions.GetPageSize() * (Options.Dpi / 72.0);

	if (PageSize.width() * PageSize.height() > lcInstructionsMaxPagePixels)
		return lcUnexpected(tr("The pages are too large for pictures with this resolution."));

	// The pictures are made in a folder next to them, that is deleted in any case.
	const QDir TargetDirectory = QFileInfo(FileName).dir();

	lcRemoveOldInstructionsFolders(TargetDirectory);

	QTemporaryDir Directory(TargetDirectory.filePath(QLatin1String(".leocad-XXXXXX")));

	if (!Directory.isValid())
		return lcUnexpected(tr("Error writing file '%1'.").arg(FileNames.front()));

	// It stays there if the program is killed, the marker says that the next export can remove it.
	QFile Marker(Directory.filePath(lcInstructionsExportMarker));

	if (Marker.open(QIODevice::WriteOnly))
		Marker.write(lcGetInstructionsExportOwner().toLatin1());

	Marker.close();

	QElapsedTimer Timer;
	Timer.start();

	for (int Page = FirstPage; Page <= LastPage; Page++)
	{
		const int Index = Page - FirstPage;

		if (const lcResult<void> Result = UpdateProgress(Options, Timer, Index, static_cast<int>(FileNames.size())); !Result)
			return lcUnexpected(Result.error());

		lcResult<QImage> Rendered = RenderPage(Page - 1, qMax(qRound(PageSize.width()), 1));

		if (!Rendered)
			return lcUnexpected(Rendered.error());

		QImage Image = std::move(Rendered).value();

		Image.setDotsPerMeterX(qRound(Options.Dpi / 0.0254));
		Image.setDotsPerMeterY(qRound(Options.Dpi / 0.0254));

		if (!Image.save(QDir(Directory.path()).filePath(QString("new-%1").arg(Index)), "PNG"))
			return lcUnexpected(tr("Error writing file '%1'.").arg(FileNames[Index]));
	}

	if (const lcResult<void> Placed = lcPlaceInstructionsFiles(QDir(Directory.path()), FileNames); !Placed)
		return lcUnexpected(Placed.error());

	return FileNames;
}

#ifndef QT_NO_PRINTER

void lcInstructionsRenderer::SetupPrinter(QPrinter& Printer) const
{
	const lcInstructionsSettings& Settings = mInstructions.GetSettings();
	const QSizeF PaperSize(qMin(Settings.Width, Settings.Height), qMax(Settings.Width, Settings.Height));

	// Finds the paper that printers know, if there is one.
	Printer.setPageSize(QPageSize(PaperSize, QPageSize::Millimeter));
	Printer.setPageOrientation(Settings.Width > Settings.Height ? QPageLayout::Landscape : QPageLayout::Portrait);
}

lcResult<void> lcInstructionsRenderer::Print(QPrinter* Printer, int MaxDpi, const std::function<bool(int Page, int Count)>& Progress, bool Preview)
{
	const int PageCount = static_cast<int>(mInstructions.GetPages().size());
	int FromPage = Printer->fromPage();
	int ToPage = Printer->toPage();

	if (FromPage == 0 && ToPage == 0)
	{
		FromPage = 1;
		ToPage = PageCount;
	}

	FromPage = qMax(1, FromPage);
	ToPage = qMin(PageCount, ToPage);

	if (ToPage < FromPage)
		return lcResult<void>();

	const int Copies = Printer->supportsMultipleCopies() ? 1 : qMax(Printer->copyCount(), 1);
	std::vector<int> Pages;

	for (int Page = FromPage; Page <= ToPage; Page++)
		Pages.push_back(Page);

	if (Printer->pageOrder() == QPrinter::LastPageFirst)
		std::reverse(Pages.begin(), Pages.end());

	std::vector<int> PrintedPages;

	if (Printer->collateCopies())
	{
		for (int Copy = 0; Copy < Copies; Copy++)
			PrintedPages.insert(PrintedPages.end(), Pages.begin(), Pages.end());
	}
	else
	{
		for (const int Page : Pages)
			PrintedPages.insert(PrintedPages.end(), Copies, Page);
	}

	// The pages have margins of their own.
	Printer->setFullPage(true);

	QPainter Painter;

	if (!Painter.begin(Printer))
		return lcUnexpected(tr("Could not start printing."));

	const QSizeF PageSize = mInstructions.GetPageSize();
	const QRectF PaperRect = Printer->pageLayout().fullRectPixels(Printer->resolution());
	const double Scale = qMin(PaperRect.width() / PageSize.width(), PaperRect.height() / PageSize.height());
	const int Count = static_cast<int>(PrintedPages.size());

	Painter.translate((PaperRect.width() - PageSize.width() * Scale) / 2.0, (PaperRect.height() - PageSize.height() * Scale) / 2.0);
	Painter.scale(Scale, Scale);

	for (int Index = 0; Index < Count; Index++)
	{
		if (Printer->printerState() == QPrinter::Aborted || Printer->printerState() == QPrinter::Error)
			return lcUnexpected(tr("Printing was stopped."));

		if (Progress && !Progress(Index, Count))
		{
			// The preview shows the pages that are ready, without any it would crash.
			if (!Preview)
				Printer->abort();

			return lcResult<void>();
		}

		if (Index && !Printer->newPage())
			return lcUnexpected(tr("Printing was stopped."));

		if (const lcResult<void> Drawn = DrawPage(Painter, PrintedPages[Index] - 1, qMin(Scale * 72.0, static_cast<double>(MaxDpi))); !Drawn)
		{
			if (!Preview)
				Printer->abort();

			return Drawn;
		}
	}

	return lcResult<void>();
}

#endif
