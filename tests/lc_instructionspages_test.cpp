#include "lc_global.h"
#include "lc_instructionspages_test.h"
#include "lc_rendertestproject.h"
#include "lc_instructions.h"
#include "lc_instructionsdialog.h"
#include "lc_instructionsrenderer.h"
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
		Test.GetModel()->SetCurrentStep(2);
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
