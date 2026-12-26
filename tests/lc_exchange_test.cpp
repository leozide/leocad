#include "lc_global.h"
#include "lc_exchange_test.h"
#include "lc_mcptestproject.h"
#include "lc_testlibrary.h"
#include "lc_bricklink.h"
#include "lc_colors.h"
#include "lc_model.h"
#include "lc_piecedata.h"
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

		return Current->Load(FileName).has_value();
	}

	QByteArray Export()
	{
		const QString FileName = Directory.filePath("wanted.xml");
		lcPartsList PartsList;

		Current->GetMainModel()->GetPartsList(gDefaultColor, true, false, PartsList);

		return lcExportBrickLink(FileName, PartsList) ? lcReadExchangeFile(FileName) : QByteArray();
	}

	lcTestLibrary Library;
	QTemporaryDir Directory;
	std::unique_ptr<Project> Current;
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
		lcExchangeLine(4, "unknown.part.dat") +
		lcExchangeLine(2, "sub.ldr") + lcExchangeLine(4, "sub.ldr") +
		lcExchangeLine(4, "drawn.ldr") + // Isn't exported either.
		"0 FILE sub.ldr\n" + lcExchangeLine(16, "3001.dat") + lcExchangeLine(5, "3001.dat") +
		"0 FILE drawn.ldr\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"));

	const QByteArray Expected = "<INVENTORY>\n" +
		lcMakeWantedItem("2436", 1, 11) +
		lcMakeWantedItem("2555", 2, 1) +
		lcMakeWantedItem("3001", 2, -1) + // Colors 16 and 24.
		lcMakeWantedItem("3001", 1, -10) +
		lcMakeWantedItem("3001", 1, 0) +
		lcMakeWantedItem("3001", 2, 47) +
		lcMakeWantedItem("3001", 3, 5) +
		lcMakeWantedItem("3001", 1, 6) +
		lcMakeWantedItem("3001", 1, 7) +
		lcMakeWantedItem("3626bp01", 1, 3) +
		lcMakeWantedItem("unknown", 1, 5) +
		"</INVENTORY>\n";

	lcCompareWantedLists(Test.Export(), Expected);
}

// A file in the folder of the library replaces the table that comes with LeoCAD.
void lcExchangeTests::BrickLinkExportOwnTable()
{
	std::map<QByteArray, QByteArray> Files = lcMakeExchangeLibrary();
	Files["ldraw2bl.txt"] = "{ \"Parts\": { \"3001\": \"9001\" }, \"Colors\": { \"4\": \"77\" } }";

	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat") + lcExchangeLine(1, "2436a.dat"), Files));

	lcCompareWantedLists(Test.Export(), "<INVENTORY>\n" + lcMakeWantedItem("2436a", 1, 0) + lcMakeWantedItem("9001", 1, 77) + "</INVENTORY>\n");
}

void lcExchangeTests::BrickLinkExportEmpty()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load("0 Empty\n"));

	const lcResult<void> Result = Test.Current->ExportBrickLink(QString());

	QVERIFY(!Result);
	QCOMPARE(Result.error(), QString("Nothing to export."));
}

// With a file name there is no dialog.
void lcExchangeTests::BrickLinkExportProject()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat") + lcExchangeLine(16, "3001.dat")));

	const QByteArray Expected = Test.Export();
	const QString FileName = Test.Directory.filePath("project.xml");

	QVERIFY(Test.Current->ExportBrickLink(FileName));
	QVERIFY(!Expected.isEmpty());
	lcCompareWantedLists(lcReadExchangeFile(FileName), Expected);
}

void lcExchangeTests::BrickLinkExportError()
{
	lcExchangeTestProject Test;
	QVERIFY(Test.Load(lcExchangeLine(4, "3001.dat")));

	lcPartsList PartsList;
	Test.Current->GetMainModel()->GetPartsList(gDefaultColor, true, false, PartsList);

	const lcResult<void> Result = lcExportBrickLink(Test.Directory.filePath("missing/wanted.xml"), PartsList);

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

	const QString FileName = Library.Directory.filePath("wanted.xml");
	const std::vector<lcPieceData*> Parts = Library.Library->GetParts();
	QByteArray Results;

	QVERIFY(!Parts.empty());

	const auto AddResult = [&FileName, &Results](const QByteArray& Name, const lcPieceData* PieceData, int ColorIndex)
	{
		lcPartsList PartsList;
		PartsList[PieceData][ColorIndex] = 1;

		if (!lcExportBrickLink(FileName, PartsList))
			return false;

		Results += Name + '\t' + lcReadExchangeFile(FileName).simplified() + '\n';

		return true;
	};

	for (const lcPieceData* PieceData : Parts)
		QVERIFY(AddResult(PieceData->mFileName, PieceData, lcGetColorIndex(4)));

	for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
		QVERIFY(AddResult("color " + QByteArray::number(gColorList[ColorIndex].Code), Parts.front(), static_cast<int>(ColorIndex)));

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
