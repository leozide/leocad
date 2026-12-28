#include "lc_global.h"
#include "lc_instructions_test.h"
#include "lc_rendertestproject.h"
#include "lc_instructions.h"
#include "lc_instructionsrenderer.h"

static QByteArray lcInstructionsLine(int Color, int Height, const char* Part)
{
	return "1 " + QByteArray::number(Color) + " 0 " + QByteArray::number(Height * -24) + " 0 1 0 0 0 1 0 0 0 1 " + Part + "\n";
}

// A model of submodels in each other: the wall is used by two models and by two steps, and the door only by a hidden piece.
static QByteArray lcGetInstructionsModel()
{
	return "0 FILE main.ldr\n" + lcInstructionsLine(4, 0, "3001.dat") + "0 STEP\n" + lcInstructionsLine(4, 1, "3001.dat") + lcInstructionsLine(16, 2, "house.ldr") + "0 STEP\n" +
		lcInstructionsLine(16, 3, "wall.ldr") + lcInstructionsLine(16, 4, "wall.ldr") + "0 STEP\n" + "0 !LEOCAD PIECE HIDDEN\n" + lcInstructionsLine(16, 5, "door.ldr") + lcInstructionsLine(2, 6, "3003.dat") +
		"0 FILE house.ldr\n" + lcInstructionsLine(1, 0, "3001.dat") + "0 STEP\n" + lcInstructionsLine(16, 1, "wall.ldr") +
		"0 FILE wall.ldr\n" + lcInstructionsLine(14, 0, "3003.dat") + "0 STEP\n" + lcInstructionsLine(14, 1, "3003.dat") + "0 STEP\n" + lcInstructionsLine(14, 2, "3003.dat") +
		"0 FILE door.ldr\n" + lcInstructionsLine(0, 0, "3003.dat");
}

// Returns the steps of all pages, such as "main.ldr 1, main.ldr 2 | wall.ldr 1".
static QString lcGetPageSteps(const lcInstructions& Instructions)
{
	QStringList Pages;

	for (const lcInstructionsPage& Page : Instructions.GetPages())
	{
		QStringList Steps;

		for (const lcInstructionsStep& Step : Page.Steps)
			Steps.append(QString("%1 %2").arg(Step.Model->GetFileName(), QString::number(Step.Step)));

		Pages.append(Steps.isEmpty() ? Page.Title : Steps.join(", "));
	}

	return Pages.join(" | ");
}

void lcInstructionsTests::InstructionsPageOrder()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(lcGetInstructionsModel()));

	QCOMPARE(lcGetPageSteps(lcInstructions(Test.Current.get())), QString("main.ldr 1 | house.ldr 1 | wall.ldr 1 | wall.ldr 2 | wall.ldr 3 | house.ldr 2 | main.ldr 2 | main.ldr 3 | main.ldr 4 | Parts List"));
}

// The submodels of a step are built in the order in which it uses them, wherever they are in the file or in memory.
void lcInstructionsTests::InstructionsPageOrderInStep()
{
	QByteArray Main = "0 FILE main.ldr\n", SubModels;
	QStringList Expected;

	for (int Index = 0; Index < 12; Index++)
	{
		// 0, 5, 10, 3 and so on.
		const QByteArray Name = "part" + QByteArray::number(Index * 5 % 12) + ".ldr";

		Main += lcInstructionsLine(16, Index, Name);
		SubModels += "0 FILE part" + QByteArray::number(Index) + ".ldr\n" + lcInstructionsLine(4, 0, "3003.dat");
		Expected.append(QString::fromLatin1(Name) + " 1");
	}

	Expected.append("main.ldr 1");
	Expected.append("Parts List");

	lcMcpTestProject Test;
	QVERIFY(Test.Load(Main + SubModels));

	QCOMPARE(lcGetPageSteps(lcInstructions(Test.Current.get())), Expected.join(" | "));
}

void lcInstructionsTests::InstructionsPageGrid_data()
{
	QTest::addColumn<bool>("Vertical");
	QTest::addColumn<QString>("Cells"); // Column and row of each step on the first page.

	QTest::newRow("horizontal") << false << "0 0, 1 0, 2 0, 0 1, 1 1, 2 1";
	QTest::newRow("vertical") << true << "0 0, 0 1, 1 0, 1 1, 2 0, 2 1";
}

void lcInstructionsTests::InstructionsPageGrid()
{
	QFETCH(bool, Vertical);
	QFETCH(QString, Cells);

	QByteArray LDraw = "0 FILE main.ldr\n0 !LEOCAD INSTRUCTIONS PAGE SIZE 210 297 MARGINS 10 10 10 10 ROWS 2 COLUMNS 3 DIRECTION " + QByteArray(Vertical ? "VERTICAL\n" : "HORIZONTAL\n");

	for (int Step = 0; Step < 8; Step++)
		LDraw += lcInstructionsLine(4, Step, "3001.dat") + "0 STEP\n";

	lcMcpTestProject Test;
	QVERIFY(Test.Load(LDraw + lcInstructionsLine(16, 8, "wall.ldr") + "0 FILE wall.ldr\n" + lcInstructionsLine(4, 0, "3001.dat") + "0 STEP\n" + lcInstructionsLine(4, 1, "3001.dat")));

	const lcInstructions Instructions(Test.Current.get());

	// A submodel starts a new page.
	QCOMPARE(lcGetPageSteps(Instructions), QString("main.ldr 1, main.ldr 2, main.ldr 3, main.ldr 4, main.ldr 5, main.ldr 6 | main.ldr 7, main.ldr 8 | wall.ldr 1, wall.ldr 2 | main.ldr 9 | Parts List"));

	const QSizeF PageSize = Instructions.GetPageSize();
	QStringList PageCells;

	for (const lcInstructionsStep& Step : Instructions.GetPages().front().Steps)
	{
		QVERIFY(Step.Rect.width() > PageSize.width() / 4.0 && Step.Rect.height() > PageSize.height() / 3.0);
		PageCells.append(QString("%1 %2").arg(static_cast<int>(Step.Rect.center().x() / PageSize.width() * 3.0)).arg(static_cast<int>(Step.Rect.center().y() / PageSize.height() * 2.0)));
	}

	QCOMPARE(PageCells.join(", "), Cells);
}

void lcInstructionsTests::InstructionsPartsListImage_data()
{
	QTest::addColumn<QByteArray>("Pieces");
	QTest::addColumn<int>("MaxWidth");
	QTest::addColumn<bool>("KeepMissingParts");
	QTest::addColumn<QSize>("Expected"); // Empty if it depends on the font, a width of 0 if there is no image.

	const QByteArray Bricks = lcInstructionsLine(4, 0, "3001.dat") + lcInstructionsLine(4, 1, "3001.dat") + lcInstructionsLine(1, 2, "3001.dat") + lcInstructionsLine(4, 3, "3024.dat") + lcInstructionsLine(47, 4, "3005.dat");
	const QByteArray Missing = lcInstructionsLine(4, 0, "missing.dat");

	QTest::newRow("bricks") << Bricks << 300 << false << QSize();
	QTest::newRow("bricks wide") << Bricks << 1024 << true << QSize();
	QTest::newRow("bricks narrow") << Bricks << 60 << false << QSize();
	QTest::newRow("large part") << Bricks + lcInstructionsLine(2, 0, "3811.dat") << 300 << false << QSize();
	QTest::newRow("submodel") << Bricks + lcInstructionsLine(16, 5, "wall.ldr") << 300 << false << QSize();
	QTest::newRow("missing left out") << Bricks + Missing << 300 << false << QSize();
	QTest::newRow("missing kept") << Bricks + Missing << 300 << true << QSize();
	QTest::newRow("only missing") << Missing << 300 << false << QSize(1, 1);
	QTest::newRow("empty") << QByteArray() << 300 << false << QSize(0, 0);
}

// Run it with a folder in LEOCAD_TEST_RENDER_REFERENCE before and after a change to compare the pictures.
void lcInstructionsTests::InstructionsPartsListImage()
{
	QFETCH(QByteArray, Pieces);
	QFETCH(int, MaxWidth);
	QFETCH(bool, KeepMissingParts);
	QFETCH(QSize, Expected);

	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + Pieces + (Pieces.isEmpty() ? QByteArray() : "0 STEP\n" + lcInstructionsLine(4, 9, "3003.dat")) + "0 FILE wall.ldr\n" + lcInstructionsLine(14, 0, "3003.dat") + lcInstructionsLine(14, 1, "3003.dat")));

	const auto GetImage = [&](lcStep Step)
	{
		const lcResult<QImage> Image = Test.GetModel()->GetPartsListImage(MaxWidth, Step, LC_RGBA(255, 255, 255, 255), QFont("Arial", 16, QFont::Bold), Qt::black, KeepMissingParts);

		return Image ? Image.value() : QImage(2, 2, QImage::Format_ARGB32);
	};

	const QImage Image = GetImage(1);
	QCOMPARE(GetImage(1), Image);

	if (Expected.isValid())
		QCOMPARE(Image.size(), Expected);
	else
	{
		// The margins are not a part of the width.
		QVERIFY(Image.width() > 40 && Image.width() <= MaxWidth + 40 && Image.height() > 40);
		QVERIFY(lcCompareWithReference(QString("parts-%1").arg(QTest::currentDataTag()).replace(' ', '-'), Image));
	}

	// Step 0 has the parts of the whole model.
	QCOMPARE(GetImage(0).isNull(), Pieces.isEmpty());
	QVERIFY(Pieces.isEmpty() || lcCompareWithReference(QString("all-parts-%1").arg(QTest::currentDataTag()).replace(' ', '-'), GetImage(0)));
}

void lcInstructionsTests::InstructionsPageImages()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetInstructionsModel()));
	gApplication->mProject->GetMainModel()->WaitForAssets();

	lcInstructions Instructions(gApplication->mProject);
	lcInstructionsRenderer Renderer(Instructions);

	// The nine steps and the parts list.
	QCOMPARE(Instructions.GetPages().size(), size_t(10));

	for (size_t PageIndex = 0; PageIndex < Instructions.GetPages().size(); PageIndex++)
	{
		const lcResult<QImage> Image = Renderer.RenderPage(PageIndex, 612);

		QVERIFY2(Image, qPrintable(Image ? QString() : Image.error()));
		QCOMPARE(Image.value().size(), QSize(612, 866));
		QVERIFY(lcCompareWithReference(QString("page-%1").arg(PageIndex + 1), Image.value()));
	}
}

static int lcCountPdfPages(const QString& FileName)
{
	QFile File(FileName);

	return File.open(QIODevice::ReadOnly) ? File.readAll().count("/Type /Page\n") : 0;
}

void lcInstructionsTests::InstructionsPrint()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetInstructionsModel()));

	const auto Print = [&Test](const QString& FileName, const std::function<void(QPrinter&)>& Setup)
	{
		QPrinter Printer(QPrinter::ScreenResolution);

		Printer.setOutputFormat(QPrinter::PdfFormat);
		Printer.setOutputFileName(FileName);
		Setup(Printer);

		return QMetaObject::invokeMethod(Test.Window.get(), "Print", Qt::DirectConnection, Q_ARG(QPrinter*, &Printer)) ? lcCountPdfPages(FileName) : -1;
	};

	// The numbers of pages that the print dialog and the preview can ask for.
	QCOMPARE(Print(Test.FilePath("all.pdf"), [](QPrinter&) {}), 10);
	QCOMPARE(Print(Test.FilePath("range.pdf"), [](QPrinter& Printer) { Printer.setFromTo(2, 4); }), 3);
	QCOMPARE(Print(Test.FilePath("after.pdf"), [](QPrinter& Printer) { Printer.setFromTo(9, 20); }), 2);
	QCOMPARE(Print(Test.FilePath("reverse.pdf"), [](QPrinter& Printer) { Printer.setPageOrder(QPrinter::LastPageFirst); }), 10);
}

// A view with options of its own draws the same picture with any preferences.
void lcInstructionsTests::InstructionsRenderOptions()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderTestWindow Test;
	QVERIFY(Test.Open("0 FILE main.ldr\n" + lcInstructionsLine(4, 0, "3001.dat") + "0 STEP\n" + lcInstructionsLine(1, 1, "3001.dat") + "0 STEP\n"));
	Test.GetModel()->SetCurrentStep(2, true);

	const QImage Plain = Test.GetExportImage();
	QCOMPARE(Test.GetExportImage(), Plain);

	lcPreferences& Preferences = lcGetPreferences();

	Preferences.mHighlightNewParts = true;
	const QImage Highlighted = Test.GetExportImage();
	QVERIFY(lcCountDifferentPixels(Plain, Highlighted) > 50);

	Preferences.mFadeSteps = true;
	const QImage Faded = Test.GetExportImage();
	QVERIFY(lcCountDifferentPixels(Highlighted, Faded) > 1000);

	Preferences.mLineWidth = 0.0f;
	Preferences.mDrawEdgeLines = false;
	Preferences.mDrawConditionalLines = false;
	Preferences.mShadingMode = lcShadingMode::Flat;
	QVERIFY(lcCountDifferentPixels(Faded, Test.GetExportImage()) > 1000);

	lcRenderOptions Options;

	Options.ShadingMode = lcShadingMode::DefaultLights;
	Options.DrawEdgeLines = true;
	Options.DrawConditionalLines = true;
	Options.LineWidth = 1.0f;
	Options.HighlightNewParts = false;
	Options.FadeSteps = false;
	QCOMPARE(Test.GetExportImage(Options), Plain);

	Options.HighlightNewParts = true;
	QCOMPARE(Test.GetExportImage(Options), Highlighted);

	Options.FadeSteps = true;
	QCOMPARE(Test.GetExportImage(Options), Faded);
}

// Where faces are in the same place, the picture doesn't depend on the addresses of the meshes in memory.
void lcInstructionsTests::InstructionsMeshOrder()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	const auto GetColor = [](const char* FirstPart, const char* SecondPart)
	{
		lcRenderTestWindow Test;

		if (!Test.Open("0 FILE main.ldr\n" + lcInstructionsLine(4, 0, FirstPart) + lcInstructionsLine(1, 0, SecondPart)))
			return QColor();

		// From above the bottom of the plates has the same depth everywhere.
		Test.SetCamera(lcVector3(0.0f, -1.0f, -1000.0f), lcVector3(0.0f, 0.0f, 0.0f));

		return QColor(Test.GetExportImage().pixel(160, 120));
	};

	const QColor Color = GetColor("3022.dat", "3020.dat");

	QVERIFY(Color.isValid() && Color != QColor(Qt::white));
	QCOMPARE(GetColor("3020.dat", "3022.dat"), Color);
}
