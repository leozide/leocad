#include "lc_global.h"
#include "lc_mcpbusy_test.h"
#include "lc_rendertestproject.h"
#include "lc_doublespinbox.h"
#include "minifig.h"
#include "lc_propertieswidget.h"
#include <QtTest/QtTest>

static const char gMcpBusyModel[] =
	"0 FILE main.ldr\n"
	"0 !LEOCAD CAMERA FOV 30 ZNEAR 25 ZFAR 50000\n"
	"0 !LEOCAD CAMERA POSITION 200 -200 -200 TARGET_POSITION 0 0 0 UP_VECTOR 0 -1 0\n"
	"0 !LEOCAD CAMERA NAME Front\n"
	"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 STEP\n"
	"0 !LEOCAD PIECE POSITION_KEY 1 0 -48 0\n"
	"0 !LEOCAD PIECE POSITION_KEY 2 40 -48 0\n"
	"0 !LEOCAD PIECE POSITION_KEY 3 80 -48 20\n"
	"1 1 0 -48 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 STEP\n"
	"1 14 0 -80 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"1 16 100 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n"
	"0 FILE sub.ldr\n"
	"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"0 STEP\n"
	"1 2 0 -16 0 1 0 0 0 1 0 0 0 1 3024.dat\n";

static QJsonArray lcMcpBusyAddOps(int Height = -200)
{
	return { QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, Height, 0 } } } };
}

// What clients see of the tools. The user can let a client use tools that only read without a question, so it matters if this changes.
void lcMcpBusyTests::McpToolHints()
{
	enum lcHint
	{
		ReadOnly,
		Changes,
		Destroys
	};

	const std::map<QString, lcHint> Hints
	{
		{ "search_parts", ReadOnly }, { "get_part", ReadOnly }, { "find_sets", ReadOnly }, { "list_colors", ReadOnly }, { "get_project", ReadOnly }, { "list_models", ReadOnly },
		{ "get_model", ReadOnly }, { "get_ldraw", ReadOnly }, { "get_parts_list", ReadOnly }, { "check_model", ReadOnly }, { "list_connectors", ReadOnly }, { "get_snapshot", ReadOnly },
		{ "list_part_faces", ReadOnly }, { "get_instructions", ReadOnly }, { "get_instructions_page", ReadOnly },
		{ "new_project", Destroys }, { "open_project", Destroys }, { "save_project", Destroys }, { "export", Destroys }, { "put_model", Destroys }, { "import_models", Destroys },
		{ "decorate_part", Destroys }, { "edit_model", Destroys }, { "export_instructions", Destroys },
		{ "set_active_model", Changes }, { "add_model", Changes }, { "attach", Changes }, { "select", Changes }, { "set_step", Changes }, { "insert_step", Changes }, { "remove_step", Changes },
		{ "suggest_steps", Changes }, { "edit_instructions", Changes }, { "undo", Changes }, { "redo", Changes }
	};

	const QJsonArray Tools = lcMcpCommands().ListTools();

	for (const QJsonValue Value : Tools)
	{
		const QJsonObject Tool = Value.toObject();
		const QJsonObject Annotations = Tool["annotations"].toObject();
		const QByteArray Name = Tool["name"].toString().toLatin1();
		const auto Hint = Hints.find(Name);

		QVERIFY2(Hint != Hints.end(), Name + " is new, add it to this test");
		QVERIFY2(Annotations["readOnlyHint"] == QJsonValue(Hint->second == ReadOnly), Name);
		QVERIFY2(Annotations["destructiveHint"] == QJsonValue(Hint->second == Destroys), Name);
	}

	QCOMPARE(Tools.size(), static_cast<int>(Hints.size()));
}

void lcMcpBusyTests::McpBusyMessages()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	lcView* const View = Test.Window->GetActiveView();
	const auto GetError = [&Test](const char* Name = "edit_model")
	{
		const QJsonObject Arguments = strcmp(Name, "edit_model") ? QJsonObject() : QJsonObject{ { "ops", lcMcpBusyAddOps() } };
		const lcMcpToolResult Result = Test.Call(Name, Arguments);

		return Result.Ok ? QString() : Result.Text;
	};

	View->SetSize(100, 100);
	View->StartOrbitTracking();
	QCOMPARE(GetError(), QString("LeoCAD is busy because the user is using the mouse in it. Try again in a moment."));
	QCOMPARE(GetError("get_model"), QString());
	View->StopTracking(false);

	{
		QMenu Menu;
		Menu.addAction("Action");
		Menu.popup(QPoint(0, 0));
		QCOMPARE(GetError(), QString("LeoCAD is busy because the user has a menu open. Try again in a moment."));
		QCOMPARE(GetError("get_model"), QString());
		Menu.close();
	}

	Model->BeginMouseTool(lcTool::Move, View);
	QCOMPARE(GetError(), QString("LeoCAD is busy because the user is changing a value in model 'main.ldr'. Try again in a moment."));
	QCOMPARE(GetError("get_model"), QString());
	Model->EndMouseTool(lcTool::Move, View, false);

	// The arguments are checked before the state.
	Model->BeginMouseTool(lcTool::Move, View);
	MCP_ERROR(Test.Call("edit_model"), "ops: is required");
	Model->EndMouseTool(lcTool::Move, View, false);

	QCOMPARE(GetError(), QString());
}

void lcMcpBusyTests::McpSnapshotWhileEditing_data()
{
	QTest::addColumn<int>("Tool");
	QTest::addColumn<int>("Piece");

	QTest::newRow("move") << static_cast<int>(lcTool::Move) << 0;
	QTest::newRow("move keyframes") << static_cast<int>(lcTool::Move) << 1;
	QTest::newRow("rotate") << static_cast<int>(lcTool::Rotate) << 0;
	QTest::newRow("rotate keyframes") << static_cast<int>(lcTool::Rotate) << 1;
	QTest::newRow("zoom") << static_cast<int>(lcTool::Zoom) << 0;
	QTest::newRow("pan") << static_cast<int>(lcTool::Pan) << 0;
	QTest::newRow("orbit") << static_cast<int>(lcTool::RotateView) << 0;
	QTest::newRow("roll") << static_cast<int>(lcTool::Roll) << 0;
	QTest::newRow("property") << static_cast<int>(lcTool::Count) << 0;
	QTest::newRow("property keyframes") << static_cast<int>(lcTool::Count) << 1;
	QTest::newRow("submodel") << static_cast<int>(lcTool::Move) << 3;
}

// A picture of another step doesn't have an effect on what the user is doing, in any order.
void lcMcpBusyTests::McpSnapshotWhileEditing()
{
	QFETCH(int, Tool);
	QFETCH(int, Piece);
	LC_TEST_NEEDS_PICTURES();

	const auto Run = [Tool, Piece](bool Render) -> QStringList
	{
		QStringList States;
		lcRenderTestWindow Test;

		if (!Test.Open(gMcpBusyModel))
			return States;

		lcModel* const Model = Test.GetModel();
		lcView* const View = Test.View;
		lcCamera* const Camera = Model->GetCameras().front().get();

		Model->SetCurrentStep(2);
		View->SetCamera(Camera, false);
		Test.Select({ static_cast<size_t>(Piece) }, static_cast<size_t>(Piece));

		const auto Step = [&]()
		{
			if (Render)
			{
				for (const lcStep ImageStep : { lcStep(1), lcStep(3) })
				{
					for (const bool Zoom : { false, true })
					{
						lcCamera Copy(true);
						View->CopyCameraPosition(&Copy);
						const lcResult<QImage> Image = Model->RenderStepImage(Zoom, 64, 64, ImageStep, &Copy, lcBackgroundOptions(), lcRenderOptions(), nullptr);

						if (!Image)
							States.append(Image.error());
					}
				}
			}

			States.append(Test.GetLDraw());
			States.append(QString("%1 %2 %3 %4").arg(Model->GetCurrentStep()).arg(Model->IsEditing()).arg(Model->GetUndoDescription(), Model->GetRedoDescription()));

			for (const std::unique_ptr<lcPiece>& Current : Model->GetPieces())
				for (int Index = 0; Index < 16; Index++)
					States.append(QString::number(Current->mModelWorld.GetFloats()[Index]));
		};

		const lcTool MouseTool = static_cast<lcTool>(Tool);

		if (MouseTool == lcTool::Count)
			Model->BeginPropertyEdit(lcObjectPropertyId::PieceColor, 0);
		else
			Model->BeginMouseTool(MouseTool, View);

		Step();

		for (int Move = 1; Move < 4; Move++)
		{
			switch (MouseTool)
			{
			case lcTool::Move:
				Model->UpdateMoveTool(lcVector3(20.0f * Move, 0.0f, 0.0f), false, false, false);
				break;

			case lcTool::Rotate:
				Model->UpdateRotateTool(lcVector3(0.0f, 0.0f, 1.0f), 15.0f * Move, false, false);
				break;

			case lcTool::Zoom:
				Model->UpdateZoomTool(Camera, 2.0f * Move);
				break;

			case lcTool::Pan:
				Model->UpdatePanTool(Camera, lcVector3(5.0f * Move, 0.0f, 0.0f));
				break;

			case lcTool::RotateView:
				Model->UpdateOrbitTool(Camera, lcMatrix44Identity(), 0.1f * Move, 0.2f * Move);
				break;

			case lcTool::Roll:
				Model->UpdateRollTool(Camera, 0.1f * Move);
				break;

			default:
				Model->SetObjectsProperty({ Model->GetPieces()[Piece].get() }, lcObjectPropertyId::PieceColor, Move);
				break;
			}

			Step();
		}

		if (MouseTool == lcTool::Count)
			Model->EndPropertyEdit(lcObjectPropertyId::PieceColor, true);
		else
			Model->EndMouseTool(MouseTool, View, true);

		Step();
		Model->UndoAction();
		Step();
		Model->RedoAction();
		Step();

		return States;
	};

	const QStringList Expected = Run(false);

	QVERIFY(Expected.size() > 100);
	QVERIFY(Expected.first() != Expected[Expected.size() / 2]);
	QCOMPARE(Run(true), Expected);
}

// Where the undo list of a model ends up after the focus is in the field of a property.
void lcMcpBusyTests::McpPropertyEditHistory()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	const auto Id = lcObjectPropertyId::PieceColor;
	lcObject* const Piece = Model->GetPieces()[0].get();
	const auto GetLists = [Model]() { return Model->GetUndoDescription() + '|' + Model->GetRedoDescription(); };

	Model->SetObjectsProperty({ Piece }, Id, 7);
	const QString Before = Test.GetLDraw();
	const QString Undo = GetLists();
	QVERIFY(Undo.size() > 1);

	// Only the focus.
	for (const bool Accept : { true, false })
	{
		Model->BeginPropertyEdit(Id, 0);
		QVERIFY(Model->IsEditing());
		Model->EndPropertyEdit(Id, Accept);
		QVERIFY(!Model->IsEditing());
		QCOMPARE(GetLists(), Undo);
		QCOMPARE(Test.GetLDraw(), Before);
	}

	// A change, taken back.
	Model->BeginPropertyEdit(Id, 0);
	Model->SetObjectsProperty({ Piece }, Id, 9);
	QVERIFY(Test.GetLDraw() != Before);
	Model->EndPropertyEdit(Id, false);
	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(GetLists(), Undo);

	// A change to a list that has something to redo.
	Model->UndoAction();
	QVERIFY(Model->CanRedo());
	Model->BeginPropertyEdit(Id, 0);
	Model->EndPropertyEdit(Id, true);
	QVERIFY(Model->CanRedo());
	Model->BeginPropertyEdit(Id, 0);
	Model->SetObjectsProperty({ Piece }, Id, 9);
	Model->EndPropertyEdit(Id, true);
	QVERIFY(!Model->CanRedo());
	QVERIFY(Model->CanUndo());
}

// The first field with a tool tip in the properties of the selected piece, used like with a keyboard.
struct lcMcpBusyField
{
	lcMcpBusyField(lcMcpTestWindow& Test, const QString& ToolTip)
	{
		for (lcDoubleSpinBox* const Widget : Test.Window->findChildren<lcDoubleSpinBox*>())
			if (!Field && Widget->toolTip() == ToolTip)
				Field = Widget;
	}

	void SetFocus(bool Focus)
	{
		QFocusEvent Event(Focus ? QEvent::FocusIn : QEvent::FocusOut);
		QApplication::sendEvent(Field, &Event);
	}

	void Type(const QString& Text)
	{
		Field->selectAll();

		for (const QChar Character : Text)
			PressKey(0, Character);
	}

	void PressKey(int Key, const QString& Text = QString())
	{
		QKeyEvent Event(QEvent::KeyPress, Key, Qt::NoModifier, Text);
		QApplication::sendEvent(Field, &Event);
	}

	lcDoubleSpinBox* Field = nullptr;
};

void lcMcpBusyTests::McpPropertyFieldHistory()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	const QJsonArray Ids = Test.GetIds();
	const auto GetX = [Model]() { return Model->GetPieces()[0]->mModelWorld.r[3].x; };
	lcMcpBusyField Position(Test, "Position of the object");

	QVERIFY(Position.Field);
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Ids[0] } } }));
	const QString Before = Model->GetUndoDescription();

	// The value is applied while it's typed, Escape takes it back.
	Position.SetFocus(true);
	QVERIFY(Model->IsEditing());
	Position.Type("37");
	QCOMPARE(GetX(), 37.0f);
	Position.PressKey(Qt::Key_Escape);
	QCOMPARE(GetX(), 0.0f);
	QVERIFY(!Model->IsEditing());
	QCOMPARE(Model->GetUndoDescription(), Before);

	// It's one entry of the undo list, no matter how the edit ends.
	for (const bool Return : { true, false })
	{
		Position.SetFocus(true);
		Position.Type("37");

		if (Return)
			Position.PressKey(Qt::Key_Return);
		else
			Position.SetFocus(false);

		QCOMPARE(GetX(), 37.0f);
		QVERIFY(!Model->IsEditing());
		QCOMPARE(Model->GetUndoDescription(), QString("Move"));
		QVERIFY(gApplication->mProject->IsModified());
		Position.SetFocus(false);
		Model->UndoAction();
		QCOMPARE(GetX(), 0.0f);
		QCOMPARE(Model->GetUndoDescription(), Before);
	}
}

// The library of the tests has no parts of minifigs, the same as LeoCAD without a parts library.
void lcMcpBusyTests::MinifigWithoutParts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	MinifigWizard Wizard;
	Wizard.LoadTemplate(MinifigWizard::GetDefaultTemplateName());
	Wizard.Calculate();

	for (int Type = 0; Type < LC_MFW_NUMITEMS; Type++)
		QVERIFY(!Wizard.mSettings[Type].empty());
}
