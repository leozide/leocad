#include "lc_global.h"
#include "lc_instructionspages_test.h"
#include "lc_rendertestproject.h"
#include "lc_exportfolder.h"
#include "lc_instructions.h"
#include "lc_instructionsdialog.h"
#include "lc_instructionsrenderer.h"
#include "lc_piecedata.h"
#include "lc_mcpruntime.h"
#include <QPrintPreviewWidget>
#include <csignal>

static const QByteArray gPagesPrefix("0 !LEOCAD INSTRUCTIONS ");

static QByteArray lcPagesLine(int Color, int Height, const char* Part)
{
	return "1 " + QByteArray::number(Color) + " 0 " + QByteArray::number(Height * -24) + " 0 1 0 0 0 1 0 0 0 1 " + Part + "\n";
}

// A tower with one brick in each step.
static QByteArray lcGetPagesTower(int StepCount)
{
	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Step = 0; Step < StepCount; Step++)
		LDraw += lcPagesLine(Step % 2 ? 4 : 14, Step, "3001.dat") + "0 STEP\n";

	return LDraw;
}

static QStringList lcGetPageTexts(const lcInstructionsPage& Page)
{
	QStringList Texts;

	for (const lcInstructionsItem& Item : Page.Items)
		if (Item.Type == lcInstructionsItemType::Text)
			Texts.append(Item.Text);

	return Texts;
}

// The steps of the pages with the first one of their pieces, their numbers and the number of new parts.
static QString lcGetPageNumbers(const lcInstructions& Instructions)
{
	QStringList Pages;

	for (const lcInstructionsPage& Page : Instructions.GetPages())
	{
		QStringList Steps;

		for (const lcInstructionsStep& Step : Page.Steps)
		{
			int PartCount = 0;

			for (const lcInstructionsPart& Part : Step.Parts)
				PartCount += Part.Count;

			Steps.append(QString("%1: %2-%3 %4x").arg(Step.Number).arg(Step.FirstStep).arg(Step.Step).arg(PartCount));
		}

		Pages.append(Steps.isEmpty() ? Page.Title : Steps.join(", "));
	}

	return Pages.join(" | ");
}

void lcInstructionsPagesTests::PagesHiddenSteps()
{
	lcMcpTestProject Test;

	const QByteArray Pages = gPagesPrefix + "PAGE ROWS 2\n" + gPagesPrefix + "SHOW BOM 0\n";
	QVERIFY(Test.Load(lcGetPagesTower(7) + Pages + gPagesPrefix + "STEP 2 HIDDEN\n" + gPagesPrefix + "STEP 3 HIDDEN\n" + gPagesPrefix + "STEP 5 PAGE_BREAK\n" + gPagesPrefix + "STEP 7 HIDDEN\n"));

	// The pieces of the last step must be somewhere.
	QCOMPARE(lcGetPageNumbers(lcInstructions(Test.Current.get())), QString("1: 1-1 1x, 2: 2-4 3x | 3: 5-5 1x, 4: 6-6 1x | 5: 7-7 1x"));

	// The page break of a hidden step comes with its pieces.
	QVERIFY(Test.Load(lcGetPagesTower(4) + Pages + gPagesPrefix + "STEP 2 HIDDEN\n" + gPagesPrefix + "STEP 2 PAGE_BREAK\n"));
	QCOMPARE(lcGetPageNumbers(lcInstructions(Test.Current.get())), QString("1: 1-1 1x | 2: 2-3 2x, 3: 4-4 1x"));

	// Steps without anything new are left out, but not if they show the model from another direction.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + Pages + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n0 STEP\n0 STEP\n" + lcPagesLine(4, 1, "3001.dat") + gPagesPrefix + "STEP 3 VIEW 30 135 0 ZOOM 1 ONLY\n"));

	const lcInstructions Instructions(Test.Current.get());
	QCOMPARE(lcGetPageNumbers(Instructions), QString("1: 1-1 1x, 2: 2-3 0x | 3: 4-4 1x"));
	QCOMPARE(Instructions.GetEmptyStepCount(), size_t(1));
	QCOMPARE(Instructions.GetPages()[0].Steps[1].View.Longitude, 135.0f);
	QCOMPARE(Instructions.GetPages()[1].Steps[0].View.Longitude, 45.0f);
	QCOMPARE(Instructions.FindPage(Test.Current->GetMainModel(), 1), size_t(0));
	QCOMPARE(Instructions.FindPage(Test.Current->GetMainModel(), 4), size_t(1));
	QCOMPARE(Instructions.FindPage(Test.Current->GetMainModel(), 100), size_t(1));

	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	QVERIFY(lcInstructions(Test.Current.get()).GetPages().empty());
}

void lcInstructionsPagesTests::PagesSubmodels()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 1, "side wall.ldr") + lcPagesLine(16, 2, "side wall.ldr") + lcPagesLine(16, 3, "side wall.ldr") + "0 STEP\n" + lcPagesLine(16, 4, "side wall.ldr") +
		"0 FILE side wall.ldr\n" + lcPagesLine(1, 0, "3003.dat") + "0 STEP\n" + lcPagesLine(1, 1, "3003.dat")));

	const lcInstructions Instructions(Test.Current.get());
	const std::vector<lcInstructionsPage>& Pages = Instructions.GetPages();

	QCOMPARE(lcGetPageNumbers(Instructions), QString("1: 1-1 1x | 1: 1-1 1x | 2: 2-2 1x | 2: 2-2 3x | 3: 3-3 1x | Parts List"));

	const QString Times(QChar(0x00d7));

	// The title and how many are needed are on the first page, the name on all of them.
	QCOMPARE(Pages[1].Steps[0].Multiplier, 3);
	QVERIFY(lcGetPageTexts(Pages[1]).contains("3" + Times + " side wall"));
	QVERIFY(!lcGetPageTexts(Pages[2]).contains("3" + Times + " side wall") && lcGetPageTexts(Pages[2]).contains("side wall"));
	QVERIFY(!lcGetPageTexts(Pages[0]).contains("main"));

	// Later the parts say where the submodel was built.
	QVERIFY(lcGetPageTexts(Pages[3]).contains("3" + Times));
	QVERIFY(lcGetPageTexts(Pages[4]).contains("1" + Times + " (page 2)"));

	// Eight bricks of the walls, and the names of the parts.
	QVERIFY(lcGetPageTexts(Pages[5]).contains("8" + Times) && lcGetPageTexts(Pages[5]).contains("3003") && lcGetPageTexts(Pages[5]).contains("6"));
}

void lcInstructionsPagesTests::PagesOfManyParts()
{
	QByteArray LDraw("0 FILE main.ldr\n" + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n");

	for (int Color = 0; Color < 400; Color++)
		LDraw += lcPagesLine(0x2000000 + Color, Color + 1, "3001.dat");

	lcMcpTestProject Test;
	QVERIFY(Test.Load(LDraw));

	const lcInstructions Instructions(Test.Current.get());
	std::map<QString, std::set<int>> Colors;
	QString LastTitle;
	size_t StepPage = 0;

	for (size_t PageIndex = 0; PageIndex < Instructions.GetPages().size(); PageIndex++)
	{
		const lcInstructionsPage& Page = Instructions.GetPages()[PageIndex];

		if (!Page.Steps.empty() && Page.Steps.back().Step == 2)
			StepPage = PageIndex;

		for (const lcInstructionsItem& Item : Page.Items)
		{
			if (Item.Type != lcInstructionsItemType::Part || !Page.Steps.empty())
				continue;

			QVERIFY(Colors[Page.Title].insert(Item.ColorIndex).second);
			QVERIFY(Item.Rect.width() > 20.0);
		}
	}

	// The parts of the step have pages of their own before it, and all parts are there once.
	QCOMPARE(Colors.size(), size_t(2));
	QCOMPARE(Colors["Parts for Step 2"].size(), size_t(400));
	QCOMPARE(Colors["Parts List"].size(), size_t(401));
	QVERIFY(StepPage > 1 && Instructions.GetPages()[StepPage - 1].Title == "Parts for Step 2");
}

void lcInstructionsPagesTests::PagesStayInMargins_data()
{
	QTest::addColumn<QByteArray>("Setup");

	QTest::newRow("default") << QByteArray();
	QTest::newRow("landscape") << QByteArray("PAGE SIZE 297 210 MARGINS 10 20 30 40 ROWS 1 COLUMNS 2 DIRECTION HORIZONTAL");
	QTest::newRow("many steps") << QByteArray("PAGE SIZE 210 297 MARGINS 5 5 5 5 ROWS 4 COLUMNS 3 DIRECTION VERTICAL");
	QTest::newRow("small") << QByteArray("PAGE SIZE 60 60 MARGINS 5 5 5 5 ROWS 1 COLUMNS 1 DIRECTION HORIZONTAL");
	QTest::newRow("large") << QByteArray("PAGE SIZE 1000 1000 MARGINS 0 0 0 0 ROWS 10 COLUMNS 10 DIRECTION HORIZONTAL");
}

void lcInstructionsPagesTests::PagesStayInMargins()
{
	QFETCH(QByteArray, Setup);

	QByteArray LDraw = "0 FILE main.ldr\n" + (Setup.isEmpty() ? QByteArray() : gPagesPrefix + Setup + "\n");
	std::mt19937 Random(5);

	for (int Step = 0; Step < 30; Step++)
	{
		for (unsigned int Piece = Random() % 12; Piece < 12; Piece++)
			LDraw += lcPagesLine(Random() % 16, Step, std::array<const char*, 5>{ "3001.dat", "3005.dat", "3024.dat", "3811.dat", "a model with a long name.ldr" }[Random() % 5]);

		LDraw += "0 STEP\n";
	}

	lcMcpTestProject Test;
	QVERIFY(Test.Load(LDraw + "0 FILE a model with a long name.ldr\n" + lcPagesLine(4, 0, "3001.dat")));

	const lcInstructions Instructions(Test.Current.get());
	const lcInstructionsSettings& Settings = Instructions.GetSettings();
	const double Points = 72.0 / 25.4;
	const QRectF Area = QRectF(QPointF(0.0, 0.0), Instructions.GetPageSize()).adjusted(Settings.MarginLeft * Points - 0.01, Settings.MarginTop * Points - 0.01, 0.01 - Settings.MarginRight * Points, 0.01 - Settings.MarginBottom * Points);

	for (const lcInstructionsPage& Page : Instructions.GetPages())
	{
		std::vector<QRectF> Used;

		for (const lcInstructionsItem& Item : Page.Items)
		{
			QVERIFY(!Item.Rect.isEmpty() && Area.contains(Item.Rect));

			// The boxes are behind the parts, and the names of parts below their counts.
			if (Item.Type != lcInstructionsItemType::Part && Item.Type != lcInstructionsItemType::StepImage)
				continue;

			for (const QRectF& Rect : Used)
				QVERIFY(!Rect.intersects(Item.Rect));

			Used.push_back(Item.Rect.adjusted(0.01, 0.01, -0.01, -0.01));
		}
	}
}

// Returns the part of a page that isn't white.
static QRect lcGetPagesInk(const QImage& Image, const QRect& Area)
{
	QRect Ink;

	for (int y = Area.top(); y <= Area.bottom(); y++)
		for (int x = Area.left(); x <= Area.right(); x++)
			if (qGray(Image.pixel(x, y)) < 250)
				Ink |= QRect(x, y, 1, 1);

	return Ink;
}

static QRect lcGetPagesStepRect(const lcInstructions& Instructions, size_t PageIndex, const QImage& Image)
{
	const double Scale = Image.width() / Instructions.GetPageSize().width();
	const QRectF Rect = Instructions.GetPages()[PageIndex].Steps.front().ImageRect;

	return QRectF(Rect.topLeft() * Scale, Rect.size() * Scale).toRect().intersected(Image.rect());
}

void lcInstructionsPagesTests::PagesShowAllOfTheModel()
{
	LC_TEST_NEEDS_PICTURES();

	const std::array<QByteArray, 4> Views = { "30 45 0 ZOOM 1", "-90 0 0 ZOOM 1", "80 -170 33 ZOOM 1", "0 90 90 ZOOM 1" };

	for (const QByteArray& View : Views)
	{
		// Away from the center, and with one piece that is far away.
		lcMcpTestWindow Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n1 4 2000 -900 300 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 1 2000 -924 300 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 2 2900 -900 300 1 0 0 0 1 0 0 0 1 3001.dat\n" + gPagesPrefix + "STEP 1 VIEW " + View + "\n"));

		const lcInstructions Instructions(gApplication->mProject);
		lcInstructionsRenderer Renderer(Instructions);

		for (size_t PageIndex = 0; PageIndex < 3; PageIndex++)
		{
			const lcResult<QImage> Image = Renderer.RenderPage(PageIndex, 600);
			QVERIFY(Image);

			const QRect StepRect = lcGetPagesStepRect(Instructions, PageIndex, Image.value());
			const QRect Ink = lcGetPagesInk(Image.value(), StepRect);

			// There is a border on all sides, so nothing is cut off. The picture of the last step is as large as possible.
			QVERIFY(!Ink.isEmpty() && StepRect.contains(Ink.adjusted(-1, -1, 1, 1)));

			if (PageIndex == 2)
				QVERIFY(Ink.width() > StepRect.width() - 20 || Ink.height() > StepRect.height() - 20);

			QVERIFY(qAbs(Ink.center().x() - StepRect.center().x()) < 25 && qAbs(Ink.center().y() - StepRect.center().y()) < 25);
		}
	}
}

// A frame that is 480 studs long and wide. Edge lines as wide as those of small models would cover all of it.
void lcInstructionsPagesTests::PagesLargeModelColors()
{
	LC_TEST_NEEDS_PICTURES();

	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Index = 0; Index < 120; Index++)
	{
		for (int Side = 0; Side < 2; Side++)
		{
			LDraw += "1 4 " + QByteArray::number(Index * 80) + " 0 " + QByteArray::number(Side * 9600) + " 1 0 0 0 1 0 0 0 1 3001.dat\n";
			LDraw += "1 4 " + QByteArray::number(Side * 9600) + " 0 " + QByteArray::number(Index * 80) + " 0 0 1 0 1 0 -1 0 0 3001.dat\n";
		}
	}

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(LDraw));

	const lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);

	for (int Width : { 800, 2480 })
	{
		const lcResult<QImage> Image = Renderer.RenderPage(0, Width);
		QVERIFY(Image);

		const QRect StepRect = lcGetPagesStepRect(Instructions, 0, Image.value());
		int Red = 0, Dark = 0;

		for (int y = StepRect.top(); y <= StepRect.bottom(); y++)
		{
			for (int x = StepRect.left(); x <= StepRect.right(); x++)
			{
				const QRgb Pixel = Image.value().pixel(x, y);

				if (qRed(Pixel) > 100 && qRed(Pixel) > qGreen(Pixel) * 2)
					Red++;
				else if (qRed(Pixel) < 100)
					Dark++;
			}
		}

		QVERIFY2(Red > 1000 && Red > Dark, qPrintable(QString("Width %1: %2 red and %3 dark pixels").arg(Width).arg(Red).arg(Dark)));
	}
}

// The same pages have the same bytes, whatever the preferences, the selection or the current step are.
void lcInstructionsPagesTests::PagesDontChange()
{
	LC_TEST_NEEDS_PICTURES();

	const auto GetPages = [](const std::function<void(lcMcpTestWindow&)>& Prepare)
	{
		lcMcpTestWindow Test;
		std::vector<QByteArray> Files;

		if (!Test.Load(lcGetPagesTower(4) + lcPagesLine(16, 4, "wall.ldr") + lcPagesLine(47, 5, "3001.dat") + "0 FILE wall.ldr\n" + lcPagesLine(14, 0, "3003.dat") + lcPagesLine(1, 0, "3005.dat")))
			return Files;

		Prepare(Test);

		const lcInstructions Instructions(gApplication->mProject);
		lcInstructionsRenderer Renderer(Instructions);

		for (size_t PageIndex = 0; PageIndex < Instructions.GetPages().size(); PageIndex++)
		{
			const lcResult<QImage> Image = Renderer.RenderPage(PageIndex, 500);
			QByteArray File;
			QBuffer Buffer(&File);

			if (!Image || !Buffer.open(QIODevice::WriteOnly) || !Image.value().save(&Buffer, "PNG"))
				return std::vector<QByteArray>();

			Files.push_back(File);
		}

		return Files;
	};

	const std::vector<QByteArray> Pages = GetPages([](lcMcpTestWindow&) {});
	QCOMPARE(Pages.size(), size_t(7));

	const auto CheckPages = [&](const char* Name, const std::vector<QByteArray>& Changed)
	{
		for (size_t PageIndex = 0; PageIndex < Pages.size(); PageIndex++)
			QVERIFY2(PageIndex < Changed.size() && Changed[PageIndex] == Pages[PageIndex], qPrintable(QString("%1, page %2").arg(Name).arg(PageIndex + 1)));
	};

	for (int Run = 0; Run < 5; Run++)
		CheckPages("again", GetPages([](lcMcpTestWindow&) {}));

	CheckPages("selection", GetPages([](lcMcpTestWindow& Test)
	{
		Test.GetModel()->SetCurrentStep(2, true);
		Test.GetModel()->SetSelectionAndFocusAction({ Test.GetModel()->GetPieces().front().get(), Test.GetModel()->GetPieces().back().get() }, nullptr, 0, lcSelectionMode::Single);
	}));

	CheckPages("preferences", GetPages([](lcMcpTestWindow&)
	{
		lcPreferences& Preferences = lcGetPreferences();

		Preferences.mShadingMode = lcShadingMode::Flat;
		Preferences.mDrawEdgeLines = false;
		Preferences.mDrawConditionalLines = false;
		Preferences.mLineWidth = 5.0f;
		Preferences.mFadeSteps = true;
		Preferences.mHighlightNewParts = true;
	}));
}

static int lcCountOrange(const QImage& Image)
{
	int Count = 0;

	for (int y = 0; y < Image.height(); y++)
	{
		for (int x = 0; x < Image.width(); x++)
		{
			const QColor Color = Image.pixelColor(x, y);

			Count += Color.red() > 240 && qAbs(Color.green() - 80) < 25 && Color.blue() < 30;
		}
	}

	return Count;
}

void lcInstructionsPagesTests::PagesOutlineNewPieces()
{
	LC_TEST_NEEDS_PICTURES();

	const auto Count = [](const QByteArray& Settings, size_t PageIndex)
	{
		// The second brick is behind the first one.
		lcMcpTestWindow Test;

		if (!Test.Load("0 FILE main.ldr\n" + Settings + lcPagesLine(1, 0, "3001.dat") + lcPagesLine(1, 1, "3001.dat") + "0 STEP\n" + lcPagesLine(15, 2, "3001.dat") + "0 STEP\n1 15 0 -24 200 1 0 0 0 1 0 0 0 1 3005.dat\n"))
			return -1;

		const lcInstructions Instructions(gApplication->mProject);
		const lcResult<QImage> Image = lcInstructionsRenderer(Instructions).RenderPage(PageIndex, 600);

		return Image ? lcCountOrange(Image.value()) : -1;
	};

	QCOMPARE(Count(QByteArray(), 0), 0);
	QVERIFY(Count(QByteArray(), 1) > 500);
	QCOMPARE(Count(gPagesPrefix + "SHOW HIGHLIGHT 0\n", 1), 0);
	QVERIFY(Count(QByteArray(), 2) > 50);
}

static QByteArray lcReadPagesFile(const QString& FileName)
{
	QFile File(FileName);

	return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
}

static QStringList lcGetPagesFolder(const QString& Folder)
{
	return QDir(Folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

void lcInstructionsPagesTests::PagesExportPdf()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(4) + gPagesPrefix + "PAGE SIZE 297 210 MARGINS 10 10 10 10 ROWS 1 COLUMNS 1 DIRECTION HORIZONTAL\n"));

	const lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);
	lcInstructionsExportOptions Options;
	QTemporaryDir Folder;
	const QString FileName = Folder.filePath("pages.pdf");

	Options.Dpi = 100;

	const lcResult<void> Result = Renderer.ExportPdf(FileName, Options);
	QVERIFY2(Result, qPrintable(Result ? QString() : Result.error()));

	const QByteArray File = lcReadPagesFile(FileName);

	QVERIFY(File.startsWith("%PDF-") && File.trimmed().endsWith("%%EOF"));
	QCOMPARE(File.count("/Type /Page\n"), 5);

	// The page size in points.
	const QRegularExpressionMatch MediaBox = QRegularExpression("/MediaBox \\[0 0 ([0-9.]+) ([0-9.]+)\\]").match(QString::fromLatin1(File.constData(), File.size()));
	QVERIFY(MediaBox.hasMatch());
	QVERIFY(qAbs(MediaBox.captured(1).toDouble() - 841.9) < 1.0 && qAbs(MediaBox.captured(2).toDouble() - 595.3) < 1.0);

	// Texts are not pictures.
	QVERIFY(File.contains("/Font"));

	// Files are only replaced if this was asked for.
	Options.FirstPage = 2;
	Options.LastPage = 3;
	QVERIFY(!Renderer.ExportPdf(FileName, Options));
	QCOMPARE(lcReadPagesFile(FileName), File);

	Options.Overwrite = true;
	QVERIFY(Renderer.ExportPdf(FileName, Options));
	QCOMPARE(lcReadPagesFile(FileName).count("/Type /Page\n"), 2);

	for (const std::pair<int, int>& Range : { std::pair<int, int>(0, 1), std::pair<int, int>(3, 2), std::pair<int, int>(1, 6), std::pair<int, int>(6, 6) })
	{
		Options.FirstPage = Range.first;
		Options.LastPage = Range.second;
		QVERIFY(!Renderer.ExportPdf(FileName, Options));
	}

	Options.FirstPage = 1;
	Options.LastPage = 1;
	QVERIFY(!Renderer.ExportPdf(Folder.filePath("missing/pages.pdf"), Options));
	QCOMPARE(lcGetPagesFolder(Folder.path()), QStringList("pages.pdf"));
}

void lcInstructionsPagesTests::PagesExportImages()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(4)));

	const lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);
	lcInstructionsExportOptions Options;
	QTemporaryDir Folder;
	const QString FileName = Folder.filePath("house.v2.png");

	Options.Dpi = 100;
	Options.FirstPage = 2;
	Options.LastPage = 4;

	const lcResult<QStringList> Files = Renderer.ExportPng(FileName, Options);
	const QStringList Names = { "house.v2-002.png", "house.v2-003.png", "house.v2-004.png" };

	QVERIFY2(Files, qPrintable(Files ? QString() : Files.error()));
	QCOMPARE(Files.value().size(), 3);
	QCOMPARE(lcGetPagesFolder(Folder.path()), Names);

	const QImage Image(Files.value().front());

	QCOMPARE(Image.size(), QSize(827, 1170));
	QCOMPARE(qRound(Image.dotsPerMeterX() * 0.0254), 100);
	QCOMPARE(Image.convertToFormat(QImage::Format_RGB32), lcInstructionsRenderer(Instructions).RenderPage(1, 827).value());

	// One file is in the way, so none is changed.
	const QByteArray First = lcReadPagesFile(Folder.filePath(Names[0]));
	QVERIFY(QFile::remove(Folder.filePath(Names[1])));
	Options.Dpi = 80;
	QVERIFY(!Renderer.ExportPng(FileName, Options));
	QCOMPARE(lcGetPagesFolder(Folder.path()), QStringList({ Names[0], Names[2] }));

	Options.Overwrite = true;
	QVERIFY(Renderer.ExportPng(FileName, Options));
	QCOMPARE(lcGetPagesFolder(Folder.path()), Names);
	QVERIFY(lcReadPagesFile(Folder.filePath(Names[0])) != First);

	// A folder can't be replaced.
	QVERIFY(QFile::remove(Folder.filePath(Names[2])) && QDir(Folder.path()).mkdir(Names[2]));
	const QByteArray Second = lcReadPagesFile(Folder.filePath(Names[0]));
	Options.Dpi = 100;
	QVERIFY(!Renderer.ExportPng(FileName, Options));
	QCOMPARE(lcReadPagesFile(Folder.filePath(Names[0])), Second);
	QCOMPARE(lcGetPagesFolder(Folder.path()), Names);
}

// There is no part of a file after an export was stopped, and what was there before is still there.
void lcInstructionsPagesTests::HtmlExportOrder_data()
{
	QTest::addColumn<bool>("SubModels");
	QTest::addColumn<bool>("SinglePage");
	QTest::addColumn<QStringList>("Names");

	QTest::newRow("all") << false << true << QStringList{ "other.ldr", "third.ldr", "second.ldr", "first.ldr", "main.ldr" };
	QTest::newRow("submodels") << true << true << QStringList{ "third.ldr", "second.ldr", "first.ldr", "main.ldr" };
	QTest::newRow("pages") << false << false << QStringList{ "other.ldr", "third.ldr", "second.ldr", "first.ldr", "main.ldr" };
}

// The index has the models in the order of the project, wherever they are in the memory.
void lcInstructionsPagesTests::HtmlExportOrder()
{
	LC_TEST_NEEDS_PICTURES();

	QFETCH(bool, SubModels);
	QFETCH(bool, SinglePage);
	QFETCH(QStringList, Names);

	const QByteArray Position(" 0 0 0 1 0 0 0 1 0 0 0 1 ");
	QByteArray Lines = "0 FILE main.ldr\n";

	for (const char* Name : { "third.ldr", "first.ldr", "second.ldr" })
		Lines += "1 16" + Position + Name + "\n";

	for (const char* Name : { "first.ldr", "second.ldr", "third.ldr", "other.ldr" })
		Lines += QByteArray("0 FILE ") + Name + "\n1 4" + Position + "3001.dat\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Lines));

	// Usually models that are loaded later have higher addresses, so the opposite order isn't the one of the addresses.
	std::vector<std::unique_ptr<lcModel>>& Models = const_cast<std::vector<std::unique_ptr<lcModel>>&>(gApplication->mProject->GetModels());
	std::reverse(Models.begin(), Models.end());

	QTemporaryDir Folder;
	lcHTMLExportOptions Options(gApplication->mProject);

	Options.PathName = Folder.path();
	Options.TransparentImages = false;
	Options.SubModels = SubModels;
	Options.CurrentOnly = false;
	Options.SinglePage = SinglePage;
	Options.IndexPage = false;
	Options.StepImagesWidth = Options.StepImagesHeight = 32;
	Options.PartsListStep = Options.PartsListEnd = false;

	const lcResult<void> Result = gApplication->mProject->ExportHTML(Options);
	QVERIFY2(Result, qPrintable(Result ? QString() : Result.error()));

	const QString Index = QString::fromUtf8(lcReadPagesFile(Folder.filePath("model-index.html")));
	QRegularExpressionMatchIterator Matches = QRegularExpression(">([a-z]+\\.ldr)<").globalMatch(Index);
	QStringList IndexNames;

	while (Matches.hasNext())
		IndexNames.append(Matches.next().captured(1));

	QCOMPARE(IndexNames, Names);
}

// Names and descriptions are text in all pages.
void lcInstructionsPagesTests::HtmlExportNames()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 <script>alert(1)</script>\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 <script>&\"x.ldr\n0 STEP\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 print.dat\n"
		"0 FILE <script>&\"x.ldr\n0 <script>alert(2)</script>\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"0 FILE print.dat\n0 <script>alert(3)</script>\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n"));

#ifndef Q_OS_WIN
	QVERIFY(gApplication->mProject->Save(Test.FilePath("<script>&\"y.mpd")));
#endif

	for (bool SinglePage : { true, false })
	{
		QTemporaryDir Folder;
		lcHTMLExportOptions Options(gApplication->mProject);

		Options.PathName = Folder.path();
		Options.TransparentImages = false;
		Options.SubModels = false;
		Options.CurrentOnly = false;
		Options.SinglePage = SinglePage;
		Options.IndexPage = true;
		Options.StepImagesWidth = Options.StepImagesHeight = 32;
		Options.PartsListStep = Options.PartsListEnd = true;
		QVERIFY(gApplication->mProject->ExportHTML(Options));

		const QStringList Pages = QDir(Folder.path()).entryList({ "*.html" });
		QVERIFY(!Pages.isEmpty());
		int EscapedCount = 0;

		for (const QString& Page : Pages)
		{
			const QString Html = QString::fromUtf8(lcReadPagesFile(Folder.filePath(Page)));

			QVERIFY2(!Html.contains("<script", Qt::CaseInsensitive), qPrintable(Page + ": " + Html));
			EscapedCount += Html.count("&lt;script&gt;&amp;&quot;x.ldr");
		}

		QVERIFY(EscapedCount > 0);
	}
}

void lcInstructionsPagesTests::PagesExportCanceled()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(6)));

	const lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);
	QTemporaryDir Folder;
	std::vector<int> Calls;
	lcInstructionsExportOptions Options;

	Options.Dpi = 72;
	Options.Progress = [&Calls](int Page, int Count)
	{
		Calls.push_back(Page);

		return Page < 3 && Count == 7;
	};

	QVERIFY(!Renderer.ExportPdf(Folder.filePath("new.pdf"), Options));
	QCOMPARE(Calls, std::vector<int>({ 0, 1, 2, 3 }));
	QVERIFY(!Renderer.ExportPng(Folder.filePath("new.png"), Options));
	QCOMPARE(lcGetPagesFolder(Folder.path()), QStringList());

	Options.Progress = [](int Page, int)
	{
		if (Page)
			QTest::qSleep(30);

		return true;
	};
	Options.MaxTime = 20;
	QVERIFY(!Renderer.ExportPdf(Folder.filePath("new.pdf"), Options));

	const lcResult<QStringList> Stopped = Renderer.ExportPng(Folder.filePath("new.png"), Options);
	QVERIFY(!Stopped && Stopped.error().contains("Stopped after"));
	QCOMPARE(lcGetPagesFolder(Folder.path()), QStringList());

	Options = lcInstructionsExportOptions();
	Options.Dpi = 72;
	QVERIFY(Renderer.ExportPdf(Folder.filePath("old.pdf"), Options));
	QVERIFY(Renderer.ExportPng(Folder.filePath("old.png"), Options));

	const QStringList Names = lcGetPagesFolder(Folder.path());
	const QByteArray Pdf = lcReadPagesFile(Folder.filePath("old.pdf"));
	const QByteArray Png = lcReadPagesFile(Folder.filePath("old-001.png"));

	QCOMPARE(Names.size(), 8);

	Options.Dpi = 100;
	Options.Overwrite = true;
	Options.Progress = [](int Page, int)
	{
		return Page < 5;
	};
	QVERIFY(!Renderer.ExportPdf(Folder.filePath("old.pdf"), Options));
	QVERIFY(!Renderer.ExportPng(Folder.filePath("old.png"), Options));
	QCOMPARE(lcGetPagesFolder(Folder.path()), Names);
	QCOMPARE(lcReadPagesFile(Folder.filePath("old.pdf")), Pdf);
	QCOMPARE(lcReadPagesFile(Folder.filePath("old-001.png")), Png);
}

// The program is asked to end during an export.
void lcInstructionsPagesTests::PagesExportSignal()
{
#ifndef Q_OS_UNIX
	QSKIP("Only for systems with signals.");
#else
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(6)));

	const lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);
	QTemporaryDir Folder;
	lcInstructionsExportOptions Options;
	int LastPage = 0;

	Options.Dpi = 72;
	Options.Progress = [&LastPage](int Page, int)
	{
		LastPage = Page;

		if (Page == 2)
			raise(SIGTERM);

		return true;
	};

	{
		lcMcpSignalHandler Handler;
		int Count = 0;

		connect(&Handler, &lcMcpSignalHandler::QuitRequested, this, [&Count]() { Count++; });

		QVERIFY(!Renderer.ExportPng(Folder.filePath("house.png"), Options));
		QCOMPARE(LastPage, 2);
		QVERIFY(!Renderer.ExportPdf(Folder.filePath("house.pdf"), Options));
		QCOMPARE(LastPage, 0);

		// Nothing is left, and the program finds out about it.
		QCOMPARE(QDir(Folder.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList());
		QTRY_COMPARE(Count, 1);
	}

	Options.Progress = nullptr;
	QVERIFY(Renderer.ExportPdf(Folder.filePath("house.pdf"), Options));
#endif
}

// What is left from a program that was killed during an export goes away with the next one, but nothing that could belong to somebody else.
void lcInstructionsPagesTests::PagesOldExportFolders()
{
#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
	QSKIP("Needs a function to change the time of a file.");
#else
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(1)));

	const lcInstructions Instructions(gApplication->mProject);
	QTemporaryDir Folder;
	QByteArray InUse;
	const auto AddFolder = [&Folder](const QString& Name, const QByteArray& Owner, int Days, const QStringList& FileNames)
	{
		const QDir Directory(Folder.filePath(Name));

		QVERIFY(QDir().mkpath(Directory.path()));

		for (const QString& FileName : FileNames + QStringList("leocad-export"))
		{
			QFile File(Directory.filePath(FileName));

			if (FileName == "leocad-export" && Owner.isEmpty())
				continue;

			QVERIFY(File.open(QIODevice::WriteOnly));
			File.write(Owner);
			File.flush();
			QVERIFY(File.setFileTime(QDateTime::currentDateTime().addDays(-Days), QFileDevice::FileModificationTime));
		}
	};

	AddFolder(".leocad-aaaaaa", "999999999 1\n", 2, { "new-0", "new-1" });
	AddFolder(".leocad-bbbbbb", "999999999 1\n", 0, { "new-0" }); // Not old, it could be from another computer.
	AddFolder(".leocad-cccccc", QByteArray(), 2, { "new-0" }); // No marker.
	AddFolder(".leocad-dddddd", "999999999 1\n", 2, { "new-0", "old-0" }); // The only copy of a file that was there before.
	AddFolder(".leocad-eeeeee", "999999999 1\n", 2, { "new-0", "letter.txt" });
	AddFolder(".leocad-ffffff", QByteArray::number(QCoreApplication::applicationPid()) + ' ' + QByteArray::number(lcMcpGetProcessStartTime(QCoreApplication::applicationPid())) + '\n', 2, { "new-0" }); // Still used.
	AddFolder("leocad-aaaaaa", "999999999 1\n", 2, { "new-0" });

	lcInstructionsExportOptions Options;

	Options.Dpi = 72;
	Options.LastPage = 1;
	QVERIFY(lcInstructionsRenderer(Instructions).ExportPng(Folder.filePath("house.png"), Options));
	QCOMPARE(QDir(Folder.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name), QStringList({ ".leocad-bbbbbb", ".leocad-cccccc", ".leocad-dddddd", ".leocad-eeeeee", ".leocad-ffffff", "house-001.png", "leocad-aaaaaa" }));
	QCOMPARE(QDir(Folder.filePath(".leocad-eeeeee")).entryList(QDir::Files).size(), 3);
#endif
}

static bool lcWritePagesFile(const QString& FileName, const QByteArray& Data)
{
	QFile File(FileName);

	return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
}

// The first line of the marker as if an export of this computer was killed.
static QByteArray lcGetKilledExportOwner(const QDir& Directory)
{
	const lcExportFolder Folder(Directory);
	const QStringList Names = Directory.entryList({ ".leocad-*" }, QDir::Dirs | QDir::Hidden, QDir::Time);
	const QList<QByteArray> Owner = lcReadPagesFile(Directory.filePath(Names.value(0) + "/leocad-export")).split('\n').front().split(' ');

	return Owner.size() == 3 ? "999999999 1 " + Owner[2] + '\n' : QByteArray();
}

// Files from before an export that was killed while it replaced them. They are never deleted.
void lcInstructionsPagesTests::PagesRestoreFiles()
{
	QTemporaryDir Folder;
	const QDir Directory(Folder.path());
	const QStringList Names{ Folder.filePath("a%b-001.png"), Folder.filePath("a%b-002.png"), Folder.filePath("a%b-003.png") };

	{
		// The names are in the marker as soon as files are moved away.
		lcExportFolder Export(Directory);
		QVERIFY(lcWritePagesFile(Names[1], "mine"));

		for (int Index = 0; Index < 3; Index++)
			QVERIFY(lcWritePagesFile(Export.GetFilePath(Index), "new"));

		QVERIFY(Export.PlaceFiles(Names));
		const QList<QByteArray> Marker = lcReadPagesFile(QFileInfo(Export.GetFilePath(0)).dir().filePath("leocad-export")).split('\n');
		QCOMPARE(Marker.mid(1), QList<QByteArray>({ "a%25b-001.png", "a%25b-002.png", "a%25b-003.png", "" }));

		// It's still used, and nobody can take its files.
		const lcExportLeftovers Leftovers = lcExportFolder::RestoreFiles(Directory);
		QVERIFY(Leftovers.Restored.isEmpty() && Leftovers.Kept.isEmpty() && Leftovers.GetMessages().isEmpty());
		Export.UndoPlaceFiles();
		QCOMPARE(lcReadPagesFile(Names[1]), QByteArray("mine"));
	}

	QCOMPARE(Directory.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList("a%b-002.png"));

	{
		// A file that can't be brought back is not deleted with the folder.
		lcExportFolder Export(Directory);

		QVERIFY(lcWritePagesFile(Export.GetFilePath(0), "new") && Export.PlaceFiles({ Names[1] }));
		QVERIFY(QFile::remove(Names[1]) && Directory.mkdir("a%b-002.png"));
		Export.UndoPlaceFiles();
	}

	const QStringList Folders = Directory.entryList({ ".leocad-*" }, QDir::Dirs | QDir::Hidden);
	QCOMPARE(Folders.size(), 1);
	QVERIFY(Directory.rmdir("a%b-002.png") && QFile::rename(Folder.filePath(Folders[0] + "/old-0"), Names[1]) && QDir(Folder.filePath(Folders[0])).removeRecursively());

	const QByteArray Owner = lcGetKilledExportOwner(Directory);
	QVERIFY(!Owner.isEmpty());

	const auto AddFolder = [&](const QString& Name, const QByteArray& Marker, const QStringList& FileNames)
	{
		QVERIFY(Directory.mkpath(Name));
		QVERIFY(lcWritePagesFile(Folder.filePath(Name + "/leocad-export"), Marker));

		for (const QString& FileName : FileNames)
			QVERIFY(lcWritePagesFile(Folder.filePath(Name + '/' + FileName), "from " + (Name + '/' + FileName).toUtf8()));
	};

	AddFolder(".leocad-aaaaaa", Owner + "free.png\ntwo%20words.png\n", { "new-1", "old-0", "old-1" });
	AddFolder(".leocad-bbbbbb", Owner + "x.png\na%25b-002.png\n", { "old-1" }); // There is another file now.
	AddFolder(".leocad-cccccc", Owner, { "old-0" }); // The name isn't known.
	AddFolder(".leocad-dddddd", Owner + "..%2Fevil.png\nevil.txt\n", { "old-0", "old-1" });
	AddFolder(".leocad-eeeeee", "999999999 1 0123456789abcdef\nother.png\n", { "old-0" }); // Another computer that could still use it.
	AddFolder(".leocad-ffffff", Owner + "letter.png\n", { "old-0", "letter.txt" });
	AddFolder(".leocad-gggggg", Owner, { "new-0" });

	const lcExportLeftovers Leftovers = lcExportFolder::RestoreFiles(Directory);
	QCOMPARE(Leftovers.Restored, QStringList({ Folder.filePath("free.png"), Folder.filePath("two words.png") }));
	QCOMPARE(Leftovers.Kept, QStringList({ Folder.filePath(".leocad-bbbbbb/old-1") + " (a%b-002.png)", Folder.filePath(".leocad-cccccc/old-0"), Folder.filePath(".leocad-dddddd/old-0"), Folder.filePath(".leocad-dddddd/old-1"), Folder.filePath(".leocad-ffffff/old-0") }));
	QCOMPARE(Leftovers.GetMessages().size(), 2);
	QCOMPARE(lcReadPagesFile(Folder.filePath("free.png")), QByteArray("from .leocad-aaaaaa/old-0"));
	QCOMPARE(lcReadPagesFile(Folder.filePath("two words.png")), QByteArray("from .leocad-aaaaaa/old-1"));
	QCOMPARE(lcReadPagesFile(Names[1]), QByteArray("mine"));
	QCOMPARE(Directory.entryList({ ".leocad-*" }, QDir::Dirs | QDir::Hidden, QDir::Name), QStringList({ ".leocad-bbbbbb", ".leocad-cccccc", ".leocad-dddddd", ".leocad-eeeeee", ".leocad-ffffff" }));

	QCOMPARE(lcExportFolder::RestoreFiles(Directory).Kept, Leftovers.Kept);
}

// The next export doesn't replace a file that was just brought back.
void lcInstructionsPagesTests::PagesRestoreFilesMcp()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(1)));

	QTemporaryDir Folder;
	const QDir Directory(Folder.path());
	const QJsonObject Arguments{ { "format", "png" }, { "path", Folder.filePath("house.png") }, { "dpi", 72 }, { "last_page", 1 } };
	const QByteArray Owner = lcGetKilledExportOwner(Directory);

	QVERIFY(Directory.mkpath(".leocad-aaaaaa") && lcWritePagesFile(Folder.filePath(".leocad-aaaaaa/leocad-export"), Owner + "house-001.png\n") && lcWritePagesFile(Folder.filePath(".leocad-aaaaaa/old-0"), "mine"));

	const lcMcpToolResult Result = Test.Call("export_instructions", Arguments);
	QVERIFY(!Result.Ok);
	QVERIFY2(Result.Text.contains("already exists") && Result.Text.contains("at their places again: " + Folder.filePath("house-001.png")), qPrintable(Result.Text));
	QCOMPARE(lcReadPagesFile(Folder.filePath("house-001.png")), QByteArray("mine"));
	QCOMPARE(Directory.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList("house-001.png"));

	// This one can't be brought back.
	QVERIFY(Directory.mkpath(".leocad-aaaaaa") && lcWritePagesFile(Folder.filePath(".leocad-aaaaaa/leocad-export"), Owner + "house-001.png\n") && lcWritePagesFile(Folder.filePath(".leocad-aaaaaa/old-0"), "older"));
	QJsonObject OverwriteArguments = Arguments;
	OverwriteArguments["overwrite"] = true;

	const lcMcpToolResult Overwritten = Test.Call("export_instructions", OverwriteArguments);
	QVERIFY2(Overwritten.Ok, qPrintable(Overwritten.Text));
	QVERIFY2(Overwritten.Data.toObject()["warnings"].toArray()[0].toString().contains(".leocad-aaaaaa/old-0 (house-001.png)"), qPrintable(Overwritten.Text));
	QCOMPARE(lcReadPagesFile(Folder.filePath(".leocad-aaaaaa/old-0")), QByteArray("older"));
	QVERIFY(!QImage(Folder.filePath("house-001.png")).isNull());
}

void lcInstructionsPagesTests::PagesMissingPage()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(lcGetPagesTower(1)));

	const lcInstructions Instructions(Test.Current.get());

	QVERIFY(!lcInstructionsRenderer(Instructions).RenderPage(2, 100));
	QVERIFY(!lcInstructionsRenderer(Instructions).RenderPage(static_cast<size_t>(-1), 100));
}

// Nothing can change the pages while they are exported, from the first page on.
void lcInstructionsPagesTests::PagesWindowDuringExport()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(3)));

	const lcModel* const Model = gApplication->mProject->GetMainModel();
	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	QCheckBox* const Break = Dialog.findChild<QCheckBox*>("PageBreak");
	QListWidget* const List = Dialog.findChild<QListWidget*>();
	int Clicks = 0;

	QVERIFY(Break && List);
	Dialog.show();
	QVERIFY(QTest::qWaitForWindowExposed(&Dialog));
	List->setCurrentRow(1);
	Dialog.findChild<QScrollArea*>()->ensureWidgetVisible(Break);
	connect(Break, &QCheckBox::clicked, this, [&Clicks]() { Clicks++; });

	const auto SendInput = [&]()
	{
		QWindow* const Window = Dialog.windowHandle();
		const QPoint Position = Break->mapTo(&Dialog, QPoint(8, Break->height() / 2));

		QTest::mouseClick(Window, Qt::LeftButton, Qt::NoModifier, Position);
		QTest::keyClick(Window, Qt::Key_Z, Qt::ControlModifier);
	};

	// The input does something without an export.
	SendInput();
	QCOMPARE(Clicks, 1);
	QCOMPARE(Model->GetInstructionsData().GetStep(2).PageBreak, Break->isChecked());

	const lcInstructionsModelData Data = Model->GetInstructionsData();

	{
		lcInstructionsProgress Progress(&Dialog, "Export");

		for (int Page = 0; Page < 3; Page++)
		{
			SendInput();
			QVERIFY(Progress(Page, 3));
			QCOMPARE(Clicks, 1);
			QVERIFY(Model->GetInstructionsData() == Data);
		}

		QVERIFY(QApplication::activeModalWidget());
	}

	QVERIFY(!QApplication::activeModalWidget());
	SendInput();
	QCOMPARE(Clicks, 2);
}

// The number is what has to be built for the step that is next, also if the submodel around it is built several times.
void lcInstructionsPagesTests::PagesMultipliers()
{
	const auto GetMultipliers = [](const lcInstructions& Instructions)
	{
		QStringList Multipliers;

		for (const lcInstructionsPage& Page : Instructions.GetPages())
			for (const lcInstructionsStep& Step : Page.Steps)
				if (Step.FirstOfModel)
					Multipliers.append(QString("%1x%2").arg(Step.Multiplier).arg(QString(Step.Model->GetFileName()).remove(".ldr")));

		return Multipliers.join(' ');
	};
	const auto AddUses = [](int Count, int Height, const char* Model)
	{
		QByteArray Lines;

		for (int Use = 0; Use < Count; Use++)
			Lines += lcPagesLine(16, Height + Use * 3, Model);

		return Lines;
	};
	const QByteArray Brick = lcPagesLine(4, 0, "3001.dat"), Step = "0 STEP\n", D = "0 FILE d.ldr\n" + Brick;
	const QByteArray A = "0 FILE a.ldr\n" + Brick + AddUses(2, 1, "d.ldr");
	lcMcpTestProject Test;

	// Three with two each.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + AddUses(3, 0, "a.ldr") + A + D));
	QCOMPARE(GetMultipliers(lcInstructions(Test.Current.get())), QString("6xd 3xa 1xmain"));

	// One more level.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + AddUses(2, 0, "b.ldr") + "0 FILE b.ldr\n" + AddUses(3, 0, "a.ldr") + A + D));
	QCOMPARE(GetMultipliers(lcInstructions(Test.Current.get())), QString("12xd 6xa 2xb 1xmain"));

	// Used by two submodels: the pages are for the first one, the second one says how many it needs in its parts list.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + AddUses(3, 0, "a.ldr") + Step + AddUses(1, 9, "b.ldr") + A + "0 FILE b.ldr\n" + AddUses(4, 0, "d.ldr") + D));

	const lcInstructions Both(Test.Current.get());

	QCOMPARE(GetMultipliers(Both), QString("6xd 3xa 1xmain 1xb"));
	QVERIFY(lcGetPageTexts(Both.GetPages()[Both.FindPage(Test.Current->GetModel("b.ldr"), 1)]).contains(QString("4") + QChar(0x00d7) + " (page 1)"));

	// Used in several steps of the same model.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + AddUses(3, 0, "a.ldr") + "0 FILE a.ldr\n" + Brick + AddUses(2, 1, "d.ldr") + Step + AddUses(5, 9, "d.ldr") + D));
	QCOMPARE(GetMultipliers(lcInstructions(Test.Current.get())), QString("6xd 3xa 1xmain"));
}

// The names of files and models can have the placeholders of texts.
void lcInstructionsPagesTests::PagesFileNames()
{
	QCOMPARE(lcInstructionsRenderer::GetPngFileNames("/folder/a%1b%2.png", 9, 10), QStringList({ "/folder/a%1b%2-009.png", "/folder/a%1b%2-010.png" }));
	QCOMPARE(lcInstructionsRenderer::GetPngFileNames("/%1/%L2.x.png", 1000, 1000), QStringList({ "/%1/%L2.x-1000.png" }));

	lcMcpTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPagesLine(16, 0, "a%2b%1.ldr") + "0 STEP\n" + lcPagesLine(16, 1, "a%2b%1.ldr") + "0 FILE a%2b%1.ldr\n" + lcPagesLine(4, 0, "3001.dat")));

	const lcInstructions Instructions(Test.Current.get());

	QVERIFY(lcGetPageTexts(Instructions.GetPages()[0]).contains("a%2b%1"));
}

// Checks the PDF file with the programs of Poppler, if they were asked for and are installed.
void lcInstructionsPagesTests::PagesPdfTools()
{
	LC_TEST_NEEDS_PICTURES();

	const QString PdfInfo = QStandardPaths::findExecutable("pdfinfo");
	const QString PdfToText = QStandardPaths::findExecutable("pdftotext");

	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_PDF_TOOLS") || PdfInfo.isEmpty() || PdfToText.isEmpty())
		QSKIP("Set LEOCAD_TEST_PDF_TOOLS=1 with pdfinfo and pdftotext installed to check the PDF file with them.");

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(2) + lcPagesLine(16, 2, "side wall.ldr") + lcPagesLine(16, 3, "side wall.ldr") + "0 FILE side wall.ldr\n" + lcPagesLine(1, 0, "3003.dat")));

	const lcInstructions Instructions(gApplication->mProject);
	QTemporaryDir Folder;
	const QString FileName = Folder.filePath("pages.pdf");

	QVERIFY(lcInstructionsRenderer(Instructions).ExportPdf(FileName, lcInstructionsExportOptions()));

	const auto Run = [](const QString& Program, const QStringList& Arguments)
	{
		QProcess Process;

		Process.start(Program, Arguments);

		return Process.waitForFinished() && Process.exitCode() == 0 && Process.readAllStandardError().isEmpty() ? QString::fromUtf8(Process.readAllStandardOutput()) : QString();
	};

	const QString Info = Run(PdfInfo, { FileName });
	QVERIFY2(Info.contains(QRegularExpression("Pages: +5\n")) && Info.contains("(A4)"), qPrintable(Info));

	const QStringList Pages = Run(PdfToText, { "-layout", FileName, "-" }).split(QChar('\f'));
	QVERIFY(Pages.size() >= 5);
	QVERIFY2(Pages[2].contains(QString("2") + QChar(0x00d7) + " side wall"), qPrintable(Pages[2]));
	QVERIFY2(Pages[4].contains("Parts List") && Pages[4].contains("3003") && Pages[4].contains(QString("2") + QChar(0x00d7)), qPrintable(Pages[4]));
}

// The preview has the pages that were ready when it was canceled.
void lcInstructionsPagesTests::PagesPreviewCanceled()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(4)));

	const lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);

	for (int LastPage = 0; LastPage < 3; LastPage++)
	{
		QPrinter Printer(QPrinter::HighResolution);
		Renderer.SetupPrinter(Printer);

		QPrintPreviewWidget Preview(&Printer);
		lcResult<void> Result;

		connect(&Preview, &QPrintPreviewWidget::paintRequested, &Preview, [&](QPrinter* PreviewPrinter)
		{
			Result = Renderer.Print(PreviewPrinter, 72, [LastPage](int Page, int) { return Page < LastPage; }, true);
		});

		Preview.show();
		Preview.updatePreview();
		QVERIFY(Result);
		QCOMPARE(Preview.pageCount(), qMax(LastPage, 1));
	}
}

static lcInstructionsStepData lcGetPagesStep(lcStep Step, const lcModel* Model)
{
	return Model->GetInstructionsData().GetStep(Step);
}

void lcInstructionsPagesTests::PagesWindowControls()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(3) + lcPagesLine(16, 3, "wall.ldr") + "0 FILE wall.ldr\n" + lcPagesLine(14, 0, "3003.dat") + "0 STEP\n" + lcPagesLine(14, 1, "3003.dat")));

	const lcModel* const Main = gApplication->mProject->GetMainModel();
	const lcModel* const Wall = gApplication->mProject->GetModel("wall.ldr");
	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	QListWidget* const List = Dialog.findChild<QListWidget*>();
	QDoubleSpinBox* const Latitude = Dialog.findChild<QDoubleSpinBox*>("Latitude");
	QCheckBox* const PageBreak = Dialog.findChild<QCheckBox*>("PageBreak");
	QCheckBox* const Hidden = Dialog.findChild<QCheckBox*>("Hidden");
	QSpinBox* const Rows = Dialog.findChild<QSpinBox*>("Rows");
	QCheckBox* const BillOfMaterials = Dialog.findChild<QCheckBox*>("BillOfMaterials");
	QComboBox* const PageSize = Dialog.findChild<QComboBox*>("PageSize");
	const auto Trigger = [&Dialog](const QKeySequence& Shortcut)
	{
		for (QAction* Action : Dialog.findChildren<QAction*>())
			if (Action->shortcut() == Shortcut && Action->isEnabled())
				return Action->trigger(), true;

		return false;
	};

	QVERIFY(List && Latitude && PageBreak && Hidden && Rows && BillOfMaterials && PageSize);
	QCOMPARE(List->count(), 7);
	QVERIFY(!Trigger(QKeySequence::Undo) && !Main->IsModified());

	// Looking at pages changes nothing.
	for (int Row = List->count() - 1; Row >= 0; Row--)
		List->setCurrentRow(Row);

	QVERIFY(!Main->IsModified() && !Wall->IsModified());

	// Each change of a control is one undo step of the model that the step belongs to.
	List->setCurrentRow(4);
	Latitude->setValue(-20.0);
	QCOMPARE(lcGetPagesStep(2, Wall).View->Latitude, -20.0f);
	QVERIFY(Wall->IsModified() && !Main->IsModified());

	List->setCurrentRow(1);
	Hidden->click();
	QVERIFY(lcGetPagesStep(2, Main).Hidden && !lcGetPagesStep(2, Main).View);
	QCOMPARE(List->count(), 6);

	Rows->setValue(2);
	QCOMPARE(Main->GetInstructionsData().mSettings.Rows, 2);
	QCOMPARE(List->count(), 4);

	BillOfMaterials->click();
	QCOMPARE(List->count(), 3);

	PageSize->setCurrentIndex(1);
	QVERIFY(QMetaObject::invokeMethod(PageSize, "activated", Q_ARG(int, 1)));
	QCOMPARE(Main->GetInstructionsData().mSettings.Width, 148.0f);
	QCOMPARE(Main->GetInstructionsData().mSettings.Height, 210.0f);

	for (int Undo = 0; Undo < 5; Undo++)
		QVERIFY(Trigger(QKeySequence::Undo));

	QVERIFY(!Trigger(QKeySequence::Undo) && !Main->IsModified() && !Wall->IsModified());
	QCOMPARE(List->count(), 7);

	for (int Redo = 0; Redo < 5; Redo++)
		QVERIFY(Trigger(QKeySequence::Redo));

	QVERIFY(!Trigger(QKeySequence::Redo));
	QCOMPARE(List->count(), 3);
	QCOMPARE(lcGetPagesStep(2, Wall).View->Latitude, -20.0f);

	// The hidden step has no page, so there is a button for it.
	QPushButton* const ShowHidden = Dialog.findChild<QPushButton*>("ShowHidden");
	QVERIFY(ShowHidden);
	List->setCurrentRow(0);
	QMetaObject::invokeMethod(Dialog.findChild<lcInstructionsPageView*>(), "StepClicked", Q_ARG(int, 1));
	QVERIFY(!ShowHidden->isHidden());
	ShowHidden->click();
	QVERIFY(!lcGetPagesStep(2, Main).Hidden);

	// The page break is for the step that is shown, and the main window can undo it too.
	PageBreak->click();
	QVERIFY(lcGetPagesStep(2, Main).PageBreak);
	QCOMPARE(List->currentRow(), 1);

	gApplication->mProject->GetMainModel()->UndoAction();
	QVERIFY(!lcGetPagesStep(2, Main).PageBreak);
}

void lcInstructionsPagesTests::PagesWindowMouse()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesTower(3)));

	lcModel* const Model = gApplication->mProject->GetMainModel();
	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	lcInstructionsPageView* const View = Dialog.findChild<lcInstructionsPageView*>();

	Dialog.SetCurrentPage(1);
	Dialog.show();
	QVERIFY(QTest::qWaitForWindowExposed(&Dialog));
	QTest::qWait(100);

	const QPoint Center = View->rect().center();

	// A click changes nothing.
	QTest::mouseClick(View, Qt::LeftButton, Qt::NoModifier, Center);
	QVERIFY(!Model->IsModified());

	QTest::mousePress(View, Qt::LeftButton, Qt::NoModifier, Center);

	for (int Move = 1; Move <= 5; Move++)
	{
		QMouseEvent Event(QEvent::MouseMove, Center + QPoint(Move * 20, Move * 4), View->mapToGlobal(Center + QPoint(Move * 20, Move * 4)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(View, &Event);
	}

	QVERIFY(!Model->IsModified());
	QTest::mouseRelease(View, Qt::LeftButton, Qt::NoModifier, Center + QPoint(100, 20));

	QVERIFY(lcGetPagesStep(2, Model).View.has_value());
	QCOMPARE(lcGetPagesStep(2, Model).View->Longitude, -5.0f);
	QCOMPARE(lcGetPagesStep(2, Model).View->Latitude, 40.0f);

	// The next step has the same view.
	QCOMPARE(Model->GetInstructionsData().GetView(3).Longitude, -5.0f);
	QCOMPARE(Model->GetInstructionsData().GetView(1).Longitude, 45.0f);

	// The turns of the wheel become one change after a short time.
	QMetaObject::invokeMethod(View, "Zoomed", Q_ARG(int, 120));
	QMetaObject::invokeMethod(View, "Zoomed", Q_ARG(int, 120));
	QCOMPARE(lcGetPagesStep(2, Model).View->Zoom, 1.0f);
	QTRY_VERIFY(lcGetPagesStep(2, Model).View->Zoom > 1.2f);

	Model->UndoAction();
	QCOMPARE(lcGetPagesStep(2, Model).View->Zoom, 1.0f);
	Model->UndoAction();
	QVERIFY(!lcGetPagesStep(2, Model).View && !Model->IsModified());
}

void lcInstructionsPagesTests::PagesWindowEmptyModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	QCOMPARE(Dialog.findChild<QListWidget*>()->count(), 0);

	// The setup of the pages works without them.
	Dialog.findChild<QSpinBox*>("Rows")->setValue(3);
	QCOMPARE(gApplication->mProject->GetMainModel()->GetInstructionsData().mSettings.Rows, 3);
	QCOMPARE(Dialog.findChild<QListWidget*>()->count(), 0);
}

// Steps, callouts in brackets with their number, and what the parts lists have.
static QString lcGetCalloutPages(const lcInstructions& Instructions)
{
	QStringList Pages;
	const auto GetStep = [](const lcInstructionsStep& Step)
	{
		QStringList Parts;

		for (const lcInstructionsPart& Part : Step.Parts)
			Parts.append(QString("%1x%2").arg(Part.Count).arg(QString::fromLatin1(Part.PieceData->mFileName).remove(".dat").remove(".ldr")));

		return QString("%1%2(%3)").arg(QString(Step.Model->GetFileName()).remove(".ldr")).arg(Step.Number).arg(Parts.join(' '));
	};

	for (const lcInstructionsPage& Page : Instructions.GetPages())
	{
		QStringList Steps;

		for (const lcInstructionsStep& Step : Page.Steps)
		{
			if (Step.Parent)
				continue;

			QString Text = GetStep(Step);

			for (const lcInstructionsCallout& Callout : Step.Callouts)
			{
				QStringList CalloutSteps;

				for (const size_t StepIndex : Callout.StepIndices)
					CalloutSteps.append(GetStep(Page.Steps[StepIndex]));

				Text += QString(" [%1x %2]").arg(Callout.Count).arg(CalloutSteps.join(' '));
			}

			Steps.append(Text);
		}

		Pages.append(Steps.isEmpty() ? Page.Title : Steps.join(", "));
	}

	return Pages.join(" | ");
}

static QString lcGetPageIssues(const lcInstructions& Instructions)
{
	QStringList Issues;

	for (const lcInstructionsIssue& Issue : Instructions.GetIssues())
		Issues.append(QString("%1 %2: %3").arg(QString(Issue.Model->GetFileName()).remove(".ldr")).arg(Issue.Step).arg(Issue.Text));

	return Issues.join(" | ");
}

static const QByteArray gPagesWall = "0 FILE wall.ldr\n" + lcPagesLine(1, 0, "3003.dat") + "0 STEP\n" + lcPagesLine(1, 1, "3003.dat") + lcPagesLine(1, 2, "3005.dat");

void lcInstructionsPagesTests::PagesCallouts()
{
	const QByteArray Main = "0 FILE main.ldr\n" + lcPagesLine(4, 0, "3001.dat") + lcPagesLine(16, 1, "wall.ldr") + lcPagesLine(16, 4, "wall.ldr") + "0 STEP\n" + lcPagesLine(4, 7, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 8, "wall.ldr");
	lcMcpTestProject Test;

	QVERIFY(Test.Load(Main + gPagesWall));
	QCOMPARE(lcGetCalloutPages(lcInstructions(Test.Current.get())), QString("wall1(1x3003) | wall2(1x3005 1x3003) | main1(1x3001 2xwall) | main2(1x3001) | main3(1xwall) | Parts List"));

	QVERIFY(Test.Load(Main + gPagesPrefix + "STEP 1 CALLOUT Wall.ldr\n" + gPagesWall));

	const lcInstructions Instructions(Test.Current.get());
	const lcInstructionsPage& Page = Instructions.GetPages()[0];
	const QStringList Texts = lcGetPageTexts(Page);
	const QString Times(QChar(0x00d7));

	// The parts of the submodel are only in the callout, and the later step says where it is.
	QCOMPARE(lcGetCalloutPages(Instructions), QString("main1(1x3001) [2x wall1(1x3003) wall2(1x3005 1x3003)] | main2(1x3001) | main3(1xwall) | Parts List"));
	QCOMPARE(lcGetPageIssues(Instructions), QString());
	QVERIFY(Texts.contains("2" + Times + " wall") && Texts.count("1") == 3 && Texts.contains("2"));
	QVERIFY(lcGetPageTexts(Instructions.GetPages()[2]).contains("1" + Times + " (page 1)"));

	// The parts at the end are the same.
	QStringList Counts = lcGetPageTexts(Instructions.GetPages()[3]).filter(Times);

	Counts.sort();
	QCOMPARE(Counts, QStringList({ "2" + Times, "3" + Times, "6" + Times }));

	const lcModel* const Wall = Test.Current->GetModel("wall.ldr");

	QCOMPARE(Page.Steps.size(), size_t(3));
	QCOMPARE(Page.Steps[1].Parent.value(), size_t(0));
	QVERIFY(Page.Steps[0].Callouts[0].Rect.contains(Page.Steps[2].Rect) && Page.Steps[0].Rect.contains(Page.Steps[0].Callouts[0].Rect));
	QVERIFY(!Page.Steps[0].Callouts[0].Rect.intersects(Page.Steps[0].ImageRect));
	QCOMPARE(Instructions.FindPage(Wall, 2), size_t(0));

	// Each step that is marked has a callout, with the number that it needs.
	QVERIFY(Test.Load(Main + gPagesPrefix + "STEP 1 CALLOUT wall.ldr\n" + gPagesPrefix + "STEP 3 CALLOUT wall.ldr\n" + gPagesPrefix + "SHOW STEP_NUMBER 0 PARTS_LIST 0 BOM 0\n" + gPagesWall));

	const lcInstructions Both(Test.Current.get());

	QCOMPARE(lcGetCalloutPages(Both), QString("main1(1x3001) [2x wall1(1x3003) wall2(1x3005 1x3003)] | main2(1x3001) | main3() [1x wall1(1x3003) wall2(1x3005 1x3003)]"));
	QCOMPARE(lcGetPageTexts(Both.GetPages()[0]), QStringList({ "2" + Times + " wall", "1" }));
	QCOMPARE(lcInstructions::GetSubModelSteps(Test.Current->GetMainModel(), Test.Current->GetModel("wall.ldr")), std::vector<lcStep>({ 1, 3 }));

	// It has pages of its own if a step before the callout uses it.
	QVERIFY(Test.Load(Main + gPagesPrefix + "STEP 3 CALLOUT wall.ldr\n" + gPagesWall));
	QCOMPARE(lcGetCalloutPages(lcInstructions(Test.Current.get())), QString("wall1(1x3003) | wall2(1x3005 1x3003) | main1(1x3001 2xwall) | main2(1x3001) | main3() [1x wall1(1x3003) wall2(1x3005 1x3003)] | Parts List"));
}

// Marks that can't be shown are reported.
void lcInstructionsPagesTests::PagesCalloutMarks()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPagesLine(16, 0, "wall.ldr") + "0 STEP\n" + lcPagesLine(4, 7, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 8, "empty.ldr") + gPagesPrefix + "SHOW BOM 0\n" +
		gPagesPrefix + "STEP 1 HIDDEN\n" + gPagesPrefix + "STEP 1 CALLOUT wall.ldr\n" + gPagesPrefix + "STEP 2 CALLOUT wall.ldr\n" + gPagesPrefix + "STEP 2 CALLOUT gone.ldr\n" + gPagesPrefix + "STEP 3 CALLOUT empty.ldr\n" + gPagesPrefix + "STEP 3 CALLOUT main.ldr\n" +
		gPagesWall + "0 FILE empty.ldr\n"));

	const lcInstructions Instructions(Test.Current.get());

	// The callout of a hidden step comes with its pieces.
	QCOMPARE(lcGetCalloutPages(Instructions), QString("main1(1x3001) [1x wall1(1x3003) wall2(1x3005 1x3003)] | main2(1xempty)"));

	const QString Issues = lcGetPageIssues(Instructions);

	QCOMPARE(Instructions.GetIssues().size(), size_t(3));
	QVERIFY2(Issues.contains("main 2: There is no callout for gone.ldr") && Issues.contains("main 3: There is no callout for empty.ldr, because it has no") && Issues.contains("main 3: There is no callout for main.ldr"), qPrintable(Issues));
}

void lcInstructionsPagesTests::PagesCalloutFallback_data()
{
	QTest::addColumn<QByteArray>("Setup");
	QTest::addColumn<int>("StepCount");
	QTest::addColumn<int>("PartCount"); // In each step.
	QTest::addColumn<bool>("Callout");
	QTest::addColumn<QString>("Issue");

	QTest::newRow("six steps") << QByteArray() << 6 << 2 << true << "";
	QTest::newRow("seven steps") << QByteArray() << 7 << 1 << false << "7 steps";
	QTest::newRow("many parts") << QByteArray() << 6 << 60 << false << "more room";
	QTest::newRow("small page") << QByteArray("PAGE SIZE 50 50 MARGINS 5 5 5 5 ROWS 1 COLUMNS 1") << 2 << 1 << false << "more room";
	QTest::newRow("small cells") << QByteArray("PAGE SIZE 210 297 MARGINS 12 12 12 12 ROWS 4 COLUMNS 4") << 3 << 1 << true << "";
	QTest::newRow("large page") << QByteArray("PAGE SIZE 1000 1000 MARGINS 0 0 0 0 ROWS 3 COLUMNS 3") << 6 << 20 << true << "";
}

void lcInstructionsPagesTests::PagesCalloutFallback()
{
	QFETCH(QByteArray, Setup);
	QFETCH(int, StepCount);
	QFETCH(int, PartCount);
	QFETCH(bool, Callout);
	QFETCH(QString, Issue);

	QByteArray LDraw = "0 FILE main.ldr\n" + (Setup.isEmpty() ? QByteArray() : gPagesPrefix + Setup + "\n") + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 1, "wall.ldr") + gPagesPrefix + "STEP 2 CALLOUT wall.ldr\n0 FILE wall.ldr\n";

	for (int Step = 0; Step < StepCount; Step++)
	{
		for (int Part = 0; Part < PartCount; Part++)
			LDraw += lcPagesLine(0x2000000 + Part, Step, "3001.dat");

		LDraw += "0 STEP\n";
	}

	lcMcpTestProject Test;
	QVERIFY(Test.Load(LDraw));

	const lcInstructions Instructions(Test.Current.get());
	const lcModel* const Wall = Test.Current->GetModel("wall.ldr");
	const lcModel* const Main = Test.Current->GetMainModel();
	const size_t MainPage = Instructions.FindPage(Main, 2);
	int WallSteps = 0;

	QCOMPARE(Instructions.FindPage(Wall, 1) == MainPage, Callout);
	QCOMPARE(Instructions.GetPages()[MainPage].Steps.back().Model == Wall, Callout);

	for (const lcInstructionsPage& Page : Instructions.GetPages())
		for (const lcInstructionsStep& Step : Page.Steps)
			WallSteps += Step.Model == Wall;

	// No step is lost, and the reader is told what is different.
	QCOMPARE(WallSteps, StepCount);
	QCOMPARE(Instructions.GetIssues().size(), size_t(Issue.isEmpty() ? 0 : 1));
	QVERIFY2(lcGetPageIssues(Instructions).contains(Issue), qPrintable(lcGetPageIssues(Instructions)));
	QVERIFY(Issue.isEmpty() || (Instructions.GetIssues()[0].Model == Main && Instructions.GetIssues()[0].Step == 2));
}

// A submodel in a callout has pages of its own before it.
void lcInstructionsPagesTests::PagesNestedCallouts()
{
	const QByteArray Wall = "0 FILE wall.ldr\n" + lcPagesLine(1, 0, "3003.dat") + "0 STEP\n" + lcPagesLine(1, 1, "door.ldr") + lcPagesLine(1, 2, "door.ldr") + gPagesPrefix + "STEP 2 CALLOUT door.ldr\n";
	const QByteArray Door = "0 FILE door.ldr\n" + lcPagesLine(1, 0, "3005.dat");
	const QByteArray Main = "0 FILE main.ldr\n" + gPagesPrefix + "SHOW BOM 0\n" + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 1, "wall.ldr");
	lcMcpTestProject Test;

	QVERIFY(Test.Load(Main + Wall + Door));
	QCOMPARE(lcGetCalloutPages(lcInstructions(Test.Current.get())), QString("main1(1x3001) | wall1(1x3003) | wall2() [2x door1(1x3005)] | main2(1xwall)"));

	// All doors are counted if there are more walls.
	QVERIFY(Test.Load(Main + lcPagesLine(16, 5, "wall.ldr") + lcPagesLine(16, 9, "wall.ldr") + Wall + Door));
	QCOMPARE(lcGetCalloutPages(lcInstructions(Test.Current.get())), QString("main1(1x3001) | wall1(1x3003) | wall2() [6x door1(1x3005)] | main2(3xwall)"));

	QVERIFY(Test.Load(Main + gPagesPrefix + "STEP 2 CALLOUT wall.ldr\n" + Wall + Door));

	const lcInstructions Instructions(Test.Current.get());

	QCOMPARE(lcGetCalloutPages(Instructions), QString("main1(1x3001) | door1(1x3005) | main2() [1x wall1(1x3003) wall2(2xdoor)]"));
	QCOMPARE(lcGetPageIssues(Instructions), QString("main 2: The callouts in wall.ldr are not shown, because it's a callout itself."));
}

void lcInstructionsPagesTests::PagesCalloutsStayInMargins_data()
{
	PagesStayInMargins_data();
}

void lcInstructionsPagesTests::PagesCalloutsStayInMargins()
{
	QFETCH(QByteArray, Setup);

	QByteArray LDraw = "0 FILE main.ldr\n" + (Setup.isEmpty() ? QByteArray() : gPagesPrefix + Setup + "\n");
	std::mt19937 Random(11);
	const std::array<QByteArray, 4> Names = { "a wall with a long name.ldr", "door.ldr", "window.ldr", "roof.ldr" };
	const auto AddPieces = [&Random, &LDraw](int Step, unsigned int MaxCount)
	{
		for (unsigned int Piece = Random() % MaxCount; Piece < MaxCount; Piece++)
			LDraw += lcPagesLine(Random() % 16, Step, std::array<const char*, 4>{ "3001.dat", "3005.dat", "3024.dat", "3811.dat" }[Random() % 4]);
	};

	for (int Step = 0; Step < 20; Step++)
	{
		AddPieces(Step, 9);

		for (unsigned int Callout = Random() % 3; Callout > 0; Callout--)
		{
			const QByteArray& Name = Names[Random() % Names.size()];

			LDraw += lcPagesLine(16, Step, Name) + gPagesPrefix + "STEP " + QByteArray::number(Step + 1) + " CALLOUT " + Name + "\n";
		}

		LDraw += "0 STEP\n";
	}

	for (size_t Model = 0; Model < Names.size(); Model++)
	{
		LDraw += "0 FILE " + Names[Model] + "\n";

		for (size_t Step = 0; Step <= Model; Step++)
		{
			AddPieces(static_cast<int>(Step), 5);
			LDraw += "0 STEP\n";
		}
	}

	lcMcpTestProject Test;
	QVERIFY(Test.Load(LDraw));

	const lcInstructions Instructions(Test.Current.get());
	const lcInstructionsSettings& Settings = Instructions.GetSettings();
	const double Points = 72.0 / 25.4;
	const QRectF Area = QRectF(QPointF(0.0, 0.0), Instructions.GetPageSize()).adjusted(Settings.MarginLeft * Points - 0.01, Settings.MarginTop * Points - 0.01, 0.01 - Settings.MarginRight * Points, 0.01 - Settings.MarginBottom * Points);
	size_t CalloutCount = 0;

	for (const lcInstructionsPage& Page : Instructions.GetPages())
	{
		std::vector<QRectF> Used, Callouts;

		for (const lcInstructionsItem& Item : Page.Items)
		{
			QVERIFY(!Item.Rect.isEmpty() && Area.contains(Item.Rect));

			if (Item.Type != lcInstructionsItemType::Part && Item.Type != lcInstructionsItemType::StepImage)
				continue;

			for (const QRectF& Rect : Used)
				QVERIFY(!Rect.intersects(Item.Rect));

			Used.push_back(Item.Rect.adjusted(0.01, 0.01, -0.01, -0.01));
		}

		for (const lcInstructionsStep& Step : Page.Steps)
		{
			for (const lcInstructionsCallout& Callout : Step.Callouts)
			{
				QVERIFY(Step.Rect.adjusted(-0.01, -0.01, 0.01, 0.01).contains(Callout.Rect));

				for (const QRectF& Rect : Callouts)
					QVERIFY(!Rect.intersects(Callout.Rect));

				Callouts.push_back(Callout.Rect);

				for (const size_t StepIndex : Callout.StepIndices)
				{
					QVERIFY(Callout.Rect.contains(Page.Steps[StepIndex].Rect));
					QVERIFY(Page.Steps[StepIndex].ImageRect.width() >= 60.0 && Page.Steps[StepIndex].ImageRect.height() >= 48.0);
				}
			}

			if (!Step.Parent)
				for (const QRectF& Rect : Callouts)
					QVERIFY(!Rect.intersects(Step.ImageRect));
		}

		CalloutCount += Callouts.size();
	}

	QCOMPARE(CalloutCount > 0, QTest::currentDataTag() != QByteArray("small"));
}

// The box has a frame, and the pictures of its steps are inside of it.
void lcInstructionsPagesTests::PagesCalloutPicture()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 1, "wall.ldr") + gPagesPrefix + "STEP 2 CALLOUT wall.ldr\n0 FILE wall.ldr\n" + lcPagesLine(1, 0, "3003.dat") + "0 STEP\n" + lcPagesLine(2, 1, "3003.dat")));

	const lcInstructions Instructions(gApplication->mProject);
	QCOMPARE(Instructions.GetPages().size(), size_t(3));

	const lcInstructionsPage& Page = Instructions.GetPages()[1];
	const lcResult<QImage> Rendered = lcInstructionsRenderer(Instructions).RenderPage(1, 1000);
	QVERIFY(Rendered);

	const QImage& Image = Rendered.value();
	const double Scale = Image.width() / Instructions.GetPageSize().width();
	const auto GetPixels = [Scale](const QRectF& Rect)
	{
		return QRectF(Rect.topLeft() * Scale, Rect.size() * Scale).toRect();
	};
	const auto CountColor = [&Image](const QRect& Rect, const std::function<bool(const QColor&)>& IsColor)
	{
		int Count = 0;

		for (int y = Rect.top(); y <= Rect.bottom(); y++)
			for (int x = Rect.left(); x <= Rect.right(); x++)
				Count += IsColor(Image.pixelColor(x, y));

		return Count;
	};
	const auto IsBlue = [](const QColor& Color) { return Color.blue() > 100 && Color.blue() > Color.red() * 2; };
	const auto IsGreen = [](const QColor& Color) { return Color.green() > 60 && Color.green() > Color.red() * 2 && Color.green() > Color.blue(); };
	const QRect First = GetPixels(Page.Steps[1].ImageRect), Second = GetPixels(Page.Steps[2].ImageRect), Box = GetPixels(Page.Steps[0].Callouts[0].Rect);

	// The first step has the blue brick, the second one both, with an outline around the new one.
	QVERIFY(CountColor(First, IsBlue) > 500 && CountColor(First, IsGreen) == 0);
	QVERIFY(CountColor(Second, IsBlue) > 200 && CountColor(Second, IsGreen) > 200);
	QCOMPARE(lcCountOrange(Image.copy(First)), 0);
	QVERIFY(lcCountOrange(Image.copy(Second)) > 50);

	// The picture of the step has the new pieces of the callout.
	QVERIFY(CountColor(GetPixels(Page.Steps[0].ImageRect), IsGreen) > 500);

	// Nothing touches the frame from the inside.
	const QRect Inside = Box.adjusted(4, 4, -4, -4);
	const QRect Ink = lcGetPagesInk(Image, Inside);
	QVERIFY(!Ink.isEmpty() && Inside.adjusted(1, 1, -1, -1).contains(Ink));

	const QPoint Middle(Box.center().x(), Box.top());
	QVERIFY(lcGetPagesInk(Image, QRect(Middle - QPoint(20, 2), QSize(40, 5))).width() == 40);
}

void lcInstructionsPagesTests::PagesWindowCallouts()
{
	LC_TEST_NEEDS_PICTURES();

	const QByteArray Lines = "0 FILE main.ldr\n" + lcPagesLine(16, 0, "wall.ldr") + lcPagesLine(16, 3, "wall.ldr") + lcPagesLine(16, 6, "a&b.ldr") + "0 STEP\n" + lcPagesLine(4, 7, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 8, "wall.ldr");
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Lines + gPagesWall + "0 FILE a&b.ldr\n" + lcPagesLine(1, 0, "3003.dat") + lcPagesLine(1, 1, "wall.ldr")));

	const lcModel* const Main = gApplication->mProject->GetMainModel();
	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	QListWidget* const List = Dialog.findChild<QListWidget*>();
	QCheckBox* const AllUses = Dialog.findChild<QCheckBox*>("AllUses");
	QLabel* const Issues = Dialog.findChild<QLabel*>("Issues");
	lcInstructionsPageView* const View = Dialog.findChild<lcInstructionsPageView*>();
	const auto GetCheck = [&Dialog](const QString& Text)
	{
		for (QCheckBox* Check : Dialog.findChildren<QCheckBox*>())
			if (!Check->isHidden() && Check->text().contains(Text))
				return Check;

		return static_cast<QCheckBox*>(nullptr);
	};
	const auto GetCallouts = [Main]()
	{
		return QStringList({ lcGetPagesStep(1, Main).Callouts.join(' '), lcGetPagesStep(3, Main).Callouts.join(' ') }).join('|');
	};

	QVERIFY(List && AllUses && Issues && View);
	QCOMPARE(List->count(), 7);

	// The pages of the submodels have none for themselves.
	QVERIFY(!GetCheck("wall.ldr") && AllUses->parentWidget()->isHidden());

	List->setCurrentRow(3);
	QVERIFY(GetCheck(QString("2") + QChar(0x00d7) + " wall.ldr") && GetCheck("a&&b.ldr"));
	QVERIFY(!GetCheck("wall.ldr")->isChecked() && AllUses->isChecked());

	// One undo step for all uses, and the window stays at the step.
	GetCheck("wall.ldr")->click();
	QCOMPARE(GetCallouts(), QString("wall.ldr|wall.ldr"));
	QVERIFY(GetCheck("wall.ldr")->isChecked() && Issues->isHidden());
	QCOMPARE(List->count(), 7);

	const int CalloutPage = List->currentRow();

	AllUses->click();
	GetCheck("wall.ldr")->click();
	QCOMPARE(GetCallouts(), QString("|wall.ldr"));

	const auto Undo = [&Dialog]()
	{
		for (QAction* Action : Dialog.findChildren<QAction*>())
			if (Action->shortcut() == QKeySequence(QKeySequence::Undo))
				Action->trigger();
	};

	Undo();
	QCOMPARE(GetCallouts(), QString("wall.ldr|wall.ldr"));
	QCOMPARE(List->currentRow(), CalloutPage);

	// The steps in the callout can be selected and have a view, and the window stays at the page where this was done.
	const lcModel* const Wall = gApplication->mProject->GetModel("wall.ldr");
	QDoubleSpinBox* const Longitude = Dialog.findChild<QDoubleSpinBox*>("Longitude");

	QMetaObject::invokeMethod(&Dialog, "CurrentPageChanged", Q_ARG(int, CalloutPage));
	QMetaObject::invokeMethod(View, "StepClicked", Q_ARG(int, 2));
	QVERIFY(AllUses->parentWidget()->isHidden());
	Longitude->setValue(100.0);
	QCOMPARE(lcGetPagesStep(2, Wall).View->Longitude, 100.0f);
	QCOMPARE(List->currentRow(), CalloutPage);
	QCOMPARE(Longitude->value(), 100.0);

	List->setCurrentRow(List->count() - 2);
	QMetaObject::invokeMethod(View, "StepClicked", Q_ARG(int, 2));
	Longitude->setValue(50.0);
	QCOMPARE(List->currentRow(), List->count() - 2);

	Undo();
	Undo();
	Undo();
	QCOMPARE(GetCallouts(), QString("|"));
	QVERIFY(!Main->IsModified() && !Wall->IsModified());
}

// The steps have several parts, so that there is something to move.
static QByteArray lcGetPagesMoveModel(const QByteArray& Lines)
{
	QByteArray LDraw = "0 FILE main.ldr\n" + lcPagesLine(4, 0, "3001.dat") + "0 STEP\n" + lcPagesLine(16, 1, "wall.ldr") + lcPagesLine(16, 4, "wall.ldr");

	for (int Color = 1; Color < 7; Color++)
		LDraw += lcPagesLine(Color, 6 + Color, "3001.dat");

	return LDraw + gPagesPrefix + "SHOW BOM 0\n" + gPagesPrefix + "STEP 2 CALLOUT wall.ldr\n" + Lines + gPagesWall;
}

static const lcInstructionsElement* lcFindPagesElement(const lcInstructionsPage& Page, lcInstructionsElementType Type, size_t StepIndex = 0)
{
	for (const lcInstructionsElement& Element : Page.Elements)
		if (Element.Id.Type == Type && Element.StepIndex == StepIndex)
			return &Element;

	return nullptr;
}

// Compares with the accuracy of what is saved.
static bool lcIsPagesRect(const QRectF& First, const QRectF& Second)
{
	return qAbs(First.left() - Second.left()) < 0.1 && qAbs(First.top() - Second.top()) < 0.1 && qAbs(First.right() - Second.right()) < 0.1 && qAbs(First.bottom() - Second.bottom()) < 0.1;
}

void lcInstructionsPagesTests::PagesMovedItems()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(lcGetPagesMoveModel(QByteArray())));

	const lcInstructions Automatic(Test.Current.get());
	const lcInstructionsPage OldPage = Automatic.GetPages()[1];
	const QRectF Cell = OldPage.Steps[0].Rect;

	QCOMPARE(OldPage.Elements.size(), size_t(4));

	for (const lcInstructionsElement& Element : OldPage.Elements)
		QVERIFY(!Element.Moved && Element.StepIndex == 0);

	const auto GetPlace = [&Cell](double Left, double Top, double Width, double Height)
	{
		return QRectF(Cell.left() + Left * Cell.width(), Cell.top() + Top * Cell.height(), Width * Cell.width(), Height * Cell.height());
	};

	QVERIFY(Test.Load(lcGetPagesMoveModel(gPagesPrefix + "STEP 2 RECT PARTS_LIST 0 0.7 0.5 0.3\n" + gPagesPrefix + "STEP 2 RECT STEP_NUMBER 0 0 0.2 0.1\n" + gPagesPrefix + "STEP 2 RECT STEP_IMAGE 0 0.15 0.6 0.5\n")));

	const lcInstructions Instructions(Test.Current.get());
	const lcInstructionsPage& Page = Instructions.GetPages()[1];
	const lcInstructionsElement* const Parts = lcFindPagesElement(Page, lcInstructionsElementType::PartsList);
	const lcInstructionsElement* const Number = lcFindPagesElement(Page, lcInstructionsElementType::StepNumber);
	const lcInstructionsElement* const Image = lcFindPagesElement(Page, lcInstructionsElementType::StepImage);
	const lcInstructionsElement* const Callout = lcFindPagesElement(Page, lcInstructionsElementType::Callout);

	QVERIFY(Parts->Moved && Number->Moved && Image->Moved && !Callout->Moved);
	QVERIFY(lcIsPagesRect(Parts->Rect, GetPlace(0.0, 0.7, 0.5, 0.3)));
	QVERIFY(lcIsPagesRect(Number->Rect, GetPlace(0.0, 0.0, 0.2, 0.1)));
	QVERIFY(lcIsPagesRect(Image->Rect, GetPlace(0.0, 0.15, 0.6, 0.5)));
	QCOMPARE(Page.Steps[0].ImageRect, Image->Rect);

	// The callout stays where it was, although there is more room now.
	QCOMPARE(Callout->Rect, lcFindPagesElement(OldPage, lcInstructionsElementType::Callout)->Rect);
	QCOMPARE(lcGetPageIssues(Instructions), QString());

	int PartCount = 0;

	for (const lcInstructionsItem& Item : Page.Items)
	{
		// The number is larger if it has more room.
		if (Item.Type == lcInstructionsItemType::Text && Item.Text == "2" && Item.Rect == Number->Rect)
			QVERIFY(Item.FontSize > 36);

		PartCount += Item.Type == lcInstructionsItemType::Part && Parts->Rect.contains(Item.Rect);
	}

	QCOMPARE(PartCount, 6);

	// The other pages are the same, and the parts of the cell are the same on another paper.
	QCOMPARE(Instructions.GetPages()[0].Steps[0].ImageRect, Automatic.GetPages()[0].Steps[0].ImageRect);
	QVERIFY(Test.Load(lcGetPagesMoveModel(gPagesPrefix + "PAGE SIZE 420 297 MARGINS 10 10 10 10 ROWS 1 COLUMNS 1\n" + gPagesPrefix + "STEP 2 RECT STEP_IMAGE 0 0.1 0.6 0.4\n")));

	const lcInstructions Large(Test.Current.get());
	const QRectF LargeCell = Large.GetPages()[1].Steps[0].Rect;

	QVERIFY(lcIsPagesRect(Large.GetPages()[1].Steps[0].ImageRect, QRectF(LargeCell.left(), LargeCell.top() + LargeCell.height() * 0.1, LargeCell.width() * 0.6, LargeCell.height() * 0.4)));
}

void lcInstructionsPagesTests::PagesMovedItemsLimits_data()
{
	QTest::addColumn<QByteArray>("Rect");
	QTest::addColumn<QString>("Issue");

	QTest::newRow("outside") << QByteArray("STEP_IMAGE -5 9 0.5 0.3") << "";
	QTest::newRow("small picture") << QByteArray("STEP_IMAGE 0 0.9 0 0") << "";
	QTest::newRow("large number") << QByteArray("STEP_NUMBER 0 0 20 20") << "overlap";
	QTest::newRow("small number") << QByteArray("STEP_NUMBER 0 0 0 0") << "";
	QTest::newRow("small parts list") << QByteArray("PARTS_LIST 0.1 0 0.01 0.01") << "The parts list needs more room";
	QTest::newRow("low parts list") << QByteArray("PARTS_LIST 0.1 1.5 1 0.01") << "The parts list needs more room";
	QTest::newRow("small callout") << QByteArray("CALLOUT 0.9 0.9 0.01 0.01 wall.ldr") << "The callout for wall.ldr needs more room";
	QTest::newRow("large callout") << QByteArray("CALLOUT 0 0 20 20 wall.ldr") << "overlap";
}

// Everything stays on the page, and is large enough.
void lcInstructionsPagesTests::PagesMovedItemsLimits()
{
	QFETCH(QByteArray, Rect);
	QFETCH(QString, Issue);

	lcMcpTestProject Test;
	QVERIFY(Test.Load(lcGetPagesMoveModel(gPagesPrefix + "STEP 2 RECT " + Rect + "\n")));

	const lcInstructions Instructions(Test.Current.get());
	const lcInstructionsPage& Page = Instructions.GetPages()[1];
	const QRectF PageRect = QRectF(QPointF(0.0, 0.0), Instructions.GetPageSize()).adjusted(-0.01, -0.01, 0.01, 0.01);
	const QRectF PageArea = Instructions.GetPageArea();
	constexpr double PrinterMargin = 5.0 / 25.4 * 72.0 - 0.01;
	int MovedCount = 0;

	for (const lcInstructionsItem& Item : Page.Items)
		QVERIFY(PageRect.contains(Item.Rect) && Item.Rect.width() > 5.0 && Item.Rect.height() > 5.0);

	// In the margins, but where printers can print, and never over the number of the page or the title at the bottom.
	for (const lcInstructionsElement& Element : Page.Elements)
	{
		QVERIFY(PageRect.adjusted(PrinterMargin, PrinterMargin, -PrinterMargin, 0.0).contains(Element.Rect));
		QVERIFY(Element.Rect.bottom() <= PageArea.bottom() + 0.01);

		for (const QRectF& Title : Page.Titles)
			QVERIFY(!Title.intersects(Element.Rect.adjusted(0.01, 0.01, -0.01, -0.01)));

		MovedCount += Element.Moved;
	}

	QCOMPARE(MovedCount, 1);
	QCOMPARE(Page.Steps.size(), size_t(3));
	QVERIFY2(Issue.isEmpty() ? !lcGetPageIssues(Instructions).contains("needs more room") : lcGetPageIssues(Instructions).contains(Issue), qPrintable(lcGetPageIssues(Instructions)));
}

void lcInstructionsPagesTests::PagesMovedCallout()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(lcGetPagesMoveModel(gPagesPrefix + "STEP 2 RECT CALLOUT 0 0.55 1 0.45 WALL.LDR\n")));

	const lcInstructions Instructions(Test.Current.get());
	const lcInstructionsPage& Page = Instructions.GetPages()[1];
	const lcInstructionsElement* const Callout = lcFindPagesElement(Page, lcInstructionsElementType::Callout);
	const QRectF Cell = Page.Steps[0].Rect;

	QVERIFY(Callout && Callout->Moved);
	QVERIFY(lcIsPagesRect(Callout->Rect, QRectF(Cell.left(), Cell.top() + Cell.height() * 0.55, Cell.width(), Cell.height() * 0.45)));
	QCOMPARE(Page.Steps[0].Callouts[0].Rect, Callout->Rect);

	// All of its contents come along, and the pictures are larger than with the automatic size.
	for (const size_t StepIndex : Page.Steps[0].Callouts[0].StepIndices)
	{
		QVERIFY(Callout->Rect.contains(Page.Steps[StepIndex].Rect));
		QVERIFY(Page.Steps[StepIndex].Rect.contains(Page.Steps[StepIndex].ImageRect));
		QVERIFY(Page.Steps[StepIndex].ImageRect.width() > 150.0);
	}

	// A place without a callout does nothing.
	QVERIFY(Test.Load(lcGetPagesMoveModel(gPagesPrefix + "STEP 1 RECT CALLOUT 0 0.55 1 0.45 wall.ldr\n" + gPagesPrefix + "STEP 9 RECT PARTS_LIST 0 0 1 1\n")));

	const lcInstructions Others(Test.Current.get());

	for (const lcInstructionsPage& OtherPage : Others.GetPages())
		for (const lcInstructionsElement& Element : OtherPage.Elements)
			QVERIFY(!Element.Moved);
}

void lcInstructionsPagesTests::PagesMovedItemsOverlap()
{
	const auto GetIssues = [](const QByteArray& Lines)
	{
		lcMcpTestProject Test;

		return Test.Load(lcGetPagesMoveModel(Lines)) ? lcGetPageIssues(lcInstructions(Test.Current.get())) : QString("error");
	};

	QCOMPARE(GetIssues(QByteArray()), QString());
	QCOMPARE(GetIssues(gPagesPrefix + "STEP 2 RECT STEP_NUMBER 0.4 0.03 0.1 0.05\n"), QString("main 2: These overlap: the number of step 2 and the parts list of step 2."));
	QVERIFY(GetIssues(gPagesPrefix + "STEP 2 RECT CALLOUT 0 0 1 0.9 wall.ldr\n").contains("the picture of step 2 and the callout for wall.ldr"));

	// The room around the model in the picture is empty, so something can be there.
	QCOMPARE(GetIssues(gPagesPrefix + "STEP 2 RECT STEP_IMAGE 0 0 1 0.8\n" + gPagesPrefix + "STEP 2 RECT STEP_NUMBER 0 0.7 0.05 0.05\n" + gPagesPrefix + "STEP 2 RECT PARTS_LIST 0 0 0.2 0.5\n").contains("the number of step 2"), false);

	// It can't be moved over the number of the page, but over other steps on the same page.
	QVERIFY(!GetIssues(gPagesPrefix + "STEP 1 RECT PARTS_LIST 0.7 0.98 0.3 0.1\n").contains("number of the page"));
	QVERIFY(GetIssues(gPagesPrefix + "PAGE SIZE 297 210 MARGINS 10 10 10 10 ROWS 1 COLUMNS 2\n" + gPagesPrefix + "STEP 1 RECT PARTS_LIST 1.3 0 0.5 0.3\n").contains("the parts list of step 1 and the"));
}

// The picture is drawn at its new place, and behind everything else.
void lcInstructionsPagesTests::PagesMovedPicture()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPagesLine(4, 0, "3001.dat") + gPagesPrefix + "SHOW BOM 0 PARTS_LIST 0\n" + gPagesPrefix + "STEP 1 RECT STEP_IMAGE 0.5 0.5 0.4 0.3\n" + gPagesPrefix + "STEP 1 RECT STEP_NUMBER 0.68 0.63 0.1 0.05\n"));

	const lcInstructions Instructions(gApplication->mProject);
	const lcResult<QImage> Rendered = lcInstructionsRenderer(Instructions).RenderPage(0, 1000);
	QVERIFY(Rendered);

	const QImage& Image = Rendered.value();
	const double Scale = Image.width() / Instructions.GetPageSize().width();
	const lcInstructionsPage& Page = Instructions.GetPages()[0];
	const QRectF ImageRect = Page.Steps[0].ImageRect;
	const QRectF NumberRect = lcFindPagesElement(Page, lcInstructionsElementType::StepNumber)->Rect;
	const QRect Pixels = QRectF(ImageRect.topLeft() * Scale, ImageRect.size() * Scale).toAlignedRect();
	const QRect Ink = lcGetPagesInk(Image, QRect(0, 0, Image.width(), qRound(Image.height() * 0.93)));

	QVERIFY(Pixels.contains(Ink) && Ink.width() > Pixels.width() / 2);

	int Black = 0;

	for (int y = qRound(NumberRect.top() * Scale); y < qRound(NumberRect.bottom() * Scale); y++)
		for (int x = qRound(NumberRect.left() * Scale); x < qRound(NumberRect.right() * Scale); x++)
			Black += qGray(Image.pixel(x, y)) < 20;

	QVERIFY(Black > 50);
	QVERIFY(!Instructions.GetIssues().empty());
}

void lcInstructionsPagesTests::PagesWindowMoveItems()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetPagesMoveModel(QByteArray())));

	const lcModel* const Main = gApplication->mProject->GetMainModel();
	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	QListWidget* const List = Dialog.findChild<QListWidget*>();
	lcInstructionsPageView* const View = Dialog.findChild<lcInstructionsPageView*>();
	QPushButton* const Reset = Dialog.findChild<QPushButton*>("ResetItem");
	QPushButton* const ResetAll = Dialog.findChild<QPushButton*>("ResetAllItems");
	const auto FindAction = [&Dialog](const QString& Text)
	{
		for (QAction* Action : Dialog.findChildren<QAction*>())
			if (Action->text() == Text)
				return Action;

		return static_cast<QAction*>(nullptr);
	};
	QAction* const MoveItems = FindAction("Move Items");
	const auto GetRects = [Main]() { return lcGetPagesStep(2, Main).Rects; };

	QVERIFY(List && View && Reset && ResetAll && MoveItems);
	Dialog.show();
	QVERIFY(QTest::qWaitForWindowExposed(&Dialog));
	List->setCurrentRow(1);
	QVERIFY(Reset->isHidden());
	MoveItems->trigger();
	QTest::qWait(300);
	QVERIFY(!Reset->isHidden() && !Reset->isEnabled() && !ResetAll->isEnabled());

	// The places in the window.
	const auto GetPlace = [View](const lcInstructions& Instructions, const QPointF& Point)
	{
		const QSizeF Size = QSizeF(View->GetImageSize(Instructions.GetPageSize())) / View->devicePixelRatioF();
		const QPointF Corner(qRound((View->width() - Size.width()) / 2.0), qRound((View->height() - Size.height()) / 2.0));

		return (Corner + Point * (Size.width() / Instructions.GetPageSize().width())).toPoint();
	};
	const auto Drag = [View](const QPoint& From, const QPoint& To, bool Cancel = false)
	{
		QTest::mousePress(View, Qt::LeftButton, Qt::ShiftModifier, From);

		for (const QPoint& Position : { (From + To) / 2, To })
		{
			QMouseEvent Move(QEvent::MouseMove, Position, View->mapToGlobal(Position), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
			QApplication::sendEvent(View, &Move);
		}

		if (Cancel)
			QTest::keyClick(View, Qt::Key_Escape);

		QTest::mouseRelease(View, Qt::LeftButton, Qt::ShiftModifier, To);
		QTest::qWait(300);
	};

	const lcInstructions Before(gApplication->mProject);
	const QRectF Callout = lcFindPagesElement(Before.GetPages()[1], lcInstructionsElementType::Callout)->Rect;
	const QRectF Cell = Before.GetPages()[1].Steps[0].Rect;
	const QPoint Middle = GetPlace(Before, Callout.center());

	// Moved up, a click alone changes nothing.
	Drag(Middle, Middle);
	QVERIFY(GetRects().empty());
	Drag(Middle, Middle - QPoint(0, 60), true);
	QVERIFY(GetRects().empty());
	Drag(Middle, Middle - QPoint(0, 60));
	QCOMPARE(GetRects().size(), size_t(1));

	const lcInstructionsElementId Id{ lcInstructionsElementType::Callout, "wall.ldr" };
	const double Scale = Before.GetPageSize().width() * View->devicePixelRatioF() / View->GetImageSize(Before.GetPageSize()).width();
	const QRectF Moved = lcPlaceInstructionsRect(QRectF(GetRects()[Id].Left, GetRects()[Id].Top, GetRects()[Id].Width, GetRects()[Id].Height), Cell, Before.GetMoveArea(), QSizeF());

	QVERIFY(lcIsPagesRect(Moved, Callout.translated(0.0, -60.0 * Scale)));
	QVERIFY(Reset->isEnabled() && ResetAll->isEnabled());
	QCOMPARE(List->currentRow(), 1);

	// Larger at the corner, which is the next undo step.
	const QPoint Corner = GetPlace(Before, Moved.bottomRight());
	Drag(Corner, Corner + QPoint(30, 40));

	const QRectF Larger = lcPlaceInstructionsRect(QRectF(GetRects()[Id].Left, GetRects()[Id].Top, GetRects()[Id].Width, GetRects()[Id].Height), Cell, Before.GetMoveArea(), QSizeF());
	QVERIFY(lcIsPagesRect(Larger, Moved.adjusted(0.0, 0.0, 30.0 * Scale, 40.0 * Scale) & Before.GetMoveArea()));

	FindAction("Undo")->trigger();
	QTest::qWait(300);
	QVERIFY(qAbs(GetRects()[Id].Height - static_cast<float>(Moved.height() / Cell.height())) < 0.001f);

	// Back to automatic, also with undo.
	Reset->click();
	QVERIFY(GetRects().empty() && !Reset->isEnabled());
	FindAction("Undo")->trigger();
	QCOMPARE(GetRects().size(), size_t(1));
	ResetAll->click();
	QVERIFY(GetRects().empty());
	FindAction("Undo")->trigger();
	FindAction("Undo")->trigger();
	QVERIFY(GetRects().empty() && !Main->IsModified());

	// It stops at the line with the number of the page, and the saved place is the one that is shown.
	Drag(Middle, Middle + QPoint(0, 1000));
	const lcInstructions Below(gApplication->mProject);
	QCOMPARE(GetRects().size(), size_t(1));
	QVERIFY(qAbs(lcFindPagesElement(Below.GetPages()[1], Id.Type)->Rect.bottom() - Below.GetPageArea().bottom()) < 0.01);
	QVERIFY(qAbs(Cell.top() + (GetRects()[Id].Top + GetRects()[Id].Height) * Cell.height() - Below.GetPageArea().bottom()) < 0.5);
	FindAction("Undo")->trigger();

	// The mouse turns the model again.
	MoveItems->trigger();
	Drag(GetPlace(Before, Before.GetPages()[1].Steps[0].ImageRect.center()), GetPlace(Before, Before.GetPages()[1].Steps[0].ImageRect.center()) + QPoint(40, 0));
	QVERIFY(GetRects().empty() && lcGetPagesStep(2, Main).View);
}
