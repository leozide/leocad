#include "lc_global.h"
#include "lc_mcpinstructions_test.h"
#include "lc_rendertestproject.h"
#include "lc_instructionsdialog.h"

static const char* const gMcpInstructionsModel =
	"0 FILE main.ldr\n"
	"1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 STEP\n"
	"1 16 0 -24 0 1 0 0 0 1 0 0 0 1 wall.ldr\n"
	"1 16 0 -48 0 1 0 0 0 1 0 0 0 1 wall.ldr\n"
	"0 STEP\n"
	"1 0x2FF8000 0 -72 0 1 0 0 0 1 0 0 0 1 3003.dat\n"
	"0 FILE wall.ldr\n"
	"1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 STEP\n"
	"1 1 0 -24 0 1 0 0 0 1 0 0 0 1 3003.dat\n";

static QJsonObject lcMcpStepOp(int Step, QJsonObject Op = QJsonObject())
{
	Op.insert("op", "step");
	Op.insert("step", Step);

	return Op;
}

static lcMcpToolResult lcMcpEditInstructions(lcMcpTestWindow& Test, const QJsonArray& Ops)
{
	return Test.Call("edit_instructions", { { "ops", Ops } });
}

void lcMcpInstructionsTests::McpGetInstructions()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	const lcMcpToolResult Result = Test.Call("get_instructions");
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Data = Result.Data.toObject();
	const QJsonArray Pages = Data["pages"].toArray();

	QCOMPARE(Data["page_count"].toInt(), 6);
	QCOMPARE(Pages.size(), 6);
	QVERIFY(!Data.contains("next_page"));
	QCOMPARE(Data["page_setup"].toObject()["size"].toArray(), QJsonArray({ 210, 297 }));

	const QJsonObject Wall = Pages[1].toObject()["steps"].toArray()[0].toObject();
	QCOMPARE(Pages[1].toObject()["page"].toInt(), 2);
	QCOMPARE(Wall["model"].toString(), QString("wall.ldr"));
	QCOMPARE(Wall["step"].toInt(), 1);
	QCOMPARE(Wall["multiplier"].toInt(), 2);
	QCOMPARE(Wall["parts"].toArray(), QJsonArray({ QJsonObject{ { "part", "3001.dat" }, { "color", 1 }, { "count", 1 } } }));
	QCOMPARE(Wall["view"].toObject(), QJsonObject({ { "latitude", 30 }, { "longitude", 45 }, { "roll", 0 }, { "zoom", 1 }, { "own", false } }));

	const QJsonObject Last = Pages[4].toObject()["steps"].toArray()[0].toObject();
	QCOMPARE(Last["model"].toString(), QString("main.ldr"));
	QCOMPARE(Last["parts"].toArray()[0].toObject()["color"].toString(), QString("#FF8000"));
	QCOMPARE(Pages[5].toObject()["title"].toString(), QString("Parts List"));
	QCOMPARE(Pages[5].toObject()["kinds_of_parts"].toInt(), 4);

	const QJsonObject Part = Test.Call("get_instructions", { { "first_page", 3 }, { "limit", 2 } }).Data.toObject();
	QCOMPARE(Part["pages"].toArray(), QJsonArray({ Pages[2], Pages[3] }));
	QCOMPARE(Part["next_page"].toInt(), 5);

	QVERIFY(!gApplication->mProject->IsModified());
}

void lcMcpInstructionsTests::McpGetInstructionsWarnings()
{
	QByteArray Bricks("0 FILE main.ldr\n");

	for (int Brick = 0; Brick < 30; Brick++)
		Bricks += "1 4 0 " + QByteArray::number(Brick * -24) + " 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Bricks));
	QVERIFY(Test.Call("get_instructions").Text.contains("suggest_steps for them: main.ldr"));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", Test.GetIds() } } }));

	const QJsonObject Data = Test.Call("get_instructions").Data.toObject();
	QCOMPARE(Data["page_count"].toInt(), 0);
	QCOMPARE(Data["warnings"].toArray().size(), 1);
}

void lcMcpInstructionsTests::McpEditInstructions()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	const QString Before = Test.GetLDraw();
	const auto GetStep = [&Test](int Page, int Step)
	{
		return Test.Call("get_instructions").Data.toObject()["pages"].toArray()[Page - 1].toObject()["steps"].toArray()[Step].toObject();
	};

	const lcMcpToolResult Result = lcMcpEditInstructions(Test, { QJsonObject{ { "op", "page_setup" }, { "paper", "a5" }, { "landscape", true }, { "margins", QJsonArray{ 5, 6, 7, 8 } }, { "columns", 2 }, { "bom", false } },
		lcMcpStepOp(3, { { "view", QJsonObject{ { "longitude", -120 }, { "zoom", 1.5 } } }, { "page_break", true } }) });

	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["changed"].toBool(), true);
	QCOMPARE(Result.Data.toObject()["model"].toString(), QString("main.ldr"));
	QCOMPARE(Result.Data.toObject()["page_count"].toInt(), 4);
	QCOMPARE(Result.Data.toObject()["pages"].toArray(), QJsonArray({ 4 }));

	const QJsonObject Setup = Test.Call("get_instructions").Data.toObject()["page_setup"].toObject();
	QCOMPARE(Setup["size"].toArray(), QJsonArray({ 210, 148 }));
	QCOMPARE(Setup["margins"].toArray(), QJsonArray({ 5, 6, 7, 8 }));

	const QJsonObject Step = GetStep(4, 0);
	QCOMPARE(Step["step"].toInt(), 3);
	QVERIFY(Step["page_break"].toBool());
	QCOMPARE(Step["view"].toObject(), QJsonObject({ { "latitude", 30 }, { "longitude", -120 }, { "roll", 0 }, { "zoom", 1.5 }, { "own", true } }));

	const QString Changed = Test.GetLDraw();
	QVERIFY2(Changed.contains("INSTRUCTIONS STEP 3 VIEW 30 -120 0 ZOOM 1.5") && Changed.contains("INSTRUCTIONS STEP 3 PAGE_BREAK"), qPrintable(Changed));

	// Nothing to do is no undo step.
	QCOMPARE(lcMcpEditInstructions(Test, { lcMcpStepOp(3, { { "page_break", true } }) }).Data.toObject()["changed"].toBool(), false);

	// All ops of a call are one undo step.
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	QVERIFY(!gApplication->mProject->IsModified());
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Test.GetLDraw(), Changed);

	// What is left out stays, and a view can be removed.
	MCP_VERIFY(lcMcpEditInstructions(Test, { lcMcpStepOp(3, { { "view", QJsonObject{ { "latitude", -10 }, { "this_step_only", true } } } }) }));
	QCOMPARE(GetStep(4, 0)["view"].toObject(), QJsonObject({ { "latitude", -10 }, { "longitude", -120 }, { "roll", 0 }, { "zoom", 1.5 }, { "own", true }, { "this_step_only", true } }));
	MCP_VERIFY(lcMcpEditInstructions(Test, { lcMcpStepOp(3, { { "reset_view", true }, { "page_break", false } }) }));
	QVERIFY(!Test.GetLDraw().contains("INSTRUCTIONS STEP"));

	// The pieces of a hidden step come later.
	const lcMcpToolResult Hidden = lcMcpEditInstructions(Test, { lcMcpStepOp(1, { { "model", "wall.ldr" }, { "hidden", true } }) });
	QCOMPARE(Hidden.Data.toObject()["model"].toString(), QString("wall.ldr"));
	QCOMPARE(Hidden.Data.toObject()["pages"].toArray(), QJsonArray({ 2 }));
	QCOMPARE(GetStep(2, 0)["step"].toInt(), 2);
	QCOMPARE(GetStep(2, 0)["first_step"].toInt(), 1);
	QCOMPARE(GetStep(2, 0)["parts"].toArray().size(), 2);

	MCP_VERIFY(lcMcpEditInstructions(Test, { QJsonObject{ { "op", "clear" }, { "model", "wall.ldr" } } }));
	QCOMPARE(GetStep(2, 0)["step"].toInt(), 1);
}

// A client is told about lines that are not in the model.
void lcMcpInstructionsTests::McpInstructionsIgnoredLines()
{
	const QByteArray Prefix = "0 !LEOCAD INSTRUCTIONS ", Piece = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";
	QByteArray Unknown;

	for (int Line = 0; Line < 1001; Line++)
		Unknown += Prefix + "STYLE " + QByteArray::number(Line) + "\n";

	lcMcpTestWindow Test;
	const auto GetWarnings = [](const lcMcpToolResult& Result)
	{
		QStringList Warnings;

		for (const QJsonValue& Warning : Result.Data.toObject()["warnings"].toArray())
			Warnings.append(Warning.toString());

		return Warnings.filter("building instructions");
	};
	const auto PutModel = [&Test](const QByteArray& LDraw)
	{
		return Test.Call("put_model", { { "name", "wall.ldr" }, { "ldraw", QString::fromLatin1(LDraw) }, { "replace", true } });
	};

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Piece));

	// The same warning every time, but not for something else.
	for (const QByteArray& Ignored : { Prefix + "STEP 10001 HIDDEN\n", Unknown, Unknown })
	{
		const lcMcpToolResult Result = PutModel(Piece + Ignored);

		QVERIFY2(Result.Ok, qPrintable(Result.Text));
		QCOMPARE(GetWarnings(Result).size(), 1);
		QVERIFY(GetWarnings(Result).front().contains("wall.ldr") && Result.Text.contains("Warning: "));
		QCOMPARE(GetWarnings(PutModel(Piece + Prefix + "STEP 1 HIDDEN\n")), QStringList());
	}

	// Damaged lines, and the ones that stay.
	for (const char* Ignored : { "STEP 1 RECT STEP_IMAGE nan 0 1 1", "STEP 1 RECT STEP_IMAGE 0 0 99 1", "STEP 1 RECT STEP_IMAGE 0 0 1", "STEP 1 RECT CALLOUT 0 0 1 1 other.ldr", "STEP 1 CALLOUT", "STEP 0 HIDDEN", "STEP x HIDDEN", "STEP 1 VIEW 100 0 0",
		"STEP 1 VIEW 1 0 0 ZOOM inf", "PAGE SIZE 1 1", "PAGE MARGINS 200 0 200 0", "PAGE ROWS 0", "PAGE DIRECTION UP", "SHOW BOM yes" })
	{
		const lcMcpToolResult Result = PutModel(Piece + Prefix + Ignored + '\n');

		QVERIFY2(Result.Ok, qPrintable(Result.Text));
		QVERIFY2(GetWarnings(Result).size() == 1, Ignored);
		QVERIFY2(GetWarnings(Result).front().contains("wall.ldr") && GetWarnings(Result).front().contains("make no sense"), qPrintable(Result.Text));
	}

	QCOMPARE(GetWarnings(PutModel(Piece + Prefix + "STEP 1 CALLOUT " + QByteArray(300, 'n') + ".ldr\n" + Prefix + "STEP 1 RECT PARTS_LIST x\n")).size(), 1);
	QCOMPARE(GetWarnings(PutModel(Piece + Prefix + "STEP 1 CALLOUT a.ldr\n" + Prefix + "STEP 1 RECT CALLOUT 0 0 1 1 a.ldr\n" + Prefix + "STEP 1 RECT ARROW nan\n" + Prefix + "PAGE SIZE 100 100 COLOR 4\n" + Prefix + "SHOW LOGO big\n" + Prefix + "STEP\n" + Prefix + "STEP 1\n")), QStringList());

	// The project doesn't have the model of a call that failed.
	QVERIFY(!PutModel(Piece + Unknown + "1 16 0 0 0 1 0 0 0 1 0 0 0 1 wall.ldr\n").Ok);
	QVERIFY(gApplication->mProject->GetLoadWarningDetails().empty());

	// The files that are imported.
	QTemporaryDir Folder;
	QFile File(Folder.filePath("house.mpd"));

	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE door.ldr\n" + Piece + "0 FILE roof.ldr\n" + Piece + Prefix + "STEP 10001 HIDDEN\n");
	File.close();

	const lcMcpToolResult Imported = Test.Call("import_models", { { "path", File.fileName() } });
	QVERIFY2(Imported.Ok, qPrintable(Imported.Text));
	QCOMPARE(GetWarnings(Imported).size(), 1);
	QVERIFY(GetWarnings(Imported).front().contains("roof.ldr"));

	// The file that is opened.
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE door.ldr\n" + Piece + Prefix + "STEP 1 RECT PARTS_LIST 0 0 nan 1\n");
	File.close();

	const lcMcpToolResult Opened = Test.Call("open_project", { { "path", File.fileName() }, { "discard_changes", true } });
	QVERIFY2(Opened.Ok, qPrintable(Opened.Text));
	QVERIFY2(Opened.Text.contains("make no sense"), qPrintable(Opened.Text));
}

void lcMcpInstructionsTests::McpInstructionsCallouts()
{
	lcMcpTestWindow Test;
	const QByteArray Line = "1 16 0 -96 0 1 0 0 0 1 0 0 0 1 wall.ldr\n";
	QVERIFY(Test.Load(QByteArray(gMcpInstructionsModel).replace("0 FILE wall.ldr\n", "0 STEP\n" + Line + "0 FILE wall.ldr\n")));

	const QString Before = Test.GetLDraw();
	const auto GetSteps = [&Test](int Page)
	{
		return Test.Call("get_instructions").Data.toObject()["pages"].toArray()[Page - 1].toObject()["steps"].toArray();
	};
	const auto MakeOp = [](QJsonObject Op = QJsonObject())
	{
		Op.insert("op", "callout");
		Op.insert("submodel", "Wall.ldr");

		return Op;
	};

	// All uses by default.
	const lcMcpToolResult Result = lcMcpEditInstructions(Test, { MakeOp() });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["page_count"].toInt(), 5);
	QCOMPARE(Result.Data.toObject()["pages"].toArray(), QJsonArray({ 2, 4 }));
	QVERIFY(Result.Data.toObject()["warnings"].toArray().isEmpty());

	const QString Changed = Test.GetLDraw();
	QVERIFY2(Changed.contains("INSTRUCTIONS STEP 2 CALLOUT wall.ldr") && Changed.contains("INSTRUCTIONS STEP 4 CALLOUT wall.ldr"), qPrintable(Changed));

	const QJsonArray Steps = GetSteps(2);
	QCOMPARE(Steps.size(), 1);
	QCOMPARE(Steps[0].toObject()["parts"].toArray(), QJsonArray());

	const QJsonObject Callout = Steps[0].toObject()["callouts"].toArray()[0].toObject();
	QCOMPARE(Callout["submodel"].toString(), QString("wall.ldr"));
	QCOMPARE(Callout["multiplier"].toInt(), 2);
	QCOMPARE(Callout["steps"].toArray().size(), 2);
	QCOMPARE(Callout["steps"].toArray()[1].toObject()["model"].toString(), QString("wall.ldr"));
	QCOMPARE(Callout["steps"].toArray()[1].toObject()["parts"].toArray().size(), 1);
	QCOMPARE(GetSteps(4)[0].toObject()["callouts"].toArray()[0].toObject()["multiplier"].toInt(), 1);
	QVERIFY(Test.Call("get_instructions").Text.contains("callout wall.ldr, build it 2 times"));

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	MCP_VERIFY(Test.Call("redo"));

	// One use has pages of its own again.
	MCP_VERIFY(lcMcpEditInstructions(Test, { MakeOp({ { "step", 2 }, { "callout", false } }) }));
	QCOMPARE(GetSteps(2)[0].toObject()["model"].toString(), QString("wall.ldr"));
	QVERIFY(!Test.GetLDraw().contains("STEP 2 CALLOUT") && Test.GetLDraw().contains("STEP 4 CALLOUT"));

	// A callout that a step doesn't use any more is reported, and can be removed.
	QJsonArray Ids;
	Ids.append(Test.GetIds()[4]);
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "set" }, { "pieces", Ids }, { "step", 1 } }, QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 1 }, { "position", QJsonArray{ 0, -120, 0 } }, { "step", 4 } } }));
	QVERIFY(Test.Call("get_instructions").Data.toObject()["warnings"].toArray()[0].toString().contains("main.ldr step 4: There is no callout for wall.ldr"));
	MCP_VERIFY(lcMcpEditInstructions(Test, { MakeOp({ { "callout", false } }) }));
	QVERIFY(Test.Call("get_instructions").Data.toObject()["warnings"].toArray().isEmpty() && !Test.GetLDraw().contains("CALLOUT"));

	// The reason why a callout isn't shown.
	QByteArray Tower;

	for (int Step = 0; Step < 7; Step++)
		Tower += "1 4 0 " + QByteArray::number(Step * -24) + " 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n";

	MCP_VERIFY(Test.Call("put_model", { { "name", "wall.ldr" }, { "ldraw", QString::fromLatin1(Tower) }, { "replace", true } }));

	const lcMcpToolResult Long = lcMcpEditInstructions(Test, { MakeOp({ { "step", 2 } }) });
	QVERIFY2(Long.Ok && Long.Data.toObject()["warnings"].toArray()[0].toString().contains("callouts can only have 6"), qPrintable(Long.Text));
}

void lcMcpInstructionsTests::McpInstructionsMoveItems()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	const QString Before = Test.GetLDraw();
	const QJsonObject Callout{ { "op", "callout" }, { "submodel", "wall.ldr" } };
	const auto MakeOp = [](const char* Item, const QJsonArray& Rect, const QJsonObject& Arguments = QJsonObject())
	{
		QJsonObject Op = Arguments;

		Op.insert("op", "move_item");
		Op.insert("step", 2);
		Op.insert("item", Item);
		Op.insert("rect", Rect);

		return Op;
	};
	const auto GetItems = [&Test]()
	{
		return Test.Call("get_instructions").Data.toObject()["pages"].toArray()[1].toObject()["steps"].toArray()[0].toObject()["items"].toArray();
	};

	// All in one undo step.
	const lcMcpToolResult Result = lcMcpEditInstructions(Test, { Callout, MakeOp("picture", { 0, 0.3, 0.5, 0.5 }), MakeOp("callout", { 0.55, 0.2, 0.45, 0.6 }, { { "submodel", "WALL.ldr" } }) });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QVERIFY2(Result.Data.toObject()["warnings"].toArray().isEmpty(), qPrintable(Result.Text));

	const QString Changed = Test.GetLDraw();
	QVERIFY2(Changed.contains("STEP 2 RECT STEP_IMAGE 0 0.3 0.5 0.5") && Changed.contains("STEP 2 RECT CALLOUT 0.55 0.2 0.45 0.6 wall.ldr"), qPrintable(Changed));

	// Only the ones that were moved are listed.
	const QJsonArray Items = GetItems();
	QCOMPARE(Items.size(), 2);
	QCOMPARE(Items[0].toObject()["item"].toString(), QString("picture"));
	QCOMPARE(Items[1].toObject()["submodel"].toString(), QString("wall.ldr"));

	const QJsonArray Rect = Items[1].toObject()["rect"].toArray();
	QVERIFY(qAbs(Rect[0].toDouble() - 0.55) < 0.001 && qAbs(Rect[1].toDouble() - 0.2) < 0.001 && qAbs(Rect[2].toDouble() - 0.45) < 0.001 && qAbs(Rect[3].toDouble() - 0.6) < 0.001);

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Test.GetLDraw(), Changed);

	// Overlaps are allowed and reported.
	const lcMcpToolResult Overlap = lcMcpEditInstructions(Test, { MakeOp("step_number", { 0.6, 0.4, 0.1, 0.1 }) });
	QVERIFY2(Overlap.Ok && Overlap.Data.toObject()["warnings"].toArray()[0].toString().contains("main.ldr step 2: These overlap: the number of step 2 and the callout for wall.ldr"), qPrintable(Overlap.Text));

	MCP_VERIFY(lcMcpEditInstructions(Test, { QJsonObject{ { "op", "reset_items" }, { "step", 2 }, { "item", "step_number" } } }));
	QCOMPARE(Test.GetLDraw(), Changed);
	MCP_VERIFY(lcMcpEditInstructions(Test, { QJsonObject{ { "op", "reset_items" }, { "step", 2 } } }));
	QVERIFY(GetItems().isEmpty() && !Test.GetLDraw().contains("RECT") && Test.GetLDraw().contains("CALLOUT"));

	// The place goes with the callout.
	MCP_VERIFY(lcMcpEditInstructions(Test, { MakeOp("callout", { 0.5, 0.2, 0.45, 0.6 }, { { "submodel", "wall.ldr" } }) }));
	QVERIFY(Test.GetLDraw().contains("RECT CALLOUT"));
	MCP_VERIFY(lcMcpEditInstructions(Test, { QJsonObject{ { "op", "callout" }, { "submodel", "wall.ldr" }, { "callout", false } } }));
	QCOMPARE(Test.GetLDraw(), Before);
}

void lcMcpInstructionsTests::McpEditInstructionsErrors_data()
{
	QTest::addColumn<QJsonArray>("Ops");
	QTest::addColumn<QString>("Error");

	const QJsonObject View{ { "longitude", 10 } };

	QTest::newRow("no ops") << QJsonArray() << "no ops";
	QTest::newRow("unknown op") << QJsonArray{ QJsonObject{ { "op", "arrow" } } } << "op";
	QTest::newRow("callout without submodel") << QJsonArray{ QJsonObject{ { "op", "callout" } } } << "submodel is required";
	QTest::newRow("callout of an unknown model") << QJsonArray{ QJsonObject{ { "op", "callout" }, { "submodel", "roof.ldr" } } } << "no model 'roof.ldr'";
	QTest::newRow("callout of an unused model") << QJsonArray{ QJsonObject{ { "op", "callout" }, { "submodel", "main.ldr" } } } << "main.ldr doesn't use 'main.ldr'";
	QTest::newRow("callout of another step") << QJsonArray{ QJsonObject{ { "op", "callout" }, { "submodel", "wall.ldr" }, { "step", 1 } } } << "step 1 of main.ldr doesn't use";
	QTest::newRow("callout in the submodel") << QJsonArray{ QJsonObject{ { "op", "callout" }, { "model", "wall.ldr" }, { "submodel", "wall.ldr" } } } << "wall.ldr doesn't use";
	QTest::newRow("item without step") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "item", "picture" } } } << "step is required";
	QTest::newRow("item of a missing step") << QJsonArray{ QJsonObject{ { "op", "reset_items" }, { "step", 99 } } } << "no step 99";
	QTest::newRow("no item") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "rect", QJsonArray{ 0, 0, 1, 1 } } } } << "item is required";
	QTest::newRow("unknown item") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "item", "arrow" }, { "rect", QJsonArray{ 0, 0, 1, 1 } } } } << "item";
	QTest::newRow("no rect") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "item", "picture" } } } << "rect must have 4 numbers";
	QTest::newRow("short rect") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "item", "picture" }, { "rect", QJsonArray{ 0, 0, 1 } } } } << "rect must have 4 numbers";
	QTest::newRow("empty rect") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "item", "picture" }, { "rect", QJsonArray{ 0, 0, 0, 1 } } } } << "larger than 0";
	QTest::newRow("large rect") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "item", "picture" }, { "rect", QJsonArray{ 0, 0, 21, 1 } } } } << "20";
	QTest::newRow("submodel of a picture") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 1 }, { "item", "picture" }, { "submodel", "wall.ldr" }, { "rect", QJsonArray{ 0, 0, 1, 1 } } } } << "only for callouts";
	QTest::newRow("callout that isn't one") << QJsonArray{ QJsonObject{ { "op", "move_item" }, { "step", 2 }, { "item", "callout" }, { "submodel", "wall.ldr" }, { "rect", QJsonArray{ 0, 0, 1, 1 } } } } << "is not a callout of step 2";
	QTest::newRow("submodel of a step") << QJsonArray{ lcMcpStepOp(1, { { "submodel", "wall.ldr" } }) } << "submodel can't be used";
	QTest::newRow("no step") << QJsonArray{ QJsonObject{ { "op", "step" }, { "hidden", true } } } << "step is required";
	QTest::newRow("step 0") << QJsonArray{ lcMcpStepOp(0) } << "step";
	QTest::newRow("no such step") << QJsonArray{ lcMcpStepOp(4, { { "hidden", true } }) } << "the last step is 3";
	QTest::newRow("no such model") << QJsonArray{ lcMcpStepOp(1, { { "model", "roof.ldr" } }) } << "roof.ldr";
	QTest::newRow("two models") << QJsonArray{ lcMcpStepOp(1, { { "hidden", true } }), lcMcpStepOp(1, { { "model", "wall.ldr" }, { "hidden", true } }) } << "one call for each model";
	QTest::newRow("later error") << QJsonArray{ lcMcpStepOp(1, { { "hidden", true } }), lcMcpStepOp(9) } << "Op 1";
	QTest::newRow("latitude") << QJsonArray{ lcMcpStepOp(1, { { "view", QJsonObject{ { "latitude", 91 } } } }) } << "latitude";
	QTest::newRow("zoom") << QJsonArray{ lcMcpStepOp(1, { { "view", QJsonObject{ { "zoom", 0 } } } }) } << "zoom";
	QTest::newRow("view and reset") << QJsonArray{ lcMcpStepOp(1, { { "view", View }, { "reset_view", true } }) } << "either view or reset_view";
	QTest::newRow("argument of another op") << QJsonArray{ lcMcpStepOp(1, { { "rows", 2 } }) } << "rows can't be used";
	QTest::newRow("setup of a submodel") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "model", "wall.ldr" }, { "rows", 2 } } } << "belongs to the main model";
	QTest::newRow("paper and size") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "paper", "a4" }, { "size", QJsonArray{ 100, 100 } } } } << "either paper or size";
	QTest::newRow("one number as size") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "size", QJsonArray{ 100 } } } } << "2 numbers";
	QTest::newRow("empty size") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "size", QJsonArray() } } } << "2 numbers";
	QTest::newRow("three margins") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "margins", QJsonArray{ 1, 2, 3 } } } } << "4 numbers";
	QTest::newRow("large margins") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "margins", QJsonArray{ 105, 10, 105, 10 } } } } << "margins";
	QTest::newRow("too many columns") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "columns", 11 } } } << "columns";
	QTest::newRow("huge paper") << QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "size", QJsonArray{ 1e9, 100 } } } } << "size";
}

void lcMcpInstructionsTests::McpEditInstructionsErrors()
{
	QFETCH(QJsonArray, Ops);
	QFETCH(QString, Error);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	MCP_ERROR(lcMcpEditInstructions(Test, Ops), Error);
	QVERIFY(!gApplication->mProject->IsModified());
}

// The window is modal and has pointers to the models, so nothing can change them.
void lcMcpInstructionsTests::McpInstructionsWindowIsOpen()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	{
		lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);

		Dialog.setWindowModality(Qt::ApplicationModal);
		Dialog.show();
		MCP_VERIFY(Test.Call("get_instructions"));
		MCP_ERROR(Test.Call("insert_step"), "the window 'Instructions' is open");
	}

	MCP_VERIFY(Test.Call("get_instructions"));
}

void lcMcpInstructionsTests::McpInstructionsErrors()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	MCP_ERROR(Test.Call("get_instructions", { { "first_page", 7 } }), "the last page is 6");
	MCP_ERROR(Test.Call("get_instructions", { { "limit", 1000 } }), "limit");
	MCP_ERROR(Test.Call("get_instructions_page"), "page");
	MCP_ERROR(Test.Call("get_instructions_page", { { "page", 7 } }), "the last page is 6");
	MCP_ERROR(Test.Call("get_instructions_page", { { "page", 1 }, { "width", 5000 } }), "width");

	const auto Export = [&Test](const QString& Path, QJsonObject Arguments = QJsonObject())
	{
		Arguments.insert("path", Path);

		if (!Arguments.contains("format"))
			Arguments.insert("format", "pdf");

		return Test.Call("export_instructions", Arguments);
	};

	MCP_ERROR(Export("pages.pdf"), "not an absolute path");
	MCP_ERROR(Export(Test.FilePath("pages.png")), "must have the extension");
	MCP_ERROR(Export(Test.FilePath("pages.svg"), { { "format", "svg" } }), "format");
	MCP_ERROR(Export(Test.FilePath("pages.pdf"), { { "dpi", 10000 } }), "dpi");
	MCP_ERROR(Export(Test.FilePath("pages.pdf"), { { "first_page", 3 }, { "last_page", 2 } }), "no pages from 3 to 2");
	MCP_ERROR(Export(Test.FilePath("pages.pdf"), { { "last_page", 7 } }), "the last page is 6");
	MCP_ERROR(Export(Test.FilePath("missing/pages.pdf")), "does not exist");
	QCOMPARE(QDir(Test.FilePath("")).entryList(QDir::Files), QStringList("model.mpd"));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", Test.GetIds() } } }));
	MCP_ERROR(Test.Call("get_instructions_page", { { "page", 1 } }), "no pages");
	MCP_ERROR(Export(Test.FilePath("pages.pdf")), "no pages");
}

void lcMcpInstructionsTests::McpGetInstructionsPage()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	const lcMcpToolResult Result = Test.Call("get_instructions_page", { { "page", 2 }, { "width", 400 } });

	QVERIFY2(Result.Ok && Result.Images.size() == 1, qPrintable(Result.Text));
	QVERIFY(Result.Text.contains("wall.ldr step 1") && Result.Text.contains("Page 2 of 6"));
	QCOMPARE(QImage::fromData(Result.Images[0].Bytes, "PNG").size(), QSize(400, 566));

	// The same page again, and another one.
	QCOMPARE(Test.Call("get_instructions_page", { { "page", 2 }, { "width", 400 } }).Images[0].Bytes, Result.Images[0].Bytes);
	QVERIFY(Test.Call("get_instructions_page", { { "page", 3 }, { "width", 400 } }).Images[0].Bytes != Result.Images[0].Bytes);

	// Pages that are very high are not larger than other pictures.
	MCP_VERIFY(lcMcpEditInstructions(Test, { QJsonObject{ { "op", "page_setup" }, { "size", QJsonArray{ 100, 1000 } } } }));
	const QSize Size = QImage::fromData(Test.Call("get_instructions_page", { { "page", 1 }, { "width", 2048 } }).Images[0].Bytes, "PNG").size();
	QVERIFY(Size.height() <= 2050 && Size.height() > 2000 && Size.width() < 210);
}

void lcMcpInstructionsTests::McpExportInstructions()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpInstructionsModel));

	const QString Before = Test.GetLDraw();
	QJsonObject Arguments{ { "format", "pdf" }, { "path", Test.FilePath("house.pdf") }, { "dpi", 72 } };
	const lcMcpToolResult Pdf = Test.Call("export_instructions", Arguments);

	QVERIFY2(Pdf.Ok, qPrintable(Pdf.Text));
	QCOMPARE(Pdf.Data.toObject()["pages"].toInt(), 6);
	QCOMPARE(Pdf.Data.toObject()["files"].toArray().size(), 1);
	QCOMPARE(Pdf.Data.toObject()["bytes"].toDouble(), static_cast<double>(QFileInfo(Test.FilePath("house.pdf")).size()));
	MCP_ERROR(Test.Call("export_instructions", Arguments), "already exists");
	Arguments["overwrite"] = true;
	MCP_VERIFY(Test.Call("export_instructions", Arguments));

	Arguments = QJsonObject{ { "format", "png" }, { "path", Test.FilePath("house.png") }, { "dpi", 72 }, { "first_page", 2 }, { "last_page", 3 } };
	const lcMcpToolResult Png = Test.Call("export_instructions", Arguments);

	QVERIFY2(Png.Ok, qPrintable(Png.Text));
	QCOMPARE(Png.Data.toObject()["files"].toArray().size(), 2);
	QCOMPARE(QDir(Test.FilePath("")).entryList({ "*.png" }, QDir::Files, QDir::Name), QStringList({ "house-002.png", "house-003.png" }));
	Arguments["first_page"] = 1;
	MCP_ERROR(Test.Call("export_instructions", Arguments), "house-002.png' already exists");
	QVERIFY(!QFile::exists(Test.FilePath("house-001.png")));

	QCOMPARE(Test.GetLDraw(), Before);
	QVERIFY(!gApplication->mProject->IsModified());
}
