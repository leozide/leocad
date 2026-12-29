#include "lc_global.h"
#include "lc_mcpbusy_test.h"
#include "lc_mcptestthreads.h"
#include "lc_rendertestproject.h"
#include "lc_colorpicker.h"
#include "lc_commands.h"
#include "lc_doublespinbox.h"
#include "minifig.h"
#include "lc_modelhistory.h"
#include "lc_piecedata.h"
#include "lc_propertieswidget.h"
#include <QNetworkProxy>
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

static bool lcMcpBusyHasPictures()
{
	return qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE");
}

// A window that can draw if the platform can do it.
struct lcMcpBusyScope
{
	std::unique_ptr<lcRenderTestScope> Scope;
};

struct lcMcpBusyWindow : public lcMcpBusyScope, public lcRenderTestWindow
{
	bool OpenWindow(const char* LDraw = gMcpBusyModel)
	{
		if (lcMcpBusyHasPictures())
			Scope = std::make_unique<lcRenderTestScope>();

		if (Scope ? !Scope->Valid || !Open(LDraw) : !Load(LDraw))
			return false;

		// It was loaded before it became the project of the application.
		lcGetActiveProject()->UpdateFileWatcher();

		return true;
	}
};

// Calls all tools that only read. Returns the errors.
static QStringList lcMcpBusyRead(lcMcpTestWindow& Test)
{
	const std::vector<std::pair<const char*, QJsonObject>> Calls
	{
		{ "search_parts", { { "query", "brick" } } }, { "get_part", { { "part", "3001.dat" } } }, { "list_colors", {} }, { "get_project", {} }, { "list_models", {} }, { "get_model", {} },
		{ "get_ldraw", {} }, { "get_parts_list", {} }, { "check_model", {} }, { "list_connectors", { { "part", "3001.dat" } } }, { "list_part_faces", { { "part", "3001.dat" } } }, { "suggest_steps", { { "model", "sub.ldr" } } },
		{ "get_instructions", {} }, { "get_snapshot", { { "width", 64 }, { "height", 64 }, { "step", 1 } } }, { "get_instructions_page", { { "page", 1 }, { "width", 200 } } }
	};
	QStringList Errors;

	for (const auto& [Name, Arguments] : Calls)
	{
		const QByteArray Tool(Name);

		if (!lcMcpBusyHasPictures() && (Tool == "get_snapshot" || Tool == "get_instructions_page"))
			continue;

		if (const lcMcpToolResult Result = Test.Call(Name, Arguments); !Result.Ok)
			Errors.append(QString("%1: %2").arg(Name, Result.Text));
	}

	// The test library doesn't have the list of sets, which is the only thing that can be wrong.
	if (const lcMcpToolResult Result = Test.Call("find_sets", { { "part", "3001.dat" } }); !Result.Ok && !Result.Text.contains("sets"))
		Errors.append(Result.Text);

	return Errors;
}

static lcMcpToolResult lcMcpBusyAdd(lcMcpTestWindow& Test)
{
	return Test.Edit(lcMcpBusyAddOps());
}

static QJsonObject lcMcpBusyGetState(lcMcpTestWindow& Test)
{
	return Test.Call("get_project").Data.toObject()["state"].toObject();
}

static void lcMcpBusyCloseDialog(QWidget* Widget)
{
	if (QMessageBox* const MessageBox = qobject_cast<QMessageBox*>(Widget))
	{
		for (const QMessageBox::StandardButton Type : { QMessageBox::Cancel, QMessageBox::No, QMessageBox::Close, QMessageBox::Ok })
			if (QAbstractButton* const Button = MessageBox->button(Type))
				return Button->click();
	}

	if (QDialog* const Dialog = qobject_cast<QDialog*>(Widget))
		Dialog->reject();
	else
		Widget->close();
}

// Runs a function that opens a dialog, and another one while the dialog is open. Closes the dialog and all others that come after it.
static bool lcMcpBusyRunDialog(const std::function<void()>& Open, const std::function<void(QWidget*)>& Check)
{
	QWidget* const Before = QApplication::activeModalWidget();
	bool Checked = false;
	QTimer Timer;

	QObject::connect(&Timer, &QTimer::timeout, &Timer, [&]()
	{
		QWidget* const Dialog = QApplication::activeModalWidget();

		if (!Dialog || Dialog == Before || qobject_cast<QProgressDialog*>(Dialog))
			return;

		if (Checked)
			return lcMcpBusyCloseDialog(Dialog);

		Checked = true;
		Check(Dialog);
	});

	Timer.start(10);
	Open();

	// The ones that don't wait.
	QElapsedTimer Time;
	Time.start();

	while (QApplication::activeModalWidget() != Before && Time.elapsed() < 10000)
		QTest::qWait(10);

	return Checked && QApplication::activeModalWidget() == Before;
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

	QVERIFY(Model->BeginMouseTool(lcTool::Move, View));
	QCOMPARE(GetError(), QString("LeoCAD is busy because the user is changing a value in model 'main.ldr'. Try again in a moment."));
	QCOMPARE(GetError("get_model"), QString());
	Model->EndMouseTool(lcTool::Move, View, false);

	// The arguments are checked before the state.
	QVERIFY(Model->BeginMouseTool(lcTool::Move, View));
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

		Model->SetCurrentStep(2, true);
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
			States.append(QString("%1 %2 %3 %4").arg(Model->GetCurrentStep()).arg(Model->IsEditActive()).arg(Model->GetUndoDescription(), Model->GetRedoDescription()));

			for (const std::unique_ptr<lcPiece>& Current : Model->GetPieces())
				for (int Index = 0; Index < 16; Index++)
					States.append(QString::number(Current->mModelWorld.GetFloats()[Index]));
		};

		const lcTool MouseTool = static_cast<lcTool>(Tool);

		if (MouseTool == lcTool::Count)
			Model->BeginPropertyEdit(lcObjectPropertyId::PieceColor, 0);
		else
			States.append(Model->BeginMouseTool(MouseTool, View) ? "started" : "not started");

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
				States.append(Model->SetObjectsProperty({ Model->GetPieces()[Piece].get() }, lcObjectPropertyId::PieceColor, Move, lcModelHistoryEditMerge::PropertiesEdit) ? "set" : "not set");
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

	QVERIFY(Model->SetObjectsProperty({ Piece }, Id, 7, lcModelHistoryEditMerge::PropertiesEdit));
	const QString Before = Test.GetLDraw();
	const QString Undo = GetLists();
	QVERIFY(Undo.size() > 1);

	// Only the focus.
	for (const bool Accept : { true, false })
	{
		Model->BeginPropertyEdit(Id, 0);
		QVERIFY(Model->IsEditActive());
		Model->EndPropertyEdit(Id, Accept);
		QVERIFY(!Model->IsEditActive());
		QCOMPARE(GetLists(), Undo);
		QCOMPARE(Test.GetLDraw(), Before);
	}

	// A change, taken back.
	Model->BeginPropertyEdit(Id, 0);
	QVERIFY(Model->SetObjectsProperty({ Piece }, Id, 9, lcModelHistoryEditMerge::PropertiesEdit));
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
	QVERIFY(Model->SetObjectsProperty({ Piece }, Id, 9, lcModelHistoryEditMerge::PropertiesEdit));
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
	QVERIFY(Model->IsEditActive());
	Position.Type("37");
	QCOMPARE(GetX(), 37.0f);
	Position.PressKey(Qt::Key_Escape);
	QCOMPARE(GetX(), 0.0f);
	QVERIFY(!Model->IsEditActive());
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
		QVERIFY(!Model->IsEditActive());
		QCOMPARE(Model->GetUndoDescription(), QString("Move"));
		QVERIFY(lcGetActiveProject()->IsModified());
		Position.SetFocus(false);
		Model->UndoAction();
		QCOMPARE(GetX(), 0.0f);
		QCOMPARE(Model->GetUndoDescription(), Before);
	}
}

// The focus stays in the field after Return, and what is typed next is another edit.
void lcMcpBusyTests::PropertyFieldAfterReturn()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	const auto GetX = [Model]() { return Model->GetPieces()[0]->mModelWorld.r[3].x; };
	lcMcpBusyField Position(Test, "Position of the object");

	QVERIFY(Position.Field);
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));
	Position.SetFocus(true);
	Position.Type("37");
	Position.PressKey(Qt::Key_Return);
	Model->SetSaved();
	QVERIFY(!Model->IsModified());

	Position.Type("52");
	QCOMPARE(GetX(), 52.0f);
	Position.PressKey(Qt::Key_Escape);
	QCOMPARE(GetX(), 37.0f);
	QVERIFY(!Model->IsModified());

	Position.SetFocus(true);
	Position.PressKey(Qt::Key_Return);
	Position.Type("52");
	Position.PressKey(Qt::Key_Return);
	QCOMPARE(GetX(), 52.0f);
	QVERIFY(Model->IsModified());
	QVERIFY(!Model->IsEditActive());
	Model->UndoAction();
	QCOMPARE(GetX(), 37.0f);
	Model->UndoAction();
	QCOMPARE(GetX(), 0.0f);
}

// The ladder of the middle mouse button takes the focus and then changes the value.
void lcMcpBusyTests::PropertyFieldWithoutFocus()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	const auto GetX = [Model]() { return Model->GetPieces()[0]->mModelWorld.r[3].x; };
	lcMcpBusyField Position(Test, "Position of the object");

	QVERIFY(Position.Field);
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));
	const QString Before = Model->GetUndoDescription();

	Position.Field->setValue(10.0);
	Position.Field->setValue(20.0);
	QCOMPARE(GetX(), 20.0f);
	QVERIFY(!Model->IsEditActive());
	QVERIFY(Model->IsModified());
	QCOMPARE(Model->GetUndoDescription(), QString("Move"));

	// What the ladder does if it's canceled.
	Position.Field->setValue(0.0);
	QCOMPARE(GetX(), 0.0f);
	QCOMPARE(Model->GetUndoDescription(), Before);

	Position.Field->setValue(10.0);
	Position.Field->setValue(20.0);
	Model->UndoAction();
	QCOMPARE(GetX(), 0.0f);
	QCOMPARE(Model->GetUndoDescription(), Before);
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

// A field that only has the focus isn't in the way of the tools.
void lcMcpBusyTests::McpPropertyFieldFocus()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	const QJsonArray Ids = Test.GetIds();
	const auto GetX = [Model]() { return Model->GetPieces()[0]->mModelWorld.r[3].x; };
	const auto Move = [&](float X) { return Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Ids[0] } }, { "by", QJsonArray{ X - GetX(), 0, 0 } } } }); };
	const char* const Busy = "the user is changing a number in the properties";
	lcMcpBusyField Position(Test, "Position of the object");

	QVERIFY(Position.Field);
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Ids[0] } } }));
	const QString Before = Test.GetLDraw();

	// Undo and redo work too, the field doesn't clear what can be redone.
	Position.SetFocus(true);
	QVERIFY(Model->IsEditActive());
	QCOMPARE(lcMcpBusyGetState(Test)["accepts_changes"], QJsonValue(true));
	QVERIFY(Model->IsEditActive());
	MCP_VERIFY(Move(60));
	QCOMPARE(GetX(), 60.0f);
	Position.SetFocus(false);
	Position.SetFocus(true);
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	Position.SetFocus(false);
	Position.SetFocus(true);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(GetX(), 60.0f);
	QCOMPARE(Position.Field->value(), 60.0);

	// The field still has the focus. What is typed now is a new edit, and Escape goes back to the change of the tool.
	Position.Type("37");
	QCOMPARE(GetX(), 37.0f);
	MCP_ERROR(Move(80), Busy);
	MCP_ERROR(Test.Call("undo"), Busy);
	MCP_ERROR(Test.Call("save_project"), Busy);
	QCOMPARE(lcMcpBusyGetState(Test)["reason"], QJsonValue("editing"));
	Position.PressKey(Qt::Key_Escape);
	QCOMPARE(GetX(), 60.0f);
	MCP_VERIFY(Move(80));

	Position.SetFocus(true);
	MCP_VERIFY(Move(90));
	Position.Type("37");
	Position.PressKey(Qt::Key_Return);
	QCOMPARE(GetX(), 37.0f);
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetX(), 90.0f);

	// A tool would replace a text that isn't complete.
	Position.SetFocus(true);
	Position.Type("-");
	QCOMPARE(GetX(), 90.0f);
	MCP_ERROR(Move(80), Busy);
	QCOMPARE(Position.Field->text(), QString("-"));
	Position.PressKey(0, "5");
	QCOMPARE(GetX(), -5.0f);
	Position.SetFocus(false);
	MCP_VERIFY(Move(80));

	// The object of the field is deleted.
	Position.SetFocus(true);
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[0] } } } }));
	Position.SetFocus(false);
	QVERIFY(!Model->IsEditActive());
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetX(), 80.0f);
}

void lcMcpBusyTests::McpPropertyTextField_data()
{
	QTest::addColumn<QString>("ToolTip");
	QTest::addColumn<QString>("Before");
	QTest::addColumn<QString>("Typed");

	QTest::newRow("step") << "Step when piece is added to the model" << "1" << "2";
	QTest::newRow("name") << "Camera name" << "Front" << "Left";
}

// A tool would replace what the user is typing, because it updates the properties.
void lcMcpBusyTests::McpPropertyTextField()
{
	QFETCH(QString, ToolTip);
	QFETCH(QString, Before);
	QFETCH(QString, Typed);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();

	if (ToolTip.startsWith("Camera"))
		Model->SetSelectionAndFocusAction({}, Model->GetCameras()[0].get(), LC_CAMERA_SECTION_POSITION, lcSelectionMode::Single);
	else
		MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));

	QLineEdit* Field = nullptr;

	for (QLineEdit* const Widget : Test.Window->findChildren<QLineEdit*>())
		if (Widget->toolTip() == ToolTip)
			Field = Widget;

	const auto SetFocus = [&Field](bool Focus, Qt::FocusReason Reason = Qt::OtherFocusReason)
	{
		QFocusEvent Event(Focus ? QEvent::FocusIn : QEvent::FocusOut, Reason);
		QApplication::sendEvent(Field, &Event);
	};

	// The field isn't visible, so it only gets events that are sent directly.
	const auto PressKey = [&Field](int Key, const QString& Text = QString())
	{
		QKeyEvent Event(QEvent::KeyPress, Key, Qt::NoModifier, Text);
		QApplication::sendEvent(Field, &Event);
	};

	const auto Type = [&Field, &PressKey](const QString& Text)
	{
		Field->selectAll();

		for (const QChar Character : Text)
			PressKey(0, Character);
	};

	QVERIFY(Field);
	QCOMPARE(Field->text(), Before);
	SetFocus(true);
	MCP_VERIFY(lcMcpBusyAdd(Test));

	Type(Typed);
	const size_t PieceCount = Model->GetPieces().size();
	MCP_ERROR(lcMcpBusyAdd(Test), "the user is typing in the properties");
	QCOMPARE(Field->text(), Typed);
	QCOMPARE(Model->GetPieces().size(), PieceCount);
	QCOMPARE(lcMcpBusyGetState(Test)["reason"], QJsonValue("editing"));

	// The menu of the field doesn't end it.
	QMenu Menu(Field);
	Menu.addAction("Copy");
	Menu.popup(QPoint());
	SetFocus(false, Qt::PopupFocusReason);
	Menu.close();
	SetFocus(true, Qt::PopupFocusReason);
	MCP_ERROR(lcMcpBusyAdd(Test), "the user is typing in the properties");

	PressKey(Qt::Key_Return);
	MCP_VERIFY(lcMcpBusyAdd(Test));
	QCOMPARE(Field->text(), Typed);

	// The same text again isn't a change of the model.
	Type(Typed);
	PressKey(Qt::Key_Return);
	MCP_VERIFY(lcMcpBusyAdd(Test));

	Type(Before);
	SetFocus(false);
	MCP_VERIFY(lcMcpBusyAdd(Test));
	QCOMPARE(Field->text(), Before);

	// A text that can't be used doesn't stop the tools after the user left the field.
	SetFocus(true);
	Field->selectAll();
	PressKey(Qt::Key_Delete);
	MCP_ERROR(lcMcpBusyAdd(Test), "the user is typing in the properties");
	SetFocus(false);
	MCP_VERIFY(lcMcpBusyAdd(Test));
}

// The panel scrolls if the wheel is turned over it, it must not change what is under the mouse.
void lcMcpBusyTests::PropertyFieldWheel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gMcpBusyModel));

	lcModel* const Model = Test.GetModel();
	const auto Turn = [](QWidget* Widget)
	{
		const QPoint Center = Widget->rect().center();
#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
		QWheelEvent Event(Center, Widget->mapToGlobal(Center), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
#else
		QWheelEvent Event(Center, Widget->mapToGlobal(Center), QPoint(), QPoint(0, 120), 120, Qt::Vertical, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, Qt::MouseEventNotSynthesized, false);
#endif
		Event.ignore();
		QApplication::sendEvent(Widget, &Event);
	};

	const lcPropertiesWidget* const Properties = Test.Window->findChild<lcPropertiesWidget*>();
	QVERIFY(Properties);

	Model->SetSelectionAndFocusAction({}, Model->GetCameras()[0].get(), LC_CAMERA_SECTION_POSITION, lcSelectionMode::Single);
	const QString Before = Test.GetLDraw();
	const QString Description = Model->GetUndoDescription();
	int Count = 0;

	for (QWidget* const Widget : Properties->findChildren<QWidget*>())
	{
		if (!qobject_cast<QAbstractSpinBox*>(Widget) && !qobject_cast<QComboBox*>(Widget))
			continue;

		Count++;
		Turn(Widget);
		QVERIFY(Widget->focusPolicy() != Qt::WheelFocus);
		QCOMPARE(Test.GetLDraw(), Before);
	}

	QVERIFY(Count > 10);
	QCOMPARE(Model->GetUndoDescription(), Description);
	QVERIFY(!Model->IsEditActive());
	MCP_VERIFY(lcMcpBusyAdd(Test));
}

static void lcMcpBusyAddDialogs(bool OnlyIndependent)
{
	QTest::addColumn<int>("Command");
	QTest::addColumn<QString>("Title");
	QTest::addColumn<bool>("NeedsPictures");
	QTest::addColumn<bool>("Independent");

	const auto Add = [OnlyIndependent](const char* Name, lcCommandId Command, const char* Title, bool NeedsPictures = false, bool Independent = false)
	{
		if (Independent || !OnlyIndependent)
			QTest::newRow(Name) << static_cast<int>(Command) << QString(Title) << NeedsPictures << Independent;
	};

	Add("unsaved changes", LC_FILE_NEW, "Save Model");
	Add("open", LC_FILE_OPEN, "Open Model");
	Add("merge", LC_FILE_MERGE, "Merge Model");
	Add("save as", LC_FILE_SAVEAS, "Save Model");
	Add("save image", LC_FILE_SAVE_IMAGE, "Save Image");
	Add("import ldd", LC_FILE_IMPORT_LDD, "Import");
	Add("import studio", LC_FILE_IMPORT_STUDIO, "Import");
	Add("export 3ds", LC_FILE_EXPORT_3DS, "Export 3D Studio");
	Add("export collada", LC_FILE_EXPORT_COLLADA, "Export COLLADA");
	Add("export html", LC_FILE_EXPORT_HTML, "HTML Options");
	Add("export csv", LC_FILE_EXPORT_CSV, "Export CSV");
	Add("export wavefront", LC_FILE_EXPORT_WAVEFRONT, "Export Wavefront");
	Add("export povray", LC_FILE_EXPORT_POVRAY, "Export POV-Ray");
	Add("bricklink check", LC_FILE_EXPORT_BRICKLINK, "BrickLink", false, true);
	Add("render povray", LC_FILE_RENDER_POVRAY, "POV-Ray", false, true);
	Add("render blender", LC_FILE_RENDER_BLENDER, "Blender", false, true);
	Add("render eyesight", LC_FILE_RENDER_EYESIGHT, "eyesight", false, true);
	Add("print", LC_FILE_PRINT, "Print", true);
	Add("print preview", LC_FILE_PRINT_PREVIEW, "Print Preview", true);
	Add("select by name", LC_EDIT_SELECT_BY_NAME, "Select");
	Add("preferences", LC_VIEW_PREFERENCES, "Preferences", true, true);
	Add("minifig", LC_PIECE_MINIFIG_WIZARD, "Minifig", true);
	Add("array", LC_PIECE_ARRAY, "Array");
	Add("decorate", LC_PIECE_DECORATE, "Decorate Part", true);
	Add("mirror", LC_PIECE_MIRROR, "Mirror");
	Add("suggest steps", LC_PIECE_SUGGEST_STEPS, "Suggest Steps");
	Add("find sets", LC_PIECE_FIND_SETS, "Sets", false, true);
	Add("move to model", LC_PIECE_MOVE_SELECTION_TO_MODEL, "New Submodel");
	Add("group", LC_PIECE_GROUP, "Group");
	Add("edit groups", LC_PIECE_GROUP_EDIT, "Edit Groups");
	Add("new submodel", LC_MODEL_NEW, "New Submodel");
	Add("model properties", LC_MODEL_PROPERTIES, "main.ldr Properties");
	Add("submodels", LC_MODEL_LIST, "Submodels");
	Add("updates", LC_HELP_UPDATES, "Updates", false, true);
	Add("about", LC_HELP_ABOUT, "About", true, true);
}

void lcMcpBusyTests::McpDialogs_data()
{
	lcMcpBusyAddDialogs(false);
}

// Tools that only read work while a dialog is open. The others work too if it is independent of the project, or name it.
void lcMcpBusyTests::McpDialogs()
{
	QFETCH(int, Command);
	QFETCH(QString, Title);
	QFETCH(bool, NeedsPictures);
	QFETCH(bool, Independent);

	if (NeedsPictures && !lcMcpBusyHasPictures())
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test this dialog.");

	// Some dialogs download something.
	const QNetworkProxy Proxy = QNetworkProxy::applicationProxy();
	QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", 9));
	const auto Restore = qScopeGuard([&Proxy]() { QNetworkProxy::setApplicationProxy(Proxy); });

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	MCP_VERIFY(lcMcpBusyAdd(Test));
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));

	// Commands that replace the project ask what to do with the changes first.
	if (Command != LC_FILE_NEW)
		MCP_VERIFY(Test.Call("save_project"));

	const QString Before = Test.GetLDraw();
	QStringList Errors;
	lcMcpToolResult Change, Save, Suggest;
	QJsonObject State;
	QString During;
	QPointer<QWidget> Window;

	QVERIFY(lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(static_cast<lcCommandId>(Command)); }, [&](QWidget* Dialog)
	{
		Window = Dialog;
		Errors = lcMcpBusyRead(Test);
		Change = lcMcpBusyAdd(Test);
		Save = Test.Call("save_project");
		Suggest = Test.Call("suggest_steps", { { "model", "sub.ldr" }, { "apply", true } });
		State = lcMcpBusyGetState(Test);
		During = Test.GetLDraw();
	}));

	QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
	QVERIFY2(State["dialog"].toString().contains(Title), qPrintable(State["dialog"].toString()));

	if (Independent)
	{
		MCP_VERIFY(Change);
		MCP_VERIFY(Save);
		MCP_VERIFY(Suggest);
		QCOMPARE(State["accepts_changes"], QJsonValue(true));
		QVERIFY(!State.contains("reason"));
		QVERIFY(During != Before);
		QCOMPARE(Test.GetLDraw(), During);
		QVERIFY(!Test.Call("get_project").Text.contains("the user can't use the main window"));

		MCP_VERIFY(lcMcpBusyAdd(Test));
		return;
	}

	QVERIFY2(!Change.Ok && !Save.Ok, "The tools changed something while the dialog was open");
	QVERIFY2(Change.Text.contains(Title), qPrintable(Change.Text));
	QVERIFY2(Change.Text.startsWith("This tool can't be used while") && Change.Text.contains("Ask the user to"), qPrintable(Change.Text));
	QCOMPARE(Save.Text, Change.Text);
	QCOMPARE(Suggest.Text, Change.Text);
	QCOMPARE(State["accepts_changes"], QJsonValue(false));
	QCOMPARE(State["reason"], QJsonValue("dialog"));
	QCOMPARE(State["message"], QJsonValue(Change.Text));
	QCOMPARE(During, Before);
	QCOMPARE(Test.GetLDraw(), Before);

	MCP_VERIFY(lcMcpBusyAdd(Test));
	QCOMPARE(lcMcpBusyGetState(Test)["accepts_changes"], QJsonValue(true));
}

void lcMcpBusyTests::McpReplaceProjectInDialog_data()
{
	lcMcpBusyAddDialogs(true);
}

// The project, its models and the views can all be replaced while an independent dialog is open.
void lcMcpBusyTests::McpReplaceProjectInDialog()
{
	QFETCH(int, Command);
	QFETCH(bool, NeedsPictures);

	if (NeedsPictures && !lcMcpBusyHasPictures())
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test this dialog.");

	const QNetworkProxy Proxy = QNetworkProxy::applicationProxy();
	QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", 9));
	const auto Restore = qScopeGuard([&Proxy]() { QNetworkProxy::setApplicationProxy(Proxy); });

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));

	QStringList Errors;
	QString During;

	const auto Call = [&](const char* Name, const QJsonObject& Arguments)
	{
		if (const lcMcpToolResult Result = Test.Call(Name, Arguments); !Result.Ok)
			Errors.append(QString("%1: %2").arg(Name, Result.Text));

		// Whatever was deleted later, and the pictures.
		QTest::qWait(20);
	};

	QVERIFY(lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(static_cast<lcCommandId>(Command)); }, [&](QWidget*)
	{
		Call("put_model", { { "name", "sub.ldr" }, { "replace", true }, { "ldraw", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat" } });
		Call("new_project", { { "discard_changes", true } });
		Call("edit_model", { { "ops", lcMcpBusyAddOps() } });
		Call("undo", {});
		Call("redo", {});
		Call("add_model", { { "name", "other.ldr" } });
		During = Test.GetLDraw();
	}));

	QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
	QCOMPARE(Test.GetLDraw(), During);
	MCP_VERIFY(lcMcpBusyAdd(Test));
}

// Dialogs of an independent dialog don't count, others do.
void lcMcpBusyTests::McpIndependentDialogs()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	QDialog Outer(Test.Window.get());
	Outer.setWindowTitle("Outer");
	Outer.setModal(true);
	Outer.show();
	QVERIFY(!lcMcpBusyAdd(Test).Ok);
	lcMcpSetIndependentDialog(&Outer);
	MCP_VERIFY(lcMcpBusyAdd(Test));

	{
		QWidget* const Child = new QWidget(&Outer);
		QMessageBox Inner(Child);
		Inner.setText("Inner");
		Inner.setModal(true);
		Inner.show();
		MCP_VERIFY(lcMcpBusyAdd(Test));
		QCOMPARE(lcMcpBusyGetState(Test)["dialog"], QJsonValue("Inner"));
	}

	{
		QMessageBox Other;
		Other.setText("Other");
		Other.setModal(true);
		Other.show();
		MCP_ERROR(lcMcpBusyAdd(Test), "Other");
	}

	{
		// An independent dialog doesn't help if the one that opened it isn't.
		QDialog Dependent;
		Dependent.setWindowTitle("Dependent");
		Dependent.setModal(true);
		Dependent.show();

		QDialog Inner(&Dependent);
		Inner.setWindowTitle("Inner");
		Inner.setModal(true);
		lcMcpSetIndependentDialog(&Inner);
		Inner.show();
		QVERIFY(!lcMcpBusyAdd(Test).Ok);
	}

	MCP_VERIFY(lcMcpBusyAdd(Test));
}

// The menu of a view opens the dialog, and a tool deletes the view.
void lcMcpBusyTests::McpFindSetsFromMenu()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));

	QPointer<lcViewWidget> Widget = Test.Window->GetActiveView()->GetWidget();
	bool Triggered = false;
	QTimer Timer;

	connect(&Timer, &QTimer::timeout, &Timer, [&]()
	{
		if (QMenu* const Menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()); Menu && !Triggered)
		{
			Triggered = true;
			QTest::mouseClick(Menu, Qt::LeftButton, Qt::NoModifier, Menu->actionGeometry(Test.Window->mActions[LC_PIECE_FIND_SETS]).center());
		}
	});
	Timer.start(10);

	lcMcpToolResult Result;

	QVERIFY(lcMcpBusyRunDialog([&]() { QTest::mouseClick(Widget.data(), Qt::RightButton); }, [&](QWidget*)
	{
		Result = Test.Call("new_project", { { "discard_changes", true } });
		QTest::qWait(50);
	}));

	QVERIFY(Triggered);
	MCP_VERIFY(Result);
	QVERIFY(!Widget);
	MCP_VERIFY(lcMcpBusyAdd(Test));
}

// The settings are applied to the window and the views of the new project.
void lcMcpBusyTests::McpAcceptPreferences()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	const bool Before = lcGetPreferences().mDrawAxes;
	bool Checked = false;
	lcMcpToolResult Result;

	for (int Pass = 0; Pass < 2; Pass++)
	{
		QVERIFY(lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(LC_VIEW_PREFERENCES); }, [&](QWidget* Dialog)
		{
			QCheckBox* const AxisIcon = Dialog->findChild<QCheckBox*>("AxisIconCheckBox");
			AxisIcon->setChecked(!AxisIcon->isChecked());
			Result = Test.Call("new_project", { { "discard_changes", true } });
			QTest::qWait(20);
			Checked = true;
			static_cast<QDialog*>(Dialog)->accept();
		}));

		QVERIFY(Checked);
		MCP_VERIFY(Result);
		QCOMPARE(lcGetPreferences().mDrawAxes, Pass ? Before : !Before);
		MCP_VERIFY(lcMcpBusyAdd(Test));
		MCP_VERIFY(Test.Call("get_snapshot", { { "width", 64 }, { "height", 64 } }));
	}
}

static const char gMcpBrickLinkModel[] =
	"0 FILE main.ldr\n"
	"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"1 4 0 -48 0 1 0 0 0 1 0 0 0 1 missing1.dat\n"
	"1 4 0 -72 0 1 0 0 0 1 0 0 0 1 missing2.dat\n";

// The dialog never uses a list of pieces that isn't the one of the model any more.
void lcMcpBusyTests::McpBrickLinkChanged()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow(gMcpBrickLinkModel));

	const QJsonArray Ids = Test.GetIds();
	QStringList Texts;
	bool Open = false;

	const auto FindButton = [](QWidget* Dialog, const QString& Text) -> QPushButton*
	{
		for (QPushButton* const Button : Dialog->findChildren<QPushButton*>())
			if (Button->text() == Text)
				return Button;

		return nullptr;
	};

	const auto GetProblems = [&Texts](QWidget* Dialog)
	{
		const QTreeWidget* const Tree = Dialog->findChild<QTreeWidget*>("issues");
		QStringList Problems;

		for (int Index = 0; Index < Tree->topLevelItemCount(); Index++)
			for (int Child = 0; Child < Tree->topLevelItem(Index)->childCount(); Child++)
				Problems.append(Tree->topLevelItem(Index)->child(Child)->text(0));

		Texts.append(Problems.join(QChar(',')));
	};

	const auto Run = [&](const std::function<void(QWidget*)>& Check)
	{
		Texts.clear();
		Open = false;
		return lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(LC_FILE_EXPORT_BRICKLINK); }, Check);
	};

	const auto GetSelected = [&Test]()
	{
		QStringList Selected;

		for (const std::unique_ptr<lcPiece>& Piece : Test.GetModel()->GetPieces())
			if (Piece->IsSelected())
				Selected.append(QString::fromLatin1(Piece->mPieceData->mFileName));

		return Selected;
	};

	// A piece of the list is gone.
	QVERIFY(Run([&](QWidget* Dialog)
	{
		GetProblems(Dialog);
		MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } } }));
		FindButton(Dialog, "&Select Pieces")->click();
		Open = Dialog->isVisible();
		GetProblems(Dialog);
		Texts.append(Dialog->findChild<QLabel*>("summary")->text());
		FindButton(Dialog, "&Select Pieces")->click();
	}));

	QVERIFY(Open);
	QCOMPARE(Texts.size(), 3);
	QVERIFY2(Texts[0].contains("missing1.dat") && Texts[0].contains("missing2.dat"), qPrintable(Texts[0]));
	QVERIFY2(!Texts[1].contains("missing1.dat") && Texts[1].contains("missing2.dat"), qPrintable(Texts[1]));
	QVERIFY2(Texts[2].startsWith("The model has changed while this window was open."), qPrintable(Texts[2]));
	QCOMPARE(GetSelected(), QStringList("missing2.dat"));

	// Other changes don't matter.
	QVERIFY(Run([&](QWidget* Dialog)
	{
		MCP_VERIFY(lcMcpBusyAdd(Test));
		FindButton(Dialog, "&Select Pieces")->click();
		Open = Dialog->isVisible();
	}));

	QVERIFY(!Open);
	QCOMPARE(GetSelected(), QStringList("missing2.dat"));

	// The whole project is another one, and nothing is wrong with it.
	QVERIFY(Run([&](QWidget* Dialog)
	{
		MCP_VERIFY(Test.Call("new_project", { { "discard_changes", true } }));
		MCP_VERIFY(lcMcpBusyAdd(Test));
		FindButton(Dialog, "&Export Anyway")->click();
		Open = Dialog->isVisible();
		GetProblems(Dialog);
		Texts.append(Dialog->findChild<QLabel*>("summary")->text());
		QVERIFY(!FindButton(Dialog, "&Select Pieces")->isEnabled());
		QVERIFY(FindButton(Dialog, "&Export Anyway")->isEnabled());
		static_cast<QDialog*>(Dialog)->reject();
	}));

	QVERIFY(Open);
	QCOMPARE(Texts.size(), 2);
	QCOMPARE(Texts[0], QString());
	QVERIFY2(Texts[1].endsWith("All parts can be ordered at BrickLink."), qPrintable(Texts[1]));
}

// Closes the messages of commands that can't do anything, such as copying without a selection.
struct lcMcpBusyMessages
{
	lcMcpBusyMessages(const std::function<void()>& Check = nullptr)
	{
		QObject::connect(&Timer, &QTimer::timeout, &Timer, [this, Check]()
		{
			QMessageBox* const MessageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());

			if (!Enabled || !MessageBox)
				return;

			if (Check)
				Check();

			lcMcpBusyCloseDialog(MessageBox);
		});

		Timer.start(10);
	}

	QTimer Timer;
	bool Enabled = true;
};

// Random actions of the user and calls of a client, in all orders. Remembers what was accepted, so that it can be repeated without everything else.
struct lcMcpStress
{
	using lcAction = std::function<void(lcMcpBusyWindow&)>;

	lcMcpStress(lcMcpBusyWindow& Window, unsigned int Seed)
		: Test(Window), Random(Seed), Messages([this]() { Call(false); })
	{
	}

	int Get(int Count)
	{
		return static_cast<int>(Random() % static_cast<unsigned int>(Count));
	}

	void Fail(const QString& Text)
	{
		if (Error.isEmpty())
			Error = QString("Step %1: %2").arg(Step).arg(Text);
	}

	// Something that the user does, which always happens.
	void Do(const lcAction& Action)
	{
		Action(Test);
		Accept(Action);
	}

	void Accept(const lcAction& Action)
	{
		Accepted.push_back(Action);
		States.push_back(GetState(Test));
	}

	// Everything that the next action can depend on.
	static QString GetState(lcMcpBusyWindow& Window)
	{
		QString State;

		// The size of a new view changes later, and the dialogs do this too.
		QCoreApplication::processEvents();

		const lcView* const View = Window.Window->GetActiveView();
		const lcVector3 Position = View->GetCamera()->mPosition, Target = View->GetCamera()->mTargetPosition;

		for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		{
			State += QString("%1 step %2 editing %3 undo '%4' redo '%5' selected").arg(Model->GetFileName()).arg(Model->GetCurrentStep()).arg(Model->IsEditActive() && !Model->IsPropertyEditUnchanged()).arg(Model->GetUndoDescription(), Model->GetRedoDescription());

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
				State += QString(" %1%2").arg(Piece->IsSelected()).arg(Piece->IsFocused());

			State += QChar(10) + Window.GetLDraw({ { "model", Model->GetFileName() } });
		}

		return State + QString("active %1 tool %2 camera %3 %4 %5, %6 %7 %8\n").arg(Window.GetModel()->GetFileName()).arg(static_cast<int>(Window.Window->GetTool())).arg(Position.x).arg(Position.y).arg(Position.z).arg(Target.x).arg(Target.y).arg(Target.z);
	}

	void Command(lcCommandId Id)
	{
		Do([Id](lcMcpBusyWindow& Window) { Window.Window->HandleCommand(Id); });
	}

	void Read()
	{
		static const std::vector<std::pair<const char*, QJsonObject>> Calls
		{
			{ "get_project", {} }, { "get_model", {} }, { "get_ldraw", {} }, { "get_parts_list", {} }, { "check_model", {} }, { "list_models", {} }, { "suggest_steps", {} }, { "get_instructions", {} },
			{ "get_snapshot", { { "width", 64 }, { "height", 64 }, { "step", 1 } } }
		};
		const auto& [Name, Arguments] = Calls[Get(static_cast<int>(Calls.size()) - (lcMcpBusyHasPictures() ? 0 : 1))];
		const lcMcpToolResult Result = Test.Call(Name, Arguments);

		Reads++;

		// There can only be one of these.
		if (LongTool && !Result.Ok && Result.Text.startsWith("LeoCAD is busy with ") && (Arguments.isEmpty() && (!qstrcmp(Name, "check_model") || !qstrcmp(Name, "suggest_steps"))))
			return;

		// These are errors for an empty model, and not about the state of the window.
		if (!Result.Ok && (Result.Text.contains("busy") || Result.Text.contains("can't be used")))
			Fail(QString("%1: %2").arg(Name, Result.Text));
	}

	// Calls a tool that changes something. The state that get_project returns says if it works.
	void Change(std::optional<bool> Expected = std::nullopt)
	{
		// The same pieces have other ids in another window.
		const auto GetIds = [Index = Get(1000)](lcMcpBusyWindow& Window)
		{
			const QJsonArray Ids = Window.GetIds();

			return Ids.isEmpty() ? QJsonArray{ 0 } : QJsonArray{ Ids.at(Index % static_cast<int>(Ids.size())) };
		};
		const auto MakeOps = [](const QJsonObject& Op) { return QJsonObject{ { "ops", QJsonArray{ Op } } }; };
		const QJsonArray Vector{ 20 * (Get(9) - 4), 24 * (Get(5) - 2), 20 * (Get(9) - 4) };
		const char* Name = "edit_model";
		QJsonObject Arguments;

		switch (Get(14))
		{
		case 0: case 1: case 2:
			Arguments = MakeOps({ { "op", "add" }, { "part", Get(2) ? "3001.dat" : "3024.dat" }, { "color", Get(16) }, { "position", Vector } });
			break;

		case 3: case 4: case 5:
			Arguments = MakeOps({ { "op", "move" }, { "pieces", GetIds(Test) }, { "by", Vector } });
			break;

		case 6:
			Arguments = MakeOps({ { "op", "remove" }, { "pieces", GetIds(Test) } });
			break;

		case 7: case 8:
			Name = "undo";
			break;

		case 9:
			Name = "redo";
			break;

		case 10:
			Name = "select";
			Arguments = { { "pieces", GetIds(Test) } };
			break;

		case 11:
			Name = "set_active_model";
			Arguments = { { "model", Get(2) ? "main.ldr" : "sub.ldr" } };
			break;

		case 12:
			Name = "insert_step";
			Arguments = { { "step", 1 + Get(3) } };
			break;

		default:
			Name = "set_step";
			Arguments = { { "step", 1 + Get(3) } };
			break;
		}

		const QJsonObject State = lcMcpBusyGetState(Test);
		const bool AcceptsChanges = State["accepts_changes"].toBool();
		const lcMcpToolResult Result = Test.Call(Name, Arguments);
		const bool RunningTool = State["reason"] == QJsonValue("tool");

		// The message of a tool that is running has the time.
		const bool Refused = !Result.Ok && (RunningTool ? Result.Text.startsWith("LeoCAD is busy with ") : Result.Text == State["message"].toString());

		if (RunningTool != (LongTool && !LongTool->Finished))
			Fail(QString("The state is %1").arg(QString::fromUtf8(QJsonDocument(State).toJson(QJsonDocument::Compact))));

		if (Refused == AcceptsChanges)
			Fail(QString("The state is %1, but %2 returned '%3'").arg(QString::fromUtf8(QJsonDocument(State).toJson(QJsonDocument::Compact)), Name, Result.Text));

		if (Expected && !RunningTool && *Expected != AcceptsChanges)
			Fail(QString("%1 returned '%2'").arg(Name, Result.Text));

		Refusals += Refused;
		Changes += Result.Ok;

		// Errors in the arguments don't change anything either.
		if (!Result.Ok)
			return;

		Accept([=](lcMcpBusyWindow& Window)
		{
			QJsonObject Current = Arguments;

			if (Current.contains("pieces"))
				Current["pieces"] = GetIds(Window);

			if (QJsonArray Ops = Current.value("ops").toArray(); !Ops.isEmpty())
			{
				QJsonObject Op = Ops[0].toObject();

				if (Op.contains("pieces"))
					Op["pieces"] = GetIds(Window);

				Ops[0] = Op;
				Current["ops"] = Ops;
			}

			Window.Call(Name, Current);
		});
	}

	void Call(std::optional<bool> Expected = std::nullopt)
	{
		for (int Count = 1 + Get(3); Count > 0; Count--)
		{
			if (Get(3))
				Change(Expected);
			else
				Read();
		}
	}

	void OpenDialog()
	{
		struct lcDialog
		{
			lcCommandId Command;
			bool Independent;
			bool NeedsPictures;
		};

		static const lcDialog Dialogs[]
		{
			{ LC_HELP_UPDATES, true, false }, { LC_FILE_RENDER_POVRAY, true, false }, { LC_FILE_RENDER_BLENDER, true, false }, { LC_FILE_SAVEAS, false, false }, { LC_FILE_EXPORT_HTML, false, false },
			{ LC_MODEL_PROPERTIES, false, false }, { LC_MODEL_LIST, false, false }, { LC_MODEL_NEW, false, false }, { LC_EDIT_SELECT_BY_NAME, false, false },
			{ LC_VIEW_PREFERENCES, true, true }, { LC_HELP_ABOUT, true, true }, { LC_PIECE_MINIFIG_WIZARD, false, true }
		};

		const lcDialog& Dialog = Dialogs[Get(static_cast<int>(std::size(Dialogs)))];

		if (Dialog.NeedsPictures && (!lcMcpBusyHasPictures() || Get(4)))
			return;

		const QScopedValueRollback<bool> Disabled(Messages.Enabled, false);

		if (!lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(Dialog.Command); }, [&](QWidget*) { Call(Dialog.Independent); }))
			Fail(QString("The dialog of command %1 wasn't opened or closed").arg(static_cast<int>(Dialog.Command)));

		DialogCount++;
	}

	void OpenMenu()
	{
		QMenu Menu;
		Menu.addAction("Action");
		QTimer::singleShot(0, &Menu, [&]()
		{
			Call(false);
			Menu.close();
		});
		Menu.exec(QPoint(0, 0));
	}

	// Presses a button in the view, moves the mouse and releases it.
	void UseMouse()
	{
		static const lcTool Tools[]{ lcTool::Select, lcTool::Select, lcTool::Move, lcTool::Rotate, lcTool::RotateView, lcTool::Pan, lcTool::Zoom, lcTool::Eraser, lcTool::Paint };
		const lcTool Tool = Tools[Get(static_cast<int>(std::size(Tools)))];
		const auto GetView = [](lcMcpBusyWindow& Window) { return Window.Window->GetActiveView(); };
		const auto GetPosition = [this]() { return QPoint(100 + Get(200), 100 + Get(200)); };

		Do([=, Position = GetPosition()](lcMcpBusyWindow& Window)
		{
			Window.Window->SetTool(Tool);
			lcView* const View = GetView(Window);
			View->SetSize(400, 400);
			View->SetMousePosition(Position.x(), Position.y());
			View->OnMouseMove();
			View->OnLeftButtonDown();
		});

		Call();

		for (int Count = Get(4); Count > 0; Count--)
		{
			Do([=, Position = GetPosition()](lcMcpBusyWindow& Window)
			{
				GetView(Window)->SetMousePosition(Position.x(), Position.y());
				GetView(Window)->OnMouseMove();
			});

			Call();
		}

		const bool Cancel = !Get(4);

		Do([=](lcMcpBusyWindow& Window)
		{
			if (Cancel)
				GetView(Window)->CancelTrackingOrClearSelectionAction();
			else
				GetView(Window)->OnLeftButtonUp();

			Window.Window->SetTool(lcTool::Select);
		});
	}

	// Types in a field of the properties. The names and the order are the same in all windows.
	void UseField()
	{
		const auto Use = [](lcMcpBusyWindow& Window, const std::function<void(lcMcpBusyField&)>& Action)
		{
			lcMcpBusyField Field(Window, "Position of the object");

			if (Field.Field)
				Action(Field);
		};

		if (const lcDoubleSpinBox* const Field = lcMcpBusyField(Test, "Position of the object").Field; !Field || !Field->isEnabled() || !Field->isVisibleTo(Test.Window.get()))
			return;

		Do([=](lcMcpBusyWindow& Window) { Use(Window, [](lcMcpBusyField& Field) { Field.SetFocus(true); }); });
		Call(true);

		if (Get(3))
		{
			const QString Text = Get(4) ? QString::number(Get(200) - 100) : QString("-");

			Do([=](lcMcpBusyWindow& Window) { Use(Window, [&Text](lcMcpBusyField& Field) { if (Field.Field->isEnabled()) Field.Type(Text); }); });
			Call();

			if (const int End = Get(3); End < 2)
				Do([=](lcMcpBusyWindow& Window) { Use(Window, [End](lcMcpBusyField& Field) { Field.PressKey(End ? Qt::Key_Return : Qt::Key_Escape); }); });
		}

		Call();
		Do([=](lcMcpBusyWindow& Window) { Use(Window, [](lcMcpBusyField& Field) { Field.SetFocus(false); }); });
	}

	// Starts a tool that goes on while everything else happens, or ends it.
	void UseLongTool()
	{
		if (!LongTool)
		{
			LongTool = std::make_unique<lcLongTool>(&Protocol);
			LongTool->Apply = Get(2);
			LongTool->Arguments = { { "model", Get(3) ? "main.ldr" : "sub.ldr" } };

			// The steps must not be applied in the middle of another action, because the order would be unknown.
			if (LongTool->Apply)
			{
				LongTool->Arguments["apply"] = true;
				LongTool->Arguments["max_per_step"] = 1 + Get(4);
				LongTool->Threads = std::make_unique<lcMcpTestThreads>();
			}

			QObject::connect(&LongTool->Call, &lcMcpCall::Finished, &LongTool->Call, [Tool = LongTool.get()](const QByteArray& Reply)
			{
				Tool->Result = QJsonDocument::fromJson(Reply).object()["result"].toObject();
				Tool->Finished = true;
			});

			const char* Name = LongTool->Apply || Get(2) ? "suggest_steps" : "check_model";

			if (!LongTool->Apply && lcMcpBusyHasPictures() && Get(2))
			{
				Name = "export_instructions";
				LongTool->Arguments = { { "format", Get(2) ? "pdf" : "png" }, { "path", Folder.filePath(QString("%1.").arg(LongToolCount)) }, { "dpi", 72 } };
				LongTool->Arguments["path"] = LongTool->Arguments["path"].toString() + LongTool->Arguments["format"].toString();
			}

			const QJsonObject Params{ { "name", Name }, { "arguments", LongTool->Arguments } };
			LongTool->Call.Start(QJsonDocument(QJsonObject{ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/call" }, { "params", Params } }).toJson());
			LongToolCount++;

			return;
		}

		if (Get(3))
			return;

		if (LongTool->Apply && Get(2))
		{
			LongTool->Threads->Release();

			if (!QTest::qWaitFor([this]() { return LongTool->Finished; }, 20000))
				Fail("A tool didn't end");
		}

		EndLongTool();
	}

	// Cancels the tool if it's still running.
	void EndLongTool()
	{
		std::unique_ptr<lcLongTool> Tool = std::move(LongTool);
		const QString Text = Tool->Result["content"].toArray().at(0).toObject()["text"].toString();

		if (!Tool->Finished || Tool->Result["isError"].toBool())
		{
			if (Tool->Finished && !Text.startsWith("The model was changed in LeoCAD") && !Text.startsWith("The project was changed in LeoCAD") && !Text.contains("has no pieces") && !Text.contains("has key frames"))
				Fail(Text);

			LongToolStops++;

			// Exports that were stopped leave nothing, not even a hidden folder.
			const QString Path = Tool->Arguments["path"].toString();
			Tool.reset();

			if (!Path.isEmpty() && !QDir(Folder.path()).entryList({ QFileInfo(Path).completeBaseName() + "[-.]*", ".*" }, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty())
				Fail("There are files of an export that was stopped");
		}
		else if (Tool->Result["structuredContent"].toObject()["applied"].toBool())
		{
			Accept([Arguments = Tool->Arguments](lcMcpBusyWindow& Window) { Window.Call("suggest_steps", Arguments); });
			Changes++;
		}
	}

	void UseCommand()
	{
		static const lcCommandId Commands[]
		{
			LC_EDIT_UNDO, LC_EDIT_UNDO, LC_EDIT_UNDO, LC_EDIT_REDO, LC_EDIT_REDO, LC_EDIT_SELECT_ALL, LC_EDIT_SELECT_NONE, LC_PIECE_DELETE, LC_PIECE_DUPLICATE, LC_PIECE_MOVE_PLUSX, LC_PIECE_MOVE_MINUSY,
			LC_PIECE_ROTATE_PLUSZ, LC_VIEW_TIME_NEXT, LC_VIEW_TIME_PREVIOUS, LC_VIEW_TIME_LAST, LC_VIEW_TIME_INSERT_BEFORE, LC_PIECE_SHOW_LATER, LC_PIECE_HIDE_SELECTED, LC_PIECE_UNHIDE_ALL, LC_EDIT_SELECT_INVERT
		};

		Command(Commands[Get(static_cast<int>(std::size(Commands)))]);
	}

	void Run(int Steps)
	{
		for (Step = 0; Step < Steps && Error.isEmpty(); Step++)
		{
			switch (Get(14))
			{
			case 0: case 1: case 2: case 3:
				Call(true);
				break;

			case 4:
				OpenDialog();
				break;

			case 5:
				OpenMenu();
				break;

			case 6: case 7:
				UseMouse();
				break;

			case 8: case 9:
				UseField();
				break;

			case 10: case 11:
				UseLongTool();
				break;

			default:
				UseCommand();
				break;
			}

			// Copies would fill the model.
			if (Test.GetModel()->GetPieces().size() > 60)
			{
				Command(LC_EDIT_SELECT_ALL);
				Command(LC_PIECE_DELETE);
			}

			for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
				if (Model->IsEditActive())
					Fail("An edit didn't end");

			if (LongTool && LongTool->Finished)
				EndLongTool();
		}

		if (LongTool)
			EndLongTool();
	}

	struct lcLongTool
	{
		explicit lcLongTool(lcMcpProtocol* Protocol)
			: Call(Protocol, "client")
		{
		}

		std::unique_ptr<lcMcpTestThreads> Threads;
		lcMcpCall Call;
		QJsonObject Arguments;
		QJsonObject Result;
		bool Apply = false;
		bool Finished = false;
	};

	lcMcpBusyWindow& Test;
	std::mt19937 Random;
	lcMcpBusyMessages Messages;
	std::vector<lcAction> Accepted;
	QStringList States;
	QString Error;
	int Step = 0;
	int Reads = 0;
	int Changes = 0;
	int Refusals = 0;
	int DialogCount = 0;
	int LongToolCount = 0;
	int LongToolStops = 0;
	lcMcpProtocol Protocol{ &Test.Test.Commands, "1.0", QString() };
	std::unique_ptr<lcLongTool> LongTool;
	QTemporaryDir Folder;
};

static QString lcMcpBusyGetFile(lcMcpTestWindow& Test)
{
	// Pieces with key frames are saved where they are in the current step.
	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		Model->SetCurrentStep(1, Model.get() == lcGetActiveProject()->GetActiveModel());

	return Test.GetLDraw({ { "model", "main.ldr" } }) + Test.GetLDraw({ { "model", "sub.ldr" } });
}

// The first change adds the lines for the author and the name, which undo leaves there.
static bool lcMcpBusyStart(lcMcpTestWindow& Test)
{
	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
	{
		if (!Test.Call("edit_model", { { "model", Model->GetFileName() }, { "ops", lcMcpBusyAddOps() } }).Ok)
			return false;

		Model->UndoAction();
	}

	return true;
}

// Returns the first lines that are different.
static QString lcMcpBusyCompare(const QString& Actual, const QString& Expected)
{
	const QStringList ActualLines = Actual.split(QChar(10)), ExpectedLines = Expected.split(QChar(10));

	for (int Line = 0; Line < qMax(ActualLines.size(), ExpectedLines.size()); Line++)
		if (ActualLines.value(Line) != ExpectedLines.value(Line))
			return QString("Line %1 of %2 and %3 is '%4' and not '%5'").arg(Line).arg(ActualLines.size()).arg(ExpectedLines.size()).arg(ActualLines.value(Line), ExpectedLines.value(Line));

	return QString();
}

void lcMcpBusyTests::McpStress_data()
{
	QTest::addColumn<int>("Seed");

	for (int Seed = 1; Seed <= 8; Seed++)
		QTest::newRow(QByteArray::number(Seed).constData()) << Seed;
}

// Set LEOCAD_TEST_STRESS_STEPS for a longer run. If a step fails, the state after each accepted action tells where the difference began.
void lcMcpBusyTests::McpStress()
{
	QFETCH(int, Seed);

	const int Steps = qEnvironmentVariableIsSet("LEOCAD_TEST_STRESS_STEPS") ? qEnvironmentVariableIntValue("LEOCAD_TEST_STRESS_STEPS") : lcMcpBusyHasPictures() ? 50 : 250;
	const QNetworkProxy Proxy = QNetworkProxy::applicationProxy();
	QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", 9));
	const auto Restore = qScopeGuard([&Proxy]() { QNetworkProxy::setApplicationProxy(Proxy); });

	std::vector<lcMcpStress::lcAction> Accepted;
	QStringList States;
	QString Start, Expected;

	{
		lcMcpBusyWindow Test;
		QVERIFY(Test.OpenWindow());

		QVERIFY(lcMcpBusyStart(Test));
		Start = lcMcpBusyGetFile(Test);
		lcMcpStress Stress(Test, static_cast<unsigned int>(Seed));

		Stress.Run(Steps);
		QVERIFY2(Stress.Error.isEmpty(), qPrintable(Stress.Error));
		qInfo("%d steps, %d dialogs, %d calls that read, %d that changed something, %d refused, %d long tools, %d of them stopped", Steps, Stress.DialogCount, Stress.Reads, Stress.Changes, Stress.Refusals, Stress.LongToolCount, Stress.LongToolStops);

		Accepted = std::move(Stress.Accepted);
		States = Stress.States;
		Expected = lcMcpBusyGetFile(Test);

		// Everything can be undone and redone.
		for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		{
			int Count = 0;

			while (!Model->GetUndoDescription().isEmpty())
			{
				Model->UndoAction();
				Count++;
			}

			while (Count--)
				Model->RedoAction();
		}

		QCOMPARE(lcMcpBusyCompare(lcMcpBusyGetFile(Test), Expected), QString());

		for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
			while (!Model->GetUndoDescription().isEmpty())
				Model->UndoAction();

		QCOMPARE(lcMcpBusyCompare(lcMcpBusyGetFile(Test), Start), QString());
	}

	// Without the dialogs, the menus, and the calls that only read or were refused.
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());
	QVERIFY(lcMcpBusyStart(Test));
	QCOMPARE(lcMcpBusyCompare(lcMcpBusyGetFile(Test), Start), QString());

	const lcMcpBusyMessages Messages;

	for (size_t Action = 0; Action < Accepted.size(); Action++)
	{
		Accepted[Action](Test);

		const QString Difference = lcMcpBusyCompare(lcMcpStress::GetState(Test), States[static_cast<int>(Action)]);
		QVERIFY2(Difference.isEmpty(), qPrintable(QString("Action %1 of %2: %3").arg(Action).arg(Accepted.size()).arg(Difference)));
	}

	QCOMPARE(lcMcpBusyCompare(lcMcpBusyGetFile(Test), Expected), QString());
}

void lcMcpBusyTests::McpNestedDialogs()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	QStringList Titles;
	bool Nested = false;

	QVERIFY(lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(LC_MODEL_LIST); }, [&](QWidget* Dialog)
	{
		Titles.append(lcMcpBusyGetState(Test)["dialog"].toString());
		QPushButton* const Button = Dialog->findChild<QPushButton*>("NewModel");

		Nested = Button && lcMcpBusyRunDialog([Button]() { Button->click(); }, [&](QWidget*)
		{
			Titles.append(lcMcpBusyGetState(Test)["dialog"].toString());
			Titles.append(lcMcpBusyRead(Test));
		});

		Titles.append(lcMcpBusyGetState(Test)["dialog"].toString());
	}));

	QVERIFY(Nested);
	QCOMPARE(Titles, QStringList({ "Submodels", "New Submodel", "Submodels" }));
}

// Dialogs without a title, messages, and LeoCAD's own work.
void lcMcpBusyTests::McpRenderSettings_data()
{
	QTest::addColumn<int>("Command");
	QTest::addColumn<QString>("Title");

	QTest::newRow("POV-Ray") << static_cast<int>(LC_FILE_RENDER_POVRAY) << "POV-Ray Settings";
	QTest::newRow("eyesight-ng") << static_cast<int>(LC_FILE_RENDER_EYESIGHT) << "eyesight-ng Settings";
}

// The settings that a window of File > Render opens don't stop the tools either.
void lcMcpBusyTests::McpRenderSettings()
{
#if !LC_DISABLE_RENDER_DIALOG
	QFETCH(int, Command);
	QFETCH(QString, Title);
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	QString Dialogs;
	QStringList Errors;
	lcMcpToolResult Change;
	bool Nested = false;

	QVERIFY(lcMcpBusyRunDialog([&]() { Test.Window->HandleCommand(static_cast<lcCommandId>(Command)); }, [&](QWidget* Dialog)
	{
		for (QPushButton* Button : Dialog->findChildren<QPushButton*>())
		{
			if (Button->text() != QLatin1String("Settings..."))
				continue;

			Nested = lcMcpBusyRunDialog([Button]() { Button->click(); }, [&](QWidget*)
			{
				Dialogs = lcMcpBusyGetState(Test)["dialog"].toString();
				Errors = lcMcpBusyRead(Test);
				Change = lcMcpBusyAdd(Test);
			});
		}
	}));

	QVERIFY(Nested);
	QCOMPARE(Dialogs, Title);
	QCOMPARE(Errors, QStringList());
	MCP_VERIFY(Change);
#else
	QSKIP("LeoCAD was built without the windows for rendering.");
#endif
}

void lcMcpBusyTests::McpDialogMessages()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	const auto GetError = [&Test]() { return lcMcpBusyAdd(Test).Text; };

	{
		QMessageBox MessageBox;
		MessageBox.setText("<b>Really</b> do\n it?");
		MessageBox.setModal(true);
		MessageBox.show();
		QCOMPARE(GetError(), QString("This tool can't be used while LeoCAD waits for an answer of the user to 'Really do it?'. Ask the user to answer it, then try again. Tools that only read work meanwhile."));
		MessageBox.setText(QString(1000, 'x'));
		QVERIFY(GetError().size() < 500);
		MessageBox.setWindowTitle("Title");
		QVERIFY2(GetError().contains("'Title: xxx"), qPrintable(GetError()));
		QCOMPARE(lcMcpBusyGetState(Test)["dialog"], QJsonValue("Title"));
	}

	{
		QDialog Dialog;
		Dialog.setModal(true);
		Dialog.show();
		QCOMPARE(GetError(), QString("This tool can't be used while LeoCAD waits for an answer of the user to a dialog. Ask the user to answer it, then try again. Tools that only read work meanwhile."));
		QVERIFY(!lcMcpBusyGetState(Test).contains("dialog"));
		Dialog.setWindowTitle("Other[*]");
		QVERIFY2(GetError().contains("the window 'Other' is open"), qPrintable(GetError()));
	}

	// Progress processes events, so tools can run in the middle of it.
	{
		QProgressDialog Progress;
		Progress.setModal(true);
		Progress.setLabelText("Page 3 of 7");
		Progress.show();

		QStringList Errors;
		QString Error;
		QTimer::singleShot(0, &Progress, [&]()
		{
			Errors = lcMcpBusyRead(Test);
			Error = GetError();
		});
		QCoreApplication::processEvents();

		QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
		QCOMPARE(Error, QString("LeoCAD is busy with 'Page 3 of 7'. Try again when it's done. Tools that only read work meanwhile."));
		QCOMPARE(lcMcpBusyGetState(Test)["reason"], QJsonValue("progress"));
	}

	MCP_VERIFY(lcMcpBusyAdd(Test));
}

// A menu and the color picker have an event loop too.
void lcMcpBusyTests::McpMenuState()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	const QString Before = Test.GetLDraw();
	QStringList Errors;
	QString Error;
	QJsonObject State;
	int Count = 0;

	const auto Check = [&]()
	{
		QWidget* const Popup = QApplication::activePopupWidget();

		if (!Popup)
			return;

		Count++;
		Errors = lcMcpBusyRead(Test);
		Error = lcMcpBusyAdd(Test).Text;
		State = lcMcpBusyGetState(Test);
		Popup->close();
	};

	const auto Verify = [&](int Expected)
	{
		QCOMPARE(Count, Expected);
		QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
		QCOMPARE(Error, QString("LeoCAD is busy because the user has a menu open. Try again in a moment."));
		QCOMPARE(State["reason"], QJsonValue("menu"));
		QCOMPARE(Test.GetLDraw(), Before);
	};

	QMenu Menu;
	Menu.addAction("Action");
	QTimer Timer;
	connect(&Timer, &QTimer::timeout, &Timer, Check);
	Timer.start(10);
	Menu.exec(QPoint(0, 0));
	Verify(1);

	lcColorPicker Picker(nullptr);
	Picker.show();
	Picker.click();
	QTRY_COMPARE(Count, 2);
	Verify(2);

	MCP_VERIFY(lcMcpBusyAdd(Test));
}

void lcMcpBusyTests::McpProjectState()
{
	{
		lcMcpTestProject Test;
		QVERIFY(Test.Load(gMcpBusyModel));

		const QJsonObject State = Test.Call("get_project").Data.toObject()["state"].toObject();
		QCOMPARE(State["accepts_changes"], QJsonValue(false));
		QCOMPARE(State["reason"], QJsonValue("no_window"));
		QCOMPARE(State["window"], QJsonValue("none"));
	}

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	Test.Window->hide();
	QCOMPARE(lcMcpBusyGetState(Test), QJsonObject({ { "accepts_changes", true }, { "window", "hidden" } }));
	QVERIFY(!Test.Call("get_project").Text.contains("Can't be changed"));

	if (lcMcpBusyHasPictures())
	{
		Test.Window->show();
		QCOMPARE(lcMcpBusyGetState(Test)["window"], QJsonValue("open"));
		Test.Window->showMinimized();
		QCOMPARE(lcMcpBusyGetState(Test)["window"], QJsonValue("minimized"));
		Test.Window->showNormal();
	}

	lcModel* const Model = Test.GetModel();
	lcView* const View = Test.Window->GetActiveView();

	QVERIFY(Model->BeginMouseTool(lcTool::Move, View));
	QCOMPARE(lcMcpBusyGetState(Test)["reason"], QJsonValue("editing"));
	QVERIFY2(Test.Call("get_project").Text.contains("Can't be changed at the moment: LeoCAD is busy"), qPrintable(Test.Call("get_project").Text));
	const QStringList EditErrors = lcMcpBusyRead(Test);
	QVERIFY2(EditErrors.isEmpty(), qPrintable(EditErrors.join(QChar(10))));
	Model->EndMouseTool(lcTool::Move, View, false);

	View->BeginDrag(lcDragState::Piece);
	QCOMPARE(lcMcpBusyGetState(Test)["reason"], QJsonValue("mouse"));
	const QStringList Errors = lcMcpBusyRead(Test);
	QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
	View->EndDrag(false);
	QCOMPARE(lcMcpBusyGetState(Test)["accepts_changes"], QJsonValue(true));
}

// Handlers don't process events. If one does in the future, a second tool must not run in the middle of it.
void lcMcpBusyTests::McpToolInTool()
{
	struct lcNestedCommands : lcMcpCommands
	{
		lcNestedCommands()
		{
			lcMcpCommand Command = *FindCommand("get_project");
			Command.Name = "outer";
			Command.Handler = static_cast<lcMcpToolResult (lcMcpCommands::*)(const QJsonObject&)>(&lcNestedCommands::Outer);
			mCommands.push_back(Command);
		}

		lcMcpToolResult Outer(const QJsonObject&)
		{
			QTimer::singleShot(0, qApp, [this]() { Inner = CallTool("list_colors", QJsonObject()); });
			QCoreApplication::processEvents();

			return lcMcpToolResult::Success(QString());
		}

		lcMcpToolResult Inner;
	};

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());
	lcNestedCommands Commands;

	MCP_VERIFY(Commands.CallTool("outer", QJsonObject()));
	QVERIFY(!Commands.Inner.Ok);
	QCOMPARE(Commands.Inner.Text, QString("LeoCAD is busy with outer. Try again when it's done."));
	MCP_VERIFY(Commands.CallTool("list_colors", QJsonObject()));
}

static const char gMcpBusyOtherModel[] = "0 FILE main.ldr\n1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

static bool lcMcpBusyIsFileChanged(lcMcpTestWindow& Test)
{
	return Test.Call("get_project").Data.toObject()["file_changed"].toBool();
}

// Clients work while the user is asked about a file that was changed by another program, which can be the client itself.
void lcMcpBusyTests::McpFileChanged()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	const QString FileName = lcGetActiveProject()->GetFileName();
	QVERIFY(!lcMcpBusyIsFileChanged(Test));

	// Not for LeoCAD's own files.
	MCP_VERIFY(lcMcpBusyAdd(Test));
	MCP_VERIFY(Test.Call("save_project"));
	QTest::qWait(500);
	QVERIFY(!lcMcpBusyIsFileChanged(Test));
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QVERIFY(!lcGetActiveProject()->IsModified());

	QVERIFY(lcMcpReplaceFile(FileName, gMcpBusyOtherModel));
	QTRY_VERIFY(lcMcpBusyIsFileChanged(Test));
	QTRY_COMPARE(lcMcpGetQuestions().size(), 1);
	QVERIFY(!QApplication::activeModalWidget());

	// Nothing can close the project without another question.
	QVERIFY(lcGetActiveProject()->IsModified());
	MCP_ERROR(Test.Call("new_project"), "unsaved changes");

	const QStringList Errors = lcMcpBusyRead(Test);
	QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
	QCOMPARE(lcMcpBusyGetState(Test)["accepts_changes"], QJsonValue(true));
	MCP_VERIFY(lcMcpBusyAdd(Test));
	MCP_ERROR(Test.Call("save_project"), "Another program changed");
	QCOMPARE(Test.GetPieces().size(), 6);

	// Another change doesn't need another question.
	QVERIFY(lcMcpReplaceFile(FileName, QByteArray(gMcpBusyOtherModel) + "0 STEP\n"));
	QTest::qWait(500);
	QCOMPARE(lcMcpGetQuestions().size(), 1);
	QCOMPARE(lcMcpGetQuestions().first()->defaultButton(), qobject_cast<QPushButton*>(lcMcpGetQuestions().first()->button(QMessageBox::No)));

	lcMcpGetQuestions().first()->button(QMessageBox::No)->click();
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QTRY_VERIFY(!lcMcpBusyIsFileChanged(Test));
	QVERIFY(lcGetActiveProject()->IsModified());
	QCOMPARE(Test.GetPieces().size(), 6);
	MCP_VERIFY(Test.Call("save_project"));
	QTest::qWait(500);
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QVERIFY(!lcGetActiveProject()->IsModified());
}

void lcMcpBusyTests::McpFileChangedAnswers()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	const QString FileName = lcGetActiveProject()->GetFileName();
	int Count = 0;
	const auto Ask = [&]()
	{
		// A different content each time.
		if (!lcMcpReplaceFile(FileName, gMcpBusyOtherModel + QByteArray("0 // ") + QByteArray::number(++Count) + "\n"))
			return false;

		return QTest::qWaitFor([]() { return !lcMcpGetQuestions().isEmpty(); });
	};

	// The user loads the file.
	QVERIFY(Ask());
	MCP_VERIFY(lcMcpBusyAdd(Test));
	lcMcpGetQuestions().first()->button(QMessageBox::Yes)->click();
	QTRY_COMPARE(Test.GetPieces().size(), 1);
	QVERIFY(!lcGetActiveProject()->IsModified());
	QVERIFY(!lcMcpBusyIsFileChanged(Test));
	QVERIFY(lcMcpGetQuestions().isEmpty());

	// A client does it.
	QVERIFY(Ask());
	MCP_ERROR(Test.Call("open_project", { { "path", FileName } }), "unsaved changes");
	QCOMPARE(lcMcpGetQuestions().size(), 1);
	MCP_VERIFY(Test.Call("open_project", { { "path", FileName }, { "discard_changes", true } }));
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QVERIFY(!lcMcpBusyIsFileChanged(Test));

	// The file is replaced.
	QVERIFY(Ask());
	MCP_VERIFY(lcMcpBusyAdd(Test));
	MCP_VERIFY(Test.Call("save_project", { { "overwrite", true } }));
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QVERIFY(!lcMcpBusyIsFileChanged(Test));

	// The project gets another file.
	QVERIFY(Ask());
	MCP_VERIFY(Test.Call("save_project", { { "path", Test.FilePath("other.mpd") } }));
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QVERIFY(!lcMcpBusyIsFileChanged(Test));
	QVERIFY(!lcGetActiveProject()->IsModified());
}

// With unsaved changes there are more choices, which don't stop clients either.
void lcMcpBusyTests::McpFileChangedUnsaved()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	const QString FileName = lcGetActiveProject()->GetFileName();
	int Count = 0;
	const auto Ask = [&]()
	{
		MCP_VERIFY(lcMcpBusyAdd(Test));
		QVERIFY(lcMcpReplaceFile(FileName, gMcpBusyOtherModel + QByteArray("0 // ") + QByteArray::number(++Count) + "\n"));
		QTRY_COMPARE(lcMcpGetQuestions().size(), 1);
		QVERIFY(!QApplication::activeModalWidget());
		QVERIFY(lcMcpGetQuestions().first()->button(QMessageBox::Save));
		MCP_VERIFY(lcMcpBusyAdd(Test));
		QCOMPARE(lcMcpBusyGetState(Test)["accepts_changes"], QJsonValue(true));
	};

	Ask();

	if (QTest::currentTestFailed())
		return;

	const int PieceCount = Test.GetPieces().size();
	QCOMPARE(lcMcpGetQuestions().first()->defaultButton(), qobject_cast<QPushButton*>(lcMcpGetQuestions().first()->button(QMessageBox::No)));
	lcMcpGetQuestions().first()->reject();
	QTRY_VERIFY(!lcMcpBusyIsFileChanged(Test));
	QCOMPARE(Test.GetPieces().size(), PieceCount);
	QVERIFY(lcGetActiveProject()->IsModified());
	QTRY_VERIFY(lcMcpGetQuestions().isEmpty());

	Ask();

	if (QTest::currentTestFailed())
		return;

	lcMcpGetQuestions().first()->button(QMessageBox::Discard)->click();
	QTRY_COMPARE(Test.GetPieces().size(), 1);
	QVERIFY(!lcGetActiveProject()->IsModified());
	QVERIFY(!lcMcpBusyIsFileChanged(Test));
	QVERIFY(lcMcpGetQuestions().isEmpty());
}

// The question waits until the user is done with a dialog, it could cover it.
void lcMcpBusyTests::McpFileChangedInDialog()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	QDialog Dialog;
	Dialog.setModal(true);
	Dialog.setWindowTitle("Dialog");
	Dialog.show();

	QVERIFY(lcMcpReplaceFile(lcGetActiveProject()->GetFileName(), gMcpBusyOtherModel));
	QTRY_VERIFY(lcMcpBusyIsFileChanged(Test));
	QTest::qWait(500);
	QVERIFY(lcMcpGetQuestions().isEmpty());
	QCOMPARE(QApplication::activeModalWidget(), static_cast<QWidget*>(&Dialog));
	MCP_ERROR(lcMcpBusyAdd(Test), "the window 'Dialog' is open");

	Dialog.close();
	QTRY_COMPARE(lcMcpGetQuestions().size(), 1);
	MCP_VERIFY(lcMcpBusyAdd(Test));
}

// A client can change the project until the user answers the question at the start, so opening the copy asks what to do with that.
void lcMcpBusyTests::McpRecoveryQuestion()
{
	const QDir Directory(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));

	if (!lcApplication::GetMcpRecoveryFiles().isEmpty())
		QSKIP("There are files of another program.");

	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());
	QVERIFY(Directory.mkpath("."));

	const QString FileName = Directory.filePath("mcp-recovery-20260101-000000-1.mpd");
	const auto Remove = qScopeGuard([&]() { QFile::remove(FileName); });
	QVERIFY(lcMcpReplaceFile(FileName, gMcpBusyOtherModel));

	gApplication->OfferMcpRecovery();
	gApplication->OfferMcpRecovery();
	QTRY_COMPARE(lcMcpGetQuestions().size(), 1);
	QVERIFY(!QApplication::activeModalWidget());

	const QStringList Errors = lcMcpBusyRead(Test);
	QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join(QChar(10))));
	MCP_VERIFY(lcMcpBusyAdd(Test));

	QString Error;

	const auto Open = []()
	{
		lcMcpGetQuestions().first()->button(QMessageBox::Open)->click();
		QTest::qWait(100);
	};

	QVERIFY(lcMcpBusyRunDialog(Open, [&](QWidget*) { Error = lcMcpBusyAdd(Test).Text; }));
	QVERIFY2(Error.contains("Save changes to"), qPrintable(Error));

	// The answer was to cancel, so nothing happened.
	QCOMPARE(Test.GetPieces().size(), 5);
	QCOMPARE(lcApplication::GetMcpRecoveryFiles(), QStringList(FileName));
}

// The dialogs of the system have a loop that Qt doesn't know. It deletes what was closed before, also if the function that closed it didn't return yet.
void lcMcpBusyTests::QuestionHandlerRunsEvents()
{
	lcMcpBusyWindow Test;
	QVERIFY(Test.OpenWindow());

	for (const QMessageBox::StandardButton Button : { QMessageBox::Yes, QMessageBox::No })
	{
		QMessageBox::StandardButton Answer = QMessageBox::NoButton;
		int AnswerCount = 0;
		bool Pressing = false;
		bool AnsweredInside = false;

		const QPointer<QMessageBox> Question = Test.Window->ShowQuestion("Title", "Text", QMessageBox::Yes | QMessageBox::No, QMessageBox::No, [&](QMessageBox::StandardButton GivenAnswer)
		{
			Answer = GivenAnswer;
			AnswerCount++;
			AnsweredInside = Pressing;

			// The box can only be deleted here if nothing uses it anymore.
			if (!Pressing)
				QCoreApplication::sendPostedEvents();
		});

		QTRY_VERIFY(Question->isVisible());

		QTimer::singleShot(0, Question, [&]()
		{
			Pressing = true;
			QTest::mouseClick(Question->button(Button), Qt::LeftButton);
			Pressing = false;
		});

		QTRY_COMPARE(AnswerCount, 1);
		QVERIFY2(!AnsweredInside, "The answer was used while the box was still handling the mouse button.");
		QCOMPARE(Answer, Button);
		QTRY_VERIFY(!Question);
	}
}
