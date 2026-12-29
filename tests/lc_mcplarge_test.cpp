#include "lc_global.h"
#include "lc_mcplarge_test.h"
#include "lc_mcptestproject.h"
#include "lc_colors.h"
#include "lc_mainwindow.h"
#include "lc_modelhistory.h"
#include "lc_piecedata.h"
#include "lc_testmemorylimit.h"
#include "lc_view.h"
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

static bool lcMcpWriteFile(const QString& FileName, const QByteArray& Contents)
{
	QFile File(FileName);

	return File.open(QIODevice::WriteOnly) && File.write(Contents) == Contents.size();
}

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
	QCOMPARE(Test.GetLDraw({ { "model", "drawn.dat" } }), "0 FILE drawn.dat\n" + Before + "0 NOFILE\n");
	QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 6);
}

void lcMcpLargeTests::McpImportModels()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 house.ldr\n"));

	const QByteArray File =
		"0 ignored\r\n"
		"0 FILE house.ldr\r\n0 House\r\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 Wall 1.ldr\r\n1 16 0 0 20 1 0 0 0 1 0 0 0 1 wall 1.ldr\r\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 drawn.dat\r\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 nothing.dat\r\n"
		"0 NOFILE\r\n0 not in a model\r\n"
		"0 FILE Wall 1.ldr\r\n0 Wall\r\n0 !OTHER text\r\n1 0x2FF8000 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n0 STEP\r\n1 4 0 -48 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n"
		"0 !DATA picture.png\r\n0 !: AAAA\r\n"
		"0 FILE drawn.dat\r\n" + QByteArray(gMcpInlinePart);
	QVERIFY(lcMcpWriteFile(Test.FilePath("house.mpd"), File));

	Project* CurrentProject = lcGetActiveProject();
	const lcMcpToolResult Result = Test.Call("import_models", { { "path", Test.FilePath("house.mpd") } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["added"].toArray(), (QJsonArray{ "house.ldr", "Wall 1.ldr", "drawn.dat" }));
	QCOMPARE(Data["replaced"].toArray(), QJsonArray());
	QCOMPARE(Data["pieces"].toInt(), 6);
	QCOMPARE(Data["missing_parts"].toArray(), QJsonArray{ "nothing.dat" });
	QCOMPARE(Data["unknown_models"].toArray(), QJsonArray());
	QCOMPARE(Data["warnings"].toArray().size(), 3);
	QVERIFY(Result.Text.contains("1 lines before the first model were not imported."));
	QVERIFY(Result.Text.contains("picture.png"));

	QCOMPARE(lcGetActiveProject(), CurrentProject);
	QCOMPARE(CurrentProject->GetModels().size(), size_t(4));
	QCOMPARE(CurrentProject->GetActiveModel(), CurrentProject->GetMainModel());
	QVERIFY(CurrentProject->IsModified());
	QCOMPARE(CurrentProject->GetFileName(), Test.FilePath("model.mpd"));

	// The placeholder in the main model is the new model now. One 2 x 4 brick is in the main one, and 4 bricks and 2 other parts are in the house.
	QVERIFY(Test.GetModel()->GetPieces()[1]->mPieceData->IsModel());
	QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 7);
	QVERIFY(Test.GetLDraw({ { "model", "wall 1.ldr" } }).contains("0 !OTHER text\n1 0x2FF8000 0 -24 0 "));

	// A model without a name can be in front of the other ones.
	QVERIFY(lcMcpWriteFile(Test.FilePath("Unnamed.mpd"), "0 Title\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n0 NOFILE\n0 FILE named.ldr\n"));
	const lcMcpToolResult Unnamed = Test.Call("import_models", { { "path", Test.FilePath("Unnamed.mpd") } });
	MCP_VERIFY(Unnamed);
	QCOMPARE(Unnamed.Data.toObject()["added"].toArray(), (QJsonArray{ "Unnamed.mpd", "named.ldr" }));
	QCOMPARE(Unnamed.Data.toObject()["pieces"].toInt(), 1);

	// A file without names is one model.
	QVERIFY(lcMcpWriteFile(Test.FilePath("Plain.ldr"), "0 Title\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n"));
	MCP_VERIFY(Test.Call("import_models", { { "path", Test.FilePath("Plain.ldr") } }));
	QCOMPARE(Test.GetPieces({ { "model", "Plain.ldr" } }).size(), 1);

	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
	const QString Saved = Test.GetLDraw();
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("saved.mpd") } }));
	QCOMPARE(Test.GetLDraw(), Saved);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(7));
}

void lcMcpLargeTests::McpImportReplace()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 a.ldr\n0 FILE a.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 FILE b.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("new.mpd"), "0 FILE new.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 A.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 b.ldr\n"
		"0 FILE A.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n1 4 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n"));

	const QString Before = Test.GetLDraw();
	MCP_ERROR(Test.Call("import_models", { { "path", Test.FilePath("new.mpd") } }), "These models already exist: a.ldr.");
	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(3));
	QVERIFY(!lcGetActiveProject()->IsModified());

	const lcModel* Model = lcGetActiveProject()->GetModel("a.ldr");
	const lcMcpToolResult Result = Test.Call("import_models", { { "path", Test.FilePath("new.mpd") }, { "replace", true } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["added"].toArray(), QJsonArray{ "new.ldr" });
	QCOMPARE(Result.Data.toObject()["replaced"].toArray(), QJsonArray{ "a.ldr" });

	// The replaced model keeps its places, and models that are not in the file can be used by it.
	QCOMPARE(lcGetActiveProject()->GetModel("a.ldr"), Model);
	QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 2);
	QCOMPARE(Test.Call("get_model", { { "model", "new.ldr" }, { "summary", true } }).Data.toObject()["total_parts"].toInt(), 3);

	// Replacing the model that the user is looking at must not leave references to its old pieces.
	MCP_VERIFY(Test.Call("select", { { "pieces", Test.GetIds() } }));
	QVERIFY(lcMcpWriteFile(Test.FilePath("main.mpd"), "0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n"));
	MCP_VERIFY(Test.Call("import_models", { { "path", Test.FilePath("main.mpd") }, { "replace", true } }));
	QCoreApplication::processEvents();
	QCOMPARE(Test.GetPieces().size(), 1);
	MCP_ERROR(Test.Call("undo"), "nothing to undo");
}

void lcMcpLargeTests::McpImportErrors_data()
{
	QTest::addColumn<QByteArray>("Contents");
	QTest::addColumn<QString>("Error");

	const QByteArray Good = "0 FILE good.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";
	const QByteArray Matrix = " 0 0 0 1 0 0 0 1 0 0 0 1 ";

	QTest::newRow("library part") << QByteArray(Good + "0 FILE 3001.dat\n") << "'3001.dat' is the name of a part in the library.";
	QTest::newRow("name of a path") << QByteArray(Good + "0 FILE ../other.ldr\n") << "Invalid model name '../other.ldr'";
	QTest::newRow("no name") << QByteArray(Good + "0 FILE\n") << "Invalid model name ''";
	QTest::newRow("other file") << QByteArray(Good + "0 FILE bad.ldr\n1 4" + Matrix + "/etc/other.ldr\n") << "Model 'bad.ldr', line 4: '/etc/other.ldr' is not the name of a part";
	QTest::newRow("broken line") << QByteArray(Good + "0 FILE bad.ldr\n0 Title\n1 4 0 0 3001.dat\n") << "Model 'bad.ldr', line 5: a piece must be written as";
	QTest::newRow("same name") << QByteArray(Good + "0 FILE GOOD.ldr\n1 4" + Matrix + "3001.dat\n") << "Line 3: Duplicate model 'GOOD.ldr'. Model names are case-insensitive.";
	QTest::newRow("piece after the model") << QByteArray(Good + "0 NOFILE\n\n1 4" + Matrix + "3001.dat\n") << "Line 5: piece reference outside a model.";
	QTest::newRow("piece after a picture") << QByteArray(Good + "0 !DATA a.png\n0 !: AAAA\n1 4" + Matrix + "3001.dat\n") << "Line 5: piece reference outside a model.";
	QTest::newRow("piece before the first model") << QByteArray("0 Title\n1 4" + Matrix + "3001.dat\n" + Good) << "Line 3: geometry before the first FILE statement.";
	QTest::newRow("triangle before the first model") << QByteArray("3 16 0 0 0 1 0 0 0 0 1\n" + Good) << "Line 2: geometry before the first FILE statement.";
	QTest::newRow("number") << QByteArray(Good + "0 FILE bad.ldr\n1 4 nan 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n") << "Model 'bad.ldr', line 4: 'nan' is not a number.";
	QTest::newRow("color") << QByteArray(Good + "0 FILE bad.ldr\n1 #FF00FF" + Matrix + "3001.dat\n") << "Model 'bad.ldr', line 4: '#FF00FF' is not a color code";
	QTest::newRow("in itself") << QByteArray(Good + "0 FILE bad.ldr\n1 4" + Matrix + "BAD.ldr\n") << "can't contain itself";
	QTest::newRow("circle") << QByteArray(Good + "0 FILE one.ldr\n1 4" + Matrix + "two.ldr\n0 FILE two.ldr\n1 4" + Matrix + "one.ldr\n") << "can't contain itself";
	QTest::newRow("circle with the project") << QByteArray(Good + "0 FILE used.ldr\n1 4" + Matrix + "main.ldr\n") << "can't contain itself";
}

void lcMcpLargeTests::McpImportErrors()
{
	QFETCH(QByteArray, Contents);
	QFETCH(QString, Error);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 used.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("import.mpd"), Contents));

	const QString Before = Test.GetLDraw();
	MCP_ERROR(Test.Call("import_models", { { "path", Test.FilePath("import.mpd") }, { "replace", true } }), Error);

	// Nothing changes, not even the models that are right.
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(1));
	QCOMPARE(Test.GetLDraw(), Before);
	QVERIFY(!lcGetActiveProject()->IsModified());
}

// The models are imported as programs without textures would draw them.
void lcMcpLargeTests::McpImportTextures()
{
	const QByteArray Quad = " 16 0 0 0 1 0 0 1 1 0 0 1 0\n";
	const QByteArray Start = "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1 ";
	const QByteArray Contents = "0 FILE print.dat\n0 Print\n3 1 0 0 0 1 0 0 1 1 0\n" + Start + "sign.png\n0 !: 4" + Quad + "3 2 0 0 0 1 0 0 1 1 0\n0 !TEXMAP FALLBACK\n3 3 0 0 0 1 0 0 1 1 0\n0 !TEXMAP END\n"
		"0 !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 0 1 ../other.png\n3 4 0 0 0 1 0 0 1 1 0\n0 !TEXMAP WRONG\n" + Start + "own.png\n0 !: 4" + Quad + "0 !TEXMAP END\n"
		"0 FILE good.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 print.dat\n0 !DATA sign.png\n0 !: AAAA\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 !DATA own.png\n0 !: AAAA\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("import.mpd"), Contents));

	const lcMcpToolResult Result = Test.Call("import_models", { { "path", Test.FilePath("import.mpd") } });
	MCP_VERIFY(Result);
	QCOMPARE(Result.Data.toObject()["added"].toArray(), (QJsonArray{ "print.dat", "good.ldr" }));

	const QString Warnings = QString::fromUtf8(QJsonDocument(Result.Data.toObject()["warnings"].toArray()).toJson());
	QVERIFY2(Warnings.contains("embedded data was not imported: sign.png"), qPrintable(Warnings));
	QVERIFY2(Warnings.contains("the pictures aren't in the project: sign.png, ../other.png."), qPrintable(Warnings));

	const QStringList Lines = Test.GetLDraw({ { "model", "print.dat" } }).split('\n').filter(QRegularExpression("^(3|4|0 !:|0 !TEXMAP)"));
	QCOMPARE(Lines, (QStringList{ "3 1 0 0 0 1 0 0 1 1 0", "3 2 0 0 0 1 0 0 1 1 0", "3 3 0 0 0 1 0 0 1 1 0", "3 4 0 0 0 1 0 0 1 1 0", QString::fromLatin1(Start) + "own.png", QString::fromLatin1("0 !: 4" + Quad).trimmed(), "0 !TEXMAP END" }));
}

void lcMcpLargeTests::McpImportPaths()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	const auto Import = [&Test](const QString& Path)
	{
		return Test.Call("import_models", { { "path", Path } });
	};

	QVERIFY(lcMcpWriteFile(Test.FilePath("notes.txt"), "0 FILE notes.ldr\n"));

	MCP_ERROR(Import("model.mpd"), "is not an absolute path");
	MCP_ERROR(Import(":/resources/ldconfig.ldr"), "is not an absolute path");
	MCP_ERROR(Import(Test.FilePath("notes.txt")), "must have the extension");
	MCP_ERROR(Import(Test.FilePath("missing.mpd")), "does not exist");
	MCP_ERROR(Import(Test.Test.Directory.path()), "is a directory");
	MCP_ERROR(Test.Call("import_models"), "path: is required");

#ifndef Q_OS_WIN
	QVERIFY(QFile::link(Test.FilePath("notes.txt"), Test.FilePath("link.mpd")));
	MCP_ERROR(Import(Test.FilePath("link.mpd")), "is a link");
#endif

	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(1));

	Test.Window.reset();
	MCP_ERROR(Import(Test.FilePath("model.mpd")), "needs the LeoCAD window");
	Test.Window = std::make_unique<lcMainWindow>();
	Test.Window->CreateWidgets();
	lcGetActiveProject()->SetActiveModel(0, true);
}

void lcMcpLargeTests::McpImportOrder()
{
	// The models use each other the other way around after the import, so one of them would contain itself if only the first one was replaced.
	const QByteArray Matrix = " 0 0 0 1 0 0 0 1 0 0 0 1 ";
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE a.ldr\n1 4" + Matrix + "b.ldr\n0 FILE b.ldr\n1 4" + Matrix + "3001.dat\n1 4" + Matrix + "3001.dat\n0 FILE top.ldr\n1 4" + Matrix + "new2.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("order.mpd"), "0 FILE new1.ldr\n1 4" + Matrix + "b.ldr\n0 FILE new2.ldr\n1 4" + Matrix + "new1.ldr\n1 4" + Matrix + "a.ldr\n"
		"0 FILE b.ldr\n1 4" + Matrix + "a.ldr\n1 4" + Matrix + "a.ldr\n0 FILE a.ldr\n1 4" + Matrix + "3001.dat\n"));

	const lcMcpToolResult Result = Test.Call("import_models", { { "path", Test.FilePath("order.mpd") }, { "replace", true } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["added"].toArray(), (QJsonArray{ "new1.ldr", "new2.ldr" }));
	QCOMPARE(Result.Data.toObject()["replaced"].toArray(), (QJsonArray{ "b.ldr", "a.ldr" }));

	QStringList Names;

	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		Names.append(Model->GetFileName());

	QCOMPARE(Names, (QStringList{ "a.ldr", "b.ldr", "top.ldr", "new1.ldr", "new2.ldr" }));

	const auto GetPartCount = [&Test](const char* Name)
	{
		return Test.Call("get_model", { { "model", Name }, { "summary", true } }).Data.toObject()["total_parts"].toInt();
	};

	QCOMPARE(GetPartCount("a.ldr"), 1);
	QCOMPARE(GetPartCount("b.ldr"), 2);
	QCOMPARE(GetPartCount("top.ldr"), 3);
	QCoreApplication::processEvents();
}

// Models that each use the next one, the last one has a brick.
static QByteArray lcMcpMakeNestedModels(int Count, bool SubmodelsFirst, char Prefix = 'n')
{
	QByteArray LDraw;

	for (int Line = 0; Line < Count; Line++)
	{
		const int Index = SubmodelsFirst ? Count - 1 - Line : Line;
		const QByteArray Reference = Index == Count - 1 ? QByteArray("3001.dat") : Prefix + QByteArray::number(Index + 1) + ".ldr";

		LDraw += QByteArray("0 FILE ") + Prefix + QByteArray::number(Index) + ".ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Reference + '\n';
	}

	return LDraw;
}

void lcMcpLargeTests::McpNestedModels()
{
	for (bool SubmodelsFirst : { false, true })
	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n"));
		QVERIFY(lcMcpWriteFile(Test.FilePath("good.mpd"), lcMcpMakeNestedModels(250, SubmodelsFirst)));
		QVERIFY(lcMcpWriteFile(Test.FilePath("bad.mpd"), lcMcpMakeNestedModels(251, SubmodelsFirst)));

		MCP_ERROR(Test.Call("import_models", { { "path", Test.FilePath("bad.mpd") } }), "levels of submodels, there can't be more than 250. Nothing was imported.");
		QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(1));
		QVERIFY(!lcGetActiveProject()->IsModified());

		MCP_VERIFY(Test.Call("import_models", { { "path", Test.FilePath("good.mpd") } }));
		QCOMPARE(Test.Call("get_model", { { "model", "n0.ldr" }, { "summary", true } }).Data.toObject()["total_parts"].toInt(), 1);

		// Neither above nor below the other ones.
		const QString Line = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 ";
		MCP_ERROR(Test.Call("put_model", { { "name", "above.ldr" }, { "ldraw", Line + "n0.ldr" } }), "levels of submodels");
		MCP_VERIFY(Test.Call("put_model", { { "name", "below.ldr" }, { "ldraw", Line + "3001.dat" } }));
		MCP_ERROR(Test.Call("put_model", { { "name", "n249.ldr" }, { "ldraw", Line + "below.ldr" }, { "replace", true } }), "levels of submodels");
		MCP_VERIFY(Test.Call("put_model", { { "name", "n248.ldr" }, { "ldraw", Line + "below.ldr" }, { "replace", true } }));
		QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(252));

		MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
		MCP_ERROR(Test.Call("open_project", { { "path", Test.FilePath("bad.mpd") } }), "There are more than 250 levels of submodels.");
		QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(252));
		MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("good.mpd") } }));
		QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 1);
	}
}

// Models that each use the next one twice, so there are twice as many bricks with each of them.
static QByteArray lcMcpMakeRepeatedModels(int Count, bool SubmodelsFirst, const QByteArray& Contents)
{
	QByteArray LDraw;

	for (int Line = 0; Line <= Count; Line++)
	{
		const int Index = SubmodelsFirst ? Count - Line : Line;
		const QByteArray Reference = 'r' + QByteArray::number(Index + 1) + ".ldr\n";

		LDraw += "0 FILE r" + QByteArray::number(Index) + ".ldr\n";
		LDraw += Index == Count ? Contents : "1 16 0 0 0 1 0 0 0 1 0 0 0 1 " + Reference + "1 16 " + QByteArray::number(80 << (Index % 8)) + " 0 0 1 0 0 0 1 0 0 0 1 " + Reference;
	}

	return LDraw;
}

static const char* const gRepeatedMessage = "would have more than 500000 submodels";

void lcMcpLargeTests::McpRepeatedModels_data()
{
	QTest::addColumn<int>("Count");
	QTest::addColumn<bool>("SubmodelsFirst");
	QTest::addColumn<QByteArray>("Contents");

	const QByteArray Brick = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

	QTest::newRow("a million bricks") << 20 << false << Brick;
	QTest::newRow("a million bricks, submodels first") << 20 << true << Brick;
	QTest::newRow("more than there is memory for") << 40 << false << Brick;
	QTest::newRow("more than a number can have") << 100 << true << Brick;
	QTest::newRow("only empty models") << 40 << false << QByteArray();
}

// Small files can have any number of pieces if they use their submodels more than once on each level.
void lcMcpLargeTests::McpRepeatedModels()
{
	QFETCH(int, Count);
	QFETCH(bool, SubmodelsFirst);
	QFETCH(QByteArray, Contents);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("good.mpd"), lcMcpMakeRepeatedModels(8, SubmodelsFirst, Contents)));
	QVERIFY(lcMcpWriteFile(Test.FilePath("bad.mpd"), lcMcpMakeRepeatedModels(Count, SubmodelsFirst, Contents)));

	const lcTestMemoryLimit Limit(quint64(2) * 1024 * 1024 * 1024);
	QElapsedTimer Timer;

	Timer.start();

	MCP_ERROR(Test.Call("import_models", { { "path", Test.FilePath("bad.mpd") } }), gRepeatedMessage);
	MCP_ERROR(Test.Call("open_project", { { "path", Test.FilePath("bad.mpd") } }), gRepeatedMessage);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(1));
	QVERIFY(!lcGetActiveProject()->IsModified());
	QVERIFY2(Timer.elapsed() < 10000, qPrintable(QString::number(Timer.elapsed())));

	MCP_VERIFY(Test.Call("import_models", { { "path", Test.FilePath("good.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("good.mpd") }, { "discard_changes", true } }));
	QCOMPARE(Test.Call("get_model", { { "model", "r0.ldr" }, { "summary", true } }).Data.toObject()["total_parts"].toInt(), Contents.isEmpty() ? 0 : 256);
}

// Two models with 2^12 submodels each, one more than the other.
static bool lcMcpLoadRepeatedModels(lcMcpTestWindow& Test)
{
	return Test.Load("0 FILE main.ldr\n0 FILE many.ldr\n" + QByteArray("1 16 0 0 0 1 0 0 0 1 0 0 0 1 part.ldr\n").repeated(200) + lcMcpMakeRepeatedModels(12, false, "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n") + "0 FILE part.ldr\n");
}

void lcMcpLargeTests::McpRepeatedModelsEdit()
{
	lcMcpTestWindow Test;
	QVERIFY(lcMcpLoadRepeatedModels(Test));

	const auto MakeOps = [](const QString& Part, int Count)
	{
		QJsonArray Ops;

		for (int Index = 0; Index < Count; Index++)
			Ops.append(QJsonObject{ { "op", "add" }, { "part", Part }, { "color", 16 }, { "position", QJsonArray{ 40 * Index, 0, 0 } } });

		return Ops;
	};

	const auto Add = [&Test, &MakeOps](const QString& Model, const QString& Part, int Count)
	{
		return Test.Call("edit_model", { { "model", Model }, { "ops", MakeOps(Part, Count) } });
	};

	// r0.ldr has 8190 submodels, and many.ldr has part.ldr 200 times.
	MCP_ERROR(Add("part.ldr", "r0.ldr", 1), "'many.ldr' would have more than 500000 submodels");
	MCP_VERIFY(Add("main.ldr", "r0.ldr", 30));
	MCP_ERROR(Add("main.ldr", "r0.ldr", 40), gRepeatedMessage);
	QCOMPARE(lcGetActiveProject()->GetMainModel()->GetPieces().size(), size_t(30));

	// Changes of a model that is used by others.
	const QString Line = "1 16 0 0 0 1 0 0 0 1 0 0 0 1 ";
	MCP_ERROR(Test.Call("put_model", { { "name", "part.ldr" }, { "ldraw", Line + "r0.ldr" }, { "replace", true } }), gRepeatedMessage);
	MCP_VERIFY(Test.Call("put_model", { { "name", "part.ldr" }, { "ldraw", Line + "r3.ldr" }, { "replace", true } }));
	MCP_ERROR(Add("part.ldr", "r2.ldr", 1), gRepeatedMessage);

	// The mirror images of the submodels count, too.
	const QJsonObject Mirror{ { "op", "mirror" }, { "pieces", Test.GetIds() }, { "axis", QJsonArray{ 1, 0, 0 } }, { "center", QJsonArray{ -100, 0, 0 } }, { "copy", true } };
	MCP_VERIFY(Test.Edit({ Mirror }));
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Test.GetIds() }, { "axis", QJsonArray{ 1, 0, 0 } }, { "center", QJsonArray{ -100, 0, 0 } }, { "copy", true } } }), gRepeatedMessage);

	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("saved.mpd") } }));
}

// What the window can do must not make a file that can't be opened again.
void lcMcpLargeTests::RepeatedModelsWindow()
{
	lcMcpTestWindow Test;
	QVERIFY(lcMcpLoadRepeatedModels(Test));

	Project* const Current = lcGetActiveProject();
	lcModel* const Part = Current->GetModel("part.ldr");
	lcModel* const Main = Current->GetMainModel();
	lcPieceData* const Repeated = Current->GetModel("r0.ldr")->GetPieceData();
	const auto GetText = [&Current](const std::function<void()>& Action)
	{
		QString Text;

		QTimer::singleShot(0, [&Text]()
		{
			if (QMessageBox* const MessageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
			{
				Text = MessageBox->text();
				MessageBox->close();
			}
		});

		Action();
		QCoreApplication::processEvents();

		return Text;
	};

	Current->SetActiveModel(Part, true);
	QCOMPARE(GetText([&]() { Part->AddPieceAction(Repeated, 0); }), QString("Model 'many.ldr' would have more than 500000 submodels. A submodel counts again for each copy of the models that use it."));
	QVERIFY(Part->GetPieces().empty());

	Current->SetActiveModel(Main, true);

	// Each time there are twice as many.
	for (int Index = 0; Index < 5; Index++)
	{
		if (!Index)
			QVERIFY(Main->AddPieceAction(Repeated, 0));

		Main->SelectAllPiecesAction();
		QCOMPARE(GetText([&]() { Main->DuplicateSelectedPieces(); }), QString());
		QCOMPARE(Main->GetPieces().size(), size_t(2) << Index);
	}

	// There is no space for all of them again.
	Main->SelectAllPiecesAction();
	QVERIFY(GetText([&]() { Main->DuplicateSelectedPieces(); }).contains(gRepeatedMessage));
	QCOMPARE(Main->GetPieces().size(), size_t(32));

	// The history can have pieces of a submodel that is larger now.
	Main->SelectAllPiecesAction();
	Main->DeleteSelectedObjects();
	QVERIFY(Main->GetPieces().empty());
	MCP_VERIFY(Test.Call("put_model", { { "name", "r12.ldr" }, { "ldraw", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 part.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 part.ldr" }, { "replace", true } }));

	const lcResult<void> Undone = Main->Undo();
	QVERIFY(!Undone);
	QVERIFY2(Undone.error().contains(gRepeatedMessage), qPrintable(Undone.error()));
	QVERIFY2(Undone.error().contains("restore copies of 'r0.ldr', which has 16382 submodels now."), qPrintable(Undone.error()));
	QVERIFY(Main->GetPieces().empty());

	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("saved.mpd") } }));
}

// Files for other programs have each part, not only each model.
void lcMcpLargeTests::McpRepeatedModelsExport()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMcpMakeRepeatedModels(12, false, QByteArray("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n").repeated(4096))));

	for (const char* Format : { "obj", "dae", "pov", "csv" })
	{
		const QString Path = Test.FilePath("export.") + Format;
		MCP_ERROR(Test.Call("export", { { "format", Format }, { "path", Path } }), "16777216 parts");
		QVERIFY(!QFileInfo::exists(Path));
	}

	MCP_ERROR(Test.Call("get_parts_list"), "16777216 parts");
	MCP_VERIFY(Test.Call("get_parts_list", { { "model", "r4.ldr" } }));
}

// The client can stop waiting while the sizes of the models are computed.
void lcMcpLargeTests::McpRepeatedModelsCancel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("large.mpd"), lcMcpMakeRepeatedModels(16, true, "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n")));

	int Count = 0;
	QVERIFY(gApplication->LoadAndSetProject(Test.FilePath("large.mpd"), [&Count]() { Count++; return true; }));

	const std::shared_ptr<Project> Loaded = gApplication->GetProject();
	const int LastCount = Count;
	QVERIFY2(LastCount >= 3 * 17, qPrintable(QString::number(LastCount)));

	// Each model has a check after its size, and the last one is after everything was read.
	for (const int StopCount : { LastCount - 5, LastCount })
	{
		Count = 0;
		const lcResult<void> Result = gApplication->LoadAndSetProject(Test.FilePath("large.mpd"), [&Count, StopCount]() { return ++Count < StopCount; });
		QVERIFY(!Result);
		QVERIFY2(Result.error().contains("canceled"), qPrintable(Result.error()));
		QCOMPARE(gApplication->GetProject(), Loaded);
		QCOMPARE(Count, StopCount);
	}
}

void lcMcpLargeTests::McpOpenErrors_data()
{
	QTest::addColumn<QByteArray>("Contents");
	QTest::addColumn<QString>("Error");

	const QByteArray Matrix = " 0 0 0 1 0 0 0 1 0 0 0 1 ", Brick = "1 4" + Matrix + "3001.dat\n", Model = "0 FILE a.ldr\n" + Brick;
	const QString Numbers = "line 3: invalid piece reference, the color, position and matrix must be 13 numbers.";

	QTest::newRow("same name") << QByteArray(Model + "0 FILE A.LDR\n" + Brick) << "Line 3: Duplicate model 'A.LDR'. Model names are case-insensitive.";
	QTest::newRow("after the model") << QByteArray(Model + "0 NOFILE\n" + Brick) << "Line 4: piece reference outside a model.";
	QTest::newRow("before the first model") << QByteArray(Brick + Model) << "Line 2: geometry before the first FILE statement.";
	QTest::newRow("in itself") << QByteArray(Model + "1 4" + Matrix + "a.ldr\n") << "Model 'a.ldr', line 3: reference to 'a.ldr' would create a circular reference.";
	QTest::newRow("color") << QByteArray(Model + "1 #FF00FF" + Matrix + "3001.dat\n") << "Model 'a.ldr', " + Numbers;
	QTest::newRow("hexadecimal color") << QByteArray(Model + "1 0x2ZZ" + Matrix + "3001.dat\n") << Numbers;
	QTest::newRow("color with an exponent") << QByteArray(Model + "1 1e3" + Matrix + "3001.dat\n") << Numbers;
	QTest::newRow("not a number") << QByteArray(Model + "1 4 nan 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n") << Numbers;
	QTest::newRow("short") << QByteArray(Model + "1 4 0 0 0 1 0\n") << Numbers;
	QTest::newRow("no name") << QByteArray(Model + "1 4" + Matrix + '\n') << "Model 'a.ldr', line 3: invalid piece reference, the name of the part is missing.";
}

// A client has to know which line of the file to change.
void lcMcpLargeTests::McpOpenErrors()
{
	QFETCH(QByteArray, Contents);
	QFETCH(QString, Error);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("bad.mpd"), Contents));

	const Project* const Current = lcGetActiveProject();
	MCP_ERROR(Test.Call("open_project", { { "path", Test.FilePath("bad.mpd") } }), Error);
	QCOMPARE(lcGetActiveProject(), Current);
	QCOMPARE(Test.GetPieces().size(), 1);
}

// Everything that can be entered can also be saved and opened again.
void lcMcpLargeTests::SavedDescriptions_data()
{
	QTest::addColumn<QString>("Description");
	QTest::addColumn<QString>("Expected"); // What is in the file.

	QTest::newRow("words") << QString("Small house, 2 floors") << QString("Small house, 2 floors");
	QTest::newRow("empty") << QString() << QString();

	// These would be something else at the beginning of a model.
	QTest::newRow("FILE") << QString("FILE") << QString("// FILE");
	QTest::newRow("FILE with a name") << QString("FILE sub.ldr") << QString("// FILE sub.ldr");
	QTest::newRow("NOFILE") << QString("NOFILE") << QString("// NOFILE");
	QTest::newRow("!DATA") << QString("!DATA a.png") << QString("// !DATA a.png");
	QTest::newRow("Name:") << QString("Name: x.ldr") << QString("// Name: x.ldr");
	QTest::newRow("Author:") << QString("Author: me") << QString("// Author: me");
	QTest::newRow("!LEOCAD model") << QString("!LEOCAD MODEL NAME evil") << QString("// !LEOCAD MODEL NAME evil");
	QTest::newRow("!LEOCAD author") << QString("!LEOCAD MODEL AUTHOR evil") << QString("// !LEOCAD MODEL AUTHOR evil");
	QTest::newRow("!LEOCAD group") << QString("!LEOCAD GROUP BEGIN x") << QString("// !LEOCAD GROUP BEGIN x");
	QTest::newRow("spaces before FILE") << QString("  FILE  x") << QString("//   FILE  x");
	QTest::newRow("tab before FILE") << QString("\tFILE x") << QString("// \tFILE x");
	QTest::newRow("other space before FILE") << QString(QChar(0xa0)) + "FILE x" << "// " + QString(QChar(0xa0)) + "FILE x";

	// These only are at other places, or not in this spelling.
	for (const char* Description : { "STEP", "ROTSTEP 0 0 0 ABS", "!LDRAW_ORG Unofficial_Part", "BFC CERTIFY CCW", "// FILE already", "FILES", "file lower.ldr", "Name:x", "Name x", "!LEOCADX", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat", "0 FILE x.ldr" })
		QTest::newRow(Description) << QString(Description) << QString(Description);

	QTest::newRow("spaces at the ends") << QString("  a  b  ") << QString("  a  b");
	QTest::newRow("tabs") << QString("a\tb") << QString("a\tb");
	QTest::newRow("lines") << QString("a\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n0 FILE x.ldr\r0 NOFILE") << QString("a 1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat  0 FILE x.ldr 0 NOFILE");
	QTest::newRow("line before FILE") << QString("\nFILE x.ldr") << QString("//  FILE x.ldr");
	QTest::newRow("other characters") << QString::fromUtf8("H\xc3\xa4user \xe5\xae\xb6") << QString::fromUtf8("H\xc3\xa4user \xe5\xae\xb6");
	QTest::newRow("very long") << QString(100000, 'a') << QString(100000, 'a');
}

// Descriptions can have any text, no matter if they are from the window, a copy of a model or a list of sets.
void lcMcpLargeTests::SavedDescriptions()
{
	QFETCH(QString, Description);
	QFETCH(QString, Expected);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 Main\n0 Name: main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	Project* const Current = lcGetActiveProject();
	QString FileName = Test.FilePath("saved0.mpd");
	const QString Author = Current->GetModels()[1]->GetProperties().mAuthor;

	Current->GetModel("sub.ldr")->SetDescription(Description);
	QVERIFY(Current->Save(FileName));

	const auto Check = [&Expected, &Author](const Project& Saved)
	{
		QCOMPARE(Saved.GetModels().size(), size_t(2));

		const lcModel* const Model = Saved.GetModels()[1].get();
		QCOMPARE(Model->GetProperties().mDescription, Expected);
		QCOMPARE(Model->GetFileName(), QString("sub.ldr"));
		QCOMPARE(Model->GetProperties().mModelName, QString("sub.ldr"));
		QCOMPARE(Model->GetProperties().mAuthor, Author);
		QCOMPARE(Model->GetPieces().size(), size_t(1));
	};

	// The description doesn't change again when the file is saved again.
	for (int Pass = 1; Pass < 3; Pass++)
	{
		Project Saved;
		const lcResult<void> Result = Saved.Load(FileName);
		QVERIFY2(Result, Result ? "" : qPrintable(Result.error()));
		Check(Saved);

		if (QTest::currentTestFailed())
			return;

		FileName = Test.FilePath(qPrintable(QString("saved%1.mpd").arg(Pass)));
		Saved.GetModels()[1]->SetDescription(Saved.GetModels()[1]->GetProperties().mDescription);
		QVERIFY(Saved.Save(FileName));
	}

	// The text of a model can be sent back, and copies of the project have the same.
	const QString LDraw = Test.GetLDraw({ { "model", "sub.ldr" } });
	MCP_VERIFY(Test.Call("put_model", { { "name", "sub.ldr" }, { "ldraw", LDraw }, { "replace", true } }));
	Check(*Current);

	if (QTest::currentTestFailed())
		return;

	MCP_VERIFY(Test.Call("export", { { "format", "ldr" }, { "path", Test.FilePath("export.mpd") } }));

	Project Exported;
	QVERIFY(Exported.Load(Test.FilePath("export.mpd")));
	Check(Exported);

	if (QTest::currentTestFailed())
		return;

	// A file with a single model doesn't have a line with its name before it.
	QFile File(Test.FilePath("source.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write("0 Title\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n") > 0);
	File.close();

	Project Source;
	QVERIFY(Source.Load(File.fileName()));
	Source.GetModels()[0]->SetDescription(Description);
	QVERIFY(Source.Save(Test.FilePath("single.ldr")));

	Project Single;
	QVERIFY(Single.Load(Test.FilePath("single.ldr")));
	QCOMPARE(Single.GetModels().size(), size_t(1));
	QCOMPARE(Single.GetModels()[0]->GetProperties().mDescription, Expected);
	QCOMPARE(Single.GetModels()[0]->GetPieces().size(), size_t(1));
}

// In the text of a model these are commands and not a description, and clients have to know what became of them.
void lcMcpLargeTests::McpDescriptionCommands()
{
	lcMcpTestWindow Test;
	const QString Piece = "\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	lcMcpToolResult Result = Test.Call("put_model", { { "name", "a.ldr" }, { "ldraw", "0 FILE a.ldr\n0 FILE b.ldr" + Piece } });
	QVERIFY(!Result.Ok);

	for (const char* Line : { "0 FILE", "  0   FILE  " })
		MCP_ERROR(Test.Call("put_model", { { "name", "a.ldr" }, { "ldraw", Line + Piece } }), "Line 1 of the LDraw text: the name of the model is missing after FILE");

	Result = Test.Call("put_model", { { "name", "a.ldr" }, { "ldraw", "0 FILE other.ldr" + Piece } });
	QVERIFY2(Result.Ok && Result.Text.contains("line 1 has the name 'other.ldr', but the model is called 'a.ldr'"), qPrintable(Result.Text));

	Result = Test.Call("put_model", { { "name", "b.ldr" }, { "ldraw", "0 FILE B.ldr\n0 Title" + Piece } });
	QVERIFY2(Result.Ok && !Result.Text.contains("line 1"), qPrintable(Result.Text));

	Result = Test.Call("put_model", { { "name", "c.ldr" }, { "ldraw", "0 !LEOCAD MODEL NAME evil" + Piece } });
	QVERIFY2(Result.Ok && Result.Text.contains("line 1 was ignored, '!LEOCAD MODEL NAME'"), qPrintable(Result.Text));

	Result = Test.Call("put_model", { { "name", "d.ldr" }, { "ldraw", "0 Name: x.ldr" + Piece } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(lcGetActiveProject()->GetModel("d.ldr")->GetProperties().mModelName, QString("x.ldr"));

	Result = Test.Call("put_model", { { "name", "e.ldr" }, { "ldraw", "0 // FILE x.ldr" + Piece } });
	QVERIFY2(Result.Ok && !Result.Text.contains("line 1"), qPrintable(Result.Text));
	QCOMPARE(lcGetActiveProject()->GetModel("e.ldr")->GetProperties().mDescription, QString("// FILE x.ldr"));
}

void lcMcpLargeTests::SavedNames()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	Project* const Current = lcGetActiveProject();
	const QString FileName = Test.FilePath("saved.mpd");

	// The spaces around a name are not in the file.
	QVERIFY(!Current->AddModel(" sub.ldr", nullptr));
	QVERIFY(!Current->AddModel("sub.ldr ", nullptr));
	QVERIFY(!Current->AddModel("  ", nullptr));

	const lcResult<lcModel*> Added = Current->AddModel(" other ", nullptr);
	QVERIFY(Added);
	QCOMPARE(Added.value()->GetFileName(), QString("other.ldr"));
	QVERIFY(!Current->RenameModel(*Added.value(), " main.ldr "));
	QVERIFY(Current->Save(FileName));

	Project Saved;
	QVERIFY(Saved.Load(FileName));
	QCOMPARE(Saved.GetModels().size(), size_t(3));
}

void lcMcpLargeTests::McpPieceLines_data()
{
	QTest::addColumn<QString>("Line");
	QTest::addColumn<bool>("Valid");

	const QString Matrix = " 1 0 0 0 1 0 0 0 1 ";

	QTest::newRow("piece") << "1 4 0 0 0" + Matrix + "3001.dat" << true;
	QTest::newRow("more spaces") << "  1\t4   0 0\t0  " + Matrix + "   3001.dat  " << true;
	QTest::newRow("exponents") << "1 0x2FF0000 1e1 -.5 +2." + Matrix + "3001.dat" << true;
	QTest::newRow("11 numbers") << QString("1 4 0 0 0 1 0 0 0 1 0 0 0 3001.dat") << false;
	QTest::newRow("10 numbers") << QString("1 4 0 0 0 1 0 0 0 1 0 0 3001.dat") << false;
	QTest::newRow("11 numbers and a name with a space") << QString("1 4 0 0 0 1 0 0 0 1 0 0 0 3001.dat 3001.dat") << false;
	QTest::newRow("name at the number") << QString("1 4 0 0 0 1 0 0 0 1 0 0 0 13001.dat 3001.dat") << false;
	QTest::newRow("two numbers in one") << QString("1 4 0.5.5 0 1 0 0 0 1 0 0 0 1 3001.dat") << false;
	QTest::newRow("number with a unit") << "1 4 0 0mm 0" + Matrix + "3001.dat" << false;
	QTest::newRow("number with a comma") << "1 4 0 0,5 0" + Matrix + "3001.dat" << false;
	QTest::newRow("color with a point") << "1 4.5 0 0 0" + Matrix + "3001.dat" << false;
	QTest::newRow("color with a letter") << "1 4a 0 0 0" + Matrix + "3001.dat" << false;
	QTest::newRow("too large") << "1 4 1e99 0 0" + Matrix + "3001.dat" << false;
	QTest::newRow("infinite") << "1 4 inf 0 0" + Matrix + "3001.dat" << false;
	QTest::newRow("no part") << "1 4 0 0 0" + Matrix << false;
	QTest::newRow("only the type") << QString("1") << false;
}

// Files that are opened, files that are imported and text use the same rules, and errors in a file have the same line.
void lcMcpLargeTests::McpPieceLines()
{
	QFETCH(QString, Line);
	QFETCH(bool, Valid);

	lcMcpTestWindow Test;
	const QByteArray Brick = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";
	QVERIFY(Test.Load("0 FILE main.ldr\n" + Brick));
	QVERIFY(lcMcpWriteFile(Test.FilePath("file.mpd"), "0 FILE a.ldr\n" + Brick + "\n0 NOFILE\n\n0 FILE b.ldr\r\n0 Title\r\n\r\n" + Line.toUtf8() + "\r\n0 STEP\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("single.ldr"), "0 Title\n\n" + Line.toUtf8() + '\n' + Brick));

	const lcMcpToolResult Text = Test.Call("put_model", { { "name", "b.ldr" }, { "ldraw", "0 Title\n\n" + Line } });
	const lcMcpToolResult Imported = Test.Call("import_models", { { "path", Test.FilePath("file.mpd") }, { "replace", true } });
	const lcMcpToolResult ImportedSingle = Test.Call("import_models", { { "path", Test.FilePath("single.ldr") } });
	const lcMcpToolResult Opened = Test.Call("open_project", { { "path", Test.FilePath("file.mpd") }, { "discard_changes", true } });
	const lcMcpToolResult OpenedSingle = Test.Call("open_project", { { "path", Test.FilePath("single.ldr") }, { "discard_changes", true } });

	for (const lcMcpToolResult* Result : { &Text, &Imported, &ImportedSingle, &Opened, &OpenedSingle })
		QVERIFY2(Result->Ok == Valid, qPrintable(Result->Text));

	if (Valid)
		return;

	QVERIFY2(Text.Text.contains("Line 3 of the LDraw text: "), qPrintable(Text.Text));

	for (const lcMcpToolResult* Result : { &Imported, &Opened })
		QVERIFY2(Result->Text.contains("Model 'b.ldr', line 9: "), qPrintable(Result->Text));

	for (const lcMcpToolResult* Result : { &ImportedSingle, &OpenedSingle })
		QVERIFY2(Result->Text.contains("Model 'single.ldr', line 3: "), qPrintable(Result->Text));
}

// The window opens the tabs that the user had in the file, but clients can't know them.
void lcMcpLargeTests::McpOpenActiveModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	const QString Path = Test.FilePath("sub.mpd");
	QVERIFY(lcMcpWriteFile(Path, "0 FILE main.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	for (int Index = 0; Index < 2; Index++)
	{
		const lcMcpToolResult Result = Test.Call("open_project", { { "path", Path } });
		MCP_VERIFY(Result);
		QCOMPARE(Result.Data.toObject()["active_model"].toString(), QString("main.ldr"));
		QVERIFY(Result.Text.contains("Active model: main.ldr"));
		QCOMPARE(Test.Window->GetActiveModel(), lcGetActiveProject()->GetMainModel());
		QCOMPARE(lcGetActiveProject()->GetActiveModel(), lcGetActiveProject()->GetMainModel());

		MCP_VERIFY(Test.Call("set_active_model", { { "model", "sub.ldr" } }));
		MCP_VERIFY(Test.Call("new_project"));
	}
}

// A project without edits also counts as changed if its file is another one now.
void lcMcpLargeTests::McpFileChangedReason()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	const auto GetReason = [&Test]() { return Test.Call("get_project").Data.toObject().value("modified_reason"); };
	const auto IsModified = [&Test]() { return Test.Call("get_project").Data.toObject()["modified"].toBool(); };
	const QString FileName = lcGetActiveProject()->GetFileName();

	QVERIFY(!IsModified());
	QCOMPARE(GetReason(), QJsonValue(QJsonValue::Undefined));
	QTest::qWait(300);

	QVERIFY(lcMcpWriteFile(FileName, "0 FILE main.ldr\n"));
	QTRY_VERIFY(IsModified());
	QCOMPARE(GetReason(), QJsonValue("file_changed"));
	QVERIFY(Test.Call("get_project").Text.contains("Unsaved changes: yes, but only because another program changed the file"));

	MCP_VERIFY(Test.Call("add_model", { { "name", "new.ldr" } }));
	QCOMPARE(GetReason(), QJsonValue("edits"));
	QVERIFY(Test.Call("get_project").Text.contains("Unsaved changes: yes\n"));

	MCP_VERIFY(Test.Call("save_project", { { "overwrite", true } }));
	QVERIFY(!IsModified());
	QCOMPARE(GetReason(), QJsonValue(QJsonValue::Undefined));
}

// Removes the colors that a test added.
class lcTestColors
{
public:
	~lcTestColors()
	{
		gColorList.erase(gColorList.begin() + mCount, gColorList.end());
	}

	size_t GetCount() const
	{
		return mCount;
	}

protected:
	size_t mCount = gColorList.size();
};

// The indices of the colors are the order in which they were used first, also if the list was changed by something else.
void lcMcpLargeTests::ColorIndices()
{
	const int DefaultIndex = lcGetColorIndex(16), RedIndex = lcGetColorIndex(4);

	{
		const lcTestColors Colors;
		const int Count = static_cast<int>(Colors.GetCount());

		QCOMPARE(lcFindColorIndex(0x807A3E1F), -1);
		QCOMPARE(lcGetColorIndex(0x27A3E1F), Count);
		QCOMPARE(lcGetColorIndex(0x801F3E7B), Count + 1);
		QCOMPARE(lcGetColorIndex(0x807A3E1F), Count);
		QCOMPARE(lcFindColorIndex(0x27A3E1F), -1);
		QCOMPARE(lcGetColorIndex(98765), Count + 2);
		QVERIFY(!lcIsKnownColor(98765));
		QCOMPARE(QString(gColorList[Count].Name), QString("Color 7A3E1F"));

		// The first one is used if there are two with the same code.
		lcColor Color = gColorList[RedIndex];
		gColorList.push_back(Color);
		Color.Code = 98766;
		gColorList.push_back(Color);
		QCOMPARE(lcGetColorIndex(4), RedIndex);
		QCOMPARE(lcGetColorIndex(98766), Count + 4);
		QVERIFY(lcIsKnownColor(98766));

		gColorList.pop_back();
		QCOMPARE(lcFindColorIndex(98766), -1);
		Color.Code = 98767;
		gColorList.back() = gColorList[RedIndex];
		gColorList.push_back(Color);
		QCOMPARE(lcGetColorIndex(98767), Count + 4);
	}

	QCOMPARE(lcFindColorIndex(0x807A3E1F), -1);
	QCOMPARE(lcGetColorIndex(16), DefaultIndex);
	QCOMPARE(lcGetColorIndex(4), RedIndex);
}

// The time must not grow with the square of the number of colors.
void lcMcpLargeTests::McpManyColors()
{
	constexpr int ColorCount = 40000;
	const lcTestColors Colors;
	QByteArray LDraw = "0 FILE main.ldr\n";

	for (int Index = 0; Index < ColorCount; Index++)
		LDraw += "1 0x2" + QByteArray::number(Index * 397 % 0x1000000, 16).rightJustified(6, '0') + ' ' + QByteArray::number(Index) + " 0 0 1 0 0 0 1 0 0 0 1 nothing.dat\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("colors.ldr"), LDraw));

	QElapsedTimer Timer;

	Timer.start();
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("colors.ldr") } }));
	QVERIFY2(Timer.elapsed() < 8000, qPrintable(QString::number(Timer.elapsed())));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = lcGetActiveProject()->GetMainModel()->GetPieces();
	QCOMPARE(Pieces.size(), size_t(ColorCount));
	QCOMPARE(Pieces[1]->GetColorCode(), quint32(LC_COLOR_LDRAW_DIRECT | 397));
}

// The geometry of all parts is requested at once, also of the ones that no piece uses.
void lcMcpLargeTests::McpManyDrawnParts()
{
	constexpr int PartCount = 40000;
	QByteArray LDraw = "0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 part7.dat\n";

	for (int Index = 0; Index < PartCount; Index++)
		LDraw += "0 FILE part" + QByteArray::number(Index) + ".dat\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 " + QByteArray::number(10 + Index % 50) + '\n';

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("parts.mpd"), LDraw));

	QElapsedTimer Timer;

	Timer.start();
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("parts.mpd") } }));
	QTRY_VERIFY_WITH_TIMEOUT(lcGetActiveProject()->GetModels().back()->GetPieceData()->GetAssetState() == lcAssetState::Loaded, 60000);
	QVERIFY2(Timer.elapsed() < 10000, qPrintable(QString::number(Timer.elapsed())));
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(PartCount + 1));
}

static const char* const gLevelsMessage = "there would be more than 250 levels of submodels";

// Two chains with 250 and 100 levels, and a model that can be anywhere in them.
static bool lcMcpLoadChains(lcMcpTestWindow& Test)
{
	return Test.Load(lcMcpMakeNestedModels(250, false, 'a') + lcMcpMakeNestedModels(100, false, 'b') + "0 FILE part.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
}

void lcMcpLargeTests::McpNestedModelsEdit()
{
	lcMcpTestWindow Test;
	QVERIFY(lcMcpLoadChains(Test));

	const auto Add = [&Test](const QString& Model, const QString& Part)
	{
		const QJsonObject Op = { { "op", "add" }, { "part", Part }, { "color", 16 }, { "position", QJsonArray{ 40, 0, 0 } } };

		return Test.Call("edit_model", { { "model", Model }, { "ops", QJsonArray{ Op } } });
	};

	// The 150th model has room for 100 more levels, which b0 has.
	MCP_ERROR(Add("a249.ldr", "part.ldr"), gLevelsMessage);
	MCP_ERROR(Add("a249.ldr", "b0.ldr"), gLevelsMessage);
	MCP_VERIFY(Add("a149.ldr", "b0.ldr"));
	MCP_ERROR(Add("a150.ldr", "b0.ldr"), gLevelsMessage);
	MCP_VERIFY(Add("a150.ldr", "b1.ldr"));
	MCP_VERIFY(Add("a248.ldr", "part.ldr"));

	// Placeholders can become a model.
	MCP_ERROR(Add("a249.ldr", "later.ldr"), gLevelsMessage);
	MCP_VERIFY(Add("a249.ldr", "3001.dat"));

	// b0 is in a149 now, and part.ldr in a248, where nothing more fits in.
	MCP_ERROR(Add("b99.ldr", "part.ldr"), gLevelsMessage);
	MCP_ERROR(Add("part.ldr", "later.ldr"), gLevelsMessage);

	// Changing the part of a piece is the same. Nothing is changed if one of the ops is wrong.
	lcModel* Model = lcGetActiveProject()->GetModel("a200.ldr");
	const QJsonArray Pieces = { Test.Call("get_model", { { "model", "a200.ldr" } }).Data.toObject()["pieces"].toArray()[0].toObject()["id"] };
	const QJsonArray Ops = { QJsonObject{ { "op", "set" }, { "pieces", Pieces }, { "color", 1 } }, QJsonObject{ { "op", "set" }, { "pieces", Pieces }, { "part", "b0.ldr" } } };
	MCP_ERROR(Test.Call("edit_model", { { "model", "a200.ldr" }, { "ops", Ops } }), gLevelsMessage);
	QCOMPARE(Model->GetPieces()[0]->GetColorCode(), quint32(4));

	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("saved.mpd") } }));
}

// Everything in the window that adds a piece or changes its part.
void lcMcpLargeTests::NestedModelsWindow()
{
	struct lcClipboardScope
	{
		~lcClipboardScope()
		{
			gApplication->mClipboard = Clipboard;
		}

		lcClipboardData Clipboard = gApplication->mClipboard;
	};

	const lcClipboardScope Scope;
	lcMcpTestWindow Test;
	QVERIFY(lcMcpLoadChains(Test));

	Project* Current = lcGetActiveProject();
	lcModel* Model = Current->GetModel("a200.ldr");
	lcPieceData* PieceData = Current->GetModel("b0.ldr")->GetPieceData();
	const auto GetText = [&Current]()
	{
		QString Text;
		QTextStream Stream(&Text);
		Current->Save(Stream);
		Stream.flush();

		return Text;
	};

	// Closes the message that the function shows and returns its text.
	const auto GetMessage = [](const std::function<void()>& Function)
	{
		QTimer Timer;
		QString Text;

		QObject::connect(&Timer, &QTimer::timeout, &Timer, [&Text]()
		{
			QMessageBox* MessageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());

			if (!MessageBox)
				return;

			Text = MessageBox->text();
			MessageBox->accept();
		});

		Timer.start(10);
		Function();

		return Text;
	};

	Current->SetActiveModel(Model, true);
	const QString Before = GetText();
	lcPiece* Piece = Model->GetPieces()[0].get();

	QVERIFY(GetMessage([&]() { QVERIFY(!Model->AddPieceAction(PieceData, LC_PIECE_SECTION_INVALID)); }).contains(gLevelsMessage));
	const lcResult<void> PropertyResult = Model->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceId, QVariant::fromValue<void*>(PieceData), lcModelHistoryEditMerge::PropertiesEdit);
	QVERIFY(!PropertyResult);
	QVERIFY2(PropertyResult.error().contains(gLevelsMessage), qPrintable(PropertyResult.error()));

	lcFindReplaceParams Params;
	Params.FindPieceData = Piece->mPieceData.Get();
	Params.FindColorIndex = Piece->GetColorIndex();
	Params.ReplacePieceData = lcPieceDataRef(PieceData);
	Params.ReplaceColorIndex = lcGetColorIndex(LC_COLOR_NOCOLOR);
	QVERIFY(GetMessage([&]() { Model->FindReplacePiece(Params, lcFindReplaceAction::ReplaceAll); }).contains(gLevelsMessage));

	gApplication->mClipboard.Data = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 b0.ldr\n";
	const lcResult<void> PasteResult = Model->Paste(false);
	QVERIFY(!PasteResult);
	QVERIFY(PasteResult.error().contains(gLevelsMessage));

	QCOMPARE(GetText(), Before);
	QVERIFY(!Model->CanUndo());

	// The selected submodel would be one level further down.
	lcModel* NewModel = Current->GetModel("part.ldr");
	Model->SetSelectionAndFocusAction({ Piece }, Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	QVERIFY(GetMessage([&]() { Model->MoveSelectionToModel(NewModel); }).contains(gLevelsMessage));
	QCOMPARE(GetText(), Before);

	// Redo can't bring a submodel back that got more levels in between.
	lcModel* Other = Current->GetModel("part.ldr");
	Current->SetActiveModel(Current->GetModel("a248.ldr"), true);
	lcModel* Above = Current->GetActiveModel();
	QVERIFY(Above->AddPieceAction(Other->GetPieceData(), LC_PIECE_SECTION_INVALID));
	QVERIFY(Above->Undo());
	MCP_VERIFY(Test.Call("put_model", { { "name", "part.ldr" }, { "ldraw", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 b0.ldr\n" }, { "replace", true } }));

	const lcMcpToolResult Redone = Test.Call("redo", { { "model", "a248.ldr" } });
	QVERIFY(!Redone.Ok);
	QVERIFY2(Redone.Text.contains(gLevelsMessage), qPrintable(Redone.Text));
	QVERIFY(GetMessage([&]() { Test.Window->HandleCommand(LC_EDIT_REDO); }).contains(gLevelsMessage));

	// Nothing changed, and it works when there are fewer levels again.
	QCOMPARE(Above->GetPieces().size(), size_t(1));
	QVERIFY(Above->CanRedo());
	MCP_VERIFY(Test.Call("put_model", { { "name", "part.ldr" }, { "ldraw", "0 Empty\n" }, { "replace", true } }));
	MCP_VERIFY(Test.Call("redo", { { "model", "a248.ldr" } }));
	QCOMPARE(Above->GetPieces().size(), size_t(2));
	MCP_VERIFY(Test.Call("undo", { { "model", "a248.ldr" } }));

	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("saved.mpd") }, { "discard_changes", true } }));
}

void lcMcpLargeTests::McpNestedModelsCrash_data()
{
	QTest::addColumn<QString>("Tool");
	QTest::addColumn<bool>("SubmodelsFirst");

	QTest::newRow("import") << "import_models" << false;
	QTest::newRow("import, submodels first") << "import_models" << true;
	QTest::newRow("open") << "open_project" << false;
	QTest::newRow("open, submodels first") << "open_project" << true;
}

void lcMcpLargeTests::McpNestedModelsCrash()
{
	QFETCH(QString, Tool);
	QFETCH(bool, SubmodelsFirst);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));
	QVERIFY(lcMcpWriteFile(Test.FilePath("deep.mpd"), lcMcpMakeNestedModels(100000, SubmodelsFirst)));
	MCP_ERROR(Test.Call(Tool.toLatin1().constData(), { { "path", Test.FilePath("deep.mpd") } }), "levels of submodels");
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(1));
}

void lcMcpLargeTests::McpOutOfMemory()
{
	class lcMemoryCommands : public lcMcpCommands
	{
	public:
		lcMemoryCommands()
		{
			const auto Handler = static_cast<lcMcpToolResult (lcMcpCommands::*)(const QJsonObject&)>(&lcMemoryCommands::UseAllMemory);

			mCommands.push_back(lcMcpCommand{ "use_memory", "Use memory", "", QJsonObject(), lcMcpAccess::Read, false, Handler });
			mCommands.push_back(lcMcpCommand{ "change_memory", "Change memory", "", QJsonObject(), lcMcpAccess::Change, false, Handler });
		}

		lcMcpToolResult UseAllMemory(const QJsonObject&)
		{
			throw std::bad_alloc();
		}
	};

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	lcMemoryCommands Commands;
	const lcMcpToolResult Result = Commands.CallTool("use_memory", QJsonObject());
	QVERIFY(!Result.Ok);
	QCOMPARE(Result.Text, QString("There is not enough memory for this."));
	QVERIFY(Commands.CallTool("change_memory", QJsonObject()).Text.contains("can be changed in part"));
	QVERIFY(Commands.CallTool("get_project", QJsonObject()).Ok);
}

// Each tab has a view with its own memory for the picture, so the tools don't keep one for each model that they showed.
void lcMcpLargeTests::McpModelTabs()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n0 FILE user.ldr\n0 FILE last.ldr\n"));

	const QTabWidget* const Tabs = qobject_cast<QTabWidget*>(gMainWindow->centralWidget());
	QVERIFY(Tabs);

	const auto HasTab = [Tabs](const QString& Name)
	{
		for (int TabIndex = 0; TabIndex < Tabs->count(); TabIndex++)
			if (static_cast<const lcModelTabWidget*>(Tabs->widget(TabIndex))->GetModel()->GetFileName() == Name)
				return true;

		return false;
	};

	// The tabs that the user opened stay.
	lcGetActiveProject()->SetActiveModel("main.ldr", true);
	lcGetActiveProject()->SetActiveModel("user.ldr", true);

	const int UserTabs = Tabs->count();

	for (int ModelIndex = 0; ModelIndex < 3 * LC_MAX_TOOL_TABS; ModelIndex++)
	{
		const QString Name = QString("model%1.ldr").arg(ModelIndex);

		QVERIFY(Test.Call("add_model", { { "name", Name } }).Ok);
		QCOMPARE(lcGetActiveProject()->GetActiveModel()->GetFileName(), Name);
		QVERIFY(HasTab(Name));
	}

	QCOMPARE(Tabs->count(), UserTabs + LC_MAX_TOOL_TABS);
	QVERIFY(HasTab("main.ldr") && HasTab("user.ldr") && !HasTab("model0.ldr"));

	// Models without a tab can be shown again, and the ones with a tab don't need another one.
	QVERIFY(Test.Call("set_active_model", { { "model", "model0.ldr" } }).Ok);
	QCOMPARE(Tabs->count(), UserTabs + LC_MAX_TOOL_TABS);
	QVERIFY(HasTab("model0.ldr"));

	QVERIFY(Test.Call("set_active_model", { { "model", "user.ldr" } }).Ok);
	QCOMPARE(lcGetActiveProject()->GetActiveModel()->GetFileName(), QString("user.ldr"));
	QCOMPARE(Tabs->count(), UserTabs + LC_MAX_TOOL_TABS);
	QCOMPARE(static_cast<int>(lcGetActiveProject()->GetModels().size()), 3 + 3 * LC_MAX_TOOL_TABS);
}
