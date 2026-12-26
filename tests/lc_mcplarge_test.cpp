#include "lc_global.h"
#include "lc_mcplarge_test.h"
#include "lc_mcptestproject.h"
#include "lc_piecedata.h"
#include "piece.h"

// A part of 20 x 16 x 20 units with a stud on top, drawn with polygons.
static const char gMcpInlinePart[] =
	"0 Drawn brick\n"
	"0 Name: drawn.dat\n"
	"0 BFC CERTIFY CCW\n"
	"4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"
	"4 16 -10 16 10 10 16 10 10 16 -10 -10 16 -10\n"
	"4 16 -10 0 -10 -10 16 -10 10 16 -10 10 0 -10\n"
	"4 16 10 0 10 10 16 10 -10 16 10 -10 0 10\n"
	"3 4 -10 0 10 -10 16 10 -10 16 -10\n"
	"2 24 10 0 -10 10 0 10\n"
	"1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\n";

void lcMcpLargeTests::McpLongComments()
{
	// What is behind the first 1023 characters of a comment looks like a large triangle.
	const QByteArray Comment = QByteArray("0 !OTHER {\"text\": \"").leftJustified(1023, 'x') + "3 4 0 0 0 5000 0 0 0 0 5000\n";
	const QByteArray Part = Comment + gMcpInlinePart + Comment;

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 drawn.dat\n0 FILE drawn.dat\n0 Title\n" + Part));

	const auto GetWidth = [&Test](const char* Name)
	{
		return Test.Call("get_model", { { "model", Name }, { "summary", true } }).Data.toObject()["bounding_box"].toObject()["size"].toArray()[0].toDouble();
	};

	QCOMPARE(GetWidth("main.ldr"), 20.0);
	QCOMPARE(GetWidth("drawn.dat"), 20.0);

	MCP_VERIFY(Test.Call("put_model", { { "name", "other.dat" }, { "ldraw", "0 Title\n" + QString::fromLatin1(Part) } }));
	QCOMPARE(GetWidth("other.dat"), 20.0);
	QVERIFY(Test.GetLDraw({ { "model", "other.dat" } }).count(Comment) == 2);

	// Commands that are read still have a limit.
	const QString LongLine = QLatin1String("0 !: 1 4 0 0 0 1 0 0 0 1 0 0 0 1 ") + QString(1000, QLatin1Char(' ')) + QLatin1String("3001.dat");
	MCP_ERROR(Test.Call("put_model", { { "name", "bad.dat" }, { "ldraw", LongLine } }), "Line 1 of the LDraw text: the line is too long.");
}

void lcMcpLargeTests::McpOtherComments()
{
	const QStringList Lines{
		"0 !GLOWBRICKS build {\"id\":\"wall\",\"name\":\"Wall\",\"description\":\"\u00c4 \\\"quoted\\\"  text\"}",
		"0 !GLOWBRICKS step {\"title\":\"One\"}",
		"0 !GLOWBRICKS {\"id\":\"a\",\"glow\":0.5}",
		"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat",
		"0 STEP",
		"0 !GLOWBRICKS step {\"title\":\"Two\"}",
		"1 0x212AB34 0 -48 0 1 0 0 0 1 0 0 0 1 3001.dat",
		"0 // the end",
		"0 !GLOWBRICKS last"
	};

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	MCP_VERIFY(Test.Call("put_model", { { "name", "wall.ldr" }, { "ldraw", "0 FILE wall.ldr\n0 Wall\n0 Name: wall.ldr\n0 Author: GlowBricks\n" + Lines.join("\n") + "\n0 NOFILE\n\n" } }));

	const auto CheckLines = [&Test, &Lines]()
	{
		const QStringList Saved = Test.GetLDraw({ { "model", "wall.ldr" } }).split('\n');
		int Position = 0;

		for (const QString& Line : Lines)
		{
			Position = Saved.indexOf(Line, Position) + 1;
			QVERIFY2(Position > 0, qPrintable(Line));
		}
	};

	CheckLines();

	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("comments.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("comments.mpd") } }));
	CheckLines();

	// They also stay after an edit.
	MCP_VERIFY(Test.Call("edit_model", { { "model", "wall.ldr" }, { "ops", QJsonArray{ QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, -72, 0 } } } } } }));
	CheckLines();
}

void lcMcpLargeTests::McpInlineParts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	lcMcpToolResult Result = Test.Call("put_model", { { "name", "drawn.dat" }, { "ldraw", gMcpInlinePart } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["inline_part"], QJsonValue(true));
	QCOMPARE(Result.Data.toObject()["pieces"].toInt(), 0);
	QCOMPARE(Result.Data.toObject()["warnings"].toArray().size(), 0);

	Result = Test.Call("put_model", { { "name", "wall.ldr" }, { "ldraw", "1 4 0 -16 0 1 0 0 0 1 0 0 0 1 drawn.dat\n1 1 0 -32 0 1 0 0 0 1 0 0 0 1 drawn.dat\n1 1 0 -56 0 1 0 0 0 1 0 0 0 1 3001.dat\n" } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QVERIFY(!Result.Data.toObject().contains("inline_part"));
	MCP_VERIFY(Test.Call("put_model", { { "name", "main.ldr" }, { "ldraw", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 wall.ldr\n1 16 100 0 0 1 0 0 0 1 0 0 0 1 wall.ldr\n" }, { "replace", true } }));

	// The part is counted for each place.
	QJsonObject Summary = Test.Call("get_model", { { "summary", true } }).Data.toObject();
	QCOMPARE(Summary["total_parts"].toInt(), 6);
	QVERIFY(!Summary.contains("missing_parts"));
	QCOMPARE(Summary["bounding_box"].toObject()["max"].toArray()[1].toDouble(), 0.0);

	const QJsonObject Drawn = Summary["submodels"].toArray()[0].toObject()["submodels"].toArray()[0].toObject();
	QCOMPARE(Drawn["model"].toString(), QString("drawn.dat"));
	QCOMPARE(Drawn["count"].toInt(), 2);
	QCOMPARE(Drawn["total_parts"].toInt(), 1);
	QCOMPARE(Drawn["inline_part"], QJsonValue(true));

	Summary = Test.Call("get_model", { { "model", "drawn.dat" }, { "summary", true } }).Data.toObject();
	QCOMPARE(Summary["total_parts"].toInt(), 1);
	QCOMPARE(Summary["bounding_box"].toObject()["size"].toArray(), (QJsonArray{ 20, 20, 20 }));

	for (const QJsonValue Model : Test.Call("list_models").Data.toObject()["models"].toArray())
		QCOMPARE(Model.toObject().contains("inline_part"), Model.toObject()["name"].toString() == "drawn.dat");

	// The drawing is still there after saving.
	const QString Before = Test.GetLDraw({ { "model", "drawn.dat" } });
	QVERIFY(Before.contains("3 4 -10 0 10 -10 16 10 -10 16 -10\n"));
	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("drawn.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("drawn.mpd") } }));
	QCOMPARE(Test.GetLDraw({ { "model", "drawn.dat" } }), "0 FILE drawn.dat\n" + Before);
	QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 6);
}
