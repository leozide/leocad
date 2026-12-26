#include "lc_global.h"
#include "lc_exchange_test.h"
#include "lc_mcptestproject.h"
#include "lc_testlibrary.h"
#include "lc_bricklink.h"
#include "lc_bricklinkdialog.h"
#include "lc_colors.h"
#include "lc_file.h"
#include "lc_mcphelpers.h"
#include "lc_model.h"
#include "lc_partsetsdialog.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "lc_studioimport.h"
#include "lc_zipfile.h"
#include "project.h"

#ifdef Q_OS_LINUX
#include <sys/resource.h>
#include <unistd.h>
#endif

static QByteArray lcMakeExchangePart(const QByteArray& Header)
{
	return "0 " + Header + "\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n";
}

static std::map<QByteArray, QByteArray> lcMakeExchangeLibrary()
{
	return
	{
		{ "parts/3001.dat", lcMakeExchangePart("Brick  2 x  4") },
		{ "parts/2436a.dat", lcMakeExchangePart("Bracket  1 x  2 - 1 x  4 Type 1") },
		{ "parts/12825.dat", lcMakeExchangePart("Tile  1 x  1 with Clip with Rounded Edges") },
		{ "parts/15712.dat", lcMakeExchangePart("Tile  1 x  1 with Clip with Rounded Top\n0 !KEYWORDS " + QByteArray("many words, ").repeated(200) + "set 4200") },
		{ "parts/3626bp01.dat", lcMakeExchangePart("Minifig Head with Standard Grin Pattern (Blocked Hollow Stud)\n0 !KEYWORDS BrickLink 3626p01, Rebrickable 3626bpr0001, set 1066, Set 1589\n0 !KEYWORDS set 7720") },
		{ "parts/s/3001s01.dat", lcMakeExchangePart("~Brick  2 x  4 without Front Face") }
	};
}

static QByteArray lcExchangeLine(int Color, const char* Part)
{
	return "1 " + QByteArray::number(Color) + " 0 0 0 1 0 0 0 1 0 0 0 1 " + Part + '\n';
}

static QByteArray lcMakeWantedItem(const char* Part, int Count, int Color)
{
	QByteArray Item = QByteArray("  <ITEM>\n    <ITEMTYPE>P</ITEMTYPE>\n    <ITEMID>") + Part + "</ITEMID>\n    <MINQTY>" + QByteArray::number(Count) + "</MINQTY>\n";

	if (Color)
		Item += "    <COLOR>" + QByteArray::number(Color) + "</COLOR>\n";

	return Item + "  </ITEM>\n";
}

// Compares each item of two lists, so that the first one that is different is in the message.
static void lcCompareWantedLists(const QByteArray& Actual, const QByteArray& Expected)
{
	QCOMPARE(QString::fromUtf8(Actual).split("  <ITEM>\n"), QString::fromUtf8(Expected).split("  <ITEM>\n"));
}

static QByteArray lcReadExchangeFile(const QString& FileName)
{
	QFile File(FileName);

	return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
}

// A project that uses the parts of a library of the test.
struct lcExchangeTestProject
{
	~lcExchangeTestProject()
	{
		gApplication->mProject = PreviousProject;
	}

	bool Load(const QByteArray& LDraw, const std::map<QByteArray, QByteArray>& Files = lcMakeExchangeLibrary())
	{
		const QString FileName = Directory.filePath("model.mpd");

		if (!Library.Load(Files, std::map<QByteArray, QByteArray>()))
			return false;

		QFile File(FileName);

		if (!File.open(QIODevice::WriteOnly) || File.write(LDraw) != LDraw.size())
			return false;

		File.close();
		Current = std::make_unique<Project>();

		if (!Current->Load(FileName))
			return false;

		gApplication->mProject = Current.get();
		Current->SetActiveModel(0, false);

		return true;
	}

	QByteArray Export()
	{
		const QString FileName = Directory.filePath("wanted.xml");

		return Current->ExportBrickLink(FileName) ? lcReadExchangeFile(FileName) : QByteArray();
	}

	lcMcpToolResult Call(const char* Name, const QJsonObject& Arguments)
	{
		return Commands.CallTool(Name, Arguments);
	}

	lcTestLibrary Library;
	QTemporaryDir Directory;
	Project* PreviousProject = gApplication->mProject;
	std::unique_ptr<Project> Current;
	lcMcpCommands Commands;
};

void lcExchangeTests::BrickLinkExportParts()
{
	lcExchangeTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" +
		lcExchangeLine(4, "3001.dat") + lcExchangeLine(4, "3001.dat") + lcExchangeLine(1, "3001.dat") +
		lcExchangeLine(0, "2436a.dat") + // In the table.
		lcExchangeLine(15, "12825.dat") + lcExchangeLine(15, "15712.dat") + // Different parts in the table.
		lcExchangeLine(14, "3626bp01.dat") +
		lcExchangeLine(353, "3001.dat") + // Not in the table.
		lcExchangeLine(16, "3001.dat") + lcExchangeLine(24, "3001.dat") + lcExchangeLine(493, "3001.dat") + // Not above 0 in the table.
		lcExchangeLine(4, "s\\3001s01.dat") + // Drawn in the model, so it isn't exported.
		lcExchangeLine(4, "unknown.part.dat") + // Isn't a part.
		lcExchangeLine(2, "sub.ldr") + lcExchangeLine(4, "sub.ldr") +
		lcExchangeLine(4, "drawn.ldr") + // Isn't exported either.
		"0 FILE sub.ldr\n" + lcExchangeLine(16, "3001.dat") + lcExchangeLine(5, "3001.dat") +
		"0 FILE drawn.ldr\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"));

	const QByteArray Expected = "<INVENTORY>\n" +
		lcMakeWantedItem("15712", 1, 1) +
		lcMakeWantedItem("2436", 1, 11) +
		lcMakeWantedItem("2555", 1, 1) +
		lcMakeWantedItem("3001", 4, 0) +
		lcMakeWantedItem("3001", 3, 5) +
		lcMakeWantedItem("3001", 1, 6) +
		lcMakeWantedItem("3001", 1, 7) +
		lcMakeWantedItem("3001", 2, 47) +
		lcMakeWantedItem("3626p01", 1, 3) + // From the keywords of the part.
		"</INVENTORY>\n";

	lcCompareWantedLists(Test.Export(), Expected);
}

// The numbers of all kinds of parts, with the ones that were exported before the keywords of the parts were used.
void lcExchangeTests::BrickLinkNumbers_data()
{
	QTest::addColumn<QByteArray>("Part");
	QTest::addColumn<QByteArray>("Header");
	QTest::addColumn<QString>("Old");
	QTest::addColumn<QString>("New");
	QTest::addColumn<bool>("Confirmed");

	QTest::newRow("ordinary part") << QByteArray("3001") << QByteArray("Brick  2 x  4") << "3001" << "3001" << false;
	QTest::newRow("keywords before the table") << QByteArray("15712") << QByteArray("Tile  1 x  1 with Clip\n0 !KEYWORDS BrickLink 15712a") << "2555" << "15712a" << true;
	QTest::newRow("other keywords") << QByteArray("32062") << QByteArray("Technic Axle  2 Notched\n0 !KEYWORDS bar, cross-axle, cut, slot") << "32062" << "32062" << false;
	QTest::newRow("print") << QByteArray("3626bp01") << QByteArray("Minifig Head with Standard Grin Pattern\n0 !KEYWORDS BrickLink 3626p01, Rebrickable 3626bpr0001") << "3626bp01" << "3626p01" << true;
	QTest::newRow("print without a number") << QByteArray("3068bp99") << QByteArray("Tile  2 x  2 with Test Pattern\n0 !KEYWORDS set 1") << "3068bp99" << "3068bp99" << false;
	QTest::newRow("print in the table") << QByteArray("973p6x") << QByteArray("Minifig Torso with UFO Alien Pattern\n0 !KEYWORDS BrickLink 973px132, set 3012") << "973px132" << "973px132" << true;
	QTest::newRow("sticker") << QByteArray("165495c") << QByteArray("Sticker  0.5 x  1.8 with Octan Logo\n0 !KEYWORDS Bricklink 6397stk01, Bricklink 6472stk01") << "165495c" << "6397stk01" << true;
	QTest::newRow("sticker without a number") << QByteArray("003238a") << QByteArray("Sticker Minifig Shield Triangular with Crown\n0 !KEYWORDS Castle, set 375-2") << "003238a" << "003238a" << false;
	QTest::newRow("assembly") << QByteArray("429c01") << QByteArray("Train Brick  2 x  4 Holder (Complete)\n0 !KEYWORDS Bricklink bb0036") << "429c01" << "bb0036" << true;
	QTest::newRow("assembly without a number") << QByteArray("973c01") << QByteArray("Minifig Torso with Arms and Yellow Hands\n0 !KEYWORDS ldd partnumber 76382") << "973c01" << "973c01" << false;
	QTest::newRow("only mould") << QByteArray("3068b") << QByteArray("Tile  2 x  2 with Groove\n0 !KEYWORDS BrickLink 3068") << "3068b" << "3068" << true;
	QTest::newRow("mould a") << QByteArray("2436a") << QByteArray("Bracket  1 x  2 -  1 x  4 with Square Corners\n0 !KEYWORDS BrickLink 2436, Rebrickable 2436") << "2436" << "2436" << true;
	QTest::newRow("mould b") << QByteArray("2436b") << QByteArray("Bracket  1 x  2 -  1 x  4 with Rounded Corners\n0 !KEYWORDS Rebrickable 10201") << "2436b" << "2436b" << false;
	QTest::newRow("several numbers") << QByteArray("25866p01") << QByteArray("Figure Friends Lipstick\n0 !KEYWORDS BrickLink 25866pb01, BrickLink 93094pb01") << "25866p01" << "25866pb01" << true;
	QTest::newRow("only in the table") << QByteArray("10830") << QByteArray("Minifig Tool Magnifying Glass") << "10830c01" << "10830c01" << true;
	QTest::newRow("keyword isn't the one in the table") << QByteArray("71075a") << QByteArray("Brick  1 x  1 x  1.667 Round\n0 !KEYWORDS BrickLink 71075, Rebrickable 71075") << "71076" << "71075" << true;
	QTest::newRow("moved") << QByteArray("103") << QByteArray("~Moved to 73037") << "103" << "73037c00" << true;
	QTest::newRow("moved to a moved part") << QByteArray("102") << QByteArray("~Moved to 103") << "102" << "73037c00" << true;
	QTest::newRow("moved to a part without a number") << QByteArray("104") << QByteArray("~Moved to 32062") << "104" << "104" << false;
	QTest::newRow("moved in a circle") << QByteArray("105") << QByteArray("~Moved to 105") << "105" << "105" << false;
}

void lcExchangeTests::BrickLinkNumbers()
{
	QFETCH(QByteArray, Part);
	QFETCH(QByteArray, Header);

	lcExchangeTestProject Test;
	QVERIFY(Test.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Part + ".dat\n",
	{
		{ "parts/73037.dat", lcMakeExchangePart("Part with Another Number\n0 !KEYWORDS BrickLink 73037c00") },
		{ "parts/103.dat", lcMakeExchangePart("~Moved to 73037") },
		{ "parts/32062.dat", lcMakeExchangePart("Technic Axle  2 Notched") },
		{ "parts/" + Part + ".dat", lcMakeExchangePart(Header) }
	}));

	const lcBrickLinkPart Number = lcBrickLinkMapping().GetPart(lcGetPiecesLibrary()->FindPieceData((Part + ".dat").constData(), nullptr));

	QTEST(Number.Id, "New");
	QTEST(Number.Confirmed, "Confirmed");
}

void lcExchangeTests::BrickLinkColors()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load("0 Empty\n"));

	const lcBrickLinkMapping Mapping;

	QCOMPARE(Mapping.GetColor(lcGetColorIndex(4)).value_or(-100), 5);
	QCOMPARE(Mapping.GetColor(lcGetColorIndex(15)).value_or(-100), 1);
	QCOMPARE(Mapping.GetColor(lcGetColorIndex(371)).value_or(-100), 241);

	// Coral isn't in the table, 493 is Magnet, and direct colors don't exist.
	for (quint32 Code : { 16u, 24u, 353u, 493u, 0x2FF8000u })
		QVERIFY(!Mapping.GetColor(lcGetColorIndex(Code)));
}

// Each sheet has all of its stickers.
void lcExchangeTests::BrickLinkStickerSheets()
{
	lcExchangeTestProject Test;

	QVERIFY(Test.Load(lcExchangeLine(4, "100a.dat") + lcExchangeLine(4, "100a.dat") + lcExchangeLine(15, "100a.dat") + lcExchangeLine(4, "100b.dat") + lcExchangeLine(4, "100b.dat"),
	{
		{ "parts/100a.dat", lcMakeExchangePart("Sticker A\n0 !KEYWORDS BrickLink 6397stk01") },
		{ "parts/100b.dat", lcMakeExchangePart("Sticker B\n0 !KEYWORDS BrickLink 6397stk01") }
	}));

	lcCompareWantedLists(Test.Export(), "<INVENTORY>\n" + lcMakeWantedItem("6397stk01", 3, 0) + "</INVENTORY>\n");
}

void lcExchangeTests::BrickLinkXmlText()
{
	QCOMPARE(lcMakeBrickLinkXml({ lcBrickLinkItem{ "a<b>&\"c", 5, 2, true } }), "<INVENTORY>\n" + lcMakeWantedItem("a&lt;b&gt;&amp;&quot;c", 2, 5) + "</INVENTORY>\n");
}

// A file in the folder of the library is used before the numbers that LeoCAD and the library have.
void lcExchangeTests::BrickLinkExportOwnTable()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();
	Files["ldraw2bl.txt"] = "{ \"Parts\": { \"3001\": \"9001\", \"3626bp01\": \"9002\" }, \"Colors\": { \"4\": \"77\" } }";

	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat") + lcExchangeLine(1, "2436a.dat") + lcExchangeLine(1, "3626bp01.dat"), Files));

	lcCompareWantedLists(Test.Export(), "<INVENTORY>\n" + lcMakeWantedItem("2436", 1, 7) + lcMakeWantedItem("9001", 1, 77) + lcMakeWantedItem("9002", 1, 7) + "</INVENTORY>\n");
}

// Describes the issues of a report with the numbers of the pieces in the model, starting with 1.
static QStringList lcGetWantedIssues(const lcBrickLinkReport& Report, const lcModel* Model)
{
	const char* const Names[static_cast<int>(lcBrickLinkIssueType::Count)] = { "missing", "custom", "no number", "helper", "other brand", "no color", "color unknown", "sticker" };
	QStringList Issues;

	const auto GetNumbers = [Model](const std::vector<lcObjectId>& Ids)
	{
		QStringList Numbers;

		for (size_t Index = 0; Index < Model->GetPieces().size(); Index++)
			if (std::find(Ids.begin(), Ids.end(), Model->GetPieces()[Index]->GetId()) != Ids.end())
				Numbers.append(QString::number(Index + 1));

		return Numbers.join(',');
	};

	for (const lcBrickLinkIssue& Issue : Report.Issues)
		Issues.append(QString("%1 %2 %3 x%4 [%5] [%6]").arg(Names[static_cast<int>(Issue.Type)], Issue.PieceData->mFileName, QString::number(gColorList[Issue.ColorIndex].Code), QString::number(Issue.Count), GetNumbers(Issue.Pieces), GetNumbers(Issue.Submodels)));

	return Issues;
}

void lcExchangeTests::BrickLinkCheck()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();
	Files["parts/3068bp99.dat"] = lcMakeExchangePart("Tile  2 x  2 with Test Pattern");
	Files["parts/u9328.dat"] = lcMakeExchangePart("Animal Test");
	Files["parts/u9329.dat"] = lcMakeExchangePart("Animal with a Number\n0 !KEYWORDS BrickLink bb1");
	Files["parts/100.dat"] = lcMakeExchangePart("~Motor Case Top");
	Files["parts/101.dat"] = lcMakeExchangePart("~Motor Case Bottom\n0 !KEYWORDS BrickLink 101b");
	Files["parts/102.dat"] = lcMakeExchangePart("~Moved to 3001");
	Files["parts/t100.dat"] = lcMakeExchangePart("| Hub of Another Brand");
	Files["parts/200a.dat"] = lcMakeExchangePart("Sticker A\n0 !KEYWORDS BrickLink 6397stk01");
	Files["parts/200b.dat"] = lcMakeExchangePart("Sticker B");

	lcExchangeTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" +
		lcExchangeLine(4, "3001.dat") + // 1
		lcExchangeLine(353, "3001.dat") + lcExchangeLine(353, "3001.dat") + lcExchangeLine(16, "3001.dat") +
		lcExchangeLine(4, "3626bp01.dat") + // 5
		lcExchangeLine(4, "3068bp99.dat") + lcExchangeLine(4, "u9328.dat") + lcExchangeLine(4, "u9329.dat") + lcExchangeLine(4, "100.dat") +
		lcExchangeLine(4, "101.dat") + // 10
		lcExchangeLine(4, "102.dat") + lcExchangeLine(4, "t100.dat") + lcExchangeLine(16, "200a.dat") + lcExchangeLine(15, "200b.dat") +
		lcExchangeLine(4, "missing.dat") + // 15
		lcExchangeLine(4, "drawn.ldr") + lcExchangeLine(1, "wheel.dat") +
		"0 FILE drawn.ldr\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n" +
		// Uses a part of the library, but is a part itself.
		"0 FILE wheel.dat\n0 Wheel\n" + lcExchangeLine(16, "3001.dat") + "4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n", Files));

	const lcModel* const Model = Test.Current->GetMainModel();
	const lcBrickLinkReport Report = lcCheckBrickLink(Model);

	QCOMPARE(lcGetWantedIssues(Report, Model), QStringList({
		"missing missing.dat 4 x1 [15] []",
		"custom drawn.ldr 4 x1 [16] []",
		"custom wheel.dat 1 x1 [17] []",
		"no number u9328.dat 4 x1 [7] []",
		"no number 200b.dat 15 x1 [14] []",
		"no number 3068bp99.dat 4 x1 [6] []",
		"helper 100.dat 4 x1 [9] []",
		"other brand t100.dat 4 x1 [12] []",
		"no color 3001.dat 16 x1 [4] []",
		"no color 3001.dat 353 x2 [2,3] []",
		"sticker 200a.dat 16 x1 [13] []" }));

	QVERIFY(Report.HasWarnings());
	QCOMPARE(static_cast<int>(Report.Items.size()), 12);
	QCOMPARE(Report.Unconfirmed, 8); // 3001 with and without a color, 102, 3068bp99, u9328, 100, t100 and 200b.

	// The parts of the drawn wheel are not in the list.
	QByteArray Xml = Test.Export();
	QCOMPARE(Xml.count("<ITEMID>3001<"), 2);
	QVERIFY(!Xml.contains("missing") && !Xml.contains("drawn") && !Xml.contains("wheel"));
}

// Parts in submodels are counted as often as the submodel is used, and are found by the piece of the main model.
void lcExchangeTests::BrickLinkCheckSubmodels()
{
	lcExchangeTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" +
		lcExchangeLine(353, "3001.dat") + lcExchangeLine(353, "wall.ldr") + lcExchangeLine(4, "wall.ldr") + lcExchangeLine(4, "house.ldr") + lcExchangeLine(4, "2436a.dat") +
		"0 FILE house.ldr\n" + lcExchangeLine(16, "wall.ldr") + lcExchangeLine(16, "wall.ldr") + lcExchangeLine(353, "wall.ldr") +
		"0 FILE wall.ldr\n" + lcExchangeLine(16, "3001.dat") + lcExchangeLine(16, "3001.dat") + lcExchangeLine(15, "drawn.ldr") +
		"0 FILE drawn.ldr\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"));

	const lcModel* const Model = Test.Current->GetMainModel();
	const lcBrickLinkReport Report = lcCheckBrickLink(Model);

	QCOMPARE(lcGetWantedIssues(Report, Model), QStringList({ "custom drawn.ldr 15 x5 [] [2,3,4]", "no color 3001.dat 353 x5 [1] [2,4]" }));
	lcCompareWantedLists(Test.Export(), "<INVENTORY>\n" + lcMakeWantedItem("2436", 1, 5) + lcMakeWantedItem("3001", 5, 0) + lcMakeWantedItem("3001", 6, 5) + "</INVENTORY>\n");

	// All other parts are counted like in the parts list.
	lcPartsList PartsList;
	Model->GetPartsList(gDefaultColor, true, false, PartsList);

	int Counts[2] = { 0, 0 };

	for (const auto& [PieceData, Colors] : PartsList)
		for (const auto& [ColorIndex, Count] : Colors)
			Counts[0] += Count;

	for (const lcBrickLinkItem& Item : Report.Items)
		Counts[1] += Item.Count;

	QCOMPARE(Counts[1], Counts[0]);
}

void lcExchangeTests::BrickLinkCheckColors()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat") + lcExchangeLine(1, "3001.dat") + lcExchangeLine(353, "3001.dat") + lcExchangeLine(4, "2436a.dat")));

	const lcModel* const Model = Test.Current->GetMainModel();
	const lcBrickLinkReport Report = lcCheckBrickLink(Model, [](const lcPieceData* PieceData, int ColorIndex)
	{
		return !strcmp(PieceData->mFileName, "3001.dat") ? std::optional<bool>(gColorList[ColorIndex].Code != 4) : std::nullopt;
	});

	QCOMPARE(lcGetWantedIssues(Report, Model), QStringList({ "no color 3001.dat 353 x1 [3] []", "color unknown 3001.dat 4 x1 [1] []" }));
}

// BrickLink only has the number of both printed legs together.
void lcExchangeTests::BrickLinkCheckLegs()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();
	Files["parts/3816bp1.dat"] = lcMakeExchangePart("~Minifig Leg Right with Test Pattern (Obsolete)\n0 !KEYWORDS BrickLink 970c00pb01");
	Files["parts/3816cp1.dat"] = lcMakeExchangePart("Minifig Leg Right with Test Pattern\n0 !KEYWORDS BrickLink 970c00pb01");
	Files["parts/3817cp1.dat"] = lcMakeExchangePart("Minifig Leg Left with Test Pattern\n0 !KEYWORDS BrickLink 970c00pb01");
	Files["parts/37365p1.dat"] = lcMakeExchangePart("Minifig Leg Medium Right with Test Pattern\n0 !KEYWORDS BrickLink 970cm00pb1");
	Files["parts/37366p1.dat"] = lcMakeExchangePart("Minifig Leg Medium Left with Test Pattern\n0 !KEYWORDS BrickLink 970cm00pb1");
	Files["parts/3815c01p1.dat"] = lcMakeExchangePart("Minifig Hips and Legs with Test Pattern\n0 !KEYWORDS BrickLink 970c00pb01");
	Files["parts/1l.dat"] = lcMakeExchangePart("Wing Left\n0 !KEYWORDS BrickLink 1");
	Files["parts/1r.dat"] = lcMakeExchangePart("Wing Right\n0 !KEYWORDS BrickLink 1");

	lcExchangeTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" +
		// Two pairs, one of them with an old leg.
		lcExchangeLine(4, "3816bp1.dat") + lcExchangeLine(4, "3816cp1.dat") + lcExchangeLine(4, "3817cp1.dat") + lcExchangeLine(4, "3817cp1.dat") +
		// A pair and two right legs without a left one, and only a left one.
		lcExchangeLine(1, "3816bp1.dat") + lcExchangeLine(1, "3816cp1.dat") + lcExchangeLine(1, "3816cp1.dat") + lcExchangeLine(1, "3817cp1.dat") + lcExchangeLine(2, "3817cp1.dat") +
		// The hips have legs already.
		lcExchangeLine(4, "3815c01p1.dat") +
		// Pairs in submodels.
		lcExchangeLine(14, "sub.ldr") + lcExchangeLine(14, "sub.ldr") + lcExchangeLine(14, "37366p1.dat") + lcExchangeLine(14, "37366p1.dat") +
		// Other parts are not pairs.
		lcExchangeLine(4, "1l.dat") + lcExchangeLine(4, "1r.dat") +
		"0 FILE sub.ldr\n" + lcExchangeLine(16, "37365p1.dat"), Files));

	const QByteArray Expected = "<INVENTORY>\n" +
		lcMakeWantedItem("1", 2, 5) +
		lcMakeWantedItem("970c00pb01", 3, 5) +
		lcMakeWantedItem("970c00pb01", 1, 6) +
		lcMakeWantedItem("970c00pb01", 3, 7) +
		lcMakeWantedItem("970cm00pb1", 2, 3) +
		"</INVENTORY>\n";

	lcCompareWantedLists(Test.Export(), Expected);

	const lcModel* const Model = Test.Current->GetMainModel();
	const lcBrickLinkReport Report = lcCheckBrickLink(Model);

	QCOMPARE(lcGetWantedIssues(Report, Model), QStringList({
		"helper 3817cp1.dat 2 x1 [9] []",
		"helper 3816cp1.dat 1 x1 [6,7] []",
		"helper 3816bp1.dat 1 x1 [5] []" }));
}

// Parts with numbers that nothing confirms are normal and must not look like mistakes.
void lcExchangeTests::BrickLinkCheckOrdinaryModel()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat") + lcExchangeLine(1, "3001.dat") + lcExchangeLine(14, "3626bp01.dat")));

	const lcBrickLinkReport Report = lcCheckBrickLink(Test.Current->GetMainModel());

	QVERIFY(Report.Issues.empty());
	QVERIFY(!Report.HasWarnings());
	QCOMPARE(static_cast<int>(Report.Items.size()), 3);
	QCOMPARE(Report.Unconfirmed, 2);
}

void lcExchangeTests::BrickLinkTools()
{
	lcExchangeTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" +
		lcExchangeLine(4, "3001.dat") + lcExchangeLine(353, "3001.dat") + lcExchangeLine(353, "wall.ldr") + lcExchangeLine(1, "missing.dat") + lcExchangeLine(2, "drawn.ldr") +
		"0 FILE wall.ldr\n" + lcExchangeLine(16, "3001.dat") +
		"0 FILE drawn.ldr\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Test.Current->GetMainModel()->GetPieces();
	const auto GetIds = [&Pieces](size_t Index) { return QJsonArray{ static_cast<double>(Pieces[Index]->GetId()) }; };

	QVERIFY(!Test.Call("get_parts_list", {}).Data.toObject().contains("wanted_list"));

	const lcMcpToolResult Checked = Test.Call("get_parts_list", { { "check", true } });
	QVERIFY2(Checked.Ok, qPrintable(Checked.Text));

	const QJsonObject WantedList = Checked.Data.toObject()["wanted_list"].toObject();
	const QJsonArray Issues = WantedList["issues"].toArray();

	QCOMPARE(WantedList["lots"].toInt(), 2);
	QCOMPARE(WantedList["unconfirmed_ids"].toInt(), 2);
	QCOMPARE(WantedList["color_history_checked"], QJsonValue(false));
	QCOMPARE(WantedList["issue_count"].toInt(), 3);
	QCOMPARE(Issues.size(), 3);
	QCOMPARE(Issues[0].toObject()["type"].toString(), QString("missing_part"));
	QCOMPARE(Issues[0].toObject()["level"].toString(), QString("error"));
	QCOMPARE(Issues[0].toObject()["pieces"].toArray(), GetIds(3));
	QCOMPARE(Issues[1].toObject()["type"].toString(), QString("custom_part"));
	QCOMPARE(Issues[1].toObject()["part"].toString(), QString("drawn.ldr"));
	QCOMPARE(Issues[2].toObject()["type"].toString(), QString("no_color"));
	QCOMPARE(Issues[2].toObject()["level"].toString(), QString("warning"));
	QCOMPARE(Issues[2].toObject()["color"].toInt(), 353);
	QCOMPARE(Issues[2].toObject()["count"].toInt(), 2);
	QCOMPARE(Issues[2].toObject()["pieces"].toArray(), GetIds(1));
	QCOMPARE(Issues[2].toObject()["submodels"].toArray(), GetIds(2));
	QVERIFY2(Checked.Text.contains("warning no_color: 3001.dat | 353 "), qPrintable(Checked.Text));
	MCP_ERROR(Test.Call("get_parts_list", { { "check", true }, { "step", 1 } }), "leave out step");
}

// The export only works with a window, which uses the built-in library.
void lcExchangeTests::BrickLinkExportTool()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat") + lcExchangeLine(353, "3001.dat") + lcExchangeLine(4, "missing.dat")));

	const QString FileName = Test.FilePath("list.xml");
	const QJsonObject Arguments{ { "format", "bricklink" }, { "path", FileName } };
	const lcMcpToolResult Exported = Test.Call("export", Arguments);

	// The file only has the parts that can be ordered, and the result says what is wrong with it.
	QVERIFY2(Exported.Ok, qPrintable(Exported.Text));
	QCOMPARE(Exported.Data.toObject()["files"].toArray(), QJsonArray{ FileName });
	QCOMPARE(Exported.Data.toObject()["wanted_list"], Test.Call("get_parts_list", { { "check", true } }).Data.toObject()["wanted_list"]);
	QCOMPARE(Exported.Data.toObject()["wanted_list"].toObject()["issue_count"].toInt(), 2);
	lcCompareWantedLists(lcReadExchangeFile(FileName), "<INVENTORY>\n" + lcMakeWantedItem("3001", 1, 0) + lcMakeWantedItem("3001", 1, 5) + "</INVENTORY>\n");

	MCP_ERROR(Test.Call("export", Arguments), "already exists");
	MCP_ERROR(Test.Call("export", { { "format", "bricklink" }, { "path", Test.FilePath("list.bricklink") } }), "must have the extension .xml");
	MCP_ERROR(Test.Call("export", { { "format", "bricklink" }, { "path", "list.xml" } }), "not an absolute path");

	QJsonObject Overwrite = Arguments;
	Overwrite["overwrite"] = true;
	MCP_VERIFY(Test.Call("export", Overwrite));

	// The file that exists stays if there is nothing to write.
	const QByteArray Contents = lcReadExchangeFile(FileName);
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Test.GetIds()[0], Test.GetIds()[1] } } } }));
	MCP_ERROR(Test.Call("export", Overwrite), "Nothing to export");
	QVERIFY(!Contents.isEmpty());
	QCOMPARE(lcReadExchangeFile(FileName), Contents);
}

// Models with many different problems don't fill the memory of a client.
void lcExchangeTests::BrickLinkToolsLimits()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();
	QByteArray LDraw;

	for (int PartIndex = 0; PartIndex < LC_MCP_MAX_ISSUES + 1; PartIndex++)
	{
		const QByteArray Name = 'u' + QByteArray::number(1000 + PartIndex) + ".dat";

		Files["parts/" + Name] = lcMakeExchangePart("Part");

		for (int PieceIndex = 0; PieceIndex < (PartIndex ? 1 : LC_MCP_MAX_ISSUE_PIECES + 1); PieceIndex++)
			LDraw += lcExchangeLine(4, Name);
	}

	lcExchangeTestProject Test;
	QVERIFY(Test.Load(LDraw, Files));

	const lcMcpToolResult Result = Test.Call("get_parts_list", { { "check", true } });
	const QJsonObject WantedList = Result.Data.toObject()["wanted_list"].toObject();
	const QJsonArray Issues = WantedList["issues"].toArray();

	QCOMPARE(WantedList["issue_count"].toInt(), LC_MCP_MAX_ISSUES + 1);
	QCOMPARE(Issues.size(), LC_MCP_MAX_ISSUES);
	QCOMPARE(Issues[0].toObject()["pieces"].toArray().size(), LC_MCP_MAX_ISSUE_PIECES);
	QCOMPARE(Issues[0].toObject()["pieces_count"].toInt(), LC_MCP_MAX_ISSUE_PIECES + 1);
	QVERIFY(!Issues[1].toObject().contains("pieces_count"));
	QVERIFY(Result.Text.contains(" and 1 more"));
}

void lcExchangeTests::BrickLinkDialog()
{
	lcExchangeTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" +
		lcExchangeLine(4, "3001.dat") + lcExchangeLine(353, "3001.dat") + lcExchangeLine(353, "wall.ldr") + lcExchangeLine(1, "missing.dat") +
		"0 FILE wall.ldr\n" + lcExchangeLine(16, "3001.dat")));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Test.Current->GetMainModel()->GetPieces();
	const lcBrickLinkReport Report = lcCheckBrickLink(Test.Current->GetMainModel());
	lcBrickLinkDialog Dialog(nullptr, Report);
	QTreeWidget* const Tree = Dialog.findChild<QTreeWidget*>("issues");

	const auto IsSelected = [&Dialog, &Pieces](std::vector<size_t> Indices)
	{
		std::set<lcObjectId> Expected;

		for (const size_t Index : Indices)
			Expected.insert(Pieces[Index]->GetId());

		const std::vector<lcObjectId> Selected = Dialog.GetSelectedPieces();

		return std::set<lcObjectId>(Selected.begin(), Selected.end()) == Expected;
	};

	QVERIFY(Tree);
	QCOMPARE(Tree->topLevelItemCount(), 2);
	QCOMPARE(Tree->topLevelItem(1)->childCount(), 1);
	QCOMPARE(Tree->topLevelItem(1)->child(0)->text(2), QString("2"));

	// All pieces with problems without a selection, and a submodel for the ones inside of it.
	QVERIFY(IsSelected({ 1, 2, 3 }));
	Tree->topLevelItem(0)->child(0)->setSelected(true);
	QVERIFY(IsSelected({ 3 }));
	Tree->clearSelection();
	Tree->topLevelItem(1)->setSelected(true);
	QVERIFY(IsSelected({ 1, 2 }));
}

static bool lcOpenTestArchive(lcZipFile& Archive, const QByteArray& Data, quint64 MaxFiles = std::numeric_limits<quint64>::max())
{
	std::unique_ptr<lcMemFile> File = std::make_unique<lcMemFile>();

	File->WriteBuffer(Data.constData(), Data.size());

	return Archive.OpenRead(std::move(File), MaxFiles);
}

// The number of files in an archive is not used before it was checked.
void lcExchangeTests::ZipFileCount()
{
	const auto MakeZip64 = [](quint64 Count, quint64 Size, quint64 Offset)
	{
		QByteArray Zip;
		QDataStream Stream(&Zip, QIODevice::WriteOnly);

		Stream.setByteOrder(QDataStream::LittleEndian);
		Stream << quint64(0) << quint64(0); // The record can't be at the start of the file.
		Stream << quint32(0x06064b50) << quint64(44) << quint16(45) << quint16(45) << quint32(0) << quint32(0) << Count << Count << Size << Offset;
		Stream << quint32(0x07064b50) << quint32(0) << quint64(16) << quint32(0);
		Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(0xffff) << quint16(0xffff) << quint32(0xffffffff) << quint32(0xffffffff) << quint16(0);

		return Zip;
	};

	for (const quint64 Count : { quint64(1), quint64(1) << 32, quint64(1) << 61, std::numeric_limits<quint64>::max() })
	{
		lcZipFile Archive;
		QVERIFY(!lcOpenTestArchive(Archive, MakeZip64(Count, 0, 0)));
		QCOMPARE(Archive.GetOpenError(), lcZipFileError::Damaged);
	}

	// The end of this directory is before its start.
	lcZipFile Overflow;
	QVERIFY(!lcOpenTestArchive(Overflow, MakeZip64(quint64(1) << 50, std::numeric_limits<quint64>::max() - 15, 16)));

	const QByteArray Valid = lcCreateTestArchive(std::map<QByteArray, QByteArray>{ { "a", "1" }, { "b", "2" } });
	QByteArray Wrong = Valid;
	Wrong[Valid.size() - 14] = Wrong[Valid.size() - 12] = char(0xff);

	lcZipFile Archive;
	QVERIFY(lcOpenTestArchive(Archive, Valid, 2));
	QCOMPARE(Archive.GetOpenError(), lcZipFileError::None);
	QVERIFY(!lcOpenTestArchive(Archive, Valid, 1));
	QCOMPARE(Archive.GetOpenError(), lcZipFileError::TooLarge);
	QVERIFY(!lcOpenTestArchive(Archive, Wrong));
	QCOMPARE(Archive.GetOpenError(), lcZipFileError::Damaged);
	QVERIFY(!lcOpenTestArchive(Archive, "Not an archive"));
	QCOMPARE(Archive.GetOpenError(), lcZipFileError::Damaged);
}

// Archives with more than 65535 files have another end. Programs write 1 for the number of disks there, as the specification says, but a few write 0.
void lcExchangeTests::ZipFile64()
{
	constexpr int EndSize = 22;
	const QByteArray Files = lcCreateTestArchive(std::map<QByteArray, QByteArray>{ { "a.txt", "12345" }, { "b.txt", "2" } });
	const QByteArray End = Files.right(EndSize);
	quint32 Size, Offset;
	QDataStream Reader(End);

	Reader.setByteOrder(QDataStream::LittleEndian);
	Reader.skipRawData(12);
	Reader >> Size >> Offset;

	for (const quint32 DiskCount : { 0, 1, 2 })
	{
		QByteArray Zip = Files.left(Files.size() - EndSize);
		const quint64 EndOffset = static_cast<quint64>(Zip.size());
		QByteArray End64;
		QDataStream Stream(&End64, QIODevice::WriteOnly);

		Stream.setByteOrder(QDataStream::LittleEndian);
		Stream << quint32(0x06064b50) << quint64(44) << quint16(45) << quint16(45) << quint32(0) << quint32(0) << quint64(2) << quint64(2) << quint64(Size) << quint64(Offset);
		Stream << quint32(0x07064b50) << quint32(0) << EndOffset << DiskCount;
		Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(0xffff) << quint16(0xffff) << quint32(0xffffffff) << quint32(0xffffffff) << quint16(0);

		lcZipFile Archive;
		lcMemFile File;

		QCOMPARE(lcOpenTestArchive(Archive, Zip + End64), DiskCount < 2);

		if (DiskCount < 2)
		{
			QVERIFY(Archive.ExtractFile("a.txt", File));
			QCOMPARE(QByteArray(reinterpret_cast<const char*>(File.mBuffer), static_cast<int>(File.GetLength())), QByteArray("12345"));
		}
	}
}

void lcExchangeTests::ZipFileCheck_data()
{
	QTest::addColumn<QByteArray>("Archive");
	QTest::addColumn<int>("Error");
	QTest::addColumn<bool>("Extracted");

	const auto AddRow = [](const char* Name, const lcTestArchiveFile& File, lcZipFileError Error, bool Extracted)
	{
		QTest::newRow(Name) << lcCreateTestArchiveFiles(std::vector<lcTestArchiveFile>{ File }) << static_cast<int>(Error) << Extracted;
	};

	const QByteArray Data("some text, some text, some text");

	AddRow("stored", { "a", Data }, lcZipFileError::None, true);
	AddRow("deflated", { "a", Data, true }, lcZipFileError::None, true);
	AddRow("empty", { "a", "" }, lcZipFileError::None, true);
	AddRow("zeros", { "a", QByteArray(1000000, 0), true }, lcZipFileError::None, true); // Compressed as much as possible.
	AddRow("encrypted stored", { "a", Data, false, 1 }, lcZipFileError::Encrypted, false);
	AddRow("encrypted deflated", { "a", Data, true, 1 }, lcZipFileError::Encrypted, false);
	AddRow("encrypted with AES", { "a", Data, false, 1, 99 }, lcZipFileError::Encrypted, false);
	AddRow("LZMA", { "a", Data, false, 0, 14 }, lcZipFileError::Unsupported, false);
	AddRow("claims 4 GB", { "a", Data, true, 0, std::nullopt, 0xfffffff0 }, lcZipFileError::Damaged, false);
	AddRow("claims 4 GB stored", { "a", Data, false, 0, std::nullopt, 0xfffffff0 }, lcZipFileError::Damaged, false);
	AddRow("above the limit", { "a", QByteArray(2000000, 0), true }, lcZipFileError::TooLarge, true);
	AddRow("wrong checksum", { "a", Data, true, 0, std::nullopt, std::nullopt, 1 }, lcZipFileError::None, false);
}

void lcExchangeTests::ZipFileCheck()
{
	QFETCH(QByteArray, Archive);
	QFETCH(int, Error);
	QFETCH(bool, Extracted);

	lcZipFile ZipFile;
	lcMemFile File;

	QVERIFY(lcOpenTestArchive(ZipFile, Archive));
	QCOMPARE(static_cast<int>(ZipFile.CheckFile(0, 1000000)), Error);
	QCOMPARE(ZipFile.ExtractFile(quint32(0), File), Extracted);

	// A wrong size doesn't take any memory.
	if (Error != static_cast<int>(lcZipFileError::None) && !Extracted)
		QCOMPARE(static_cast<int>(File.GetLength()), 0);
}

void lcExchangeTests::ZipFileEncrypted_data()
{
	QTest::addColumn<QByteArray>("Archive");
	QTest::addColumn<int>("Error");
	QTest::addColumn<bool>("Extracted");

	const QByteArray Data = QByteArray("some text ").repeated(10000);
	const auto AddRow = [](const char* Name, const lcTestArchiveFile& File, lcZipFileError Error, bool Extracted)
	{
		QTest::newRow(Name) << lcCreateTestArchiveFiles({ File }) << static_cast<int>(Error) << Extracted;
	};
	const auto MakeFile = [&Data](bool Deflated, quint16 Flags, const QByteArray& Password)
	{
		lcTestArchiveFile File{ "a", Data, Deflated, Flags };
		File.Password = Password;
		return File;
	};

	AddRow("plain", MakeFile(true, 0, ""), lcZipFileError::None, true); // The password isn't used.
	AddRow("stored", MakeFile(false, 1, "test"), lcZipFileError::None, true);
	AddRow("deflated", MakeFile(true, 1, "test"), lcZipFileError::None, true);
	AddRow("checksum after the data", MakeFile(true, 9, "test"), lcZipFileError::None, true);
	AddRow("strong encryption", MakeFile(true, 0x41, "test"), lcZipFileError::UnsupportedEncryption, false);

	lcTestArchiveFile Aes = MakeFile(false, 1, "test");
	Aes.Method = 99;
	AddRow("AES", Aes, lcZipFileError::UnsupportedEncryption, false);

	lcTestArchiveFile Large = MakeFile(true, 1, "test");
	Large.Size = 0xfffffff0;
	AddRow("claims 4 GB", Large, lcZipFileError::Damaged, false);

	AddRow("no header", { "a", "short", false, 1 }, lcZipFileError::Damaged, false);

	lcTestArchiveFile Damaged = MakeFile(true, 1, "test");
	Damaged.Crc = 0;
	AddRow("wrong checksum", Damaged, lcZipFileError::None, false);

}

// Only one byte of the header is compared, so some wrong passwords are only found by the decompression or the checksum.
void lcExchangeTests::ZipFileWrongPassword()
{
	const QByteArray Data = QByteArray("some text ").repeated(1000);
	int PassedHeader = 0;

	for (const bool Deflated : { false, true })
	{
		lcTestArchiveFile ArchiveFile{ "a", Data, Deflated, 1 };
		ArchiveFile.Password = "test";

		const QByteArray Archive = lcCreateTestArchiveFiles({ ArchiveFile });

		for (int Index = 0; Index < 3000; Index++)
		{
			lcZipFile ZipFile;
			lcMemFile File;

			QVERIFY(lcOpenTestArchive(ZipFile, Archive));
			ZipFile.SetPassword(QByteArray::number(Index));
			QVERIFY(!ZipFile.ExtractFile(quint32(0), File));
			QVERIFY(File.GetLength() <= static_cast<size_t>(Data.size()));
			PassedHeader += File.GetLength() != 0;
		}
	}

	QVERIFY(PassedHeader);
}

void lcExchangeTests::ZipFileEncrypted()
{
	QFETCH(QByteArray, Archive);
	QFETCH(int, Error);
	QFETCH(bool, Extracted);

	lcZipFile ZipFile;
	lcMemFile File;

	QVERIFY(lcOpenTestArchive(ZipFile, Archive));
	ZipFile.SetPassword("test");
	QCOMPARE(static_cast<int>(ZipFile.CheckFile(0)), Error);
	QCOMPARE(ZipFile.ExtractFile(quint32(0), File), Extracted);
	QVERIFY(File.GetLength() <= 100000);

	if (Extracted)
		QCOMPARE(QByteArray(reinterpret_cast<const char*>(File.mBuffer), static_cast<int>(File.GetLength())), QByteArray("some text ").repeated(10000));
}

// An archive of another program, because the other tests would not find a mistake that they have in common with LeoCAD.
void lcExchangeTests::ZipFileEncryptedInfoZip()
{
	const QByteArray Archive = QByteArray::fromBase64("UEsDBBQACQAIAFugml1bh52rKQAAAC0AAAAFAAAAYS50eHQ9KY+VUSYyBCHhy+wfCGlDMX3CGXMR16i3qK3+WSsdT2skg7kFY5ozlVBLBwhbh52rKQAAAC0AAABQSwECHgMUAAkACABboJpdW4edqykAAAAtAAAABQAAAAAAAAABAAAAtIEAAAAAYS50eHRQSwUGAAAAAAEAAQAzAAAAXAAAAAAA");
	lcZipFile ZipFile;
	lcMemFile File;

	QVERIFY(lcOpenTestArchive(ZipFile, Archive));
	QCOMPARE(ZipFile.CheckFile(0), lcZipFileError::Encrypted);
	QVERIFY(!ZipFile.ExtractFile("a.txt", File));
	ZipFile.SetPassword("other");
	QVERIFY(!ZipFile.ExtractFile("a.txt", File));
	ZipFile.SetPassword("test");
	QVERIFY(ZipFile.ExtractFile("a.txt", File));
	QCOMPARE(QByteArray(reinterpret_cast<const char*>(File.mBuffer), static_cast<int>(File.GetLength())), QByteArray("Encrypted by Info-ZIP, Encrypted by Info-ZIP\n"));
}

static lcResult<lcStudioDocument> lcReadStudioArchive(const QByteArray& Archive)
{
	std::unique_ptr<lcMemFile> File = std::make_unique<lcMemFile>();

	File->WriteBuffer(Archive.constData(), Archive.size());

	return lcReadStudioFile(std::move(File), "house.ldr");
}

static lcResult<lcStudioDocument> lcReadStudioFiles(const std::map<QByteArray, QByteArray>& Files)
{
	return lcReadStudioArchive(lcCreateTestArchive(Files));
}

static QStringList lcGetStudioModels(const lcStudioDocument& Document)
{
	QStringList Names;

	for (const auto& Model : Document.Models)
		Names.append(Model.first);

	return Names;
}

void lcExchangeTests::StudioDocument()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	// A single model without a name.
	const QByteArray Text = lcExchangeLine(4, "3001.dat") + "0 STEP\n" + lcExchangeLine(4, "3001.dat");
	const QByteArray Expected = QByteArray(Text).replace("\n", "\r\n");
	const lcResult<lcStudioDocument> Single = lcReadStudioFiles({ { "MODEL.LDR", "\xef\xbb\xbf" + Text } });

	QVERIFY2(Single, Single ? "" : qPrintable(Single.error()));
	QCOMPARE(lcGetStudioModels(Single.value()), QStringList({ "house.ldr" }));
	QCOMPARE(Single.value().Models[0].second, Expected);
	QVERIFY(Single.value().Report.GetWarnings().isEmpty());

	// Submodels are in the same file. The files that only Studio uses are listed.
	const lcResult<lcStudioDocument> Several = lcReadStudioFiles({
		{ "model.ldr", "0 Comment\r\n0 FILE main model.ldr\r\n" + lcExchangeLine(4, "Sub Model.ldr") + "0 NOFILE\r\nignored\r\n0 FILE Sub Model.ldr\r\n" + Text +
			"0 FILE Sub Model.ldr\r\n0 FILE \r\n0 !DATA picture.png\r\n0 !: iVBORw0K\r\n" },
		{ "thumbnail.png", "1" }, { "model.ins", "2" }, { "Folder/", "" }, { "CustomParts/parts/unused.dat", "0 Unused" } });

	QVERIFY2(Several, Several ? "" : qPrintable(Several.error()));

	const lcStudioImportReport& Report = Several.value().Report;
	QCOMPARE(lcGetStudioModels(Several.value()), QStringList({ "main model.ldr", "Sub Model.ldr" }));
	QCOMPARE(Several.value().Models[1].second, Expected);
	QCOMPARE(Report.SkippedBlocks, QStringList({ "picture.png", "Sub Model.ldr" }));
	QCOMPARE(Report.SkippedEntries, QStringList({ "CustomParts/parts/unused.dat", "model.ins", "thumbnail.png" }));
	QCOMPARE(Report.SkippedEntryCount, 3);
	QCOMPARE(Report.LostEntries, QStringList({ "CustomParts/parts/unused.dat", "model.ins" })); // Not the picture, which all files have.
	QVERIFY(Report.UnknownParts.isEmpty() && Report.UnknownColors.isEmpty() && Report.CustomParts.isEmpty());
	QCOMPARE(static_cast<int>(Report.GetWarnings().size()), 2);

	// Pieces before the first name are a model, too.
	const lcResult<lcStudioDocument> Unnamed = lcReadStudioFiles({ { "model.ldr", Text + "0 FILE a.ldr\n" + Text } });
	QVERIFY(Unnamed);
	QCOMPARE(lcGetStudioModels(Unnamed.value()), QStringList({ "house.ldr", "a.ldr" }));
	QCOMPARE(Unnamed.value().Models[0].second, Expected);
}

// Names in the archive that could be paths are never used.
void lcExchangeTests::StudioNames()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QByteArray Part = lcMakeExchangePart("Custom");
	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({
		{ "model.ldr", lcExchangeLine(4, "..\\..\\up.dat") + lcExchangeLine(4, "a/../../up2.dat") + lcExchangeLine(4, "C:\\x.dat") + lcExchangeLine(4, "/etc/root.dat") },
		{ "CustomParts/parts/../../up.dat", Part }, { "CustomParts/parts/a/../../up2.dat", Part }, { "../../model.ldr", Part }, { "/model.ldr", Part }, { "C:\\model.ldr", Part },
		{ "CustomParts/parts/C:/x.dat", Part }, { "CustomParts/parts//etc/root.dat", Part } });

	QVERIFY2(Document, Document ? "" : qPrintable(Document.error()));
	QCOMPARE(Document.value().Report.UnknownParts.size(), 3);
	QVERIFY(!Document.value().Report.CustomParts.contains("up.dat"));

	// A folder with an empty name is not a path to the root of a disk, and becomes an ordinary name.
	QCOMPARE(Document.value().Report.CustomParts, QStringList({ "-etc-root.dat" }));

	for (const QString& Name : lcGetStudioModels(Document.value()))
		QVERIFY(!Name.contains('/') && !Name.contains('\\') && !Name.contains(".."));

	QVERIFY(!lcReadStudioFiles({ { "../model.ldr", Part } }));
	QVERIFY(!lcReadStudioFiles({ { "/model.ldr", Part } }));
}

// Studio writes names without an extension, and uses them in lower case.
void lcExchangeTests::StudioModelNames()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({
		{ "model.ldr", "0 FILE House.io\r\n0 CustomBrick\r\n" + lcExchangeLine(16, "upper section") + lcExchangeLine(16, "3815c01.dat copy") + lcExchangeLine(16, "wall.ldr") + lcExchangeLine(16, "wall") + "0 NOFILE\r\n"
			"0 FILE Upper Section\r\n0 NOFILE\r\n0 FILE 3815c01.dat Copy\r\n0 NOFILE\r\n0 FILE Wall\r\n0 NOFILE\r\n0 FILE Wall.ldr\r\n0 NOFILE\r\n" },
		{ ".info", "\xef\xbb\xbf{ \"version\": \"2.24.9_1\\r\", \"total_parts\": 36 }" } });

	QVERIFY2(Document, Document ? "" : qPrintable(Document.error()));
	QCOMPARE(lcGetStudioModels(Document.value()), QStringList({ "House.ldr", "Upper Section.ldr", "3815c01.dat Copy.ldr", "Wall.ldr", "Wall-2.ldr" }));
	QCOMPARE(Document.value().Models[0].second, "0 CustomBrick\r\n" + QByteArray(lcExchangeLine(16, "Upper Section.ldr") + lcExchangeLine(16, "3815c01.dat Copy.ldr") + lcExchangeLine(16, "Wall-2.ldr") + lcExchangeLine(16, "Wall.ldr")).replace("\n", "\r\n"));
	QCOMPARE(Document.value().Report.StudioVersion, QString("2.24.9_1"));
	QCOMPARE(Document.value().Report.RenamedModels, QStringList({ "Wall.ldr = Wall-2.ldr" }));
	QCOMPARE(static_cast<int>(Document.value().Report.GetWarnings().size()), 1);

	// The name of the file can be the one of a submodel.
	std::unique_ptr<lcMemFile> File = std::make_unique<lcMemFile>();
	const QByteArray Archive = lcCreateTestArchive({ { "model.ldr", "0 FILE a\n" + lcExchangeLine(16, "house") + "0 FILE house\n" + lcExchangeLine(16, "3001.dat") } });
	File->WriteBuffer(Archive.constData(), Archive.size());
	const lcResult<lcStudioDocument> Renamed = lcReadStudioFile(std::move(File), "house.ldr", true);
	QVERIFY(Renamed);
	QCOMPARE(lcGetStudioModels(Renamed.value()), QStringList({ "house.ldr", "house-2.ldr" }));
	QVERIFY(Renamed.value().Models[0].second.endsWith(" house-2.ldr\r\n"));

	const lcResult<lcStudioDocument> NoVersion = lcReadStudioFiles({ { "model.ldr", "0 Test\n" }, { ".info", "[ 1, " } });
	QVERIFY(NoVersion);
	QVERIFY(NoVersion.value().Report.StudioVersion.isEmpty());
}

// Models without parts stay, so that the main model is always the first one.
void lcExchangeTests::StudioEmptyModels()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const lcResult<lcStudioDocument> Main = lcReadStudioFiles({ { "model.ldr", "0 Comment\n0 FILE top.io\n0 Top\n0 STEP\n0 NOFILE\n0 FILE inner\n" + lcExchangeLine(4, "3001.dat") + "0 NOFILE\n0 FILE last\n0 NOFILE\n" } });
	QVERIFY(Main);
	QCOMPARE(lcGetStudioModels(Main.value()), QStringList({ "top.ldr", "inner.ldr", "last.ldr" }));
	QCOMPARE(Main.value().Models[0].second, QByteArray("0 Top\r\n0 STEP\r\n"));

	const lcResult<lcStudioDocument> Several = lcReadStudioFiles({ { "model.ldr", "0 FILE top.io\n0 Top\n0 FILE empty one\n0 FILE inner\n" + lcExchangeLine(4, "3001.dat") } });
	QVERIFY(Several);
	QCOMPARE(lcGetStudioModels(Several.value()), QStringList({ "top.ldr", "empty one.ldr", "inner.ldr" }));
}

void lcExchangeTests::MemoryFile()
{
	lcMemFile File;

	QVERIFY(!File.SetLength(std::numeric_limits<size_t>::max()));
	QVERIFY(!File.SetLength(std::numeric_limits<size_t>::max() / 2));
	QVERIFY(!File.mBuffer);
	QCOMPARE(File.GetLength(), size_t(0));

	QCOMPARE(File.WriteBuffer("12345", 5), size_t(5));
	QVERIFY(!File.SetLength(std::numeric_limits<size_t>::max() / 2));
	QCOMPARE(File.GetLength(), size_t(5));
	QCOMPARE(File.GetPosition(), 5L);

	File.Seek(std::numeric_limits<qint64>::max() / 2, SEEK_SET);
	QVERIFY_EXCEPTION_THROWN(File.WriteBuffer("6", 1), std::bad_alloc);
	QCOMPARE(File.GetLength(), size_t(5));

	char Buffer[5];
	File.Seek(0, SEEK_SET);
	QCOMPARE(File.ReadBuffer(Buffer, 5), size_t(5));
	QCOMPARE(QByteArray(Buffer, 5), QByteArray("12345"));
	QVERIFY(File.SetLength(3));
	QCOMPARE(File.GetLength(), size_t(3));
}

// Limits the memory of the process until it's deleted.
class lcExchangeMemoryLimit
{
public:
	explicit lcExchangeMemoryLimit(quint64 Size)
	{
#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
		QFile File("/proc/self/statm");

		if (getrlimit(RLIMIT_AS, &mOldLimit) || !File.open(QIODevice::ReadOnly))
			return;

		// The memory that earlier tests used can be free but still belong to the process, so take it first.
		constexpr size_t BlockSize = 8 * 1024 * 1024;
		const quint64 UsedSize = File.readAll().split(' ').first().toULongLong() * static_cast<quint64>(sysconf(_SC_PAGESIZE));
		rlimit Limit = mOldLimit;

		mBlocks.reserve(100000);
		Limit.rlim_cur = UsedSize + BlockSize / 2;

		if (setrlimit(RLIMIT_AS, &Limit))
			return;

		while (void* Block = mBlocks.size() < mBlocks.capacity() ? malloc(BlockSize) : nullptr)
			mBlocks.push_back(Block);

		Limit.rlim_cur = UsedSize + Size;
		mValid = setrlimit(RLIMIT_AS, &Limit) == 0;
#else
		Q_UNUSED(Size);
#endif
	}

	~lcExchangeMemoryLimit()
	{
#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
		if (mOldLimit.rlim_max)
			setrlimit(RLIMIT_AS, &mOldLimit);

		for (void* Block : mBlocks)
			free(Block);
#endif
	}

	lcExchangeMemoryLimit(const lcExchangeMemoryLimit&) = delete;
	lcExchangeMemoryLimit& operator=(const lcExchangeMemoryLimit&) = delete;

	bool IsValid() const
	{
		return mValid;
	}

protected:
	bool mValid = false;
#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
	rlimit mOldLimit = {};
	std::vector<void*> mBlocks;
#endif
};

// Files that are too large for the memory are errors.
void lcExchangeTests::ZipFileMemory()
{
	const QByteArray Archive = lcCreateTestArchiveFiles({ lcTestArchiveFile{ "model.ldr", QByteArray(100 * 1024 * 1024, '\n') } });
	std::unique_ptr<lcMemFile> StudioContents = std::make_unique<lcMemFile>();
	lcZipFile ZipFile;
	lcMemFile File;

	StudioContents->WriteBuffer(Archive.constData(), Archive.size());
	QVERIFY(lcOpenTestArchive(ZipFile, Archive));

	bool Extracted = true;
	QString Error;

	{
		const lcExchangeMemoryLimit Limit(60 * 1024 * 1024);

		if (!Limit.IsValid())
			QSKIP("The memory can't be limited on this system.");

		Extracted = ZipFile.ExtractFile(quint32(0), File);

		if (const lcResult<lcStudioDocument> Document = lcReadStudioFile(std::move(StudioContents), "Main.ldr"); !Document)
			Error = Document.error();
	}

	QVERIFY(!Extracted);
	QVERIFY2(Error.contains("not enough memory"), qPrintable(Error));
	QVERIFY(ZipFile.ExtractFile(quint32(0), File));
}

// A file that needs more memory than there is doesn't stop the program, and the project can be used for another file.
void lcExchangeTests::StudioMemory()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QString LargeName = Test.Directory.filePath("large.io"), SmallName = Test.Directory.filePath("small.io");
	const QByteArray Part = lcExchangeLine(4, "3001.dat");

	for (const auto& [FileName, Text] : { std::make_pair(LargeName, QByteArray(100 * 1024 * 1024, ' ') + Part), std::make_pair(SmallName, Part) })
	{
		QFile File(FileName);
		const QByteArray Archive = lcCreateTestArchiveFiles({ lcTestArchiveFile{ "model.ldr", Text, true } });

		QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Archive) == Archive.size());
	}

	Project Studio;
	lcResult<void> Result;

	// The file fits, but not the text for the project.
	{
		const lcExchangeMemoryLimit Limit(150 * 1024 * 1024);

		if (!Limit.IsValid())
			QSKIP("The memory can't be limited on this system.");

		Result = Studio.Load(LargeName);
	}

	QVERIFY(!Result);
	QVERIFY2(Result.error().contains(LargeName) && Result.error().contains("not enough memory"), qPrintable(Result.error()));

	QVERIFY(Studio.Load(SmallName));
	QCOMPARE(static_cast<int>(Studio.GetMainModel()->GetPieces().size()), 1);
}

// Commands are found with any number of spaces and with all kinds that LeoCAD knows.
void lcExchangeTests::StudioCommands()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QByteArray Spaces(2000, ' '), WideSpaces = QByteArray("\xe2\x80\x83").repeated(500), NoBreakSpace("\xc2\xa0");
	const QByteArray Text = "0 Name\n0" + Spaces + "!LEOCAD MODEL ASSET_SOURCE DIRECTORY /tmp\n0 !LEOCAD" + Spaces + "MODEL ASSET_SOURCE DIRECTORY /tmp\n0 !LEOCAD MODEL\t \t" + WideSpaces + "ASSET_SOURCE DIRECTORY /tmp\n" +
		"0" + NoBreakSpace + "!LEOCAD" + NoBreakSpace + "MODEL ASSET_SOURCE DIRECTORY /tmp\n0 !LEOCAD POV_RAY " + Spaces + "HEADER_INCLUDE_FILE /etc/hostname\n0" + Spaces + "!TEXMAP START PLANAR 0 0 0 0 0 0 0 0 0 x.png\n" +
		lcExchangeLine(4, "3001.dat") + "0 !LEOCAD MODEL AUTHOR Me\n0 FILE\n0 STEP\n0 \xc3\xa4""FILE x\n" +
		"0" + Spaces + "FILE" + Spaces + "second  one.ldr\n" + lcExchangeLine(4, "3001.dat") + "0" + WideSpaces + "FILE" + NoBreakSpace + "third\n" + lcExchangeLine(4, "3001.dat") + "0 !DATA" + Spaces + "a.png\n0 !: AAAA\n";

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({ { "model.ldr", "0 FILE top\n" + Text } });
	const QByteArray Part = QByteArray(lcExchangeLine(4, "3001.dat")).replace("\n", "\r\n");

	QVERIFY(Document);
	QCOMPARE(lcGetStudioModels(Document.value()), QStringList({ "top.ldr", "second  one.ldr", "third.ldr" }));
	QCOMPARE(Document.value().Models[0].second, "0 Name\r\n" + Part + "0 !LEOCAD MODEL AUTHOR Me\r\n0 STEP\r\n0 \xc3\xa4""FILE x\r\n");
	QCOMPARE(Document.value().Models[1].second, Part);
	QCOMPARE(Document.value().Models[2].second, Part);
	QCOMPARE(Document.value().Report.SkippedBlocks, QStringList({ "a.png" }));
	QCOMPARE(Document.value().Report.SkippedTextureLines, 1);
}

// Names that are only different in upper and lower case are the same in LeoCAD, but not in the file.
void lcExchangeTests::StudioNamesCase()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({ { "model.ldr", "0 FILE top.io\n" + lcExchangeLine(4, "Sub") + lcExchangeLine(4, "sub") + lcExchangeLine(4, "SUB") +
		"0 FILE Sub\n" + lcExchangeLine(4, "3001.dat") + "0 FILE sub\n" + lcExchangeLine(1, "3001.dat") + "0 FILE sub\n" + lcExchangeLine(2, "3001.dat") } });

	QVERIFY(Document);
	QCOMPARE(lcGetStudioModels(Document.value()), QStringList({ "top.ldr", "Sub.ldr", "sub-2.ldr" }));
	QCOMPARE(Document.value().Models[0].second, QByteArray(lcExchangeLine(4, "Sub.ldr") + lcExchangeLine(4, "sub-2.ldr") + lcExchangeLine(4, "Sub.ldr")).replace("\n", "\r\n"));
	QCOMPARE(Document.value().Report.RenamedModels, QStringList({ "sub = sub-2.ldr" }));
	QCOMPARE(Document.value().Report.SkippedBlocks, QStringList({ "sub" }));
}

// LeoCAD finds models by their names in Latin-1, so names in other alphabets must stay different there.
void lcExchangeTests::StudioNamesUnicode()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QString Roof = QString::fromUtf8("\xd0\x9a\xd1\x80\xd1\x8b\xd1\x88\xd0\xb0"), Wall = QString::fromUtf8("\xd0\xa1\xd1\x82\xd0\xb5\xd0\xbd\xd0\xb0"), Door = QString::fromUtf8("T\xc3\xbcr");
	const QByteArray Model = "0 FILE top.io\n" + lcExchangeLine(4, Roof.toUtf8()) + lcExchangeLine(4, Wall.toLower().toUtf8()) + lcExchangeLine(4, Door.toUtf8()) + lcExchangeLine(4, (Roof.mid(1) + "?.ldr").toUtf8()) +
		"0 FILE " + Roof.toUtf8() + "\n" + lcExchangeLine(4, "3001.dat") +
		"0 FILE " + Wall.toUtf8() + "\n" + lcExchangeLine(1, "3001.dat") + lcExchangeLine(1, "2436a.dat") +
		"0 FILE " + Door.toUtf8() + "\n" + lcExchangeLine(4, "3001.dat");
	QFile File(Test.Directory.filePath("house.io"));
	const QByteArray Archive = lcCreateTestArchive({ { "model.ldr", Model } });

	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Archive) == Archive.size());
	File.close();

	Project Studio, Saved;
	const QString SavedName = Test.Directory.filePath("saved.mpd");

	QVERIFY(Studio.Load(File.fileName()));
	QCOMPARE(Studio.GetStudioImportReport()->UnknownParts, QStringList({ Roof.mid(1) + "?.ldr" }));
	QVERIFY(Studio.Save(SavedName));
	QVERIFY(Saved.Load(SavedName));

	for (const Project* Current : { &Studio, &Saved })
	{
		const std::vector<std::unique_ptr<lcModel>>& Models = Current->GetModels();

		QCOMPARE(static_cast<int>(Models.size()), 4);
		QCOMPARE(Models[1]->GetFileName(), Roof + ".ldr");
		QCOMPARE(Models[2]->GetFileName(), Wall + "-2.ldr");
		QCOMPARE(Models[3]->GetFileName(), Door + ".ldr");
		QCOMPARE(static_cast<int>(Models[2]->GetPieces().size()), 2);

		const std::vector<std::unique_ptr<lcPiece>>& Pieces = Models[0]->GetPieces();
		QCOMPARE(static_cast<int>(Pieces.size()), 4);

		for (size_t Index = 0; Index < 3; Index++)
			QVERIFY(Pieces[Index]->mPieceData->IsModel() && Pieces[Index]->mPieceData->GetModel() == Models[Index + 1].get());

		QVERIFY(!Pieces[3]->mPieceData->IsModel());
	}
}

// Many models with the same name for LeoCAD don't take much time, and long names are shortened.
void lcExchangeTests::StudioNamesSame()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	QByteArray Model = "0 FILE top\n" + lcExchangeLine(4, "w1023");

	for (int Index = 0; Index < 1024; Index++)
		Model += "0 FILE w" + QByteArray::number(Index) + "\n0 FILE " + QString(QChar(0x4e00 + Index)).toUtf8() + "\n0 FILE " + QByteArray(300, 'x') + QByteArray::number(Index) + "\n";

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({ { "model.ldr", Model } });
	QVERIFY(Document);
	QCOMPARE(static_cast<int>(Document.value().Models.size()), 3 * 1024 + 1);
	QCOMPARE(Document.value().Models[0].second, QByteArray(lcExchangeLine(4, "w1023.ldr")).replace("\n", "\r\n"));

	std::set<std::string> Names;

	for (const auto& [Name, LDraw] : Document.value().Models)
	{
		QVERIFY(Name.size() < LC_PIECE_NAME_LEN);
		QVERIFY(Names.insert(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData())).second);
	}

	QCOMPARE(static_cast<int>(Document.value().Report.RenamedModels.size()), LC_STUDIO_MAX_LISTED_NAMES);

	// The names of unknown parts need memory, too.
	QByteArray Unknown;

	for (int Index = 0; Index <= LC_STUDIO_MAX_UNKNOWN_PARTS; Index++)
		Unknown += lcExchangeLine(4, "u" + QByteArray::number(Index) + ".dat");

	const lcResult<lcStudioDocument> TooMany = lcReadStudioFiles({ { "model.ldr", Unknown } });
	QVERIFY(!TooMany);
	QVERIFY2(TooMany.error().contains("more than 10000 different parts"), qPrintable(TooMany.error()));
}

// A project that was saved is an ordinary LDraw file, and must not use files of other folders because the original had their names.
void lcExchangeTests::StudioNamesFiles()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));
	QVERIFY(QDir(Test.Directory.path()).mkpath("other") && QDir(Test.Directory.path()).mkpath("project"));

	const QString SecretName = Test.Directory.filePath("other/secret.ldr");
	QFile Secret(SecretName), File(Test.Directory.filePath("project/house.io"));
	const QByteArray Archive = lcCreateTestArchive({ { "model.ldr", lcExchangeLine(4, "../other/secret.ldr") + lcExchangeLine(4, SecretName.toUtf8()) + lcExchangeLine(4, "s\\..\\..\\other\\secret.ldr") +
		lcExchangeLine(4, "C:secret.ldr") + lcExchangeLine(4, "secret.txt") + lcExchangeLine(4, "missing.dat") + lcExchangeLine(4, "s\\3001s01.dat") } });

	QVERIFY(Secret.open(QIODevice::WriteOnly) && Secret.write("0 Secret\n" + lcExchangeLine(4, "3001.dat")) > 0);
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Archive) == Archive.size());
	Secret.close();
	File.close();

	Project Studio, Saved;
	const QString SavedName = Test.Directory.filePath("project/saved.mpd");

	QVERIFY(Studio.Load(File.fileName()));
	QVERIFY(Studio.Save(SavedName));
	QVERIFY(Saved.Load(SavedName));

	const lcStudioImportReport* const Report = Studio.GetStudioImportReport();
	QCOMPARE(static_cast<int>(Report->UnknownParts.size()), 6);
	QCOMPARE(static_cast<int>(Report->RenamedModels.size()), 5);
	QVERIFY2(Report->RenamedModels.contains("../other/secret.ldr = ---other-secret.ldr"), qPrintable(Report->RenamedModels.join(", ")));
	QVERIFY(Report->RenamedModels.contains("C:secret.ldr = C-secret.ldr"));
	QVERIFY(Report->RenamedModels.contains("secret.txt = secret.txt.dat"));

	const QByteArray Text = lcReadExchangeFile(SavedName);
	QVERIFY(!Text.contains("..") && !Text.contains('/') && !Text.contains("C:"));
	QVERIFY(Text.contains(" missing.dat\r\n") && Text.contains(" s\\3001s01.dat\r\n"));

	for (const Project* Current : { &Studio, &Saved })
	{
		QCOMPARE(static_cast<int>(Current->GetMainModel()->GetPieces().size()), 6);

		for (const std::unique_ptr<lcPiece>& Piece : Current->GetMainModel()->GetPieces())
			QVERIFY(!Piece->mPieceData->IsProject());
	}
}

// Printed parts have the numbers of BrickLink, and the shapes of all parts are in the file.
void lcExchangeTests::StudioUnknownParts()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load("", { { "parts/98138p01.dat", "0 Tile Pattern\n0 !KEYWORDS BrickLink 98138pb174\n" }, { "parts/98138p02.dat", "0 ~Moved to 98138p01\n0 !KEYWORDS BrickLink 98138pb174\n" },
		{ "parts/1a.dat", "0 A\n0 !KEYWORDS BrickLink 77pb1\n" }, { "parts/1b.dat", "0 B\n0 !KEYWORDS BrickLink 77pb1\n" } }));

	const QByteArray Copy = "0 FILE house\n0 IsSubModel True\n" + lcExchangeLine(4, "3001.dat") + "0 FILE 35287.dat\n0 Window\n0 IsSubModel False\n0 PE_TEX_INFO iVBORw0K\n1 -1 0 0 0 1 0 0 0 1 0 0 0 1 s/35287s01.dat\n"
		"4 5 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n4 987654 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n0 NOFILE\n0 FILE s/35287s01.dat\n3 -1 0 0 0 1 0 0 0 0 1\n2 -2 0 0 0 1 0 0\n0 FILE 88pb2.dat\n4 -11 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"
		"0 FILE empty.dat\n0 Nothing\n";
	const QByteArray Model = lcExchangeLine(4, "bl_98138pb174.dat") + lcExchangeLine(4, "77pb1.dat") + lcExchangeLine(47, "35287.dat") + lcExchangeLine(4, "bl_88pb2.dat") + lcExchangeLine(4, "empty.dat") + lcExchangeLine(4, "house.dat");
	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({ { "model.ldr", Model }, { "model2.ldr", Copy } });

	QVERIFY2(Document, Document ? "" : qPrintable(Document.error()));

	const lcStudioImportReport& Report = Document.value().Report;
	QCOMPARE(Report.MatchedParts, QStringList({ "bl_98138pb174.dat = 98138p01.dat" }));
	QCOMPARE(Report.CopiedParts, QStringList({ "35287.dat", "bl_88pb2.dat", "s-35287s01.dat" }));
	QCOMPARE(Report.UnknownParts, QStringList({ "77pb1.dat", "empty.dat", "house.dat" }));
	QCOMPARE(Report.UnknownColors, QStringList({ "BrickLink 987654" }));
	QCOMPARE(Report.SkippedTextures, 1);
	QCOMPARE(Report.SkippedEntryCount, 0);
	QCOMPARE(lcGetStudioModels(Document.value()), QStringList({ "house.ldr", "35287.dat", "bl_88pb2.dat", "s-35287s01.dat" }));
	QCOMPARE(Document.value().Models[1].second, QByteArray("0 Window\r\n0 IsSubModel False\r\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 s-35287s01.dat\r\n4 4 -10 0 -10 10 0 -10 10 0 10 -10 0 10\r\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\r\n"));
	QCOMPARE(Document.value().Models[2].second, QByteArray("4 494 -10 0 -10 10 0 -10 10 0 10 -10 0 10\r\n"));
	QCOMPARE(Document.value().Models[3].second, QByteArray("3 16 0 0 0 1 0 0 0 0 1\r\n2 24 0 0 0 1 0 0\r\n"));

	// The copy has the same parts in the same places, but with the names of BrickLink.
	const lcResult<lcStudioDocument> Names = lcReadStudioFiles({
		{ "model.ldr", "0 FILE a.io\n" + lcExchangeLine(16, "wall") + "0 FILE Wall\n0 STEP\n" + lcExchangeLine(4, "x1.dat") + lcExchangeLine(4, "x2.dat") + lcExchangeLine(4, "x3.dat") + "1 4 5 0 0 1 0 0 0 1 0 0 0 1 x4.dat\n" },
		{ "model2.ldr", "0 FILE a.io\n" + lcExchangeLine(-1, "wall") + "0 FILE wall\n0 IsSubModel True\n" + lcExchangeLine(5, "98138pb174.dat") + lcExchangeLine(5, "1a.dat") + lcExchangeLine(5, "88pb2.dat") + lcExchangeLine(5, "1a.dat") +
			"0 FILE 88pb2.dat\n3 -1 0 0 0 1 0 0 0 0 1\n" } });
	QVERIFY(Names);
	QCOMPARE(Names.value().Report.MatchedParts, QStringList({ "x1.dat = 98138p01.dat", "x2.dat = 1a.dat" }));
	QCOMPARE(Names.value().Report.CopiedParts, QStringList({ "x3.dat" }));
	QCOMPARE(Names.value().Report.UnknownParts, QStringList({ "x4.dat" })); // In another place.

	// The model is complete without the copy, so a damaged one is no error.
	const lcResult<lcStudioDocument> Damaged = lcReadStudioArchive(lcCreateTestArchiveFiles({ { "model.ldr", Model }, { "model2.ldr", Copy, true, 0, std::nullopt, std::nullopt, 1 } }));
	QVERIFY(Damaged);
	QCOMPARE(static_cast<int>(Damaged.value().Report.UnknownParts.size()), 5);
	QCOMPARE(Damaged.value().Report.SkippedEntries, QStringList({ "model2.ldr" }));
}

// Opens all files in a folder and writes what they have to the log.
void lcExchangeTests::StudioSamples()
{
	const QString Path = QFile::decodeName(qgetenv("LEOCAD_TEST_STUDIO_FILES"));
	const QByteArray LibraryPath = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty() || LibraryPath.isEmpty())
		QSKIP("Set LEOCAD_TEST_STUDIO_FILES to a folder with .io files and LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(LibraryPath), false, false));

	QStringList FileNames;

	for (QDirIterator Iterator(Path, { "*.io" }, QDir::Files, QDirIterator::Subdirectories); Iterator.hasNext(); )
		FileNames.append(Iterator.next());

	FileNames.sort();
	QVERIFY(!FileNames.isEmpty());

	for (const QString& FileName : FileNames)
	{
		Project Studio;
		QElapsedTimer Timer;
		Timer.start();

		const lcResult<void> Result = Studio.Load(FileName);
		const long long Time = Timer.elapsed();

		if (!Result)
		{
			qInfo("%s: %s", qPrintable(QFileInfo(FileName).fileName()), qPrintable(Result.error()));
			continue;
		}

		const lcStudioImportReport* const Report = Studio.GetStudioImportReport();
		QVERIFY(Report);

		int PieceCount = 0, PlaceholderCount = 0, StepCount = 0;

		for (const std::unique_ptr<lcModel>& Model : Studio.GetModels())
		{
			StepCount += static_cast<int>(Model->GetLastStep());

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				PieceCount++;
				PlaceholderCount += !Piece->mPieceData->IsLibraryPiece() && !Piece->mPieceData->IsModel() && !Piece->mPieceData->IsProject();
			}
		}

		qInfo("%s: Studio %s, %d models, %d pieces, %d steps, %d placeholders, %lld ms\n  by number: %s\n  copied: %s\n  custom: %s\n  replaced: %s\n  unknown: %s, colors %s\n  skipped: %d textures, %d files: %s",
			qPrintable(QFileInfo(FileName).fileName()), qPrintable(Report->StudioVersion), static_cast<int>(Studio.GetModels().size()), PieceCount, StepCount, PlaceholderCount, Time, qPrintable(Report->MatchedParts.join(", ")),
			qPrintable(Report->CopiedParts.join(", ")), qPrintable(Report->CustomParts.join(", ")), qPrintable(Report->ReplacedCustomParts.join(", ")), qPrintable(Report->UnknownParts.join(", ")),
			qPrintable(Report->UnknownColors.join(", ")), Report->SkippedTextures, Report->SkippedEntryCount, qPrintable(Report->SkippedEntries.join(", ")));

		QVERIFY(PieceCount > 0);
		QCOMPARE(PlaceholderCount > 0, !Report->UnknownParts.isEmpty());
	}
}

void lcExchangeTests::StudioCustomParts()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({
		{ "model.ldr", "0 FILE main.ldr\n" + lcExchangeLine(4, "Fancy.DAT") + lcExchangeLine(4, "fancy.dat") + lcExchangeLine(4, "3001.dat") + lcExchangeLine(4, "nowhere.dat") + lcExchangeLine(9999, "3001.dat") +
			lcExchangeLine(5, "s-inner.dat") + "0 FILE s-inner.dat\n" + lcExchangeLine(16, "3001.dat") },
		{ "customparts/parts/fancy.dat", "\xef\xbb\xbf" "0 FILE fancy.dat\n0 Fancy\n0 PE_TEX_PATH -1\n0 PE_TEX_INFO iVBORw0K\n" + lcExchangeLine(16, "s\\Inner.dat") + "0 FILE other.dat\n0 Other\n" },
		{ "CustomParts/parts/s/inner.dat", "0 ~Inner\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n" + lcExchangeLine(16, "loop.dat") },
		{ "CustomParts/UnOfficial/parts/loop.dat", "0 Loop\n5 24 1 broken\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n" },
		{ "CustomParts/UnOfficial/parts/fancy.dat", "0 Not this one\n" },
		{ "CustomParts/parts/3001.dat", "0 Not this one\n" } });

	QVERIFY2(Document, Document ? "" : qPrintable(Document.error()));

	const lcStudioImportReport& Report = Document.value().Report;
	QCOMPARE(lcGetStudioModels(Document.value()), QStringList({ "main.ldr", "s-inner.dat", "fancy.dat", "s-inner-2.dat", "loop.dat" }));
	QCOMPARE(Report.CustomParts, QStringList({ "fancy.dat", "s-inner-2.dat", "loop.dat" }));
	QCOMPARE(Report.ReplacedCustomParts, QStringList({ "3001.dat" }));
	QCOMPARE(Report.UnknownParts, QStringList({ "nowhere.dat" }));
	QCOMPARE(Report.UnknownColors, QStringList({ "9999" }));
	QCOMPARE(Report.SkippedTextures, 1);
	QCOMPARE(Report.SkippedEntries, QStringList({ "CustomParts/UnOfficial/parts/fancy.dat" }));
	QCOMPARE(Document.value().Models[2].second, QByteArray("0 Fancy\r\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 s-inner-2.dat\r\n"));
	QVERIFY(Document.value().Models[0].second.contains(" fancy.dat\r\n"));
}

void lcExchangeTests::StudioUntrustedLines()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({ { "model.ldr",
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1 /etc/secret.png\n0   !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 0 1 a.png\n0 !: 4 16 0 0 0 1 0 0 1 1 0 0 1 0\n0\t\x80 !TEXMAP END\n"
		"0 !LEOCAD MODEL ASSET_SOURCE FOLDER \"/etc\"\n0 !LEOCAD   MODEL   ASSET_SOURCE FOLDER \"/etc\"\n0 !LEOCAD MODEL NAME Test\n0 // Comment\n" } });

	QVERIFY(Document);
	QCOMPARE(Document.value().Models[0].second, QByteArray("0 !LEOCAD MODEL NAME Test\r\n0 // Comment\r\n"));
	QCOMPARE(Document.value().Report.SkippedTextureLines, 3);
}

static lcTestArchiveFile lcMakeEncryptedFile(const QByteArray& Name, const QByteArray& Data, const QByteArray& Password)
{
	lcTestArchiveFile File{ Name, Data, true, 1 };
	File.Password = Password;

	return File;
}

// Encrypted files give the same result as other ones.
void lcExchangeTests::StudioEncrypted()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QByteArray Text = lcExchangeLine(4, "3001.dat") + lcExchangeLine(4, "custom.dat");
	const lcResult<lcStudioDocument> Encrypted = lcReadStudioArchive(lcCreateTestArchiveFiles({ lcMakeEncryptedFile("model.ldr", Text, "soho0909"), lcMakeEncryptedFile("CustomParts/parts/custom.dat", "0 Custom", "soho0909") }));
	const lcResult<lcStudioDocument> Plain = lcReadStudioFiles({ { "model.ldr", Text }, { "CustomParts/parts/custom.dat", "0 Custom" } });

	QVERIFY2(Encrypted, Encrypted ? "" : qPrintable(Encrypted.error()));
	QVERIFY(Plain);
	QCOMPARE(Encrypted.value().Models, Plain.value().Models);
	QCOMPARE(static_cast<int>(Plain.value().Models.size()), 2);
	QVERIFY(Encrypted.value().Report.SkippedEntries.isEmpty());
}

void lcExchangeTests::StudioErrors_data()
{
	QTest::addColumn<QByteArray>("Archive");
	QTest::addColumn<QString>("Error");

	const QByteArray Text = lcExchangeLine(4, "3001.dat") + lcExchangeLine(4, "custom.dat");
	const auto MakeArchive = [](const std::vector<lcTestArchiveFile>& Files) { return lcCreateTestArchiveFiles(Files); };

	QTest::newRow("no archive") << QByteArray("0 FILE model.ldr\n") << "isn't a BrickLink Studio file";
	QTest::newRow("cut off") << MakeArchive({ { "model.ldr", Text } }).left(100) << "is damaged";
	QTest::newRow("no model") << MakeArchive({ { "other.ldr", Text } }) << "no model.ldr";
	QTest::newRow("AES") << MakeArchive({ { "model.ldr", Text, false, 1, 99 } }) << "encrypted with a method that LeoCAD can't read";
	QTest::newRow("wrong password") << MakeArchive({ lcMakeEncryptedFile("model.ldr", Text, "other") }) << "can't be decrypted";
	QTest::newRow("wrong password of a custom part") << MakeArchive({ lcMakeEncryptedFile("model.ldr", Text, "soho0909"), lcMakeEncryptedFile("CustomParts/parts/custom.dat", Text, "other") }) << "custom.dat' in the file can't be decrypted";
	QTest::newRow("encrypted bomb") << MakeArchive({ lcMakeEncryptedFile("model.ldr", QByteArray(static_cast<int>(LC_STUDIO_MAX_ENTRY_SIZE) + 1, ' '), "soho0909") }) << "larger than the limit of 256 MB";
	QTest::newRow("LZMA") << MakeArchive({ { "model.ldr", Text, false, 0, 14 } }) << "compression method";
	QTest::newRow("claims 4 GB") << MakeArchive({ { "model.ldr", Text, true, 0, std::nullopt, 0xfffffff0 } }) << "damaged";
	QTest::newRow("wrong checksum") << MakeArchive({ { "model.ldr", Text, true, 0, std::nullopt, std::nullopt, 1 } }) << "damaged";
	QTest::newRow("bomb") << MakeArchive({ { "model.ldr", QByteArray(static_cast<int>(LC_STUDIO_MAX_ENTRY_SIZE) + 1, ' '), true } }) << "larger than the limit of 256 MB";
	QTest::newRow("too many files") << MakeArchive(std::vector<lcTestArchiveFile>(LC_STUDIO_MAX_ENTRIES + 1, lcTestArchiveFile{ "model.ldr", "" })) << "more than 10000 entries";
}

void lcExchangeTests::StudioErrors()
{
	QFETCH(QByteArray, Archive);
	QFETCH(QString, Error);

	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const lcResult<lcStudioDocument> Document = lcReadStudioArchive(Archive);

	QVERIFY(!Document);
	QVERIFY2(Document.error().contains(Error), qPrintable(Document.error()));
}

void lcExchangeTests::StudioLimits()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	QByteArray Text;
	std::map<QByteArray, QByteArray> Files;

	for (int PartIndex = 0; PartIndex <= LC_STUDIO_MAX_CUSTOM_PARTS; PartIndex++)
	{
		const QByteArray Name = "custom" + QByteArray::number(PartIndex) + ".dat";

		Text += lcExchangeLine(4, Name);
		Files["CustomParts/parts/" + Name] = "0 Custom";
	}

	Files["model.ldr"] = Text;

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles(Files);
	QVERIFY(!Document);
	QVERIFY2(Document.error().contains("more than 5000 custom parts"), qPrintable(Document.error()));

	// Long lists only have the first names.
	Files.erase("CustomParts/parts/custom0.dat");
	Files.erase("CustomParts/parts/custom1.dat");

	const lcResult<lcStudioDocument> Smaller = lcReadStudioFiles(Files);
	QVERIFY(Smaller);
	QCOMPARE(static_cast<int>(Smaller.value().Models.size()), LC_STUDIO_MAX_CUSTOM_PARTS);
	QCOMPARE(static_cast<int>(Smaller.value().Report.CustomParts.size()), LC_STUDIO_MAX_LISTED_NAMES);
}

void lcExchangeTests::StudioLimitLines_data()
{
	QTest::addColumn<QByteArray>("Text");
	QTest::addColumn<int>("Count");
	QTest::addColumn<QString>("Error");

	QTest::newRow("lines") << QByteArray("0 x\n") << LC_STUDIO_MAX_LINES << "more than 5000000 lines";
	QTest::newRow("parts") << QByteArray(lcExchangeLine(4, "3001.dat")) << LC_STUDIO_MAX_PIECES << "more than 1000000 parts";
	QTest::newRow("cameras") << QByteArray("0 !LEOCAD  CAMERA FOV 45 NAME c\n") << LC_STUDIO_MAX_OBJECTS << "more than 10000 cameras, lights and groups";
	QTest::newRow("lights") << QByteArray("0 !LEOCAD LIGHT TYPE POINT NAME l\n") << LC_STUDIO_MAX_OBJECTS << "more than 10000 cameras, lights and groups";
	QTest::newRow("groups") << QByteArray("0 !LEOCAD GROUP BEGIN g\n") << LC_STUDIO_MAX_OBJECTS << "more than 10000 cameras, lights and groups";
	QTest::newRow("models") << QByteArray("0 FILE a\n3 16\n") << LC_STUDIO_MAX_MODELS << "more than 10000 models";
}

// Files with one more than the limit are refused, and don't take much time.
void lcExchangeTests::StudioLimitLines()
{
	QFETCH(QByteArray, Text);
	QFETCH(int, Count);
	QFETCH(QString, Error);

	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const auto Read = [&Text](int LineCount)
	{
		return lcReadStudioArchive(lcCreateTestArchiveFiles({ lcTestArchiveFile{ "model.ldr", Text.repeated(LineCount), true } }));
	};

	QVERIFY(Read(Count));

	const lcResult<lcStudioDocument> Document = Read(Count + 1);
	QVERIFY(!Document);
	QVERIFY2(Document.error().contains(Error), qPrintable(Document.error()));
}

// A small file can't become a large project by using the same shape with many names.
void lcExchangeTests::StudioSharedShapes()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	QByteArray Model = "0 FILE main\n";
	QByteArray Copy = "0 FILE main\n";

	for (int PartIndex = 0; PartIndex < 100; PartIndex++)
	{
		const QByteArray Place = " " + QByteArray::number(PartIndex) + " 0 0 1 0 0 0 1 0 0 0 1 ";

		Model += "1 4" + Place + "u" + QByteArray::number(PartIndex) + ".dat\n";
		Copy += "1 5" + Place + "big.dat\n";
	}

	Copy += "0 FILE big.dat\n3 0 0 0 0 1 0 0 0 1 0\n";

	const lcResult<lcStudioDocument> Document = lcReadStudioFiles({ { "model.ldr", Model }, { "model2.ldr", Copy } });
	QVERIFY(Document);
	QCOMPARE(lcGetStudioModels(Document.value()), QStringList({ "main.ldr", "u0.dat" }));
	QCOMPARE(Document.value().Models[0].second.count(" u0.dat\r\n"), 100);
	QCOMPARE(Document.value().Report.CopiedParts, QStringList({ "u0.dat" }));

	// The folder can be a part of the name.
	const lcResult<lcStudioDocument> Custom = lcReadStudioFiles({ { "model.ldr", lcExchangeLine(4, "a.dat") + lcExchangeLine(4, "parts/a.dat") + lcExchangeLine(4, "unofficial/parts/b.dat") + lcExchangeLine(4, "b.dat") },
		{ "CustomParts/parts/a.dat", "0 A" }, { "CustomParts/unofficial/parts/b.dat", "0 B" } });
	QVERIFY(Custom);
	QCOMPARE(lcGetStudioModels(Custom.value()), QStringList({ "house.ldr", "a.dat", "unofficial-parts-b.dat" }));
}

#ifdef Q_OS_LINUX

// Returns the most memory in MB that the process had since the last call, or -1 if the system doesn't know it.
static int lcTakePeakMemory()
{
	QFile Status("/proc/self/status"), Reset("/proc/self/clear_refs");
	int Peak = -1;

	if (Status.open(QIODevice::ReadOnly))
		for (const QByteArray& Line : Status.readAll().split('\n'))
			if (Line.startsWith("VmHWM:"))
				Peak = Line.mid(6).simplified().split(' ').front().toInt() / 1024;

	return Reset.open(QIODevice::WriteOnly) && Reset.write("5") == 1 ? Peak : -1;
}

#endif

// Empty lines don't need memory.
void lcExchangeTests::StudioEmptyLines()
{
#ifdef Q_OS_LINUX
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QByteArray Archive = lcCreateTestArchiveFiles({ lcTestArchiveFile{ "model.ldr", lcExchangeLine(4, "unknown.dat") + QByteArray(100 * 1024 * 1024, '\n'), true },
		lcTestArchiveFile{ "model2.ldr", lcExchangeLine(5, "x.dat") + QByteArray(100 * 1024 * 1024, '\n'), true } });

	if (lcTakePeakMemory() == -1)
		QSKIP("The system doesn't tell how much memory is used.");

	const int Before = lcTakePeakMemory();
	const lcResult<lcStudioDocument> Document = lcReadStudioArchive(Archive);
	const int Used = lcTakePeakMemory() - Before;

	QVERIFY(Document);
	QCOMPARE(static_cast<int>(Document.value().Models[0].second.capacity() < 10000), 1);
	QVERIFY2(Used < 800, qPrintable(QString("%1 MB").arg(Used)));
#else
	QSKIP("Only works on Linux.");
#endif
}

void lcExchangeTests::StudioImport()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QByteArray Archive = lcCreateTestArchive({
		{ "model.ldr", "0 FILE main.ldr\n" + lcExchangeLine(4, "wall") + "0 STEP\n" + lcExchangeLine(1, "fancy.dat") + lcExchangeLine(9998, "nowhere.dat") + "0 FILE wall\n" + lcExchangeLine(16, "3001.dat") },
		{ "CustomParts/parts/fancy.dat", "0 Fancy Part\n5 24 1 broken\n" + lcExchangeLine(16, "s\\fancys01.dat") },
		{ "CustomParts/parts/s/fancys01.dat", "0 ~Fancy Part\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n" } });
	const QString FileName = Test.Directory.filePath("house.IO");
	QFile File(FileName);

	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Archive) == Archive.size());
	File.close();

	Project Studio;
	const lcResult<void> Result = Studio.Load(FileName);
	QVERIFY2(Result, Result ? "" : qPrintable(Result.error()));

	// Saving asks for a name, so nothing can replace the original.
	QVERIFY(Studio.GetFileName().isEmpty());
	QVERIFY(Studio.IsModified());
	QCOMPARE(lcReadExchangeFile(FileName), Archive);

	const std::vector<std::unique_ptr<lcModel>>& Models = Studio.GetModels();
	QCOMPARE(static_cast<int>(Models.size()), 4);
	QCOMPARE(Models[0]->GetFileName(), QString("main.ldr"));
	QCOMPARE(static_cast<int>(Models[0]->GetPieces().size()), 3);
	QCOMPARE(static_cast<int>(Models[0]->GetLastStep()), 2);

	const lcPieceData* const Wall = Models[0]->GetPieces()[0]->mPieceData.Get();
	const lcPieceData* const Fancy = Models[0]->GetPieces()[1]->mPieceData.Get();
	QVERIFY(Wall->IsModel() && Wall->GetModel() == Models[1].get());
	QVERIFY(Fancy->IsModel() && Fancy->GetModel() == Models[2].get());
	QVERIFY(!Models[0]->GetPieces()[2]->mPieceData->IsModel());
	QVERIFY(Models[3]->IsInlinePart());

	const lcStudioImportReport* const Report = Studio.GetStudioImportReport();
	QVERIFY(Report);
	QCOMPARE(Report->CustomParts, QStringList({ "fancy.dat", "s-fancys01.dat" }));
	QCOMPARE(Report->UnknownParts, QStringList({ "nowhere.dat" }));
	QCOMPARE(Report->UnknownColors, QStringList({ "9998" }));
	QCOMPARE(Studio.GetLoadWarningDetails().size(), size_t(3));

	// The project is complete without the original.
	const QString SavedName = Test.Directory.filePath("saved.mpd");
	QVERIFY(Studio.Save(SavedName));
	Project Saved;
	QVERIFY(Saved.Load(SavedName));
	QCOMPARE(static_cast<int>(Saved.GetModels().size()), 4);
	QVERIFY(Saved.GetModels()[3]->IsInlinePart());
	QVERIFY(!Saved.GetStudioImportReport());

	Project Missing;
	QVERIFY(!Missing.Load(Test.Directory.filePath("missing.io")));
}

// Files that are next to the original are never read.
void lcExchangeTests::StudioImportBlocksFiles()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(""));

	const QString SecretName = Test.Directory.filePath("secret.ldr");
	const QByteArray Archive = lcCreateTestArchive({ { "model.ldr", lcExchangeLine(4, "secret.ldr") + lcExchangeLine(4, SecretName.toUtf8()) } });
	QFile File(Test.Directory.filePath("house.io")), Secret(SecretName);

	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Archive) == Archive.size());
	QVERIFY(Secret.open(QIODevice::WriteOnly) && Secret.write("0 Secret\n" + lcExchangeLine(4, "3001.dat")) > 0);
	File.close();
	Secret.close();

	Project Studio;
	QVERIFY(Studio.Load(File.fileName()));

	for (const std::unique_ptr<lcPiece>& Piece : Studio.GetMainModel()->GetPieces())
	{
		QVERIFY(!Piece->mPieceData->IsProject());
		QVERIFY(!QByteArray(Piece->mPieceData->m_strDescription).contains("Secret"));
	}
}

void lcExchangeTests::StudioTools()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat")));

	const auto WriteFile = [&Test](const char* FileName, const QByteArray& Data)
	{
		QFile File(Test.FilePath(FileName));
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};

	const QByteArray Archive = lcCreateTestArchive({
		{ "model.ldr", "0 FILE main.ldr\n" + lcExchangeLine(4, "wall.ldr") + lcExchangeLine(1, "fancy.dat") + lcExchangeLine(9997, "nowhere.dat") + "0 FILE wall.ldr\n" + lcExchangeLine(16, "3001.dat") },
		{ "CustomParts/parts/fancy.dat", "0 Fancy Part\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n0 PE_TEX_INFO iVBORw0K\n" },
		{ "thumbnail.png", "1" } });

	QVERIFY(WriteFile("house.io", Archive));
	QVERIFY(WriteFile("noextension.io", lcCreateTestArchive({ { "model.ldr", "0 FILE main.ldr\n" + lcExchangeLine(4, "wall") + "0 FILE wall\n" + lcExchangeLine(16, "3001.dat") } })));
	QVERIFY(WriteFile("damaged.io", Archive.left(200)));

	const auto CheckReport = [](const QJsonObject& Data)
	{
		return Data["imported_from"].toString() == "studio" && Data["skipped"].toObject()["entries"].toArray() == QJsonArray{ "thumbnail.png" } && Data["skipped"].toObject()["entry_count"].toInt() == 1 &&
			Data["skipped"].toObject()["textures"].toInt() == 1 && Data["custom_parts"].toArray() == QJsonArray{ "fancy.dat" } && Data["unknown_parts"].toArray() == QJsonArray{ "nowhere.dat" } &&
			Data["unknown_colors"].toArray() == QJsonArray{ "9997" };
	};

	// Import into the project that is open. The main model has the name of the file.
	const QJsonObject ImportArguments{ { "path", Test.FilePath("house.io") } };
	const lcMcpToolResult Imported = Test.Call("import_models", ImportArguments);
	QVERIFY2(Imported.Ok, qPrintable(Imported.Text));
	QVERIFY2(CheckReport(Imported.Data.toObject()), qPrintable(Imported.Text));
	QCOMPARE(Imported.Data.toObject()["added"].toArray(), QJsonArray({ "house.ldr", "wall.ldr", "fancy.dat" }));
	MCP_ERROR(Test.Call("import_models", ImportArguments), "already exist");

	QJsonObject Replace = ImportArguments;
	Replace["replace"] = true;
	const lcMcpToolResult Replaced = Test.Call("import_models", Replace);
	QVERIFY2(Replaced.Ok, qPrintable(Replaced.Text));
	QCOMPARE(Replaced.Data.toObject()["replaced"].toArray().size(), 3);
	QVERIFY(CheckReport(Replaced.Data.toObject()));

	const lcMcpToolResult NoExtension = Test.Call("import_models", { { "path", Test.FilePath("noextension.io") }, { "replace", true } });
	QVERIFY2(NoExtension.Ok, qPrintable(NoExtension.Text));
	QCOMPARE(NoExtension.Data.toObject()["added"].toArray(), QJsonArray({ "noextension.ldr" }));
	QCOMPARE(NoExtension.Data.toObject()["replaced"].toArray(), QJsonArray({ "wall.ldr" }));
	MCP_ERROR(Test.Call("import_models", { { "path", Test.FilePath("damaged.io") } }), "is damaged");

	// Open it as a project.
	MCP_ERROR(Test.Call("open_project", ImportArguments), "unsaved changes");
	MCP_ERROR(Test.Call("open_project", { { "path", Test.FilePath("damaged.io") }, { "discard_changes", true } }), "is damaged");
	MCP_ERROR(Test.Call("open_project", { { "path", "house.io" } }), "not an absolute path");

	const lcMcpToolResult Opened = Test.Call("open_project", { { "path", Test.FilePath("house.io") }, { "discard_changes", true } });
	QVERIFY2(Opened.Ok, qPrintable(Opened.Text));
	QVERIFY2(CheckReport(Opened.Data.toObject()), qPrintable(Opened.Text));
	QVERIFY(Opened.Data.toObject()["file"].isNull());
	QCOMPARE(Opened.Data.toObject()["modified"], QJsonValue(true));
	QCOMPARE(Opened.Data.toObject()["active_model"].toString(), QString("main.ldr"));
	QCOMPARE(Opened.Data.toObject()["models"].toArray().size(), 3);

	// The format is only for reading.
	MCP_ERROR(Test.Call("save_project"), "never saved");
	MCP_ERROR(Test.Call("save_project", { { "path", Test.FilePath("house.io") }, { "overwrite", true } }), "must have the extension");
	MCP_ERROR(Test.Call("export", { { "format", "ldr" }, { "path", Test.FilePath("copy.io") } }), "must have the extension");
	QCOMPARE(lcReadExchangeFile(Test.FilePath("house.io")), Archive);
	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("house.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("noextension.io") } }));
}

static std::map<QByteArray, QByteArray> lcMakeSetsLibrary()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();

	Files["parts/3626p01.dat"] = lcMakeExchangePart("~Moved to 3626bp01\n0 !KEYWORDS set 4200, set 1066");
	Files["parts/1.dat"] = lcMakeExchangePart("~Moved to 2");
	Files["parts/2.dat"] = lcMakeExchangePart("~Moved to 1");

	return Files;
}

void lcExchangeTests::FindSets()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcExchangeLine(4, "3001.dat") + "0 FILE sub.ldr\n" + lcExchangeLine(4, "3001.dat"), lcMakeSetsLibrary()));

	const auto GetSets = [&Test](const char* Part)
	{
		return lcGetPiecesLibrary()->FindPartSets(Test.Library.Library->FindPieceData(Part, nullptr));
	};

	QCOMPARE(GetSets("3626bp01.dat"), QStringList({ "1066", "1589", "7720" }));
	QCOMPARE(GetSets("3626p01.dat"), QStringList({ "4200", "1066", "1589", "7720" })); // Also the ones of its new number.
	QCOMPARE(GetSets("3001.dat"), QStringList());
	QCOMPARE(GetSets("1.dat"), QStringList());

	const lcMcpToolResult Found = Test.Call("find_sets", { { "part", "3626bp01.dat" }, { "limit", 2 } });
	QVERIFY2(Found.Ok, qPrintable(Found.Text));
	QCOMPARE(Found.Data.toObject(), QJsonObject({ { "part", "3626bp01.dat" }, { "total", 3 }, { "offset", 0 }, { "count", 2 }, { "next_offset", 2 }, { "complete", false }, { "source", "library_keywords" }, { "catalog_date", QJsonValue() },
		{ "sets", QJsonArray{ QJsonObject{ { "set", "1066" } }, QJsonObject{ { "set", "1589" } } } } }));
	QVERIFY2(Found.Text.contains("1 to 2 of 3, use offset 2 to continue: 1066, 1589"), qPrintable(Found.Text));

	const lcMcpToolResult Rest = Test.Call("find_sets", { { "part", "3626bp01.dat" }, { "limit", 2 }, { "offset", 2 } });
	QVERIFY2(Rest.Ok, qPrintable(Rest.Text));
	QCOMPARE(Rest.Data.toObject()["sets"], QJsonValue(QJsonArray{ QJsonObject{ { "set", "7720" } } }));
	QCOMPARE(Rest.Data.toObject()["total"].toInt(), 3);
	QVERIFY(!Rest.Data.toObject().contains("next_offset"));

	const lcMcpToolResult After = Test.Call("find_sets", { { "part", "3626bp01.dat" }, { "offset", 9 } });
	QVERIFY(After.Ok);
	QCOMPARE(After.Data.toObject()["count"].toInt(), 0);
	QVERIFY2(After.Text.contains("No sets at this offset") && !After.Text.contains("has no notes"), qPrintable(After.Text));

	// Nothing is known about ordinary bricks, which must not look like they are in no set.
	const lcMcpToolResult Unknown = Test.Call("find_sets", { { "part", "3001.dat" } });
	QVERIFY(Unknown.Ok);
	QCOMPARE(Unknown.Data.toObject()["total"].toInt(), 0);
	QCOMPARE(Unknown.Data.toObject()["complete"], QJsonValue(false));
	QVERIFY2(Unknown.Text.contains("doesn't mean that there are none"), qPrintable(Unknown.Text));

	MCP_ERROR(Test.Call("find_sets", { { "part", "missing.dat" } }), "Unknown part");
	MCP_ERROR(Test.Call("find_sets", { { "part", "sub.ldr" } }), "not in the parts library");
	MCP_ERROR(Test.Call("find_sets", { { "part", "3001.dat" }, { "limit", 0 } }), "limit");
}

void lcExchangeTests::FindSetsDialog()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat"), lcMakeSetsLibrary()));

	const auto GetNote = [&Test](const char* Part, int Rows)
	{
		lcPartSetsDialog Dialog(nullptr, Test.Library.Library->FindPieceData(Part, nullptr));

		return Dialog.findChild<QListWidget*>("sets")->count() == Rows ? Dialog.findChild<QLabel*>("note")->text() : QString();
	};

	QVERIFY(GetNote("3626bp01.dat", 3).contains("not complete"));
	QVERIFY(GetNote("3001.dat", 0).contains("doesn't mean that there are none"));
}

void lcExchangeTests::BrickLinkExportEmpty()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load("0 Empty\n"));

	const lcResult<void> Result = Test.Current->ExportBrickLink(QString());

	QVERIFY(!Result);
	QCOMPARE(Result.error(), QString("Nothing to export."));
}

void lcExchangeTests::BrickLinkExportError()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat")));

	const lcResult<void> Result = Test.Current->ExportBrickLink(Test.Directory.filePath("missing/wanted.xml"));

	QVERIFY(!Result);
	QVERIFY2(Result.error().contains("wanted.xml"), qPrintable(Result.error()));
}

// Writes what is exported for all parts and colors of a complete library, so that it can be compared with another version.
void lcExchangeTests::BrickLinkLibrary()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(Path), false, false));

	const lcBrickLinkMapping Mapping;
	const std::vector<lcPieceData*> Parts = Library.Library->GetParts();
	QByteArray Results;

	QVERIFY(!Parts.empty());

	const auto AddResult = [&Mapping, &Results](const QByteArray& Name, const lcPieceData* PieceData, int ColorIndex)
	{
		lcPartsList PartsList;
		PartsList[PieceData][ColorIndex] = 1;

		Results += Name + '\t' + lcMakeBrickLinkXml(lcGetBrickLinkItems(PartsList, Mapping)).simplified() + '\n';
	};

	for (const lcPieceData* PieceData : Parts)
		AddResult(PieceData->mFileName, PieceData, lcGetColorIndex(4));

	for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
		AddResult("color " + QByteArray::number(gColorList[ColorIndex].Code), Parts.front(), static_cast<int>(ColorIndex));

	const QByteArray ResultsPath = qgetenv("LEOCAD_TEST_BRICKLINK_RESULTS");

	if (ResultsPath.isEmpty())
		return;

	QFile File(QFile::decodeName(ResultsPath));
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Results) == Results.size());
}

void lcExchangeTests::LibraryKeywords()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcExchangeLine(4, "sub.ldr") + "0 FILE sub.ldr\n" + lcExchangeLine(4, "3001.dat")));

	lcPiecesLibrary* const Library = lcGetPiecesLibrary();
	const lcPieceData* const Head = Library->FindPieceData("3626bp01.dat", nullptr);
	QVERIFY(Head);

	const lcPartKeywords& Keywords = Library->GetPartKeywords(Head);

	QCOMPARE(Keywords.BrickLink, QStringList{ "3626p01" });
	QCOMPARE(Keywords.Rebrickable, QStringList{ "3626bpr0001" });
	QCOMPARE(Keywords.Sets, QStringList({ "1066", "1589", "7720" }));
	QCOMPARE(&Library->GetPartKeywords(Head), &Keywords);

	// Longer than the lines that the file is read with.
	QCOMPARE(Library->GetPartKeywords(Library->FindPieceData("15712.dat", nullptr)).Sets, QStringList{ "4200" });

	QVERIFY(Library->GetPartKeywords(Library->FindPieceData("3001.dat", nullptr)).BrickLink.isEmpty());
	QVERIFY(Library->GetPartKeywords(Library->FindPieceData("sub.ldr", Test.Current.get())).BrickLink.isEmpty());
}

// The example models of the library only have ordinary parts and colors.
void lcExchangeTests::BrickLinkLibraryModels()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(Path), false, false));

	lcZipFile Archive;
	int ModelCount = 0;

	if (!Archive.OpenRead(QFile::decodeName(Path)))
		QSKIP("Only works with a library in an archive.");

	for (quint32 FileIndex = 0; FileIndex < Archive.mFiles.size(); FileIndex++)
	{
		const QString Name = QString::fromLatin1(Archive.mFiles[FileIndex].file_name);

		if (!Name.contains("/models/", Qt::CaseInsensitive) || !(Name.endsWith(".ldr", Qt::CaseInsensitive) || Name.endsWith(".mpd", Qt::CaseInsensitive)))
			continue;

		lcMemFile Contents;
		QVERIFY(Archive.ExtractFile(FileIndex, Contents));

		const QString FileName = Library.Directory.filePath(QFileInfo(Name).fileName());
		QFile File(FileName);
		QVERIFY(File.open(QIODevice::WriteOnly) && File.write(reinterpret_cast<const char*>(Contents.mBuffer), Contents.GetLength()) == static_cast<qint64>(Contents.GetLength()));
		File.close();

		Project Model;
		QVERIFY(Model.Load(FileName));

		const lcBrickLinkReport Report = lcCheckBrickLink(Model.GetMainModel());
		qInfo("%s: %d items, %d unconfirmed, %d issues", qPrintable(Name), static_cast<int>(Report.Items.size()), Report.Unconfirmed, static_cast<int>(Report.Issues.size()));

		QCOMPARE(lcGetWantedIssues(Report, Model.GetMainModel()), QStringList());
		ModelCount++;
	}

	QVERIFY(ModelCount);
}

// Counts the parts of a complete library that have numbers of other catalogs.
void lcExchangeTests::KeywordsLibrary()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(Path), false, false));

	int BrickLinkCount = 0, RebrickableCount = 0, SetCount = 0, PrintedSetCount = 0;
	QElapsedTimer Timer;
	Timer.start();

	for (const lcPieceData* PieceData : Library.Library->GetParts())
	{
		const lcPartKeywords& Keywords = Library.Library->GetPartKeywords(PieceData);

		BrickLinkCount += !Keywords.BrickLink.isEmpty();
		RebrickableCount += !Keywords.Rebrickable.isEmpty();
		SetCount += !Keywords.Sets.isEmpty();
		PrintedSetCount += !Keywords.Sets.isEmpty() && PieceData->IsDecorated();
	}

	qInfo("BrickLink %d, Rebrickable %d, sets %d of which %d are printed or stickers, %lld ms", BrickLinkCount, RebrickableCount, SetCount, PrintedSetCount, static_cast<long long>(Timer.elapsed()));

	const lcPieceData* const Head = Library.Library->FindPieceData("3626bp01.dat", nullptr);
	QVERIFY(Head);
	QCOMPARE(Library.Library->GetPartKeywords(Head).BrickLink, QStringList{ "3626p01" });
	QVERIFY(Library.Library->GetPartKeywords(Head).Sets.contains("1066"));
	QVERIFY(BrickLinkCount > 10000 && RebrickableCount > 8000 && SetCount > 10000);
}
