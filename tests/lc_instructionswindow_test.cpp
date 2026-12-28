#include "lc_global.h"
#include "lc_instructionswindow_test.h"
#include "lc_rendertestproject.h"
#include "lc_instructions.h"
#include "lc_instructionsdialog.h"
#include "lc_mcpruntime.h"
#include "piece.h"

static QByteArray lcWindowLine(int Color, int Height, const char* Part)
{
	return "1 " + QByteArray::number(Color) + " 0 " + QByteArray::number(Height * -24) + " 0 1 0 0 0 1 0 0 0 1 " + Part + "\n";
}

// Pages: wall 1, wall 2, main 1, main 2, main 3, and the list of parts.
static const QByteArray gWindowModel = "0 FILE main.ldr\n" + lcWindowLine(16, 0, "wall.ldr") + "0 STEP\n" + lcWindowLine(4, 3, "3001.dat") + "0 STEP\n" + lcWindowLine(1, 4, "3001.dat") + "0 STEP\n" +
	"0 FILE wall.ldr\n" + lcWindowLine(14, 0, "3003.dat") + "0 STEP\n" + lcWindowLine(14, 1, "3003.dat") + "0 STEP\n";

static lcModel* lcGetWindowModel(const char* Name)
{
	return gApplication->mProject->GetModel(QLatin1String(Name));
}

static lcInstructionsStepData lcGetWindowStep(const char* Model, lcStep Step)
{
	return lcGetWindowModel(Model)->GetInstructionsData().GetStep(Step);
}

// The window and what the tests need of it.
struct lcWindowTest
{
	explicit lcWindowTest(lcInstructionsDialog* Window)
		: Dialog(Window), List(Window->findChild<QListWidget*>()), View(Window->findChild<lcInstructionsPageView*>())
	{
	}

	template<typename T>
	T* Find(const char* Name) const
	{
		return Dialog->findChild<T*>(Name);
	}

	QAction* FindAction(const char* Text) const
	{
		for (QAction* Action : Dialog->findChildren<QAction*>())
			if (Action->text() == Text)
				return Action;

		return nullptr;
	}

	bool Trigger(const char* Text) const
	{
		QAction* const Action = FindAction(Text);

		if (!Action || !Action->isEnabled())
			return false;

		Action->trigger();

		return true;
	}

	// The step that the controls belong to.
	QString GetStep() const
	{
		for (const QGroupBox* Group : Dialog->findChildren<QGroupBox*>())
			if (Group->title().startsWith("Step ") || Group->title() == "No step")
				return Group->title();

		return QString();
	}

	lcInstructionsDialog* Dialog;
	QListWidget* List;
	lcInstructionsPageView* View;
};

// The window undoes its changes in the opposite order, no matter which model they belong to. Each model has a history of its own.
void lcInstructionsWindowTests::InstructionsWindowUndoOrder()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	const lcWindowTest Window(&Dialog);
	QDoubleSpinBox* const Latitude = Window.Find<QDoubleSpinBox>("Latitude");
	QCheckBox* const Break = Window.Find<QCheckBox>("PageBreak");
	const auto GetState = []()
	{
		const auto GetLatitude = [](const char* Model, lcStep Step)
		{
			const lcInstructionsStepData Data = lcGetWindowStep(Model, Step);
			return Data.View ? qRound(Data.View->Latitude) : 0;
		};

		return QString("%1 %2 %3 %4").arg(GetLatitude("wall.ldr", 2)).arg(GetLatitude("main.ldr", 2)).arg(lcGetWindowStep("wall.ldr", 2).PageBreak).arg(GetLatitude("main.ldr", 3));
	};

	QCOMPARE(Window.List->count(), 6);

	std::vector<QString> States{ GetState() };

	Window.List->setCurrentRow(1);
	Latitude->setValue(-20.0);
	States.push_back(GetState());
	Window.List->setCurrentRow(3);
	Latitude->setValue(50.0);
	States.push_back(GetState());
	Window.List->setCurrentRow(1);
	Break->click();
	States.push_back(GetState());
	Window.List->setCurrentRow(4);
	Latitude->setValue(60.0);
	States.push_back(GetState());

	QCOMPARE(States, std::vector<QString>({ "0 0 0 0", "-20 0 0 0", "-20 50 0 0", "-20 50 1 0", "-20 50 1 60" }));

	for (int Round = 0; Round < 2; Round++)
	{
		for (size_t State = States.size() - 1; State > 0; State--)
		{
			QVERIFY(Window.Trigger("Undo"));
			QCOMPARE(GetState(), States[State - 1]);
		}

		QVERIFY(!Window.Trigger("Undo"));
		QVERIFY(!gApplication->mProject->IsModified());

		for (size_t State = 1; State < States.size(); State++)
		{
			QVERIFY(Window.Trigger("Redo"));
			QCOMPARE(GetState(), States[State]);
		}

		QVERIFY(!Window.Trigger("Redo"));
	}

	// A new change in one model ends the redo in all of them.
	QVERIFY(Window.Trigger("Undo") && Window.Trigger("Undo"));
	Window.List->setCurrentRow(3);
	Latitude->setValue(10.0);
	QVERIFY(!Window.Trigger("Redo"));
	QCOMPARE(GetState(), QString("-20 10 0 0"));
	QVERIFY(Window.Trigger("Undo"));
	QCOMPARE(GetState(), States[2]);
}

// The window stays at the step that it shows when something else is undone.
void lcInstructionsWindowTests::InstructionsWindowUndoPosition()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	const lcWindowTest Window(&Dialog);
	QCheckBox* const Hidden = Window.Find<QCheckBox>("Hidden");

	Window.List->setCurrentRow(0);
	Hidden->click();
	QVERIFY(lcGetWindowStep("wall.ldr", 1).Hidden);
	QCOMPARE(Window.List->count(), 5);
	QCOMPARE(Window.GetStep(), QString("Step 2 of wall.ldr"));

	Window.List->setCurrentRow(2);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
	QVERIFY(Window.Trigger("Undo"));
	QCOMPARE(Window.List->count(), 6);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
	QCOMPARE(Window.List->currentRow(), 3);

	QVERIFY(Window.Trigger("Redo"));
	QCOMPARE(Window.List->currentRow(), 2);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
}

// Writes down the signals for a project that others get.
class lcSignalRecorder : public QObject
{
public:
	lcSignalRecorder()
	{
		lcProjectNotifier* const Notifier = gApplication->GetProjectNotifier();

		connect(Notifier, &lcProjectNotifier::ModelChanged, this, [this](const lcModel* Model, lcModelChange Change)
		{
			mSignals.append(QLatin1String(Change == lcModelChange::Pieces ? "pieces " : "properties ") + Model->GetFileName());
		});
		connect(Notifier, &lcProjectNotifier::ModelsChanged, this, [this](const Project* CurrentProject)
		{
			mSignals.append(QString("models %1").arg(CurrentProject == gApplication->mProject ? static_cast<int>(CurrentProject->GetModels().size()) : -1));
		});
		connect(Notifier, &lcProjectNotifier::ProjectClosing, this, [this]() { mSignals.append("closing"); });
		connect(Notifier, &lcProjectNotifier::ProjectOpened, this, [this](const Project* NewProject)
		{
			mSignals.append(NewProject == gApplication->mProject ? "opened" : "wrong project");
		});
	}

	QString Take()
	{
		const QString Signals = mSignals.join(", ");
		mSignals.clear();

		return Signals;
	}

protected:
	QStringList mSignals;
};

static QJsonArray lcWindowOps(const QJsonObject& Op)
{
	return QJsonArray{ Op };
}

static QJsonObject lcWindowAddOp(int Height, int Step)
{
	return QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, Height * -24, 0 } }, { "step", Step } };
}

static QJsonObject lcWindowViewOp(const char* Model, int Step, double Latitude)
{
	return QJsonObject{ { "op", "step" }, { "model", Model }, { "step", Step }, { "view", QJsonObject{ { "latitude", Latitude } } } };
}

// Each change of a model is one signal, when it's done.
void lcInstructionsWindowTests::ProjectChangeSignals()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcSignalRecorder Recorder;
	lcModel* const Main = Test.GetModel();

	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
	QCOMPARE(Recorder.Take(), QString("pieces main.ldr"));
	MCP_VERIFY(Test.Call("edit_instructions", { { "ops", lcWindowOps(lcWindowViewOp("wall.ldr", 1, 10.0)) } }));
	QCOMPARE(Recorder.Take(), QString("properties wall.ldr"));
	MCP_VERIFY(Test.Call("undo", { { "model", "wall.ldr" } }));
	QCOMPARE(Recorder.Take(), QString("properties wall.ldr"));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Recorder.Take(), QString("pieces main.ldr"));
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Recorder.Take(), QString("pieces main.ldr"));
	MCP_VERIFY(Test.Call("insert_step", { { "step", 2 } }));
	QCOMPARE(Recorder.Take(), QString("pieces main.ldr"));

	// The model already has the new state.
	size_t Count = 0;
	bool CanUndo = false;

	connect(gApplication->GetProjectNotifier(), &lcProjectNotifier::ModelChanged, &Recorder, [&](const lcModel* Model)
	{
		Count = Model->GetPieces().size();
		CanUndo = Model->CanUndo();
	});
	Main->UndoAction();
	Main->UndoAction();
	QCOMPARE(Count, size_t(3));
	QVERIFY(!CanUndo);
	Recorder.Take();

	// What isn't on the pages.
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[1] } } }));
	MCP_VERIFY(Test.Call("set_step", { { "step", 1 } }));
	MCP_VERIFY(Test.Call("get_instructions"));
	QCOMPARE(Recorder.Take(), QString());

	// Only once for all of the moves of the mouse.
	lcView* const View = Test.Window->GetActiveView();

	Main->SetCurrentStep(4, true);
	Main->BeginMouseTool(lcTool::Move, View);
	Main->UpdateMoveTool(lcVector3(20.0f, 0.0f, 0.0f), false, false, false);
	Main->UpdateMoveTool(lcVector3(40.0f, 0.0f, 0.0f), false, false, false);
	QCOMPARE(Recorder.Take(), QString());
	Main->EndMouseTool(lcTool::Move, View, true);
	QCOMPARE(Recorder.Take(), QString("pieces main.ldr"));

	Main->HideSelectedPieces();
	QCOMPARE(Recorder.Take(), QString("pieces main.ldr"));
}

void lcInstructionsWindowTests::ProjectChangeSignalsOfModels()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcSignalRecorder Recorder;

	MCP_VERIFY(Test.Call("add_model", { { "name", "new.ldr" } }));
	QCOMPARE(Recorder.Take(), QString("models 3"));
	MCP_VERIFY(Test.Call("put_model", { { "name", "wall.ldr" }, { "replace", true }, { "ldraw", QString(lcWindowLine(1, 0, "3003.dat")) } }));
	QCOMPARE(Recorder.Take(), QString("models 3"));
	MCP_VERIFY(Test.Call("put_model", { { "name", "other.ldr" }, { "ldraw", QString(lcWindowLine(1, 0, "3003.dat")) } }));
	QCOMPARE(Recorder.Take(), QString("models 4"));
	MCP_VERIFY(Test.Call("set_active_model", { { "model", "main.ldr" } }));
	QCOMPARE(Recorder.Take(), QString());

	std::unique_ptr<Project> Source = std::make_unique<Project>();
	QVERIFY(gApplication->mProject->Merge({ Source.get() }));
	Source.reset();
	QCOMPARE(Recorder.Take(), QString("models 5"));

	MCP_VERIFY(Test.Call("new_project", { { "discard_changes", true } }));
	QCOMPARE(Recorder.Take(), QString("closing, opened"));
}

// The turns of the wheel are finished a moment later, or by whatever the user does next.
void lcInstructionsWindowTests::InstructionsWindowClickAfterZoom()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	const lcWindowTest Window(&Dialog);
	QComboBox* const PageSize = Window.Find<QComboBox>("PageSize");
	const auto Zoom = [&Window]() { return QMetaObject::invokeMethod(Window.View, "Zoomed", Q_ARG(int, 120)); };

	Window.List->setCurrentRow(1);
	QVERIFY(Zoom());
	Window.Find<QCheckBox>("PageBreak")->click();
	QVERIFY(lcGetWindowStep("wall.ldr", 2).View->Zoom > 1.0f);
	QVERIFY(lcGetWindowStep("wall.ldr", 2).PageBreak);

	QVERIFY(Zoom());
	Window.Find<QDoubleSpinBox>("Latitude")->setValue(12.0);
	QCOMPARE(lcGetWindowStep("wall.ldr", 2).View->Latitude, 12.0f);

	QVERIFY(Zoom());
	Window.Find<QSpinBox>("Rows")->setValue(2);
	QCOMPARE(lcGetWindowModel("main.ldr")->GetInstructionsData().mSettings.Rows, 2);
	Window.Find<QSpinBox>("Rows")->setValue(1);

	QVERIFY(Zoom());
	PageSize->setCurrentIndex(1);
	QVERIFY(QMetaObject::invokeMethod(PageSize, "activated", Q_ARG(int, 1)));
	QCOMPARE(lcGetWindowModel("main.ldr")->GetInstructionsData().mSettings.Width, 148.0f);

	// The list shows the page that was clicked.
	Window.List->setCurrentRow(3);
	QVERIFY(Zoom());
	Window.List->setCurrentRow(4);
	QVERIFY(lcGetWindowStep("main.ldr", 2).View->Zoom > 1.0f);
	QCOMPARE(Window.List->currentRow(), 4);
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
}

// The pages are drawn from the models, and events are processed after each page.
void lcInstructionsWindowTests::InstructionsWindowExportRefusesTools()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QString Before = Test.GetLDraw();
	const auto GetState = [&Test]() { return Test.Call("get_project").Data.toObject()["state"].toObject(); };
	const std::vector<std::pair<const char*, QJsonObject>> Changes =
	{
		{ "insert_step", {} },
		{ "new_project", { { "discard_changes", true } } },
		{ "open_project", { { "path", Test.FilePath("model.mpd") }, { "discard_changes", true } } },
		{ "edit_instructions", { { "ops", QJsonArray{ QJsonObject{ { "op", "page_setup" }, { "rows", 2 } } } } } },
		{ "suggest_steps", { { "apply", true } } },
		{ "save_project", {} },
		{ "export_instructions", { { "path", Test.FilePath("pages.pdf") }, { "format", "pdf" } } }
	};

	QVERIFY(!lcMcpProjectUse::GetCurrent());

	{
		lcInstructionsProgress Progress(Test.Window.get(), "Export PDF");
		const std::function<bool(int, int)> Copy = Progress;

		QVERIFY(Copy(2, 7));

		for (const auto& [Name, Arguments] : Changes)
		{
			MCP_ERROR(Test.Call(Name, Arguments), "LeoCAD has been exporting or printing the building instructions for 0 seconds ('Export PDF: Page 3 of 7')");
			MCP_ERROR(Test.Call(Name, Arguments), "Tools that only read work meanwhile.");
		}

		QTRY_VERIFY_WITH_TIMEOUT(Test.Call("insert_step").Text.contains("for 1 seconds"), 5000);
		QCOMPARE(GetState()["reason"], QJsonValue("exporting"));
		QCOMPARE(GetState()["accepts_changes"], QJsonValue(false));

		for (const char* Name : { "get_project", "get_instructions", "get_model", "get_ldraw", "suggest_steps" })
			MCP_VERIFY(Test.Call(Name));
	}

	QVERIFY(!lcMcpProjectUse::GetCurrent());
	QCOMPARE(Test.GetLDraw(), Before);
	QVERIFY(!QFile::exists(Test.FilePath("pages.pdf")));
	QCOMPARE(GetState()["accepts_changes"], QJsonValue(true));
	MCP_VERIFY(Test.Call("insert_step"));
}

// Moves the mouse with the left button pressed. QTest::mouseMove only moves the cursor with Qt 5, and the system doesn't know of the button.
static void lcDragMouse(QWidget* Widget, const QPoint& Position)
{
	QMouseEvent Event(QEvent::MouseMove, Position, Widget->mapToGlobal(Position), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);

	QCoreApplication::sendEvent(Widget, &Event);
}

// The page is drawn again after each move of the mouse, which must not end the drag.
void lcInstructionsWindowTests::InstructionsWindowTurnWithMouse()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	const lcWindowTest Window(&Dialog);

	Dialog.show();
	QVERIFY(QTest::qWaitForWindowExposed(&Dialog));
	Window.List->setCurrentRow(3);
	QTest::qWait(100);

	const QPoint Center = Window.View->rect().center();

	QTest::mousePress(Window.View, Qt::LeftButton, Qt::NoModifier, Center);

	for (int Move = 1; Move <= 4; Move++)
	{
		lcDragMouse(Window.View, Center + QPoint(Move * 20, 0));
		QTest::qWait(100);
		QCOMPARE(Window.Find<QDoubleSpinBox>("Longitude")->value(), 45.0 - Move * 10.0);
	}

	QVERIFY(!lcGetWindowStep("main.ldr", 2).View);
	QTest::mouseRelease(Window.View, Qt::LeftButton, Qt::NoModifier, Center + QPoint(80, 0));
	QVERIFY(lcGetWindowStep("main.ldr", 2).View);
	QCOMPARE(lcGetWindowStep("main.ldr", 2).View->Longitude, 5.0f);
	QVERIFY(Window.Trigger("Undo"));
	QVERIFY(!lcGetWindowStep("main.ldr", 2).View);
}
