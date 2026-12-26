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
#include "lc_zipfile.h"
#include "project.h"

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
		{ "parts/15712.dat", lcMakeExchangePart("Tile  1 x  1 with Clip with Rounded Top\n0 !KEYWORDS " + QByteArray("many words, ").repeated(200) + "set 42") },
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
		lcExchangeLine(15, "12825.dat") + lcExchangeLine(15, "15712.dat") + // Both are the same part in the table.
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
		lcMakeWantedItem("2436", 1, 11) +
		lcMakeWantedItem("2555", 2, 1) +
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

static std::map<QByteArray, QByteArray> lcMakeSetsLibrary()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();

	Files["parts/3626p01.dat"] = lcMakeExchangePart("~Moved to 3626bp01\n0 !KEYWORDS set 42, set 1066");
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
	QCOMPARE(GetSets("3626p01.dat"), QStringList({ "42", "1066", "1589", "7720" })); // Also the ones of its new number.
	QCOMPARE(GetSets("3001.dat"), QStringList());
	QCOMPARE(GetSets("1.dat"), QStringList());

	const lcMcpToolResult Found = Test.Call("find_sets", { { "part", "3626bp01.dat" }, { "limit", 2 } });
	QVERIFY2(Found.Ok, qPrintable(Found.Text));
	QCOMPARE(Found.Data.toObject(), QJsonObject({ { "part", "3626bp01.dat" }, { "total", 3 }, { "complete", false }, { "source", "library_keywords" }, { "catalog_date", QJsonValue() },
		{ "sets", QJsonArray{ QJsonObject{ { "set", "1066" } }, QJsonObject{ { "set", "1589" } } } } }));
	QVERIFY2(Found.Text.contains("2 of 3: 1066, 1589"), qPrintable(Found.Text));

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
	QCOMPARE(Library->GetPartKeywords(Library->FindPieceData("15712.dat", nullptr)).Sets, QStringList{ "42" });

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
