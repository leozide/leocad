#include "lc_global.h"
#include "lc_mcpcommands_test.h"
#include "lc_mcptestproject.h"
#include "lc_mcpcommands.h"
#include "lc_mcpruntime.h"
#include "lc_application.h"
#include "lc_category.h"
#include "lc_colors.h"
#include "lc_context.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "lc_modelhistory.h"
#include "lc_piecedata.h"
#include "lc_profile.h"
#include "lc_timelinewidget.h"
#include "lc_view.h"
#include "lc_viewwidget.h"
#include "camera.h"
#include "group.h"
#include "piece.h"
#include "project.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest/QtTest>

static const char gMcpTestModel[] =
	"0 FILE main.ldr\n"
	"0 Main model\n"
	"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 STEP\n"
	"0 !LEOCAD GROUP BEGIN Tower\n"
	"1 1 20.5 -48 -10 0 0 1 0 1 0 -1 0 0 3001.dat\n"
	"0 !LEOCAD GROUP END\n"
	"0 !LEOCAD PIECE HIDDEN\n"
	"1 14 -40 -56 0.125 0.866025 0.5 0 -0.5 0.866025 0 0 0 1 3024.dat\n"
	"0 STEP\n"
	"1 4 100 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n"
	"1 1 200 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n"
	"0 FILE sub.ldr\n"
	"0 Submodel\n"
	"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"1 2 0 -16 0 1 0 0 0 1 0 0 0 1 3024.dat\n";

void lcMcpCommandsTests::McpTransforms_data()
{
	QTest::addColumn<QVector<float>>("Numbers");

	QTest::newRow("identity") << QVector<float>{ 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	QTest::newRow("moved") << QVector<float>{ 10, -24, 35.5f, 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	QTest::newRow("all different") << QVector<float>{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
	QTest::newRow("rotated") << QVector<float>{ -7, 8, 9, 0, 0, 1, 0, 1, 0, -1, 0, 0 };
}

void lcMcpCommandsTests::McpTransforms()
{
	QFETCH(QVector<float>, Numbers);

	lcMcpTestProject Test;
	QStringList Line;

	for (float Number : Numbers)
		Line.append(QString::number(Number));

	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 " + Line.join(' ').toLatin1() + " 3001.dat\n"));

	const lcPiece* Piece = Test.Current->GetMainModel()->GetPieces()[0].get();
	const lcMcpTransform Transform = lcMcpTransformFromMatrix(Piece->mModelWorld);

	for (int NumberIndex = 0; NumberIndex < 12; NumberIndex++)
		QCOMPARE(NumberIndex < 3 ? Transform.Position[NumberIndex] : Transform.Rotation[NumberIndex - 3], Numbers[NumberIndex]);

	// The inverse must agree with the matrix created by LoadLDraw().
	const lcMatrix44 Matrix = lcMcpMatrixFromTransform(Transform);

	for (int NumberIndex = 0; NumberIndex < 16; NumberIndex++)
		QCOMPARE(Matrix.GetFloats()[NumberIndex], Piece->mModelWorld.GetFloats()[NumberIndex]);
}

void lcMcpCommandsTests::McpColorParsing()
{
	lcMcpTestProject Test;
	QVERIFY(Test.LibraryLoaded);

	const size_t ColorCount = gColorList.size();
	const auto GetCode = [](const QJsonValue& Value)
	{
		const lcResult<int> ColorIndex = lcMcpParseColor(Value);
		return ColorIndex ? static_cast<int>(lcGetColorCode(ColorIndex.value())) : -1;
	};

	QCOMPARE(GetCode(4), 4);
	QCOMPARE(GetCode("4"), 4);
	QCOMPARE(GetCode("Red"), 4);
	QCOMPARE(GetCode("red"), 4);
	QCOMPARE(GetCode("Light_Bluish_Grey"), 71);
	QCOMPARE(GetCode("light bluish gray"), 71);
	QCOMPARE(GetCode(" LIGHT  bluish_Grey "), 71);
	QCOMPARE(GetCode("main_color"), 16);

	for (const QJsonValue& Invalid : { QJsonValue(987654), QJsonValue(-1), QJsonValue(4.5), QJsonValue("reddish"), QJsonValue(""), QJsonValue("No Color"), QJsonValue(true), QJsonValue() })
	{
		const lcResult<int> ColorIndex = lcMcpParseColor(Invalid);
		QVERIFY(!ColorIndex);
		QVERIFY(!ColorIndex.error().isEmpty());
	}

	QVERIFY(lcMcpParseColor("reddish").error().contains("reddish"));

	for (const char* Invalid : { "#12345", "#1234567", "#-12345", "#12345G", "#", "0x", "0x4FF0000" })
		QVERIFY(!lcMcpParseColor(Invalid));

	QCOMPARE(gColorList.size(), ColorCount);

	// All forms of a direct color share one entry.
	const lcResult<int> DirectColor = lcMcpParseColor("#1A2b3C");
	QVERIFY(DirectColor);
	QCOMPARE(gColorList.size(), ColorCount + 1);
	QCOMPARE(gColorList[DirectColor.value()].Code, LC_COLOR_DIRECT | 0x1a2b3cU);
	QCOMPARE(qRound(gColorList[DirectColor.value()].Value[0] * 255.0f), 0x1a);

	for (const QJsonValue& Value : { QJsonValue("0x21A2B3C"), QJsonValue(0x21a2b3c), QJsonValue("35269436"), QJsonValue(2149198652.0) })
	{
		const lcResult<int> ColorIndex = lcMcpParseColor(Value);
		QVERIFY(ColorIndex);
		QCOMPARE(ColorIndex.value(), DirectColor.value());
	}

	QCOMPARE(gColorList.size(), ColorCount + 1);
}

void lcMcpCommandsTests::McpToolDefinitions()
{
	lcMcpCommands Commands;
	QStringList Names;

	for (const QJsonValue Value : Commands.ListTools())
	{
		const QJsonObject Tool = Value.toObject();
		const QJsonObject Annotations = Tool["annotations"].toObject();
		const QJsonObject Schema = Tool["inputSchema"].toObject();

		Names.append(Tool["name"].toString());
		QVERIFY(Commands.HasTool(Names.back()));
		QVERIFY(!Tool["title"].toString().isEmpty());
		QVERIFY(!Tool["description"].toString().isEmpty());
		QCOMPARE(Annotations["title"], Tool["title"]);
		QCOMPARE(Annotations["readOnlyHint"].toBool(), Commands.FindCommand(Names.back())->IsReadOnly());
		QCOMPARE(Annotations["openWorldHint"], QJsonValue(false));
		QVERIFY(Annotations["destructiveHint"].isBool());
		QCOMPARE(Schema["type"].toString(), QString("object"));
		QCOMPARE(Schema["additionalProperties"], QJsonValue(false));

		for (const QJsonValue Required : Schema["required"].toArray())
			QVERIFY(Schema["properties"].toObject().contains(Required.toString()));
	}

	for (const char* Name : { "search_parts", "get_part", "list_colors", "get_project", "list_models", "get_model", "get_ldraw", "get_parts_list" })
	{
		QCOMPARE(Names.count(Name), 1);
		QVERIFY(Commands.FindCommand(Name)->IsReadOnly());
	}

	QVERIFY(!Commands.HasTool("other"));
	QVERIFY(!Commands.CallTool("other", QJsonObject()).Ok);
	QVERIFY(lcMcpCommands::GetInstructions().contains("y points DOWN"));
}

void lcMcpCommandsTests::McpSearchParts()
{
	lcMcpTestProject Test;
	QVERIFY(Test.LibraryLoaded);

	const auto GetParts = [&Test](const QJsonObject& Arguments)
	{
		const lcMcpToolResult Result = Test.Call("search_parts", Arguments);
		QStringList Parts;

		for (const QJsonValue Part : Result.Data.toObject()["parts"].toArray())
			Parts.append(Part.toObject()["part"].toString());

		return Parts;
	};

	const lcMcpToolResult Brick = Test.Call("search_parts", { { "query", "brick 2 x 4" } });
	QVERIFY(Brick.Ok);
	QVERIFY(Brick.Text.contains("3001.dat | Brick 2 x 4\n"));
	QCOMPARE(Brick.Data.toObject()["parts"].toArray()[0].toObject(), (QJsonObject{ { "part", "3001.dat" }, { "description", "Brick 2 x 4" } }));

	QCOMPARE(GetParts({ { "query", "3024" } }).value(0), QString("3024.dat"));
	QCOMPARE(GetParts({ { "query", "3024.DAT" } }).value(0), QString("3024.dat"));
	QCOMPARE(GetParts({ { "query", "plate 1 x 1" }, { "category", "plate" } }).value(0), QString("3024.dat"));
	QVERIFY(GetParts({ { "query", "3024" }, { "category", "Brick" } }).isEmpty());

	const lcMcpToolResult Limited = Test.Call("search_parts", { { "query", "" }, { "category", "Brick" }, { "limit", 3 } });
	QVERIFY(Limited.Ok);
	QCOMPARE(Limited.Data.toObject()["parts"].toArray().size(), 3);
	QVERIFY(Limited.Data.toObject()["total"].toInt() > 3);

	const lcMcpToolResult Nothing = Test.Call("search_parts", { { "query", "no such part" } });
	QVERIFY(Nothing.Ok);
	QCOMPARE(Nothing.Data.toObject()["total"].toInt(), 0);

	const lcMcpToolResult UnknownCategory = Test.Call("search_parts", { { "query", "" }, { "category", "Nonsense" } });
	QVERIFY(!UnknownCategory.Ok);
	QVERIFY(UnknownCategory.Text.contains("Nonsense"));
	QVERIFY(UnknownCategory.Text.contains("Brick"));
}

void lcMcpCommandsTests::McpGetPart()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(QByteArray(gMcpTestModel) + "1 4 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"));

	for (const char* Name : { "3001.dat", "3001", "3001.DAT" })
	{
		const lcMcpToolResult Part = Test.Call("get_part", { { "part", Name } });
		QVERIFY2(Part.Ok, qPrintable(Part.Text));

		const QJsonObject Data = Part.Data.toObject();
		QCOMPARE(Data["part"].toString(), QString("3001.dat"));
		QCOMPARE(Data["description"].toString(), QString("Brick 2 x 4"));

		// The stud height is part of the box and y points down.
		const QJsonObject Box = Data["bounding_box"].toObject();
		QCOMPARE(Box["min"].toArray(), (QJsonArray{ -40, -4, -20 }));
		QCOMPARE(Box["max"].toArray(), (QJsonArray{ 40, 24, 20 }));
		QCOMPARE(Box["size"].toArray(), (QJsonArray{ 80, 28, 40 }));
	}

	const lcMcpToolResult Submodel = Test.Call("get_part", { { "part", "sub.ldr" } });
	QVERIFY2(Submodel.Ok, qPrintable(Submodel.Text));
	QCOMPARE(Submodel.Data.toObject()["submodel"], QJsonValue(true));

	// The placeholder of a missing part that is used in the model isn't a part.
	for (const char* Name : { "missing.dat", "nothing", "" })
	{
		const lcMcpToolResult Part = Test.Call("get_part", { { "part", Name } });
		QVERIFY(!Part.Ok);
		QVERIFY(Part.Text.contains(QString("Unknown part '%1'").arg(Name)));
	}
}

void lcMcpCommandsTests::McpListColors()
{
	lcMcpTestProject Test;
	QVERIFY(Test.LibraryLoaded);

	const lcMcpToolResult All = Test.Call("list_colors");
	QVERIFY(All.Ok);

	const QJsonArray Colors = All.Data.toObject()["colors"].toArray();
	QVERIFY(Colors.size() > 100);

	bool FoundRed = false;

	for (const QJsonValue Value : Colors)
	{
		const QJsonObject Color = Value.toObject();
		const lcResult<int> ColorIndex = lcMcpParseColor(Color["code"]);

		QVERIFY(ColorIndex);
		QCOMPARE(QString(gColorList[ColorIndex.value()].Name), Color["name"].toString());
		FoundRed |= Color == QJsonObject{ { "code", 4 }, { "name", "Red" }, { "rgb", "#B40000" }, { "translucent", false } };
	}

	QVERIFY(FoundRed);
	QVERIFY(All.Text.contains("4 | Red | #B40000\n"));

	const QJsonArray ByCode = Test.Call("list_colors", { { "query", "71" } }).Data.toObject()["colors"].toArray();
	QCOMPARE(ByCode.size(), 1);
	QCOMPARE(ByCode[0].toObject()["name"].toString(), QString("Light Bluish Grey"));

	const QJsonArray ByName = Test.Call("list_colors", { { "query", "bluish_gray" } }).Data.toObject()["colors"].toArray();
	QVERIFY(ByName.size() >= 2);
	QVERIFY(ByName.size() < Colors.size());
}

void lcMcpCommandsTests::McpProjectAndModels()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const lcMcpToolResult Result = Test.Call("get_project");
	QVERIFY(Result.Ok);

	const QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["title"].toString(), QString("model.mpd"));
	QCOMPARE(Data["file"].toString(), Test.Current->GetFileName());
	QCOMPARE(Data["modified"], QJsonValue(false));
	QCOMPARE(Data["active_model"].toString(), QString("main.ldr"));
	QCOMPARE(Data["current_step"].toInt(), 3);

	const QJsonArray Models = Data["models"].toArray();
	QCOMPARE(Models.size(), 2);
	QCOMPARE(Models[0].toObject(), (QJsonObject{ { "name", "main.ldr" }, { "description", "Main model" }, { "pieces", 5 }, { "steps", 3 }, { "main", true }, { "active", true } }));
	QCOMPARE(Models[1].toObject(), (QJsonObject{ { "name", "sub.ldr" }, { "description", "Submodel" }, { "pieces", 2 }, { "steps", 1 }, { "main", false }, { "active", false } }));

	const lcMcpToolResult List = Test.Call("list_models");
	QVERIFY(List.Ok);
	QCOMPARE(List.Data.toObject()["models"].toArray(), Models);
	QVERIFY(List.Text.contains("sub.ldr | 2 pieces | 1 steps | Submodel\n"));
}

void lcMcpCommandsTests::McpModelMatchesLDraw()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const lcMcpToolResult Result = Test.Call("get_model");
	QVERIFY(Result.Ok);

	const QJsonObject Data = Result.Data.toObject();
	const QJsonArray Pieces = Data["pieces"].toArray();
	QCOMPARE(Data["model"].toString(), QString("main.ldr"));
	QCOMPARE(Data["total"].toInt(), 5);
	QCOMPARE(Pieces.size(), 5);

	QByteArray LDraw;
	QTextStream Stream(&LDraw, QIODevice::WriteOnly);
	Test.Current->GetMainModel()->SaveLDraw(Stream, false, 0, lcModelSaveMode::Document);

	int PieceIndex = 0;

	for (const QByteArray& Line : LDraw.split('\n'))
	{
		const QList<QByteArray> Tokens = Line.trimmed().split(' ');

		if (Tokens[0] != "1")
			continue;

		QVERIFY(PieceIndex < Pieces.size());
		QCOMPARE(Tokens.size(), 15);

		const QJsonObject Piece = Pieces[PieceIndex].toObject();
		QCOMPARE(Piece["color"].toDouble(), Tokens[1].toDouble());
		QCOMPARE(Piece["part"].toString(), QString(Tokens[14]));

		for (int NumberIndex = 0; NumberIndex < 3; NumberIndex++)
			QCOMPARE(Piece["position"].toArray()[NumberIndex].toDouble(), Tokens[2 + NumberIndex].toDouble());

		for (int NumberIndex = 0; NumberIndex < 9; NumberIndex++)
			QCOMPARE(Piece["rotation"].toArray()[NumberIndex].toDouble(), Tokens[5 + NumberIndex].toDouble());

		PieceIndex++;
	}

	QCOMPARE(PieceIndex, 5);

	const QJsonObject Grouped = Pieces[1].toObject();
	QCOMPARE(Grouped["group"].toString(), QString("Tower"));
	QCOMPARE(Grouped["step"].toInt(), 2);
	QCOMPARE(Grouped["hidden"], QJsonValue(false));
	QVERIFY(!Pieces[0].toObject().contains("group"));
	QCOMPARE(Pieces[2].toObject()["hidden"], QJsonValue(true));

	// The text has the same content.
	const QString Id = QString::number(static_cast<uint32_t>(Test.Current->GetMainModel()->GetPieces()[1]->GetId()));
	QCOMPARE(QString::number(Grouped["id"].toDouble()), Id);
	QVERIFY(Result.Text.contains(Id + " | 3001.dat | 1 | 2 | 20.5 -48 -10 | 0 0 1 0 1 0 -1 0 0 | group Tower\n"));

	// Model names are found regardless of case.
	const lcMcpToolResult Submodel = Test.Call("get_model", { { "model", "SUB.ldr" } });
	QVERIFY(Submodel.Ok);
	QCOMPARE(Submodel.Data.toObject()["model"].toString(), QString("sub.ldr"));
	QCOMPARE(Submodel.Data.toObject()["total"].toInt(), 2);
}

void lcMcpCommandsTests::McpModelPaging()
{
	QByteArray LDraw = "0 FILE main.ldr\n";

	for (int PieceIndex = 0; PieceIndex < 7; PieceIndex++)
		LDraw += "1 4 " + QByteArray::number(PieceIndex * 20) + " 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n";

	lcMcpTestProject Test;
	QVERIFY(Test.Load(LDraw));

	std::vector<int> Positions;
	int Offset = 0;

	for (int Expected : { 3, 3, 1 })
	{
		const lcMcpToolResult Page = Test.Call("get_model", { { "offset", Offset }, { "limit", 3 } });
		const QJsonObject Data = Page.Data.toObject();

		QVERIFY(Page.Ok);
		QCOMPARE(Data["total"].toInt(), 7);
		QCOMPARE(Data["offset"].toInt(), Offset);
		QCOMPARE(Data["count"].toInt(), Expected);
		QCOMPARE(Data["pieces"].toArray().size(), Expected);
		QCOMPARE(Data.contains("next_offset"), Expected == 3);

		for (const QJsonValue Piece : Data["pieces"].toArray())
			Positions.push_back(Piece.toObject()["position"].toArray()[0].toInt());

		Offset = Data["next_offset"].toInt();
	}

	QCOMPARE(Positions, (std::vector<int>{ 0, 20, 40, 60, 80, 100, 120 }));

	const lcMcpToolResult Past = Test.Call("get_model", { { "offset", 9007199254740991.0 } });
	QVERIFY(Past.Ok);
	QCOMPARE(Past.Data.toObject()["total"].toInt(), 7);
	QVERIFY(Past.Data.toObject()["pieces"].toArray().isEmpty());
}

void lcMcpCommandsTests::McpModelSteps()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 0 0 24\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 100 0 24\n"
		"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"0 !LEOCAD PIECE STEP_HIDE 2\n"
		"1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"0 STEP\n"
		"1 2 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	const lcStep CurrentStep = Test.Current->GetMainModel()->GetCurrentStep();
	const auto GetPieces = [&Test](int Step)
	{
		return Test.Call("get_model", { { "step", Step } }).Data.toObject()["pieces"].toArray();
	};

	const QJsonArray First = GetPieces(1);
	QCOMPARE(First.size(), 2);
	QCOMPARE(First[0].toObject()["position"].toArray(), (QJsonArray{ 0, -24, 0 }));
	QCOMPARE(First[1].toObject()["color"].toInt(), 1);
	QCOMPARE(First[1].toObject()["step_hide"].toInt(), 2);

	const QJsonArray Second = GetPieces(2);
	QCOMPARE(Second.size(), 2);
	QCOMPARE(Second[0].toObject()["position"].toArray(), (QJsonArray{ 100, -24, 0 }));
	QCOMPARE(Second[1].toObject()["color"].toInt(), 2);

	QCOMPARE(Test.Call("get_model").Data.toObject()["total"].toInt(), 3);
	QCOMPARE(Test.Current->GetMainModel()->GetCurrentStep(), CurrentStep);
}

void lcMcpCommandsTests::McpModelSummary()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const lcMcpToolResult Result = Test.Call("get_model", { { "summary", true } });
	QVERIFY(Result.Ok);

	const QJsonObject Data = Result.Data.toObject();
	QVERIFY(!Data.contains("pieces"));
	QVERIFY(!Data.contains("missing_parts"));
	QCOMPARE(Data["total"].toInt(), 5);
	QCOMPARE(Data["total_parts"].toInt(), 7);

	// The 2 x 4 bricks go down to the ground, the plate on the left is rotated by 30 degrees and the submodels end at x = 210.
	const QJsonObject Box = Data["bounding_box"].toObject();
	QCOMPARE(Box["max"].toArray()[0].toDouble(), 210.0);
	QCOMPARE(Box["max"].toArray()[1].toDouble(), 0.0);
	QCOMPARE(Box["max"].toArray()[2].toDouble(), 30.0);
	QCOMPARE(Box["min"].toArray()[2].toDouble(), -50.0);
	QVERIFY(Box["min"].toArray()[1].toDouble() < -56.0);

	const QJsonArray Parts = Data["parts"].toArray();
	QCOMPARE(Parts.size(), 5);
	QCOMPARE(Parts[0].toObject(), (QJsonObject{ { "part", "3001.dat" }, { "description", "Brick 2 x 4" }, { "color", 1 }, { "color_name", "Blue" }, { "count", 1 } }));

	QCOMPARE(Data["submodels"].toArray(), (QJsonArray{ QJsonObject{ { "model", "sub.ldr" }, { "count", 2 }, { "pieces", 2 }, { "total_parts", 2 }, { "submodels", QJsonArray() } } }));

	// Nested submodels are only expanded once, missing parts are reported.
	QVERIFY(Test.Load("0 FILE main.ldr\n"
		"1 4 0 0 0 1 0 0 0 1 0 0 0 1 a.ldr\n"
		"1 4 0 0 0 1 0 0 0 1 0 0 0 1 b.ldr\n"
		"1 4 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"
		"0 FILE a.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 b.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 b.ldr\n"
		"0 FILE b.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n"));

	const QJsonObject Nested = Test.Call("get_model", { { "summary", true } }).Data.toObject();
	const QJsonArray Submodels = Nested["submodels"].toArray();
	QCOMPARE(Nested["total_parts"].toInt(), 4);
	QCOMPARE(Nested["missing_parts"].toArray(), (QJsonArray{ "missing.dat" }));
	QCOMPARE(Submodels.size(), 2);
	QCOMPARE(Submodels[0].toObject()["total_parts"].toInt(), 2);
	QCOMPARE(Submodels[0].toObject()["submodels"].toArray()[0].toObject()["count"].toInt(), 2);
	QCOMPARE(Submodels[1].toObject()["repeated"], QJsonValue(true));

	QVERIFY(Test.Load("0 FILE main.ldr\n0 Empty\n"));
	const lcMcpToolResult Empty = Test.Call("get_model", { { "summary", true } });
	QVERIFY(Empty.Ok);
	QVERIFY(Empty.Data.toObject()["bounding_box"].isNull());
}

void lcMcpCommandsTests::McpGetLDraw()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const lcMcpToolResult Main = Test.Call("get_ldraw");
	QVERIFY(Main.Ok);
	QCOMPARE(Main.Text, QString(gMcpTestModel).replace("0 FILE sub.ldr", "0 NOFILE\n0 FILE sub.ldr") + "0 NOFILE\n");

	const lcMcpToolResult Submodel = Test.Call("get_ldraw", { { "model", "sub.ldr" } });
	QVERIFY(Submodel.Ok);
	QVERIFY(Submodel.Text.contains("1 2 0 -16 0 1 0 0 0 1 0 0 0 1 3024.dat\n"));
	QVERIFY(!Submodel.Text.contains("3001.dat"));
}

void lcMcpCommandsTests::McpPartsList()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const auto GetCounts = [](const lcMcpToolResult& Result)
	{
		QStringList Counts;

		for (const QJsonValue Value : Result.Data.toObject()["parts"].toArray())
		{
			const QJsonObject Part = Value.toObject();
			Counts.append(QString("%1 %2 %3").arg(QString::number(Part["count"].toInt()), Part["part"].toString(), QString::number(Part["color"].toInt())));
		}

		return Counts;
	};

	// The hidden plate isn't counted and the first plate in the submodel takes the color of its parent.
	const lcMcpToolResult All = Test.Call("get_parts_list");
	QVERIFY(All.Ok);
	QCOMPARE(GetCounts(All), (QStringList{ "1 3001.dat 1", "1 3001.dat 4", "1 3024.dat 1", "2 3024.dat 2", "1 3024.dat 4" }));
	QCOMPARE(All.Data.toObject()["total"].toInt(), 6);
	QVERIFY(All.Text.contains("2 | 3024.dat | Plate 1 x 1 | 2 Green\n"));

	QCOMPARE(GetCounts(Test.Call("get_parts_list", { { "step", 1 } })), (QStringList{ "1 3001.dat 4" }));
	QCOMPARE(GetCounts(Test.Call("get_parts_list", { { "step", 3 } })), (QStringList{ "1 sub.ldr 1", "1 sub.ldr 4" }));
	QCOMPARE(GetCounts(Test.Call("get_parts_list", { { "model", "sub.ldr" } })), (QStringList{ "1 3024.dat 2", "1 3024.dat 16" }));
}

void lcMcpCommandsTests::McpPieceIds()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const auto GetIds = [&Test]()
	{
		std::vector<double> Ids;

		for (const QJsonValue Piece : Test.Call("get_model").Data.toObject()["pieces"].toArray())
			Ids.push_back(Piece.toObject()["id"].toDouble());

		return Ids;
	};

	lcModel* Model = Test.Current->GetMainModel();
	const std::vector<double> Ids = GetIds();
	QCOMPARE(Ids.size(), size_t(5));
	QCOMPARE(std::set<double>(Ids.begin(), Ids.end()).size(), size_t(5));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);

	// Undo creates a new object for the deleted piece and must restore its id.
	Model->SetSelectionAndFocusAction({ Model->GetPieces()[1].get() }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Model->DeleteSelectedObjects();

	std::vector<double> Remaining = Ids;
	Remaining.erase(Remaining.begin() + 1);
	QCOMPARE(GetIds(), Remaining);
	Model->UndoAction();
	QCOMPARE(GetIds(), Ids);
	Model->RedoAction();
	QCOMPARE(GetIds(), Remaining);
	Model->UndoAction();
	QCOMPARE(GetIds(), Ids);

	// Ids are not reused, not even the ones that were used while restoring pieces.
	Model->SetSelectionAndFocusAction({ Model->GetPieces()[0].get() }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();
	const std::vector<double> Duplicated = GetIds();
	QCOMPARE(Duplicated.size(), size_t(6));
	QCOMPARE(std::set<double>(Duplicated.begin(), Duplicated.end()).size(), size_t(6));
}

void lcMcpCommandsTests::McpArgumentErrors()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const auto CheckError = [&Test](const char* Name, const QJsonObject& Arguments, const char* Error)
	{
		const lcMcpToolResult Result = Test.Call(Name, Arguments);
		QVERIFY(!Result.Ok);
		QVERIFY2(Result.Text.contains(Error), qPrintable(Result.Text));
	};

	for (const char* Name : { "get_model", "get_ldraw", "get_parts_list" })
		CheckError(Name, { { "model", "other.ldr" } }, "There is no model named 'other.ldr'");

	CheckError("search_parts", {}, "query: is required");
	CheckError("search_parts", { { "query", "brick" }, { "limit", 201 } }, "limit: must be at most 200");
	CheckError("get_model", { { "step", 0 } }, "step: must be at least 1");
	CheckError("get_model", { { "step", 4294967295.0 } }, "step: must be at most 4294967294");
	CheckError("get_model", { { "step", 2000000 } }, "too far after the last step");
	CheckError("get_parts_list", { { "step", 2000000 } }, "too far after the last step");
	CheckError("get_model", { { "offset", -1 } }, "offset: must be at least 0");
	CheckError("get_model", { { "limit", 5001 } }, "limit: must be at most 5000");
	CheckError("get_model", { { "name", "sub.ldr" } }, "name: is not a known property");
}

void lcMcpCommandsTests::McpNoProject()
{
	lcMcpTestProject Test;
	QVERIFY(Test.LibraryLoaded);
	gApplication->SetProject(nullptr);

	for (const char* Name : { "get_project", "list_models", "get_model", "get_ldraw", "get_parts_list" })
	{
		const lcMcpToolResult Result = Test.Call(Name);
		QVERIFY(!Result.Ok);
		QCOMPARE(Result.Text, QString("No project is open."));
	}

	QVERIFY(Test.Call("search_parts", { { "query", "3001" } }).Ok);
	QVERIFY(Test.Call("get_part", { { "part", "3001" } }).Ok);
}

void lcMcpCommandsTests::McpModalDialog()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	QDialog Dialog;
	Dialog.setModal(true);
	Dialog.setWindowTitle("Test");
	Dialog.show();
	QCOMPARE(QApplication::activeModalWidget(), static_cast<QWidget*>(&Dialog));

	MCP_VERIFY(Test.Call("get_project"));
	MCP_VERIFY(Test.Call("search_parts", { { "query", "3001" } }));
	MCP_ERROR(Test.Call("insert_step"), "while the window 'Test' is open");

	Dialog.close();
	MCP_VERIFY(Test.Call("insert_step"));

	// Other windows don't matter.
	Dialog.setModal(false);
	Dialog.show();
	MCP_VERIFY(Test.Call("insert_step"));
}

static const QJsonArray gMcpIdentity{ 1, 0, 0, 0, 1, 0, 0, 0, 1 };

static QJsonObject lcMcpAddOp(const QJsonArray& Position, const QJsonValue& Color = 4, const char* Part = "3001.dat")
{
	return QJsonObject{ { "op", "add" }, { "part", Part }, { "color", Color }, { "position", Position } };
}

void lcMcpCommandsTests::McpDirectColors()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 0x2FF8000 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 2164228096 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 987654 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Test.GetModel()->GetPieces();
	const lcColor& Color = gColorList[Pieces[0]->GetColorIndex()];
	QCOMPARE(Color.Code, LC_COLOR_DIRECT | 0xff8000U);
	QCOMPARE(Color.Value[0], 1.0f);
	QCOMPARE(Color.Value[2], 0.0f);
	QCOMPARE(Pieces[1]->GetColorIndex(), Pieces[0]->GetColorIndex());

	// Models without changes are saved exactly like they were loaded.
	QCOMPARE(Pieces[0]->GetColorCode(), 0x2ff8000U);
	QCOMPARE(Pieces[1]->GetColorCode(), 0x80ff8000U);
	QCOMPARE(Pieces[2]->GetColorCode(), 987654U);
	QVERIFY(Test.GetLDraw().contains("1 2164228096 0 0 0 "));
	QVERIFY(Test.GetLDraw().contains("1 987654 0 0 0 "));

	QCOMPARE(Test.GetPieces()[0].toObject()["color"], QJsonValue("#FF8000"));
	QCOMPARE(Test.GetPieces()[1].toObject()["color"], QJsonValue("#FF8000"));
	QCOMPARE(Test.GetPieces()[2].toObject()["color"], QJsonValue(987654));

	// Both ways to describe a model return values that can be sent back.
	const QJsonArray Before = Test.GetPieces();
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, -24, 0 }, Before[0].toObject()["color"]), lcMcpAddOp({ 0, -48, 0 }, "#0a0B0c") }));
	QCOMPARE(Pieces[3]->GetColorCode(), 0x2ff8000U);
	QCOMPARE(Pieces[3]->GetColorIndex(), Pieces[0]->GetColorIndex());
	QCOMPARE(Test.GetPieces()[4].toObject()["color"], QJsonValue("#0A0B0C"));

	// All forms are saved like other LDraw programs write them.
	QCOMPARE(Test.GetLDraw().count("1 0x2FF8000 0 0 0 "), 2);
	QVERIFY(Test.GetLDraw().contains("1 0x2FF8000 0 -24 0 "));
	QVERIFY(Test.GetLDraw().contains("1 0x20A0B0C 0 -48 0 "));

	// The decimal form was used by older versions.
	MCP_VERIFY(Test.Call("put_model", { { "name", "old.ldr" }, { "ldraw", "1 50298880 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" } }));
	QCOMPARE(Test.GetPieces({ { "model", "old.ldr" } })[0].toObject()["color"], QJsonValue("#FF8000"));
	QVERIFY(Test.GetLDraw({ { "model", "old.ldr" } }).contains("1 0x2FF8000 0 0 0 "));

	MCP_VERIFY(Test.Call("put_model", { { "name", "copy.ldr" }, { "ldraw", Test.GetLDraw() } }));
	const QJsonArray Copy = Test.GetPieces({ { "model", "copy.ldr" } });
	QCOMPARE(Copy.size(), 5);

	for (int PieceIndex = 0; PieceIndex < 5; PieceIndex++)
		QCOMPARE(Copy[PieceIndex].toObject()["color"], Test.GetPieces()[PieceIndex].toObject()["color"]);

	const QJsonArray Parts = Test.Call("get_parts_list").Data.toObject()["parts"].toArray();
	QCOMPARE(std::count_if(Parts.begin(), Parts.end(), [](const QJsonValue Part) { return Part.toObject()["color"] == QJsonValue("#FF8000"); }), 1);
}

void lcMcpCommandsTests::McpConfiguredDirectColor()
{
	lcMcpTestProject Test;
	QVERIFY(Test.LibraryLoaded);

	// A color of the configuration file can have a code that looks like a direct color.
	lcColor Color = gColorList[lcGetColorIndex(4)];
	Color.Code = 0x2123456;
	gColorList.push_back(Color);

	const int ColorIndex = static_cast<int>(gColorList.size()) - 1;
	QCOMPARE(lcGetColorIndex(0x2123456), ColorIndex);

	const int DirectIndex = lcGetColorIndex(0x2123457);
	QCOMPARE(gColorList[DirectIndex].Code, LC_COLOR_DIRECT | 0x123457U);
	QCOMPARE(lcGetColorIndex(LC_COLOR_DIRECT | 0x123457U), DirectIndex);
}

void lcMcpCommandsTests::McpEditPieces()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 1 0 -48 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	const QJsonArray Matrix{ 0, 0, 1, 0, 1, 0, -1, 0, 0 };
	const QJsonArray Matrix45{ 0.707107, 0, 0.707107, 0, 1, 0, -0.707107, 0, 0.707107 };
	QJsonObject Rotated = lcMcpAddOp({ 20.5, -72, -10.125 }, "Yellow", "3024");
	Rotated["rotation"] = Matrix;
	Rotated["step"] = 1;
	QJsonObject Angled = lcMcpAddOp({ 1, 2, 3 }, 16);
	Angled["rotation"] = Matrix45;

	const QJsonArray OldIds = Test.GetIds();
	const lcMcpToolResult Added = Test.Edit({ Rotated, Angled });
	QVERIFY2(Added.Ok, qPrintable(Added.Text));
	QCOMPARE(Added.Data.toObject()["warnings"].toArray().size(), 0);

	// The order of the pieces follows the steps.
	const QJsonArray NewIds = Added.Data.toObject()["ids"].toArray();
	const QJsonArray Pieces = Test.GetPieces();
	QCOMPARE(NewIds.size(), 2);
	QCOMPARE(Pieces.size(), 4);
	QCOMPARE(Test.GetIds(), (QJsonArray{ OldIds[0], NewIds[0], OldIds[1], NewIds[1] }));

	const QJsonObject First = Pieces[1].toObject();
	QCOMPARE(First["part"].toString(), QString("3024.dat"));
	QCOMPARE(First["color"].toInt(), 14);
	QCOMPARE(First["step"].toInt(), 1);
	QCOMPARE(First["position"].toArray(), (QJsonArray{ 20.5, -72, -10.125 }));
	QCOMPARE(First["rotation"].toArray(), Matrix);

	const QJsonObject Second = Pieces[3].toObject();
	QCOMPARE(Second["step"].toInt(), 2);
	QCOMPARE(Second["position"].toArray(), (QJsonArray{ 1, 2, 3 }));
	QCOMPARE(Second["rotation"].toArray(), Matrix45);

	const QString LDraw = Test.GetLDraw();
	QVERIFY2(LDraw.contains("1 14 20.5 -72 -10.125 0 0 1 0 1 0 -1 0 0 3024.dat\n"), qPrintable(LDraw));
	QVERIFY2(LDraw.contains("1 16 1 2 3 0.707107 0 0.707107 0 1 0 -0.707107 0 0.707107 3001.dat\n"), qPrintable(LDraw));

	// Change everything that set accepts, and move the piece to another step.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ NewIds[0] } }, { "part", "3001.dat" }, { "color", "Blue" }, { "step", 2 } } }));
	QCOMPARE(Test.GetIds(), (QJsonArray{ OldIds[0], OldIds[1], NewIds[1], NewIds[0] }));
	const QJsonObject Changed = Test.GetPieces()[3].toObject();
	QCOMPARE(Changed["part"].toString(), QString("3001.dat"));
	QCOMPARE(Changed["color"].toInt(), 1);
	QCOMPARE(Changed["position"].toArray(), (QJsonArray{ 20.5, -72, -10.125 }));

	const lcMcpToolResult Later = Test.Edit({ QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ NewIds[0] } }, { "step", 3 } } });
	QVERIFY(Later.Ok);
	QCOMPARE(Later.Data.toObject()["warnings"].toArray().size(), 1);

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ OldIds[0], NewIds[0] } } } }));
	QCOMPARE(Test.GetIds(), (QJsonArray{ OldIds[1], NewIds[1] }));
	QVERIFY(lcGetActiveProject()->IsModified());
	QVERIFY(Test.Window->isWindowModified());

	// The timeline shows the remaining pieces.
	QTreeWidget* Timeline = nullptr;

	for (QTreeWidget* Widget : Test.Window->findChildren<QTreeWidget*>())
		if (QByteArray(Widget->metaObject()->className()) == "lcTimelineWidget")
			Timeline = Widget;

	QVERIFY(Timeline);
	int TimelinePieces = 0;

	for (int StepIndex = 0; StepIndex < Timeline->topLevelItemCount(); StepIndex++)
		TimelinePieces += Timeline->topLevelItem(StepIndex)->childCount();

	QCOMPARE(TimelinePieces, 2);
}

void lcMcpCommandsTests::McpEditTransforms()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 10 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 4 0 0 30 0 0 1 0 1 0 -1 0 0 3001.dat\n"));

	const QJsonArray Ids = Test.GetIds();
	const auto GetPiece = [&Test](int PieceIndex) { return Test.GetPieces()[PieceIndex].toObject(); };

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", Ids }, { "by", QJsonArray{ 1, -8, 2.5 } } } }));
	QCOMPARE(GetPiece(0)["position"].toArray(), (QJsonArray{ 11, -32, 2.5 }));
	QCOMPARE(GetPiece(1)["position"].toArray(), (QJsonArray{ 1, -8, 32.5 }));

	// Repeated ids are only used once.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Ids[0], Ids[0] } }, { "by", QJsonArray{ -1, 8, -2.5 } } } }));
	QCOMPARE(GetPiece(0)["position"].toArray(), (QJsonArray{ 10, -24, 0 }));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Ids[1] } }, { "position", QJsonArray{ 0, 0, 30 } } } }));
	QCOMPARE(GetPiece(1)["position"].toArray(), (QJsonArray{ 0, 0, 30 }));

	// 90 degrees around y turns what points to +x to -z.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "axis", QJsonArray{ 0, 2, 0 } }, { "angle", 90 } } }));
	QCOMPARE(GetPiece(0)["position"].toArray(), (QJsonArray{ 10, -24, 0 }));
	QCOMPARE(GetPiece(0)["rotation"].toArray(), (QJsonArray{ 0, 0, 1, 0, 1, 0, -1, 0, 0 }));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", Ids }, { "axis", QJsonArray{ 0, 1, 0 } }, { "angle", 90 }, { "center", QJsonArray{ 0, 5, 0 } } } }));
	QCOMPARE(GetPiece(0)["position"].toArray(), (QJsonArray{ 0, -24, -10 }));
	QCOMPARE(GetPiece(1)["position"].toArray(), (QJsonArray{ 30, 0, 0 }));
	QCOMPARE(GetPiece(0)["rotation"].toArray(), (QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, -1 }));
	QCOMPARE(GetPiece(1)["rotation"].toArray(), (QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, -1 }));

	// +y turns to +z around x, and +x turns to +y around z.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "rotation", gMcpIdentity } },
		QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "axis", QJsonArray{ 1, 0, 0 } }, { "angle", 90 } } }));
	QCOMPARE(GetPiece(0)["rotation"].toArray(), (QJsonArray{ 1, 0, 0, 0, 0, -1, 0, 1, 0 }));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "rotation", gMcpIdentity } },
		QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "axis", QJsonArray{ 0, 0, 1 } }, { "angle", 30 } } }));
	QCOMPARE(GetPiece(0)["rotation"].toArray(), (QJsonArray{ 0.866025, -0.5, 0, 0.5, 0.866025, 0, 0, 0, 1 }));

	// Mirrored pieces are allowed because LDraw files can have them.
	const lcMcpToolResult Mirrored = Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "rotation", QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, 1 } } } });
	QVERIFY(Mirrored.Ok);
	QCOMPARE(Mirrored.Data.toObject()["warnings"].toArray().size(), 1);
	QCOMPARE(GetPiece(0)["rotation"].toArray(), (QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, 1 }));
}

void lcMcpCommandsTests::McpEditGroups()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	QJsonObject Grouped = lcMcpAddOp({ 0, 0, 0 });
	Grouped["group"] = "Wall";
	QJsonArray Ids = Test.Edit({ Grouped, Grouped, lcMcpAddOp({ 0, 0, 0 }), lcMcpAddOp({ 0, 0, 0 }), lcMcpAddOp({ 0, 0, 0 }) }).Data.toObject()["ids"].toArray();
	QCOMPARE(Ids.size(), 5);

	const auto GetGroups = [&Test]()
	{
		QStringList Groups;

		for (const QJsonValue Piece : Test.GetPieces())
			Groups.append(Piece.toObject()["group"].toString());

		return Groups;
	};

	const std::vector<std::unique_ptr<lcGroup>>& Groups = Test.GetModel()->GetGroups();
	QCOMPARE(GetGroups(), (QStringList{ "Wall", "Wall", "", "", "" }));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "group" }, { "pieces", QJsonArray{ Ids[2], Ids[3] } } } }));
	QCOMPARE(Groups.size(), size_t(2));
	QCOMPARE(GetGroups()[2], GetGroups()[3]);
	QVERIFY(!GetGroups()[2].isEmpty());

	// A piece brings the group that it is in.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "group" }, { "pieces", QJsonArray{ Ids[0], Ids[4] } }, { "name", "House" } } }));
	QCOMPARE(GetGroups()[0], QString("Wall"));
	QCOMPARE(GetGroups()[4], QString("House"));
	QCOMPARE(Groups.size(), size_t(3));

	for (const std::unique_ptr<lcGroup>& Group : Groups)
		QCOMPARE(Group->mGroup ? Group->mGroup->mName : QString(), Group->mName == "Wall" ? QString("House") : QString());

	// Adding the outer group to its own child must not create a loop.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "group" }, { "pieces", QJsonArray{ Ids[4] } }, { "name", "Wall" } } }));
	QCOMPARE(GetGroups()[4], QString("Wall"));

	for (const std::unique_ptr<lcGroup>& Group : Groups)
		QVERIFY(Group->GetTopGroup());

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetGroups()[4], QString("House"));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "ungroup" }, { "pieces", QJsonArray{ Ids[1] } } } }));
	QCOMPARE(GetGroups()[0], QString("Wall"));
	QCOMPARE(GetGroups()[1], QString("Wall"));
	QCOMPARE(GetGroups()[4], QString());
	QCOMPARE(Groups.size(), size_t(2));

	// Groups that lose their pieces disappear.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[0], Ids[1] } } } }));
	QCOMPARE(Groups.size(), size_t(1));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Groups.size(), size_t(2));
	QCOMPARE(GetGroups()[0], QString("Wall"));

	const lcMcpToolResult Unchanged = Test.Edit({ QJsonObject{ { "op", "ungroup" }, { "pieces", QJsonArray{ Ids[4] } } } });
	QVERIFY(Unchanged.Ok);
	QCOMPARE(Unchanged.Data.toObject()["changed"], QJsonValue(false));
}

struct lcMcpModelState
{
	explicit lcMcpModelState(lcMcpTestWindow& Test)
	{
		const lcModel* Model = Test.GetModel();

		Pieces = Test.GetPieces();
		LDraw = Test.GetLDraw();
		Step = Model->GetCurrentStep();
		Undo = Model->GetUndoDescription();
		Redo = Model->GetRedoDescription();
		Revision = Model->GetCurrentHistoryHeadRevision();
		Modified = lcGetActiveProject()->IsModified();
		GroupCount = Model->GetGroups().size();
		Focus = Model->GetFocusObject();

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			Objects.push_back(Piece.get());
			Selection.push_back(Piece->IsSelected());
		}
	}

	bool operator==(const lcMcpModelState& Other) const
	{
		return Pieces == Other.Pieces && LDraw == Other.LDraw && Step == Other.Step && Undo == Other.Undo && Redo == Other.Redo && Revision == Other.Revision &&
			Modified == Other.Modified && GroupCount == Other.GroupCount && Focus == Other.Focus && Objects == Other.Objects && Selection == Other.Selection;
	}

	QJsonArray Pieces;
	QString LDraw;
	lcStep Step;
	QString Undo;
	QString Redo;
	quint64 Revision;
	bool Modified;
	size_t GroupCount;
	const lcObject* Focus;
	std::vector<const lcPiece*> Objects;
	std::vector<bool> Selection;
};

void lcMcpCommandsTests::McpEditFailure()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	// Leave something in both directions of the undo history.
	const QJsonArray Ids = Test.GetIds();
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", Ids }, { "by", QJsonArray{ 0, 0, 1 } } } }));
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } } }));
	MCP_VERIFY(Test.Call("undo"));
	Test.GetModel()->GetPieces()[1]->SetFocused(LC_PIECE_SECTION_POSITION, true);

	const lcMcpModelState Before(Test);
	QVERIFY(Before.Focus);
	QCOMPARE(Before.Undo, QString("Move"));
	QCOMPARE(Before.Redo, QString("Delete"));

	QJsonObject Grouped = lcMcpAddOp({ 0, 0, 0 });
	Grouped["group"] = "New Group";

	const QJsonArray Ops{ Grouped, QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1], Ids[2] } } },
		QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Ids[0] } }, { "color", "Green" }, { "step", 5 } },
		QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[1] } }, { "rotation", gMcpIdentity } }, lcMcpAddOp({ 0, 0, 0 }) };

	const lcMcpToolResult Result = Test.Edit(Ops);
	QVERIFY(!Result.Ok);
	QVERIFY2(Result.Text.startsWith("ops[3] (rotate): piece " + QString::number(Ids[1].toInt()) + " was removed"), qPrintable(Result.Text));
	QVERIFY(lcMcpModelState(Test) == Before);
	QVERIFY(!Test.GetModel()->IsEditActive());

	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Test.GetIds().size(), 4);
}

void lcMcpCommandsTests::McpEditUndo()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const QJsonArray Ids = Test.GetIds();
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Ids[1], Ids[3] } } }));

	const lcMcpModelState Before(Test);
	QCOMPARE(std::count(Before.Selection.begin(), Before.Selection.end(), true), 2);

	QJsonObject Grouped = lcMcpAddOp({ 5, 6, 7 }, "#123456");
	Grouped["group"] = "Tower";
	Grouped["step"] = 1;

	const lcMcpToolResult Edited = Test.Edit({ Grouped,
		QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Ids[0], Ids[4] } }, { "by", QJsonArray{ 10, 20, 30 } } },
		QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "axis", QJsonArray{ 1, 2, 3 } }, { "angle", 33 } },
		QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Ids[2] } }, { "part", "3001.dat" }, { "color", 7 }, { "step", 1 } },
		QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } },
		QJsonObject{ { "op", "group" }, { "pieces", QJsonArray{ Ids[3], Ids[4] } }, { "name", "Subs" } } });
	QVERIFY2(Edited.Ok, qPrintable(Edited.Text));

	const lcMcpModelState After(Test);
	QCOMPARE(After.Undo, QString("Edit Model"));
	QVERIFY(After.LDraw != Before.LDraw);
	QCOMPARE(std::count(After.Selection.begin(), After.Selection.end(), true), 1);

	for (int Repeat = 0; Repeat < 2; Repeat++)
	{
		const lcMcpToolResult Undone = Test.Call("undo");
		QVERIFY(Undone.Ok);
		QCOMPARE(Undone.Data.toObject()["undone"].toString(), QString("Edit Model"));

		const lcMcpModelState Reverted(Test);
		QCOMPARE(Reverted.Pieces, Before.Pieces);
		QCOMPARE(Reverted.LDraw, Before.LDraw);
		QCOMPARE(Reverted.Selection, Before.Selection);
		QCOMPARE(Reverted.Undo, Before.Undo);
		QCOMPARE(Reverted.GroupCount, Before.GroupCount);
		QCOMPARE(Reverted.Redo, QString("Edit Model"));

		const lcMcpToolResult Redone = Test.Call("redo");
		QVERIFY(Redone.Ok);
		QCOMPARE(Redone.Data.toObject()["redone"].toString(), QString("Edit Model"));

		const lcMcpModelState Repeated(Test);
		QCOMPARE(Repeated.Pieces, After.Pieces);
		QCOMPARE(Repeated.LDraw, After.LDraw);
		QCOMPARE(Repeated.Selection, After.Selection);
		QCOMPARE(Repeated.Undo, After.Undo);
	}

	MCP_ERROR(Test.Call("redo"), "nothing to redo");
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("undo"));
	QVERIFY(!lcGetActiveProject()->IsModified());
	MCP_ERROR(Test.Call("undo"), "nothing to undo");
}

void lcMcpCommandsTests::McpEditErrors_data()
{
	QTest::addColumn<QJsonObject>("Op");
	QTest::addColumn<QString>("Error");

	const auto Make = [](const char* Op, QJsonObject Arguments)
	{
		Arguments["op"] = Op;

		if (!Arguments.contains("pieces"))
			Arguments["pieces"] = QJsonArray{ -1 }; // Replaced by the id of a piece.

		return Arguments;
	};

	QTest::newRow("unknown part") << lcMcpAddOp({ 0, 0, 0 }, 4, "nothing.dat") << "unknown part 'nothing.dat'";
	QTest::newRow("path of a model") << lcMcpAddOp({ 0, 0, 0 }, 4, "../nothing.ldr") << "paths to other files";

	for (const ushort Character : { 0x01, 0x0a, 0x0d, 0x7f, 0x85, 0x9f, 0x2028, 0x2029 })
	{
		QJsonObject Op = lcMcpAddOp({ 0, 0, 0 });

		Op["group"] = QString("Two") + QChar(Character) + "lines";
		QTest::newRow(qPrintable(QString("group with character %1").arg(Character))) << Op << "not a valid group name";
	}
	QTest::newRow("part of itself") << lcMcpAddOp({ 0, 0, 0 }, 4, "main.ldr") << "contains it";
	QTest::newRow("unknown color") << lcMcpAddOp({ 0, 0, 0 }, "reddish") << "Unknown color 'reddish'";
	QTest::newRow("invalid direct color") << lcMcpAddOp({ 0, 0, 0 }, "#12") << "six hexadecimal digits";
	QTest::newRow("short position") << lcMcpAddOp({ 0, 0 }) << "position must have 3 numbers";
	QTest::newRow("large position") << lcMcpAddOp({ 0, 1e30, 0 }) << "out of range";
	QTest::newRow("add without color") << QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "position", QJsonArray{ 0, 0, 0 } } } << "color is required";
	QTest::newRow("wrong argument") << Make("remove", { { "color", 4 } }) << "color can't be used here";
	QTest::newRow("unknown id") << Make("remove", { { "pieces", QJsonArray{ 4000000000.0 } } }) << "no piece with the id 4000000000";
	QTest::newRow("no pieces") << Make("remove", { { "pieces", QJsonArray() } }) << "at least one id";
	QTest::newRow("move without target") << Make("move", {}) << "either by or position";
	QTest::newRow("rotate without target") << Make("rotate", {}) << "either rotation";
	QTest::newRow("rotate without angle") << Make("rotate", { { "axis", QJsonArray{ 0, 1, 0 } } }) << "angle is required";
	QTest::newRow("rotate around nothing") << Make("rotate", { { "axis", QJsonArray{ 0, 0, 0 } }, { "angle", 1 } }) << "axis must not be zero";
	QTest::newRow("singular rotation") << Make("rotate", { { "rotation", QJsonArray{ 1, 0, 0, 1, 0, 0, 0, 0, 1 } } }) << "singular";
	QTest::newRow("short rotation") << Make("rotate", { { "rotation", QJsonArray{ 1, 0, 0 } } }) << "9 numbers";
	QTest::newRow("empty set") << Make("set", {}) << "at least one of color";
	QTest::newRow("empty group name") << Make("group", { { "name", " " } }) << "not a valid group name";
	QTest::newRow("unknown op") << Make("paint", {}) << "ops[0].op";
	QTest::newRow("wrong type") << Make("move", { { "by", QJsonArray{ 0, "1", 0 } } }) << "ops[0].by[1]";
}

void lcMcpCommandsTests::McpEditErrors()
{
	QFETCH(QJsonObject, Op);
	QFETCH(QString, Error);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	if (Op.value("pieces").toArray() == QJsonArray{ -1 })
		Op["pieces"] = Test.GetIds();

	const lcMcpModelState Before(Test);
	MCP_ERROR(Test.Edit({ Op }), Error);
	QVERIFY(lcMcpModelState(Test) == Before);

	QJsonArray Ops;

	while (Ops.size() < 101)
		Ops.append(lcMcpAddOp({ 0, 0, 0 }));

	MCP_ERROR(Test.Edit(Ops), "at most 100");
	MCP_ERROR(Test.Edit({}), "at least one op");
	QVERIFY(lcMcpModelState(Test) == Before);

	Ops.removeLast();
	QCOMPARE(Test.Edit(Ops).Data.toObject()["ids"].toArray().size(), 100);
}

void lcMcpCommandsTests::McpEditInactiveModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	lcModel* Main = Test.GetModel();
	lcModel* Sub = lcGetActiveProject()->GetModel("sub.ldr");
	const QJsonObject SubArgument{ { "model", "sub.ldr" } };
	QCoreApplication::processEvents();
	const lcStep SubStep = Sub->GetCurrentStep();
	const lcVector3 PreviousMax = Sub->GetPieceData()->GetBoundingBox().Max;

	MCP_VERIFY(Test.Call("edit_model", { { "model", "sub.ldr" }, { "ops", QJsonArray{ lcMcpAddOp({ 0, -100, 0 }, 16, "3024.dat") } } }));
	QCOMPARE(Test.GetModel(), Main);
	QCOMPARE(Sub->GetPieces().size(), size_t(3));
	QCOMPARE(Sub->GetCurrentStep(), SubStep);
	QVERIFY(!Test.Window->mActions[LC_EDIT_UNDO]->isEnabled());

	// The parent uses the new size of the submodel.
	QTRY_VERIFY(Sub->GetPieceData()->GetBoundingBox().Max.z > PreviousMax.z);

	MCP_ERROR(Test.Call("undo"), "nothing to undo in main.ldr");
	MCP_VERIFY(Test.Call("undo", SubArgument));
	QCOMPARE(Sub->GetPieces().size(), size_t(2));
	QCOMPARE(Sub->GetCurrentStep(), SubStep);
	QVERIFY(!Test.Window->mActions[LC_EDIT_REDO]->isEnabled());
	MCP_VERIFY(Test.Call("redo", SubArgument));
	QCOMPARE(Sub->GetPieces().size(), size_t(3));

	MCP_ERROR(Test.Call("edit_model", { { "model", "sub.ldr" }, { "ops", QJsonArray{ lcMcpAddOp({ 0, 0, 0 }, 16, "main.ldr") } } }), "contains it");
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 16, "sub.ldr") }));
	QVERIFY(Test.Window->mActions[LC_EDIT_UNDO]->isEnabled());
	QVERIFY(Test.Window->mActions[LC_EDIT_UNDO]->text().contains("Add Pieces"));
}

void lcMcpCommandsTests::McpEditPositionLimit()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	const QJsonArray Ids = Test.GetIds();
	const lcMcpModelState Before(Test);
	QJsonArray Ops;

	// Each move is in the range, but not the position after them.
	for (int OpIndex = 0; OpIndex < 100; OpIndex++)
		Ops.append(QJsonObject{ { "op", "move" }, { "pieces", Ids }, { "by", QJsonArray{ 1e7, 0, 0 } } });

	MCP_ERROR(Test.Edit(Ops), "out of range");
	QVERIFY(lcMcpModelState(Test) == Before);

	const QJsonObject MoveFar{ { "op", "move" }, { "pieces", QJsonArray{ Ids[0] } }, { "by", QJsonArray{ 9e6, 0, 0 } } };
	MCP_VERIFY(Test.Edit({ MoveFar }));
	MCP_ERROR(Test.Edit({ MoveFar }), "out of range");
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Ids[0] } }, { "by", QJsonArray{ -9e6, 0, 0 } } } }));

	// Turning around a point far away also moves a piece.
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[0] } }, { "axis", QJsonArray{ 0, 1, 0 } }, { "angle", 180 }, { "center", QJsonArray{ 9e6, 0, 0 } } } }), "out of range");
}

void lcMcpCommandsTests::McpEditStepOrder()
{
	constexpr int PieceCount = 40;
	constexpr int StepCount = 6;
	QByteArray LDraw("0 FILE main.ldr\n");

	for (int PieceIndex = 0; PieceIndex < PieceCount; PieceIndex++)
	{
		LDraw += "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

		if (PieceIndex % 8 == 7)
			LDraw += "0 STEP\n";
	}

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(LDraw));
	Test.GetModel()->SetCurrentStep(StepCount, true);

	// The order that results from moving one piece after the other behind the last one of its new step.
	std::vector<std::pair<double, int>> Expected;

	for (const QJsonValue Piece : Test.GetPieces())
		Expected.emplace_back(Piece.toObject()["id"].toDouble(), Piece.toObject()["step"].toInt());

	QCOMPARE(static_cast<int>(Expected.size()), PieceCount);

	const auto Insert = [&Expected](double Id, int Step)
	{
		const auto Position = std::find_if(Expected.begin(), Expected.end(), [Step](const std::pair<double, int>& Entry) { return Entry.second > Step; });

		Expected.insert(Position, { Id, Step });
	};

	QJsonArray Ops;
	std::vector<int> AddedSteps;
	unsigned Random = 1;

	for (int OpIndex = 0; OpIndex < 60; OpIndex++)
	{
		Random = Random * 1103515245 + 12345;
		const int Step = static_cast<int>(Random >> 16) % StepCount + 1;

		if (OpIndex % 10 == 9)
		{
			QJsonObject Add = lcMcpAddOp({ 0, 0, 0 });
			Add["step"] = Step;
			Ops.append(Add);
			AddedSteps.push_back(Step);
			Insert(-static_cast<double>(AddedSteps.size()), Step);
			continue;
		}

		QJsonArray Ids;
		std::vector<double> Moved;

		for (const std::pair<double, int>& Entry : Expected)
		{
			Random = Random * 1103515245 + 12345;

			if (Entry.first > 0 && (Random >> 16) % 8 == 0)
			{
				Ids.append(Entry.first);

				if (Entry.second != Step)
					Moved.push_back(Entry.first);
			}
		}

		if (Ids.isEmpty())
			continue;

		Ops.append(QJsonObject{ { "op", "set" }, { "pieces", Ids }, { "step", Step } });

		for (const double Id : Moved)
		{
			Expected.erase(std::find_if(Expected.begin(), Expected.end(), [Id](const std::pair<double, int>& Entry) { return Entry.first == Id; }));
			Insert(Id, Step);
		}
	}

	const lcMcpToolResult Result = Test.Edit(Ops);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonArray AddedIds = Result.Data.toObject()["ids"].toArray();
	QCOMPARE(static_cast<int>(AddedIds.size()), static_cast<int>(AddedSteps.size()));

	const QJsonArray Pieces = Test.GetPieces();
	QCOMPARE(static_cast<int>(Pieces.size()), static_cast<int>(Expected.size()));

	for (int PieceIndex = 0; PieceIndex < Pieces.size(); PieceIndex++)
	{
		const std::pair<double, int>& Entry = Expected[PieceIndex];
		const double Id = Entry.first < 0 ? AddedIds[static_cast<int>(-Entry.first) - 1].toDouble() : Entry.first;

		QCOMPARE(Pieces[PieceIndex].toObject()["id"].toDouble(), Id);
		QCOMPARE(Pieces[PieceIndex].toObject()["step"].toInt(), Entry.second);
	}
}

void lcMcpCommandsTests::McpPutModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	const auto Put = [&Test](const char* Name, const QString& LDraw, bool Replace)
	{
		return Test.Call("put_model", { { "name", Name }, { "ldraw", LDraw }, { "replace", Replace } });
	};

	const Project* CurrentProject = lcGetActiveProject();
	lcMcpToolResult Result = Put("wall.ldr", "0 Wall\n0 Author: Someone\n1 0x2FF8000 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n\n0 STEP\n1 4 40.5 -24 0 0 0 1 0 1 0 -1 0 0 3024.dat\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 later.ldr", false);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["created"], QJsonValue(true));
	QCOMPARE(Data["pieces"].toInt(), 4);
	QCOMPARE(Data["missing_parts"].toArray(), QJsonArray{ "missing.dat" });
	QCOMPARE(Data["unknown_models"].toArray(), QJsonArray{ "later.ldr" });
	QCOMPARE(Data["warnings"].toArray().size(), 2);
	QVERIFY(Result.Text.contains("Warning: "));

	QCOMPARE(CurrentProject->GetModels().size(), size_t(2));
	QCOMPARE(CurrentProject->GetActiveModel(), CurrentProject->GetMainModel());
	QVERIFY(CurrentProject->IsModified());

	lcModel* Wall = CurrentProject->GetModel("wall.ldr");
	QVERIFY(Wall);
	QCOMPARE(Wall->GetProperties().mDescription, QString("Wall"));
	QCOMPARE(Wall->GetProperties().mAuthor, QString("Someone"));
	QCOMPARE(gColorList[Wall->GetPieces()[0]->GetColorIndex()].Code, LC_COLOR_DIRECT | 0xff8000U);

	const QJsonObject WallArgument{ { "model", "wall.ldr" } };
	QCOMPARE(Test.GetPieces(WallArgument)[1].toObject()["position"].toArray(), (QJsonArray{ 40.5, -24, 0 }));
	QCOMPARE(Test.GetPieces(WallArgument)[1].toObject()["step"].toInt(), 2);

	// The placeholder turns into the model when it's created.
	const lcPieceData* Placeholder = Wall->GetPieces()[3]->mPieceData.Get();
	QVERIFY(!Placeholder->IsModel());
	Result = Put("later.ldr", "1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n", false);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["warnings"].toArray().size(), 0);
	QVERIFY(Placeholder->IsModel());
	QCOMPARE(Placeholder->GetModel(), CurrentProject->GetModel("later.ldr"));

	// A model that includes both can be placed in the main one.
	MCP_VERIFY(Put("Set Both.ldr", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 wall.ldr\n1 16 0 0 100 1 0 0 0 1 0 0 0 1 LATER.LDR\n", false));
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 16, "set both.ldr") }));
	QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 6);

	// The interface catches up after the calls.
	QTRY_VERIFY(Test.Window->mActions[LC_MODEL_FIRST + 3]->isVisible());
	QVERIFY(Test.Window->isWindowModified());
	QVERIFY(Placeholder->GetBoundingBox().Max.z > 0.0f);
	QVERIFY(Test.Window->mActions[LC_MODEL_FIRST + 3]->text().contains("Set Both.ldr"));

	// Models are only replaced on request, and keep their identity.
	const QString Before = Test.GetLDraw();
	MCP_ERROR(Put("WALL.ldr", "", false), "already exists");
	QCOMPARE(Test.GetLDraw(), Before);

	MCP_VERIFY(Test.Call("edit_model", { { "model", "wall.ldr" }, { "ops", QJsonArray{ lcMcpAddOp({ 0, 0, 0 }) } } }));
	QCOMPARE(CurrentProject->GetModel("wall.ldr")->GetPieces().size(), size_t(5));
	Result = Put("wall.ldr", "0 FILE other name.ldr\n1 2 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n0 NOFILE\n", true);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["created"], QJsonValue(false));
	QCOMPARE(CurrentProject->GetModel("wall.ldr"), Wall);
	QCOMPARE(Wall->GetPieces().size(), size_t(1));
	QCOMPARE(CurrentProject->GetModels().size(), size_t(4));
	MCP_ERROR(Test.Call("undo", WallArgument), "nothing to undo");
	QCOMPARE(Test.Call("get_model", { { "summary", true } }).Data.toObject()["total_parts"].toInt(), 3);

	// A model can't contain itself, and nothing changes if it would.
	const QString BeforeLoop = Test.GetLDraw();
	MCP_ERROR(Put("later.ldr", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 set both.ldr\n", true), "can't contain itself");
	MCP_ERROR(Put("later.ldr", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 later.ldr\n", true), "can't contain itself");
	QCOMPARE(Test.GetLDraw(), BeforeLoop);
	MCP_VERIFY(Put("first.ldr", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 second.ldr\n", false));
	MCP_ERROR(Put("second.ldr", "1 16 0 0 0 1 0 0 0 1 0 0 0 1 first.ldr\n", false), "can't contain itself");
	QVERIFY(!CurrentProject->GetModel("second.ldr"));

	// Replacing the model that the user is looking at must not leave references to its old pieces.
	MCP_VERIFY(Test.Call("select", { { "pieces", Test.GetIds() } }));
	MCP_VERIFY(Put("main.ldr", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n0 STEP\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3024.dat\n", true));
	QCOMPARE(Test.GetPieces().size(), 2);
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(2));
	QVERIFY(!Test.Window->mActions[LC_EDIT_UNDO]->isEnabled());
	QCoreApplication::processEvents();
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }) }));

	// Saving uses the new contents of a model that was in the file.
	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("saved.mpd") } }));
	const QString Saved = Test.GetLDraw();
	MCP_VERIFY(Test.Call("new_project"));
	MCP_VERIFY(Test.Call("open_project", { { "path", Test.FilePath("saved.mpd") } }));
	QCOMPARE(Test.GetLDraw(), Saved);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(5));
}

void lcMcpCommandsTests::McpPutModelErrors_data()
{
	QTest::addColumn<QString>("Name");
	QTest::addColumn<QString>("LDraw");
	QTest::addColumn<QString>("Error");

	QTest::newRow("no extension") << "wall" << "" << "Invalid model name";
	QTest::newRow("wrong extension") << "wall.txt" << "" << "must end in .ldr";
	QTest::newRow("spaces") << " wall.ldr" << "" << "Invalid model name";
	QTest::newRow("not latin") << QString::fromUtf8("w\xe2\x82\xac.ldr") << "" << "Latin-1";
	QTest::newRow("library part") << "3001.dat" << "" << "part in the library";
	QTest::newRow("several models") << "a.ldr" << "0 FILE a.ldr\n0 A\n0 FILE b.ldr\n" << "Line 3";
	QTest::newRow("embedded data") << "a.ldr" << "0 !DATA a.png\n" << "embedded data";
	QTest::newRow("piece after the model") << "a.ldr" << "0 FILE a.ldr\n0 A\n0 NOFILE\n0 Comment\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" << "Line 5 of the LDraw text: piece reference outside a model.";
	QTest::newRow("in itself") << "a.ldr" << "1 4 0 0 0 1 0 0 0 1 0 0 0 1 A.ldr\n" << "Model 'a.ldr' can't contain itself";
	QTest::newRow("line type") << "a.ldr" << "0 A\nbrick\n" << "Line 2";
	QTest::newRow("missing part name") << "a.ldr" << "1 4 0 0 0 1 0 0 0 1 0 0 0 1\n" << "Line 1";
	QTest::newRow("color name") << "a.ldr" << "1 red 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" << "'red' is not a color code";
	QTest::newRow("number") << "a.ldr" << "1 4 0 0 0 1 0 0 0 x 0 0 0 1 3001.dat\n" << "'x' is not a number";
	QTest::newRow("large position") << "a.ldr" << "1 4 1e30 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" << "'1e30' is out of range";
	QTest::newRow("empty matrix") << "a.ldr" << "1 4 0 0 0 0 0 0 0 0 0 0 0 0 3001.dat\n" << "singular";
	QTest::newRow("flat matrix") << "a.ldr" << "1 4 0 0 0 1 0 0 0 0 0 0 0 1 3001.dat\n" << "singular";
	QTest::newRow("large matrix") << "a.ldr" << "1 4 0 0 0 1e9 0 0 0 1 0 0 0 1 3001.dat\n" << "out of range";
	QTest::newRow("large key") << "a.ldr" << "0 !LEOCAD PIECE POSITION_KEY 1 1e30 0 0\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" << "out of range";

	for (const ushort Character : { 0x01, 0x7f, 0x85, 0x2028, 0x2029 })
	{
		const QString Text = QString("Two") + QChar(Character) + "lines";

		QTest::newRow(qPrintable(QString("name with character %1").arg(Character))) << Text + ".ldr" << "0 Text\n" << "Invalid model name";
		QTest::newRow(qPrintable(QString("description with character %1").arg(Character))) << "a.ldr" << "0 " + Text + "\n" << "control characters";
		QTest::newRow(qPrintable(QString("part with character %1").arg(Character))) << "a.ldr" << "1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Text + ".ldr\n" << "Line 1";
	}
	QTest::newRow("texture") << "a.ldr" << "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 secret.png\n" << "Line 1";

	for (const char* Reference : { "../secret.ldr", "../../../../etc/os-release", "..\\secret.ldr", "/etc/passwd", "C:\\secret.ldr", "c:secret.ldr", "file:///etc/passwd", "S/../../secret.dat", "secret.txt", "SECRET.TXT", "./secret.ldr" })
		QTest::newRow(QByteArray("reference ") + Reference) << "a.ldr" << QString("1 16 0 0 0 1 0 0 0 1 0 0 0 1 %1\n").arg(Reference) << "Line 1";

	QTest::newRow("path name") << "../a.ldr" << "" << "model name";
	QTest::newRow("windows path name") << "..\\a.ldr" << "" << "model name";
	QTest::newRow("drive name") << "c:a.ldr" << "" << "model name";
	QTest::newRow("not finite") << "a.ldr" << "1 4 0 nan 0 1 0 0 0 1 0 0 0 1 3001.dat\n" << "'nan' is not a number";
}

void lcMcpCommandsTests::McpPutModelErrors()
{
	QFETCH(QString, Name);
	QFETCH(QString, LDraw);
	QFETCH(QString, Error);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	for (const char* FileName : { "secret.txt", "secret.ldr" })
	{
		QFile File(Test.FilePath(FileName));
		QVERIFY(File.open(QIODevice::WriteOnly));
		File.write("0 Secret\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	}

	MCP_ERROR(Test.Call("put_model", { { "name", Name }, { "ldraw", LDraw } }), Error);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(2));
	QVERIFY(!lcGetActiveProject()->IsModified());
}

void lcMcpCommandsTests::McpPutModelMatrices()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	// Scaled, mirrored and sheared parts are common in LDraw files.
	const QString LDraw = "1 4 0 0 0 1 0 0 0 5 0 0 0 1 3001.dat\n1 4 0 0 0 -1 0 0 0 1 0 0 0 1 3001.dat\n1 4 0 0 0 1 0.5 0 0 1 0 0 0 1 3001.dat\n1 4 0 0 0 0.01 0 0 0 0.01 0 0 0 0.01 3001.dat\n";
	MCP_VERIFY(Test.Call("put_model", { { "name", "a.ldr" }, { "ldraw", LDraw } }));
	QCOMPARE(Test.GetPieces({ { "model", "a.ldr" } }).size(), 4);
}

void lcMcpCommandsTests::McpExternalFiles()
{
	lcMcpTestWindow Test;
	const auto WriteFile = [&Test](const char* Name, const QByteArray& Data)
	{
		QFile File(Test.FilePath(Name));

		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};

	QVERIFY(WriteFile("secret.txt", "0 Secret\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));
	QVERIFY(WriteFile("used.ldr", "0 External file\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 used.ldr\n"));

	// A file that is next to the project is still loaded for the user, but its contents aren't returned.
	QVERIFY(Test.GetModel()->GetPieces()[1]->mPieceData->IsProject());
	QVERIFY(!Test.GetLDraw().contains("External file"));
	QVERIFY(Test.GetLDraw().contains("used.ldr"));

	MCP_ERROR(Test.Call("get_part", { { "part", "used.ldr" } }), "Unknown part");
	MCP_ERROR(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 4, "used.ldr") }), "file outside of the project");

	for (const char* Name : { "secret.txt", "../secret.txt", "SECRET.TXT", "secret.txt/" })
	{
		MCP_ERROR(Test.Call("get_part", { { "part", Name } }), "Unknown part");
		MCP_ERROR(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 4, Name) }), "unknown part");
		MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Test.GetIds()[0] } }, { "part", Name } } }), "unknown part");
	}

	MCP_ERROR(Test.Call("get_ldraw", { { "model", "used.ldr" } }), "no model named");

	// A model can refer to one that is created later, but not to a file with that name.
	QVERIFY(WriteFile("later.ldr", "0 Secret\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	for (const char* Name : { "later.ldr", "Later.LDR" })
	{
		MCP_VERIFY(Test.Call("put_model", { { "name", "a.ldr" }, { "replace", true }, { "ldraw", QString("1 4 0 0 0 1 0 0 0 1 0 0 0 1 %1\n").arg(Name) } }));
		MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 4, "a.ldr") }));
		QVERIFY(!Test.GetLDraw({ { "model", "a.ldr" } }).contains("Secret"));
		QVERIFY(!Test.GetLDraw().contains("Secret"));
		MCP_ERROR(Test.Call("get_part", { { "part", Name } }), "Unknown part");
		MCP_ERROR(Test.Call("get_ldraw", { { "model", Name } }), "no model named");
	}

	// It makes no difference which tool adds the reference.
	QVERIFY(WriteFile("edited.ldr", "0 Secret\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));
	const lcMcpToolResult Edited = Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 4, "edited.ldr"), QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Test.GetIds()[0] } }, { "part", "Edited.LDR" } } });
	MCP_VERIFY(Edited);
	QVERIFY(Edited.Text.contains("Warning: these models are not in the project yet"));
	QVERIFY(!Test.GetModel()->GetPieces()[0]->mPieceData->IsProject());
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("redo"));
	QVERIFY(!Test.GetModel()->GetPieces()[0]->mPieceData->IsProject());
	QVERIFY(Test.GetLDraw().contains("Edited.LDR", Qt::CaseInsensitive));
	QVERIFY(!Test.GetLDraw().contains("Secret"));

	// The same is true for a copy that is written by a tool.
	MCP_VERIFY(Test.Call("export", { { "format", "ldr" }, { "path", Test.FilePath("export.ldr") } }));
	QFile Export(Test.FilePath("export.ldr"));
	QVERIFY(Export.open(QIODevice::ReadOnly));
	QVERIFY(!Export.readAll().contains("Secret"));

	// The placeholders become the model when it's created.
	MCP_VERIFY(Test.Call("put_model", { { "name", "edited.ldr" }, { "ldraw", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" } }));
	QVERIFY(Test.GetModel()->GetPieces()[0]->mPieceData->IsModel());
	MCP_ERROR(Test.Call("put_model", { { "name", "edited.ldr" }, { "replace", true }, { "ldraw", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 main.ldr\n" } }), "can't contain itself");
}

void lcMcpCommandsTests::McpProjectFiles()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const QString Original = Test.GetLDraw();
	const QString ModelPath = Test.FilePath("model.mpd");
	const QString CopyPath = Test.FilePath("copy.mpd");

	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 1, 2, 3 }) }));
	const QString Changed = Test.GetLDraw();

	// Unsaved changes are only lost on request.
	MCP_ERROR(Test.Call("new_project"), "unsaved changes");
	MCP_ERROR(Test.Call("open_project", { { "path", ModelPath } }), "unsaved changes");
	QCOMPARE(Test.GetLDraw(), Changed);

	MCP_VERIFY(Test.Call("save_project", { { "path", CopyPath } }));
	QCOMPARE(lcGetActiveProject()->GetFileName(), CopyPath);
	QVERIFY(!lcGetActiveProject()->IsModified());
	QVERIFY(!Test.Window->isWindowModified());

	const lcMcpToolResult NewProject = Test.Call("new_project");
	QVERIFY(NewProject.Ok);
	QVERIFY(NewProject.Data.toObject()["file"].isNull());
	QCOMPARE(Test.GetPieces().size(), 0);
	MCP_ERROR(Test.Call("save_project"), "never saved");
	QCOMPARE(Test.Window->GetActiveModel(), Test.GetModel());

	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 1, 2, 3 }) }));
	const lcMcpToolResult Opened = Test.Call("open_project", { { "path", CopyPath }, { "discard_changes", true } });
	QVERIFY2(Opened.Ok, qPrintable(Opened.Text));
	QCOMPARE(Opened.Data.toObject()["file"].toString(), CopyPath);
	QCOMPARE(Opened.Data.toObject()["warnings"].toArray().size(), 0);
	QCOMPARE(Test.GetLDraw(), Changed);
	QCOMPARE(Test.Window->GetActiveModel(), Test.GetModel());
	QVERIFY(Test.Window->windowFilePath().endsWith("copy.mpd"));

	// The file of the project doesn't need permission to be replaced, unless something else changed it.
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 4, 5, 6 }) }));
	MCP_VERIFY(Test.Call("save_project"));
	const QString Latest = Test.GetLDraw();
	QFile File(CopyPath);
	QVERIFY(File.open(QIODevice::Append));
	File.write("0 changed\r\n");
	File.close();
	MCP_ERROR(Test.Call("save_project"), "Another program changed");
	MCP_VERIFY(Test.Call("save_project", { { "overwrite", true } }));

	// The other file was not touched.
	MCP_VERIFY(Test.Call("open_project", { { "path", ModelPath } }));
	QCOMPARE(Test.GetLDraw(), Original);
	MCP_VERIFY(Test.Call("open_project", { { "path", CopyPath } }));
	QCOMPARE(Test.GetLDraw(), Latest);

	// A project that can't be loaded leaves the current one open.
	QFile Invalid(Test.FilePath("invalid.ldr"));
	QVERIFY(Invalid.open(QIODevice::WriteOnly));
	Invalid.write("LeoCAD 0.7 Project");
	Invalid.close();
	MCP_ERROR(Test.Call("open_project", { { "path", Invalid.fileName() } }), "legacy");
	QCOMPARE(Test.GetLDraw(), Latest);
}

void lcMcpCommandsTests::McpProjectPaths()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	QVERIFY(QDir(Test.Test.Directory.path()).mkdir("folder.ldr"));
	QFile Existing(Test.FilePath("existing.ldr"));
	QVERIFY(Existing.open(QIODevice::WriteOnly));
	Existing.write("0 Existing\n");
	Existing.close();

	for (const char* Name : { "open_project", "save_project" })
	{
		MCP_ERROR(Test.Call(Name, { { "path", "model.mpd" } }), "not an absolute path");
		MCP_ERROR(Test.Call(Name, { { "path", ":/resources/minifig.ini" } }), "not an absolute path");
		MCP_ERROR(Test.Call(Name, { { "path", Test.FilePath("folder.ldr") } }), "is a directory");
		MCP_ERROR(Test.Call(Name, { { "path", Test.FilePath("model.txt") } }), "must have the extension");
		MCP_ERROR(Test.Call(Name, { { "path", Test.FilePath("a\nb.ldr") } }), "control characters");
	}

	MCP_ERROR(Test.Call("open_project", { { "path", Test.FilePath("other.ldr") } }), "does not exist");
	MCP_ERROR(Test.Call("save_project", { { "path", Test.FilePath("missing/other.ldr") } }), "does not exist");
	QVERIFY(!QFileInfo(Test.FilePath("missing")).exists());

	MCP_ERROR(Test.Call("save_project", { { "path", Existing.fileName() } }), "already exists");
	QCOMPARE(QFileInfo(Existing.fileName()).size(), qint64(11));
	QCOMPARE(lcGetActiveProject()->GetFileName(), Test.FilePath("model.mpd"));

	MCP_VERIFY(Test.Call("save_project", { { "path", Existing.fileName() }, { "overwrite", true } }));
	QVERIFY(QFileInfo(Existing.fileName()).size() > 11);
}

void lcMcpCommandsTests::McpLinks()
{
#ifndef Q_OS_UNIX
	QSKIP("Links need permissions on other systems.");
#endif

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const QByteArray Secret("0 Secret\n");
	QFile Target(Test.FilePath("secret.txt"));
	QVERIFY(Target.open(QIODevice::WriteOnly));
	Target.write(Secret);
	Target.close();

	const auto GetSecret = [&Target]()
	{
		const QByteArray Data = Target.open(QIODevice::ReadOnly) ? Target.readAll() : QByteArray();
		Target.close();

		return Data;
	};

	// A link can't be used to reach a file of another type, directly or with another link.
	const QString Link = Test.FilePath("link.ldr");
	const QString SecondLink = Test.FilePath("second.ldr");
	const QString Dangling = Test.FilePath("dangling.ldr");
	QVERIFY(QFile::link(Target.fileName(), Link));
	QVERIFY(QFile::link(Link, SecondLink));
	QVERIFY(QFile::link(Test.FilePath("missing.txt"), Dangling));

	for (const QString& Path : { Link, SecondLink, Dangling })
	{
		MCP_ERROR(Test.Call("open_project", { { "path", Path } }), "");
		MCP_ERROR(Test.Call("save_project", { { "path", Path }, { "overwrite", true } }), "is a link");
		MCP_ERROR(Test.Call("export", { { "format", "ldr" }, { "path", Path }, { "overwrite", true } }), "is a link");
	}

	QCOMPARE(GetSecret(), Secret);
	QVERIFY(!QFileInfo(Test.FilePath("missing.txt")).exists());

	// The material file is written next to the exported one.
	QVERIFY(QFile::link(Target.fileName(), Test.FilePath("link.mtl")));
	MCP_ERROR(Test.Call("export", { { "format", "obj" }, { "path", Test.FilePath("link.obj") }, { "overwrite", true } }), "is a link");
	QCOMPARE(GetSecret(), Secret);

	// Links to other models and folders work, and stay links.
	const QString Model = Test.FilePath("real.ldr");
	const QString ModelLink = Test.FilePath("model-link.ldr");
	QVERIFY(QDir(Test.Test.Directory.path()).mkdir("folder"));
	QVERIFY(QFile::link(Test.FilePath("folder"), Test.FilePath("folder-link")));
	MCP_VERIFY(Test.Call("export", { { "format", "ldr" }, { "path", Model } }));
	QVERIFY(QFile::link(Model, ModelLink));
	MCP_VERIFY(Test.Call("export", { { "format", "ldr" }, { "path", ModelLink }, { "overwrite", true } }));
	QVERIFY(QFileInfo(ModelLink).isSymLink());
	MCP_VERIFY(Test.Call("save_project", { { "path", ModelLink }, { "overwrite", true } }));
	QVERIFY(QFileInfo(ModelLink).isSymLink());

	const QString FolderPath = Test.FilePath("folder-link/a.ldr");
	MCP_VERIFY(Test.Call("save_project", { { "path", FolderPath } }));
	MCP_VERIFY(Test.Call("open_project", { { "path", FolderPath } }));
	QCOMPARE(lcGetActiveProject()->GetFileName(), FolderPath);
	QVERIFY(QFileInfo(Test.FilePath("folder/a.ldr")).exists());
}

void lcMcpCommandsTests::McpModels()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	MCP_VERIFY(Test.Call("set_active_model", { { "model", "SUB.ldr" } }));
	QCOMPARE(Test.GetModel()->GetFileName(), QString("sub.ldr"));
	QCOMPARE(Test.Window->GetActiveModel(), Test.GetModel());
	QVERIFY(!lcGetActiveProject()->IsModified());
	MCP_ERROR(Test.Call("set_active_model", { { "model", "other.ldr" } }), "no model named 'other.ldr'");

	MCP_VERIFY(Test.Call("add_model", { { "name", "roof.ldr" } }));
	QCOMPARE(Test.GetModel()->GetFileName(), QString("roof.ldr"));
	QCOMPARE(Test.Window->GetActiveModel(), Test.GetModel());
	QVERIFY(lcGetActiveProject()->IsModified());
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(3));

	MCP_ERROR(Test.Call("add_model", { { "name", "Roof.LDR" } }), "already exists");
	MCP_ERROR(Test.Call("add_model", { { "name", "roof" } }), "Invalid model name");
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(3));

	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }) }));
	MCP_VERIFY(Test.Call("set_active_model", { { "model", "main.ldr" } }));
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }, 16, "roof.ldr") }));
	QVERIFY(Test.GetLDraw().contains("0 FILE roof.ldr"));
}

void lcMcpCommandsTests::McpStepsAndSelection()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const auto GetSteps = [&Test]()
	{
		QVector<int> Steps;

		for (const QJsonValue Piece : Test.GetPieces())
			Steps.append(Piece.toObject()["step"].toInt());

		return Steps;
	};

	QCOMPARE(GetSteps(), (QVector<int>{ 1, 2, 2, 3, 3 }));
	MCP_VERIFY(Test.Call("set_step", { { "step", 2 } }));
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(2));
	MCP_ERROR(Test.Call("set_step", { { "step", 0 } }), "step");

	MCP_VERIFY(Test.Call("insert_step"));
	QCOMPARE(GetSteps(), (QVector<int>{ 1, 3, 3, 4, 4 }));
	MCP_VERIFY(Test.Edit({ lcMcpAddOp({ 0, 0, 0 }) }));
	QCOMPARE(GetSteps(), (QVector<int>{ 1, 2, 3, 3, 4, 4 }));
	MCP_VERIFY(Test.Call("remove_step", { { "step", 3 } }));
	QCOMPARE(GetSteps(), (QVector<int>{ 1, 2, 2, 2, 3, 3 }));
	MCP_ERROR(Test.Call("remove_step", { { "step", 9 } }), "no step 9");
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetSteps(), (QVector<int>{ 1, 2, 3, 3, 4, 4 }));

	const QJsonArray Ids = Test.GetIds();
	const auto GetSelected = [&Test](const QJsonArray& Pieces)
	{
		return Test.Call("select", { { "pieces", Pieces } }).Data.toObject()["selected"].toArray();
	};

	QCOMPARE(GetSelected({ Ids[0] }), QJsonArray{ Ids[0] });
	QCOMPARE(Test.GetModel()->GetFocusObject(), static_cast<lcObject*>(Test.GetModel()->GetPieces()[0].get()));
	QCOMPARE(GetSelected({ Ids[5], Ids[1] }), (QJsonArray{ Ids[1], Ids[5] }));
	MCP_ERROR(Test.Call("select", { { "pieces", QJsonArray{ Ids[0], 4000000000.0 } } }), "4000000000");
	QVERIFY(Test.GetModel()->GetPieces()[5]->IsSelected());
	QCOMPARE(GetSelected({}), QJsonArray());
	QVERIFY(!Test.GetModel()->AnyObjectsSelected());
}

void lcMcpCommandsTests::McpStepLimits()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const QJsonArray Ids = Test.GetIds();
	const lcMcpModelState Before(Test);

	for (const double Step : { 10004.0, 2000000000.0, 4294967294.0, 4294967295.0 })
	{
		QJsonObject Add = lcMcpAddOp({ 0, 0, 0 });
		Add["step"] = Step;

		MCP_ERROR(Test.Call("set_step", { { "step", Step } }), "step");
		MCP_ERROR(Test.Call("insert_step", { { "step", Step } }), "step");
		MCP_ERROR(Test.Call("get_model", { { "step", Step } }), "step");
		MCP_ERROR(Test.Call("get_parts_list", { { "step", Step } }), "step");
		MCP_ERROR(Test.Call("get_snapshot", { { "step", Step } }), "step");
		MCP_ERROR(Test.Edit({ Add }), "at most");
		MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Ids[0] } }, { "step", Step } } }), "at most");
	}

	// The model has 3 steps, a new one can follow them.
	MCP_ERROR(Test.Call("set_step", { { "step", 5 } }), "too far");
	MCP_ERROR(Test.Call("insert_step", { { "step", 5 } }), "too far");
	QVERIFY(lcMcpModelState(Test) == Before);
	MCP_VERIFY(Test.Call("set_step", { { "step", 4 } }));

	// A call can only add a limited number of steps, but it doesn't matter how many there are.
	QJsonObject Last = lcMcpAddOp({ 0, 0, 0 });

	for (const int Step : { 10000, 20000 })
	{
		Last["step"] = Step;
		MCP_VERIFY(Test.Edit({ Last }));
		MCP_VERIFY(Test.Call("set_step", { { "step", Step } }));
	}

	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	QCOMPARE(Test.GetModel()->GetLastStep(), lcStep(20001));
}

void lcMcpCommandsTests::McpManySteps()
{
	constexpr int StepCount = 12000;
	lcMcpTestWindow Test;
	QString LDraw;

	for (int StepIndex = 0; StepIndex < StepCount; StepIndex++)
		LDraw += QString("1 4 %1 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n").arg(StepIndex * 40);

	QVERIFY(Test.Load("0 FILE main.ldr\n" + LDraw.toLatin1()));

	// All steps of a project can be reached.
	MCP_VERIFY(Test.Call("set_step", { { "step", 10001 } }));
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(10001));
	QCOMPARE(Test.Call("get_model", { { "step", 11999 }, { "summary", true } }).Data.toObject()["total"].toInt(), 11999);
	QCOMPARE(Test.Call("get_parts_list", { { "step", StepCount } }).Data.toObject()["total"].toInt(), 1);

	// The user can do the same, the last item of the timeline stands for the steps that don't have one.
	lcTimelineWidget* Timeline = Test.Window->findChild<lcTimelineWidget*>();
	QVERIFY(Timeline);
	Test.GetModel()->ShowNextStep();
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(10002));
	QCOMPARE(Timeline->topLevelItem(9999)->childCount(), StepCount - 9999);
	QVERIFY(Timeline->topLevelItem(9999)->font(0).bold());
	Test.GetModel()->ShowLastStep();
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(StepCount));
	Test.GetModel()->ShowPreviousStep();
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(StepCount - 1));

	// The text of a model can be sent back.
	const QString Text = Test.GetLDraw();
	MCP_VERIFY(Test.Call("put_model", { { "name", "copy.ldr" }, { "ldraw", Text } }));
	QCOMPARE(lcGetActiveProject()->GetModel("copy.ldr")->GetLastStep(), lcStep(StepCount));
	QCOMPARE(lcGetActiveProject()->GetModel("copy.ldr")->GetPieces().back()->GetStepShow(), lcStep(StepCount));
}

void lcMcpCommandsTests::McpTimelineLimit()
{
	lcMcpTestWindow Test;
	QByteArray LDraw("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");

	for (int StepIndex = 0; StepIndex < 20000; StepIndex++)
		LDraw += "0 STEP\n";

	QVERIFY(Test.Load(LDraw + "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 FILE small.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	lcTimelineWidget* Timeline = Test.Window->findChild<lcTimelineWidget*>();
	QVERIFY(Timeline);

	// A project can have any number of steps, but the widget doesn't show all of them.
	Timeline->Update(false, true);
	QCOMPARE(Timeline->topLevelItemCount(), 10000);
	QCOMPARE(Timeline->topLevelItem(0)->childCount(), 1);
	QCOMPARE(Timeline->topLevelItem(9999)->childCount(), 1);

	for (const lcStep Step : { lcStep(2000000000), LC_STEP_MAX - 1, LC_STEP_MAX, lcStep(1) })
	{
		Test.GetModel()->SetCurrentStep(Step, true);
		Timeline->Update(false, false);
		QCOMPARE(Test.GetModel()->GetCurrentStep(), Step);
		QCOMPARE(Timeline->topLevelItemCount(), 10000);
	}

	// Pieces without an item keep their step.
	Test.GetModel()->SelectAllPiecesAction();
	Timeline->UpdateSelection();
	QCOMPARE(Test.GetModel()->GetPieces()[1]->GetStepShow(), lcStep(20001));

	// Other models show the same as before.
	MCP_VERIFY(Test.Call("set_active_model", { { "model", "small.ldr" } }));
	Test.GetModel()->SetCurrentStep(2, true);
	Timeline->Update(true, true);
	QCOMPARE(Timeline->topLevelItemCount(), 3);
	QCOMPARE(Timeline->topLevelItem(0)->childCount(), 1);
	QCOMPARE(Timeline->topLevelItem(1)->childCount(), 1);
	QCOMPARE(Timeline->topLevelItem(2)->childCount(), 0);
}

void lcMcpCommandsTests::McpLostMouseRelease()
{
	struct lcMouseCommands : lcMcpCommands
	{
		using lcMcpCommands::GetMouseTimeout;
		using lcMcpCommands::IsMouseBusy;
	};

	const QPoint Position(10, 10);
	QVERIFY(!lcMouseCommands::IsMouseBusy(Qt::NoButton, Position, 50));
	QVERIFY(lcMouseCommands::IsMouseBusy(Qt::LeftButton, Position, 50));
	QTest::qWait(80);

	// A button that is held while nothing moves was probably released somewhere else.
	QVERIFY(!lcMouseCommands::IsMouseBusy(Qt::LeftButton, Position, 50));
	QVERIFY(lcMouseCommands::IsMouseBusy(Qt::LeftButton, Position + QPoint(1, 0), 50));
	QVERIFY(!lcMouseCommands::IsMouseBusy(Qt::NoButton, Position, 50));
	QVERIFY(lcMouseCommands::IsMouseBusy(Qt::LeftButton, Position, 50));
	QVERIFY(!lcMouseCommands::IsMouseBusy(Qt::NoButton, Position, 50));

	// The user can hold a scroll bar for a while, but LeoCAD never waits without an end.
	QCOMPARE(lcMouseCommands::GetMouseTimeout(false), 10000);
	QCOMPARE(lcMouseCommands::GetMouseTimeout(true), 60000);
}

void lcMcpCommandsTests::McpMouseGrab()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));
	const QJsonArray Ops{ lcMcpAddOp({ 0, 0, 0 }) };
	QWidget* Widget = Test.Window->statusBar();

	// The timeout of a button that is held down doesn't matter if a widget needs the mouse.
	Widget->grabMouse();
	const lcMcpToolResult Grabbed = Test.Edit(Ops);
	Widget->releaseMouse();
	MCP_ERROR(Grabbed, "using the mouse");

	// Items can be dragged from the timeline, the colors and the parts.
	for (const char* ClassName : { "lcTimelineWidget", "lcColorList", "lcPartSelectionListView" })
	{
		const QList<QWidget*> Widgets = Test.Window->findChildren<QWidget*>();
		const auto Source = std::find_if(Widgets.begin(), Widgets.end(), [ClassName](const QWidget* Current) { return Current->inherits(ClassName); });

		QVERIFY2(Source != Widgets.end(), ClassName);

		{
			const QDrag Drag(*Source);
			MCP_ERROR(Test.Edit(Ops), "using the mouse");
		}

		MCP_VERIFY(Test.Edit(Ops));
	}
}

void lcMcpCommandsTests::McpBusy()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	lcModel* Model = Test.GetModel();
	const QJsonArray Ops{ lcMcpAddOp({ 0, 0, 0 }) };

	// A property that is being edited has an open history sequence.
	Model->BeginPropertyEdit(lcObjectPropertyId::PieceColor, 0);
	QVERIFY(Model->IsEditActive());
	QVERIFY(Model->SetObjectsProperty({ Model->GetPieces()[0].get() }, lcObjectPropertyId::PieceColor, 9, lcModelHistoryEditMerge::PropertiesEdit));
	MCP_ERROR(Test.Edit(Ops), "busy");
	MCP_VERIFY(Test.Call("get_model"));
	Model->EndPropertyEdit(lcObjectPropertyId::PieceColor, false);
	QVERIFY(!Model->IsEditActive());

	// So has a piece that is being dragged with the mouse.
	lcView* View = Test.Window->GetActiveView();
	QVERIFY(View);
	Model->SetSelectionAndFocusAction({ Model->GetPieces()[0].get() }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	QVERIFY(Model->BeginMouseTool(lcTool::Move, View));
	QVERIFY(Model->IsEditActive());

	for (const char* Name : { "undo", "new_project", "insert_step" })
		MCP_ERROR(Test.Call(Name), "busy");

	Model->EndMouseTool(lcTool::Move, View, false);
	QVERIFY(!Model->IsEditActive());

	View->BeginDrag(lcDragState::Piece);
	QVERIFY(lcView::IsAnyViewTracking());
	MCP_ERROR(Test.Edit(Ops), "using the mouse");
	View->EndDrag(false);

	View->SetSize(100, 100);
	View->StartOrbitTracking();
	MCP_ERROR(Test.Edit(Ops), "using the mouse");
	View->StopTracking(false);
	QVERIFY(!lcView::IsAnyViewTracking());

	QMenu Menu;
	Menu.addAction("Action");
	Menu.popup(QPoint(0, 0));
	MCP_ERROR(Test.Edit(Ops), "menu open");
	Menu.close();

	QCOMPARE(Model->GetPieces().size(), size_t(5));
	MCP_VERIFY(Test.Edit(Ops));
}

void lcMcpCommandsTests::McpNoWindow()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load(gMcpTestModel));
	QVERIFY(!gMainWindow);

	const std::map<QString, QJsonObject> Arguments =
	{
		{ "open_project", { { "path", "/model.ldr" } } },
		{ "export", { { "path", "/model.csv" }, { "format", "csv" } } },
		{ "set_active_model", { { "model", "sub.ldr" } } },
		{ "add_model", { { "name", "other.ldr" } } },
		{ "put_model", { { "name", "other.ldr" }, { "ldraw", "" } } },
		{ "import_models", { { "path", "/model.ldr" } } },
		{ "edit_model", { { "ops", QJsonArray{ lcMcpAddOp({ 0, 0, 0 }) } } } },
		{ "decorate_part", { { "part", "3068b.dat" }, { "face", "top" }, { "image_path", "/sign.png" } } },
		{ "attach", { { "part", "3001.dat" }, { "color", 4 }, { "to", 1 } } },
		{ "select", { { "pieces", QJsonArray() } } },
		{ "set_step", { { "step", 1 } } },
		{ "suggest_steps", { { "apply", true } } },
		{ "edit_instructions", { { "ops", QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "rows", 2 } } } } } },
		{ "export_instructions", { { "path", "/model.pdf" }, { "format", "pdf" } } }
	};

	int Count = 0;

	for (const QJsonValue Tool : Test.Commands.ListTools())
	{
		const QString Name = Tool.toObject()["name"].toString();

		if (Test.Commands.FindCommand(Name)->IsReadOnly())
			continue;

		const auto Entry = Arguments.find(Name);
		MCP_ERROR(Test.Commands.CallTool(Name, Entry != Arguments.end() ? Entry->second : QJsonObject()), "window");
		Count++;
	}

	QCOMPARE(Count, 20);
}

void lcMcpCommandsTests::McpInstructionsExample()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"));

	const QString Instructions = lcMcpCommands::GetInstructions();
	const int Begin = Instructions.indexOf("[{\"op\"");
	const int End = Instructions.indexOf("}]", Begin) + 2;
	QVERIFY(Begin != -1 && End > Begin);

	const QJsonArray Ops = QJsonDocument::fromJson(Instructions.mid(Begin, End - Begin).toUtf8()).array();
	QCOMPARE(Ops.size(), 2);
	MCP_VERIFY(Test.Edit(Ops));

	// All tools that the instructions mention exist.
	QRegularExpression ToolName("\\b(?:get|edit|put|search|list|set|add)_[a-z_]+\\b");
	QRegularExpressionMatchIterator Match = ToolName.globalMatch(Instructions);
	QVERIFY(Match.hasNext());

	while (Match.hasNext())
	{
		const QString Name = Match.next().captured();
		QVERIFY2(Test.Test.Commands.HasTool(Name), qPrintable(Name));
	}
}

void lcMcpCommandsTests::McpExport()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const QString Before = Test.GetLDraw();

	for (const char* Format : { "obj", "dae", "csv", "pov", "ldr" })
	{
		const QString Path = Test.FilePath("export.") + Format;
		const QJsonObject Arguments{ { "format", Format }, { "path", Path } };
		const lcMcpToolResult Result = Test.Call("export", Arguments);
		QVERIFY2(Result.Ok, qPrintable(Result.Text));

		for (const QJsonValue File : Result.Data.toObject()["files"].toArray())
			QVERIFY2(QFileInfo(File.toString()).size() > 0, qPrintable(File.toString()));

		MCP_ERROR(Test.Call("export", Arguments), "already exists");
		QJsonObject Overwrite = Arguments;
		Overwrite["overwrite"] = true;
		MCP_VERIFY(Test.Call("export", Overwrite));
	}

	QVERIFY(QFileInfo(Test.FilePath("export.mtl")).size() > 0);
	QVERIFY(QFile::remove(Test.FilePath("export.obj")));
	MCP_ERROR(Test.Call("export", { { "format", "obj" }, { "path", Test.FilePath("export.obj") } }), "export.mtl' already exists");
	QVERIFY(!QFileInfo(Test.FilePath("export.obj")).exists());

	MCP_ERROR(Test.Call("export", { { "format", "csv" }, { "path", Test.FilePath("export.txt") } }), "must have the extension");
	MCP_ERROR(Test.Call("export", { { "format", "csv" }, { "path", "export.csv" } }), "not an absolute path");
	MCP_ERROR(Test.Call("export", { { "format", "3ds" }, { "path", Test.FilePath("export.3ds") } }), "format");
	MCP_ERROR(Test.Call("export", { { "format", "ldr" }, { "path", Test.FilePath("model.mpd") }, { "overwrite", true } }), "use save_project");

	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(Test.GetModel()->GetCurrentStep(), lcStep(3));
	QVERIFY(!lcGetActiveProject()->IsModified());
}

void lcMcpCommandsTests::McpSnapshotErrors()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	MCP_ERROR(Test.Call("get_snapshot", { { "width", 2049 } }), "width");
	MCP_ERROR(Test.Call("get_snapshot", { { "height", 0 } }), "height");
	MCP_ERROR(Test.Call("get_snapshot", { { "viewpoint", "inside" } }), "viewpoint");
	MCP_ERROR(Test.Call("get_snapshot", { { "model", "other.ldr" } }), "no model named");
	MCP_ERROR(Test.Call("get_snapshot", { { "edges", "maybe" } }), "edges");
	MCP_ERROR(Test.Call("get_snapshot", { { "edges", 1 } }), "edges");
}

void lcMcpCommandsTests::McpSnapshotEdges()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test snapshots.");

	QVERIFY(lcContext::InitializeRenderer(true));

	// Other tests need to run without a renderer.
	struct lcScopedRenderer
	{
		lcPreferences Preferences = lcGetPreferences();

		~lcScopedRenderer()
		{
			lcGetPreferences() = Preferences;
			lcContext::ShutdownRenderer();
		}
	} Renderer;

	// The main model has 200 parts, but only 2 pieces.
	QByteArray Contents = "0 FILE main.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n1 16 0 -24 0 1 0 0 0 1 0 0 0 1 sub.ldr\n0 FILE few.ldr\n1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 FILE sub.ldr\n";

	for (int Index = 0; Index < 100; Index++)
		Contents += "1 4 " + QByteArray::number(Index % 10 * 80) + " -24 " + QByteArray::number(Index / 10 * 40) + " 1 0 0 0 1 0 0 0 1 3001.dat\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Contents));

	const auto GetImage = [&Test](const QString& Model, const QJsonValue& Edges, int Size, bool Zoom, bool ExpectSmall)
	{
		QJsonObject Arguments{ { "model", Model }, { "width", Size }, { "height", Size }, { "zoom_extents", Zoom }, { "viewpoint", "home" } };

		if (!Edges.isUndefined())
			Arguments.insert("edges", Edges);

		const lcMcpToolResult Result = Test.Call("get_snapshot", Arguments);

		if (!Result.Ok || Result.Images.size() != 1 || Result.Text.contains("without edge lines") != ExpectSmall)
			return QImage();

		return QImage::fromData(Result.Images[0].Bytes, "PNG");
	};

	lcPreferences& Preferences = lcGetPreferences();
	const QJsonValue Undefined(QJsonValue::Undefined);
	Preferences.mLineWidth = 1.0f;

	for (const bool Preference : { true, false })
	{
		Preferences.mDrawEdgeLines = Preference;
		const lcMcpModelState Before(Test);
		const lcVector3 Position = Test.Window->GetActiveView()->GetCamera()->mPosition;

		const QImage FewLines = GetImage("few.ldr", true, 70, true, false);
		const QImage FewPlain = GetImage("few.ldr", false, 70, true, false);
		QVERIFY(!FewLines.isNull() && !FewPlain.isNull());
		QVERIFY(FewLines != FewPlain);
		QCOMPARE(GetImage("few.ldr", Undefined, 70, true, false), Preference ? FewLines : FewPlain);
		QCOMPARE(GetImage("few.ldr", "auto", 70, true, false), Preference ? FewLines : FewPlain);

		// 200 parts have less than 25 pixels each in 70 x 70, but not in 71 x 71. The parts in submodels count.
		const QImage ManyLines = GetImage("main.ldr", true, 70, true, false);
		const QImage ManyPlain = GetImage("main.ldr", false, 70, true, false);
		QVERIFY(!ManyLines.isNull() && !ManyPlain.isNull());
		QVERIFY(ManyLines != ManyPlain);
		QCOMPARE(GetImage("main.ldr", Undefined, 70, true, true), ManyPlain);
		QCOMPARE(GetImage("main.ldr", "auto", 70, true, true), ManyPlain);
		QCOMPARE(GetImage("main.ldr", "auto", 71, true, false), GetImage("main.ldr", Preference, 71, true, false));

		// The parts can have any size if the camera isn't moved to show all of them.
		QCOMPARE(GetImage("main.ldr", "auto", 70, false, false), GetImage("main.ldr", Preference, 70, false, false));

		QCOMPARE(Preferences.mDrawEdgeLines, Preference);
		QVERIFY(lcMcpModelState(Test) == Before);
		QVERIFY(!(Position != Test.Window->GetActiveView()->GetCamera()->mPosition));
	}

	QCOMPARE(lcGetProfileInt(LC_PROFILE_DRAW_EDGE_LINES), static_cast<int>(Renderer.Preferences.mDrawEdgeLines));
}

void lcMcpCommandsTests::McpSnapshot()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test snapshots.");

	QVERIFY(lcContext::InitializeRenderer(true));

	// Other tests need to run without a renderer.
	struct lcScopedRenderer
	{
		~lcScopedRenderer()
		{
			lcContext::ShutdownRenderer();
		}
	} Renderer;

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 1 0 -48 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 FILE sub.ldr\n1 2 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 FILE empty.ldr\n"));

	// Rows and columns of the image that have pixels of a color.
	const auto FindColor = [](const QImage& Image, const std::function<bool(QRgb)>& Match)
	{
		QRect Rect;

		for (int y = 0; y < Image.height(); y++)
			for (int x = 0; x < Image.width(); x++)
				if (Match(Image.pixel(x, y)))
					Rect |= QRect(x, y, 1, 1);

		return Rect;
	};

	const auto IsRed = [](QRgb Pixel) { return qRed(Pixel) > 100 && qGreen(Pixel) < 60 && qBlue(Pixel) < 60; };
	const auto IsBlue = [](QRgb Pixel) { return qBlue(Pixel) > 100 && qRed(Pixel) < 60; };
	const auto IsGreen = [](QRgb Pixel) { return qGreen(Pixel) > 80 && qRed(Pixel) < 80; };

	const auto GetImage = [&Test](const QJsonObject& Arguments)
	{
		const lcMcpToolResult Result = Test.Call("get_snapshot", Arguments);

		if (!Result.Ok || Result.Images.size() != 1 || Result.Images[0].MimeType != "image/png")
			return QImage();

		return QImage::fromData(Result.Images[0].Bytes, "PNG");
	};

	lcModel* Model = Test.GetModel();
	Model->SetCurrentStep(1, true);
	const lcStep SubStep = lcGetActiveProject()->GetModel("sub.ldr")->GetCurrentStep();
	const lcVector3 Position = Test.Window->GetActiveView()->GetCamera()->mPosition;
	const lcVector3 Target = Test.Window->GetActiveView()->GetCamera()->mTargetPosition;
	const lcMcpModelState Before(Test);

	QImage Image = GetImage({});
	QCOMPARE(Image.size(), QSize(800, 600));
	QVERIFY(!FindColor(Image, IsRed).isEmpty());
	QVERIFY(FindColor(Image, IsBlue).isEmpty());

	// The second brick is above the first one.
	Image = GetImage({ { "width", 200 }, { "height", 300 }, { "step", 2 }, { "viewpoint", "front" } });
	QCOMPARE(Image.size(), QSize(200, 300));
	const QRect Red = FindColor(Image, IsRed);
	const QRect Blue = FindColor(Image, IsBlue);
	QVERIFY(!Red.isEmpty());
	QVERIFY(!Blue.isEmpty());
	QVERIFY(Blue.center().y() < Red.top());
	QVERIFY(Red.left() >= 0 && Red.width() > 100);

	Image = GetImage({ { "model", "sub.ldr" }, { "width", 2048 }, { "height", 2048 } });
	QCOMPARE(Image.size(), QSize(2048, 2048));
	QVERIFY(!FindColor(Image, IsGreen).isEmpty());

	// Images only depend on the arguments, not on the selection.
	const QJsonObject Same{ { "width", 160 }, { "height", 120 }, { "zoom_extents", false } };
	const QImage Unselected = GetImage(Same);
	QVERIFY(lcMcpModelState(Test) == Before);
	Model->SelectAllPiecesAction();
	QCOMPARE(GetImage(Same), Unselected);
	QCOMPARE(Model->GetPieces()[0]->IsSelected(), true);

	QVERIFY(!GetImage({ { "model", "empty.ldr" }, { "width", 32 }, { "height", 32 } }).isNull());

	// The properties of a piece that moves between steps are the ones of the step that the user sees.
	const auto GetProperties = [&Test]()
	{
		QStringList Properties;

		for (const QLineEdit* Edit : Test.Window->findChildren<QLineEdit*>())
			Properties.append(Edit->text());

		return Properties;
	};

	MCP_VERIFY(Test.Call("put_model", { { "name", "keys.ldr" }, { "ldraw", "0 !LEOCAD PIECE POSITION_KEY 1 11 0 0\n0 !LEOCAD PIECE POSITION_KEY 2 222 0 0\n1 4 11 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n" } }));
	MCP_VERIFY(Test.Call("set_active_model", { { "model", "keys.ldr" } }));
	lcModel* KeysModel = Test.GetModel();
	KeysModel->SetCurrentStep(1, true);
	KeysModel->SetSelectionAndFocusAction({ KeysModel->GetPieces()[0].get() }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	const QStringList Properties = GetProperties();
	QCOMPARE(Properties.filter(QRegularExpression("^11([.,]0+)?$")).size(), 1);
	QVERIFY(!GetImage({ { "step", 2 }, { "width", 64 }, { "height", 64 } }).isNull());
	QCOMPARE(GetProperties(), Properties);
	QCoreApplication::processEvents();
	QCOMPARE(GetProperties(), Properties);
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("set_active_model", { { "model", "main.ldr" } }));

	QCOMPARE(Model->GetCurrentStep(), lcStep(1));
	QCOMPARE(lcGetActiveProject()->GetModel("sub.ldr")->GetCurrentStep(), SubStep);
	QVERIFY(!(Position != Test.Window->GetActiveView()->GetCamera()->mPosition));
	QVERIFY(!(Target != Test.Window->GetActiveView()->GetCamera()->mTargetPosition));
}

void lcMcpCommandsTests::McpDocumentation()
{
	QFile File(QFINDTESTDATA("../docs/mcp.md"));
	QVERIFY(File.open(QIODevice::ReadOnly));

	const QString Text = QString::fromUtf8(File.readAll());
	QStringList Documented;
	QRegularExpressionMatchIterator Matches = QRegularExpression("^\\| `([a-z_]+)` \\|", QRegularExpression::MultilineOption).globalMatch(Text);

	while (Matches.hasNext())
		Documented.append(Matches.next().captured(1));

	QStringList Tools;

	for (const QJsonValue Tool : lcMcpCommands().ListTools())
		Tools.append(Tool.toObject()["name"].toString());

	// The table of tools must not have missing, removed or repeated ones.
	Documented.sort();
	Tools.sort();
	QCOMPARE(Documented, Tools);
}

// Other tests expect the default settings.
struct lcMcpScopedSettings
{
	lcMcpScopedSettings()
	{
		for (const char* Name : { "XDG_RUNTIME_DIR", "XDG_DATA_HOME" })
		{
			Environment[Name] = qgetenv(Name);
			qputenv(Name, QFile::encodeName(Directory.path()));
		}

		const QSettings Settings;

		for (const QString& Key : Settings.allKeys())
			Values.insert(Key, Settings.value(Key));
	}

	~lcMcpScopedSettings()
	{
		QSettings Settings;
		Settings.clear();

		for (auto Value = Values.constBegin(); Value != Values.constEnd(); ++Value)
			Settings.setValue(Value.key(), Value.value());

		gApplication->mPreferences = Preferences;

		for (const auto& [Name, Value] : Environment)
		{
			if (Value.isNull())
				qunsetenv(Name);
			else
				qputenv(Name, Value);
		}
	}

	QTemporaryDir Directory;
	std::map<const char*, QByteArray> Environment;

	QMap<QString, QVariant> Values;
	lcPreferences Preferences = gApplication->mPreferences;
};

static int lcMcpGetFreePort()
{
	QTcpServer Server;

	return Server.listen(QHostAddress::LocalHost) ? static_cast<int>(Server.serverPort()) : 0;
}

static bool lcMcpIsListening(int Port)
{
	QTcpSocket Socket;

	Socket.connectToHost(QHostAddress(QHostAddress::LocalHost), static_cast<quint16>(Port));

	return Socket.waitForConnected(2000);
}

// Returns the text that is shown while the server is running.
static QString lcMcpGetStatusText(const lcMainWindow* Window)
{
	for (const QLabel* Label : Window->findChildren<QLabel*>())
		if (Label->text().startsWith("MCP") && !Label->isHidden())
			return Label->text();

	return QString();
}

void lcMcpCommandsTests::McpPreferences()
{
	const lcMcpScopedSettings Settings;
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));
	QVERIFY(!gApplication->IsMcpServerRunning());
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString());

	const int FirstPort = lcMcpGetFreePort();
	QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(true, FirstPort, QString())));
	QVERIFY(gApplication->IsMcpServerRunning());
	QVERIFY(gApplication->GetMcpProtocol());
	QCOMPARE(gApplication->GetMcpServerUrl(), QString("http://127.0.0.1:%1/mcp").arg(FirstPort));
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString("MCP :%1").arg(FirstPort));
	QVERIFY(lcMcpIsListening(FirstPort));

	// Restarts with another port and token.
	const int SecondPort = lcMcpGetFreePort();
	QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(true, SecondPort, QString())));
	QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(true, SecondPort, "secret")));
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString("MCP :%1").arg(SecondPort));
	QVERIFY(!lcMcpIsListening(FirstPort));
	QVERIFY(lcMcpIsListening(SecondPort));

	// Other processes of the user find the current token.
	QVERIFY(!lcMcpReadRuntimeFile(static_cast<quint16>(FirstPort)));
	QCOMPARE(lcMcpReadRuntimeFile(static_cast<quint16>(SecondPort))->Token, QByteArray("secret"));

	// The token is changed while requests are being received, handled and answered.
	for (int EventCount = 0; EventCount < 12; EventCount++)
	{
		const QByteArray OldToken = lcMcpReadRuntimeFile(static_cast<quint16>(SecondPort))->Token;
		const QByteArray Body = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"get_model"}})";
		QTcpSocket Socket;
		Socket.connectToHost(QHostAddress(QHostAddress::LocalHost), static_cast<quint16>(SecondPort));
		QVERIFY(Socket.waitForConnected(2000));
		Socket.write("POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(SecondPort) + "\r\nAuthorization: Bearer " + OldToken + "\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(Body.size()) + "\r\n\r\n" + Body);
		QVERIFY(Socket.waitForBytesWritten(2000));

		for (int EventIndex = 0; EventIndex < EventCount; EventIndex++)
			QCoreApplication::processEvents();

		QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(true, SecondPort, QString("token%1").arg(EventCount))));
		QTRY_COMPARE_WITH_TIMEOUT(Socket.state(), QAbstractSocket::UnconnectedState, 5000);

		// The client gets the reply or nothing.
		const QByteArray Response = Socket.readAll();
		QVERIFY2(Response.isEmpty() || (Response.startsWith("HTTP/1.1 200 ") && Response.endsWith("}")), Response.constData());
	}

	QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(true, SecondPort, "secret")));

	// A port that is in use is an error, and nothing is running.
	QTcpServer Other;
	QVERIFY(Other.listen(QHostAddress::LocalHost));
	const lcResult<void> Result = gApplication->SetMcpPreferences(true, Other.serverPort(), "secret");
	QVERIFY(!Result);
	QVERIFY(Result.error().contains(QString::number(Other.serverPort())));
	QVERIFY(!gApplication->IsMcpServerRunning());
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString());

	QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(true, SecondPort, QString())));
	QVERIFY(gApplication->IsMcpServerRunning());
	QVERIFY(static_cast<bool>(gApplication->SetMcpPreferences(false, SecondPort, QString())));
	QVERIFY(!gApplication->IsMcpServerRunning());
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString());
	QVERIFY(!lcMcpIsListening(SecondPort));
}

void lcMcpCommandsTests::McpPreferencesDialog()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test the Preferences dialog.");

	QVERIFY(lcContext::InitializeRenderer(true));

	struct lcScopedRenderer
	{
		~lcScopedRenderer()
		{
			lcContext::ShutdownRenderer();
		}
	} Renderer;

	const lcMcpScopedSettings Settings;
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	// The dialog reads limits from the OpenGL context of the view.
	Test.Window->show();
	QVERIFY(QTest::qWaitForWindowExposed(Test.Window.get()));
	QTRY_VERIFY(Test.Window->GetActiveView()->GetWidget()->context());

	const auto UseDialog = [](bool Enabled, int Port, bool Accept)
	{
		bool Used = false;

		QTimer::singleShot(0, gApplication, [&Used, Enabled, Port, Accept]()
		{
			QDialog* Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());

			if (!Dialog)
				return;

			QCheckBox* EnabledBox = Dialog->findChild<QCheckBox*>("McpEnabled");
			QSpinBox* PortBox = Dialog->findChild<QSpinBox*>("McpPort");
			const QLineEdit* TokenEdit = Dialog->findChild<QLineEdit*>("McpToken");

			if (EnabledBox && PortBox && TokenEdit)
			{
				Used = PortBox->minimum() == 1024 && PortBox->maximum() == 65535 && TokenEdit->echoMode() == QLineEdit::Password;
				EnabledBox->setChecked(Enabled);
				PortBox->setValue(Port);
			}

			if (Accept)
				Dialog->accept();
			else
				Dialog->reject();
		});

		gApplication->ShowPreferencesDialog();

		return Used;
	};

	const int Port = lcMcpGetFreePort();
	QVERIFY(UseDialog(true, Port, false));
	QVERIFY(!gApplication->IsMcpServerRunning());

	QVERIFY(UseDialog(true, Port, true));
	QCOMPARE(gApplication->GetMcpServerUrl(), QString("http://127.0.0.1:%1/mcp").arg(Port));
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString("MCP :%1").arg(Port));

	QVERIFY(UseDialog(false, Port, true));
	QVERIFY(!gApplication->IsMcpServerRunning());
	QCOMPARE(lcMcpGetStatusText(Test.Window.get()), QString());
}

void lcMcpCommandsTests::McpRecovery()
{
#if !defined(Q_OS_UNIX) || defined(Q_OS_MACOS)
	QSKIP("The directory can't be changed on this system.");
#endif

	const lcMcpScopedSettings Settings;
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpTestModel));

	const QDir Directory(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
	QVERIFY(Directory.path().startsWith(Settings.Directory.path()));
	QVERIFY(Directory.mkpath("."));

	QProcess Process;
	Process.start("true", QStringList());
	QVERIFY(Process.waitForStarted());
	const QString ProcessId = QString::number(Process.processId());
	QVERIFY(Process.waitForFinished());

	const auto AddFile = [&Directory](const QString& Time, const QString& Id, const QByteArray& Data)
	{
		QFile File(Directory.filePath(QString("mcp-recovery-%1-%2.mpd").arg(Time, Id)));

		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size() ? File.fileName() : QString();
	};

	// Clicks a button of the next message and returns its text, after the answer was used. This is when the message is gone.
	const auto Offer = [](QMessageBox::StandardButton Button)
	{
		QTimer Timer;
		QString Text;

		QObject::connect(&Timer, &QTimer::timeout, &Timer, [&Text, Button]()
		{
			for (QMessageBox* const MessageBox : gMainWindow->findChildren<QMessageBox*>())
			{
				if (!MessageBox->isVisible())
					continue;

				Text = MessageBox->text();
				MessageBox->button(Button)->click();
			}
		});

		Timer.start(10);
		gApplication->OfferMcpRecovery();

		for (int Wait = 0; Text.isEmpty() && Wait < 30; Wait++)
			QTest::qWait(10);

		if (!QTest::qWaitFor([]() { return gMainWindow->findChildren<QMessageBox*>().isEmpty(); }))
			return QString();

		return Text;
	};

	// The file of a window that is still open isn't offered.
	const qint64 OwnId = QCoreApplication::applicationPid();
	const QString Running = AddFile("20260103-000000", QString("%1-%2").arg(QString::number(OwnId), QString::number(lcMcpGetProcessStartTime(OwnId))), "0 Running\n");
	QVERIFY(!Running.isEmpty());
	QCOMPARE(Offer(QMessageBox::Cancel), QString());
	QVERIFY(!Test.Call("get_project").Text.contains("earlier session"));

	const QString Older = AddFile("20260101-000000", ProcessId, "0 Older\n");
	const QString Newest = AddFile("20260102-000000", ProcessId, "0 FILE main.ldr\n0 Recovered\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	QCOMPARE(lcApplication::GetMcpRecoveryFiles(), (QStringList{ Newest, Older }));

	// Another process can have the same id now, that doesn't matter for a window that was closed or that saved the file when it was closed.
	for (const QString& Id : { QString::number(OwnId), QString("%1-1").arg(OwnId), QString("1"), QString("1-1") })
	{
		const QString Reused = AddFile("20251231-000000", Id, "0 Reused\n");
		QCOMPARE(lcApplication::GetMcpRecoveryFiles(), (QStringList{ Newest, Older, Reused }));
		QVERIFY(QFile::remove(Reused));
	}

	const lcMcpToolResult ProjectResult = Test.Call("get_project");
	QVERIFY(ProjectResult.Text.contains(Newest));
	QCOMPARE(ProjectResult.Data.toObject()["recovery_files"].toArray().size(), 2);

	// Nothing is lost without an answer.
	QVERIFY(Offer(QMessageBox::Cancel).contains("older copies"));
	QCOMPARE(lcApplication::GetMcpRecoveryFiles().size(), 2);

	// The project that is opened wasn't saved anywhere.
	QVERIFY(!Offer(QMessageBox::Open).isEmpty());
	QVERIFY(lcGetActiveProject()->IsModified());
	QCOMPARE(lcGetActiveProject()->GetFileName(), QString());
	QCOMPARE(Test.GetPieces().size(), 1);
	QCOMPARE(lcApplication::GetMcpRecoveryFiles(), QStringList{ Older });
	QCOMPARE(Directory.entryList({ "mcp-recovery-20260102-*" }).size(), 1);

	QVERIFY(!Offer(QMessageBox::Discard).contains("older copies"));
	QVERIFY(lcApplication::GetMcpRecoveryFiles().isEmpty());
	QVERIFY(QFileInfo(Running).exists());

	// A client can also open it, the copy is removed when the project is in another file.
	const QString Last = AddFile("20260104-000000", ProcessId, "0 FILE main.ldr\n0 Recovered\n");
	MCP_VERIFY(Test.Call("open_project", { { "path", Last }, { "discard_changes", true } }));
	MCP_VERIFY(Test.Call("save_project"));
	QVERIFY(QFileInfo(Last).exists());
	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("recovered.mpd") } }));
	QVERIFY(!QFileInfo(Last).exists());
}
