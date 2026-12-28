#include "lc_global.h"
#include "lc_instructionswindow_test.h"
#include "lc_rendertestproject.h"
#include "lc_instructions.h"
#include "lc_instructionsdialog.h"
#include "lc_mcpruntime.h"
#include "lc_profile.h"
#include "piece.h"
#include <random>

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

	// What the window does a moment after a change.
	void Refresh() const
	{
		QVERIFY(QMetaObject::invokeMethod(Dialog, "Refresh"));
	}

	bool Zoom() const
	{
		return QMetaObject::invokeMethod(View, "Zoomed", Q_ARG(int, 120));
	}

	// Types a text without using it.
	void Type(const char* Name, const char* Text) const
	{
		QDoubleSpinBox* const Spin = Find<QDoubleSpinBox>(Name);

		Spin->selectAll();
		QTest::keyClicks(Spin, Text);
	}

	// The user didn't use the window for a while.
	void EndUse() const
	{
		QTest::qWait(5100);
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

static lcInstructionsDialog* lcOpenInstructionsWindow(const lcMcpTestWindow& Test)
{
	if (!Test.Window->GetInstructionsWindow())
		lcSetProfileInt(LC_PROFILE_INSTRUCTIONS_FOLLOW_CHANGES, true);

	Test.Window->HandleCommand(LC_FILE_INSTRUCTIONS);

	return Test.Window->GetInstructionsWindow();
}

// All tools work while the window is open, and it can only be open once.
void lcInstructionsWindowTests::InstructionsWindowKeepsTools()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const auto GetState = [&Test]() { return Test.Call("get_project").Data.toObject()["state"].toObject(); };
	QVERIFY(!GetState().contains("instructions_window"));

	QPointer<lcInstructionsDialog> Dialog = lcOpenInstructionsWindow(Test);
	QVERIFY(Dialog && Dialog->isVisible() && !Dialog->isModal());
	QCOMPARE(lcOpenInstructionsWindow(Test), Dialog.data());
	QCOMPARE(GetState()["instructions_window"], QJsonValue("open"));
	QCOMPARE(GetState()["accepts_changes"], QJsonValue(true));

	const lcWindowTest Window(Dialog);

	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
	QTRY_COMPARE(Window.List->count(), 7);
	MCP_VERIFY(Test.Call("suggest_steps", { { "apply", true } }));
	MCP_VERIFY(Test.Call("save_project"));
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("undo"));
	QTRY_COMPARE(Window.List->count(), 6);

	Dialog->close();
	QTRY_VERIFY(!Dialog);
	QVERIFY(!Test.Window->GetInstructionsWindow());
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
}

// The step that is shown is found again by its pieces.
void lcInstructionsWindowTests::InstructionsWindowKeepsStep()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QJsonArray Ids = Test.GetIds();
	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	Window.FindAction("Follow Changes")->setChecked(false);

	Window.List->setCurrentRow(3);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));

	// Steps before it move it.
	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(8, 1))));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
	QCOMPARE(Window.List->currentRow(), 4);

	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("undo"));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));

	// Without its pieces the next step is shown, or the last one.
	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } })));
	Window.Refresh();
	QCOMPARE(Window.List->count(), 5);
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[2] } } })));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 1 of main.ldr"));

	// There are no pages without pieces.
	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[0] } } })));
	Window.Refresh();
	QCOMPARE(Window.List->count(), 0);
	QCOMPARE(Window.GetStep(), QString("No step"));
	QVERIFY(!Window.Trigger("Export PDF..."));
	MCP_VERIFY(Test.Call("undo"));
	Window.Refresh();
	QCOMPARE(Window.List->count(), 4);
	QCOMPARE(Window.GetStep(), QString("Step 1 of wall.ldr"));
}

// A number that the user is typing is for the step that it was typed for, no matter where this step is now.
void lcInstructionsWindowTests::InstructionsWindowPendingText()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QJsonArray Ids = Test.GetIds();
	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	QDoubleSpinBox* const Latitude = Window.Find<QDoubleSpinBox>("Latitude");
	const auto GetLatitude = [](lcStep Step) { return lcGetWindowModel("main.ldr")->GetInstructionsData().GetView(Step).Latitude; };

	Window.List->setCurrentRow(4);
	Window.Type("Latitude", "12");
	QVERIFY2(Latitude->text().startsWith("12"), qPrintable(Latitude->text()));

	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(8, 1))));
	Window.Refresh();
	QVERIFY(Latitude->text().startsWith("12"));
	QCOMPARE(GetLatitude(4), 30.0f);
	QTest::keyClick(Latitude, Qt::Key_Return);
	QCOMPARE(Window.GetStep(), QString("Step 4 of main.ldr"));
	QCOMPARE(GetLatitude(4), 12.0f);
	QCOMPARE(GetLatitude(3), 30.0f);

	// The same without a refresh in between.
	Window.Type("Latitude", "24");
	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	QTest::keyClick(Latitude, Qt::Key_Return);
	QCOMPARE(GetLatitude(5), 24.0f);
	QCOMPARE(GetLatitude(4), 30.0f);

	// It's dropped if the step is gone, also in the last moment.
	for (const bool Refresh : { true, false })
	{
		const QString Before = Test.GetLDraw();
		Window.Type("Latitude", "48");
		MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[2] } } })));
		const QString After = Test.GetLDraw();

		if (Refresh)
			Window.Refresh();

		QTest::keyClick(Latitude, Qt::Key_Return);
		QCOMPARE(Test.GetLDraw(), After);
		QCOMPARE(Latitude->value(), 30.0);
		QVERIFY2(Window.Dialog->statusBar()->currentMessage().contains("nothing was changed"), qPrintable(Window.Dialog->statusBar()->currentMessage()));
		MCP_VERIFY(Test.Call("undo"));
		QCOMPARE(Test.GetLDraw(), Before);
		Window.Refresh();
		Window.List->setCurrentRow(Window.List->count() - 2);
	}
}

// The view changes with the mouse until the button is released, or until a moment after the last turn of the wheel.
void lcInstructionsWindowTests::InstructionsWindowPendingView()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QJsonArray Ids = Test.GetIds();
	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	const auto Turn = [&Window](int X, bool Finished) { return QMetaObject::invokeMethod(Window.View, "Turned", Q_ARG(QPoint, QPoint(X, 0)), Q_ARG(bool, Finished)); };
	const auto GetView = [](lcStep Step) { return lcGetWindowModel("main.ldr")->GetInstructionsData().GetView(Step); };

	// The wheel was first, so it's a change of its own before the one of the tool.
	Window.List->setCurrentRow(3);
	QVERIFY(Window.Zoom());
	QCOMPARE(GetView(2).Zoom, 1.0f);
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
	QCOMPARE(GetView(2).Zoom, 1.1f);
	QCOMPARE(lcGetWindowModel("main.ldr")->GetUndoDescription(), QString("Add Pieces"));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(lcGetWindowModel("main.ldr")->GetUndoDescription(), QString("Instructions View"));

	// The tools can be used in the middle of a drag, which goes on.
	Window.Refresh();
	QVERIFY(Turn(-20, false));
	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(8, 1))));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
	QCOMPARE(Window.Find<QDoubleSpinBox>("Longitude")->value(), 55.0);
	QVERIFY(Turn(-40, true));
	QCOMPARE(GetView(3).Longitude, 65.0f);
	QCOMPARE(GetView(2).Longitude, 45.0f);

	// It ends if the step is gone.
	QVERIFY(Turn(-20, false));
	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } })));
	const QString After = Test.GetLDraw();
	Window.Refresh();
	QVERIFY(!Window.View->IsDragging());
	QTest::qWait(700);
	QCOMPARE(Test.GetLDraw(), After);
}

// Clicks that come before the window shows a change of a tool.
void lcInstructionsWindowTests::InstructionsWindowPendingClicks()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QJsonArray Ids = Test.GetIds();
	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	const auto GetStep = [](lcStep Step) { return lcGetWindowStep("main.ldr", Step); };

	Window.List->setCurrentRow(3);
	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	Window.Find<QCheckBox>("PageBreak")->click();
	QVERIFY(GetStep(3).PageBreak);
	QVERIFY(!GetStep(2).PageBreak);

	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } })));
	const QString After = Test.GetLDraw();
	Window.Find<QCheckBox>("Hidden")->click();
	QCOMPARE(Test.GetLDraw(), After);
	QVERIFY(!Window.Find<QCheckBox>("Hidden")->isChecked());

	// The setup of the pages doesn't belong to a step.
	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "remove" }, { "pieces", QJsonArray{ Ids[2] } } })));
	Window.Find<QSpinBox>("Rows")->setValue(2);
	QCOMPARE(lcGetWindowModel("main.ldr")->GetInstructionsData().mSettings.Rows, 2);

	// A page that is clicked in the list.
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("undo"));
	Window.Refresh();
	Window.List->setCurrentRow(3);
	MCP_VERIFY(Test.Call("undo"));
	Window.List->setCurrentRow(1);
	QTRY_COMPARE(Window.GetStep(), QString("Step 2 of wall.ldr"));
	QCOMPARE(Window.List->currentRow(), 1);
}

// The window only undoes what was done in it, and nothing that depends on it was done after that.
void lcInstructionsWindowTests::InstructionsWindowInterleavedUndo()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	QAction* const Undo = Window.FindAction("Undo");
	QAction* const Redo = Window.FindAction("Redo");
	QCheckBox* const Break = Window.Find<QCheckBox>("PageBreak");
	const auto GetStep = [](lcStep Step) { return lcGetWindowStep("main.ldr", Step); };

	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
	Window.Refresh();
	QVERIFY(!Undo->isEnabled());

	Window.List->setCurrentRow(3);
	Break->click();
	QVERIFY(Undo->isEnabled());
	QVERIFY2(Undo->toolTip().contains("main.ldr"), qPrintable(Undo->toolTip()));

	// Not even in the moment before the window shows it.
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(6, 5))));
	QVERIFY(!Undo->isEnabled());
	QVERIFY2(Undo->toolTip().contains("somewhere else"), qPrintable(Undo->toolTip()));
	QVERIFY(QMetaObject::invokeMethod(Window.Dialog, "Undo"));
	QCOMPARE(Test.GetModel()->GetPieces().size(), size_t(5));
	QVERIFY(GetStep(2).PageBreak);

	// Changes of other models and of the selection don't matter.
	MCP_VERIFY(Test.Call("undo"));
	QVERIFY(Undo->isEnabled());
	MCP_VERIFY(Test.Call("edit_instructions", { { "ops", lcWindowOps(lcWindowViewOp("wall.ldr", 1, 10.0)) } }));
	MCP_VERIFY(Test.Call("select", { { "pieces", QJsonArray{ Test.GetIds()[0] } } }));
	QVERIFY(Window.Trigger("Undo"));
	QVERIFY(!GetStep(2).PageBreak);
	QCOMPARE(Test.GetModel()->GetPieces().size(), size_t(4));
	QCOMPARE(lcGetWindowStep("wall.ldr", 1).View->Latitude, 10.0f);
	QVERIFY2(Window.Dialog->statusBar()->currentMessage().startsWith("Undone in main.ldr"), qPrintable(Window.Dialog->statusBar()->currentMessage()));

	QVERIFY(Window.Trigger("Redo"));
	QVERIFY(GetStep(2).PageBreak);

	// Undone and repeated by a tool, it's still a change of the window.
	MCP_VERIFY(Test.Call("undo"));
	QVERIFY(!Undo->isEnabled());
	QVERIFY(Redo->isEnabled());
	MCP_VERIFY(Test.Call("redo"));
	QVERIFY(Undo->isEnabled());
	QVERIFY(!Redo->isEnabled());

	// It's gone after a new change.
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(6, 5))));
	QVERIFY(!Undo->isEnabled());
	QVERIFY(!Redo->isEnabled());
}

// The window shows the new project. It has pointers to the models, so nothing of the old one can stay.
void lcInstructionsWindowTests::InstructionsWindowNewProject()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QString FileName = Test.FilePath("model.mpd");
	QPointer<lcInstructionsDialog> Dialog = lcOpenInstructionsWindow(Test);
	const lcWindowTest Window(Dialog);

	Window.List->setCurrentRow(3);
	Window.Find<QCheckBox>("PageBreak")->click();
	Window.Type("Latitude", "12");
	QVERIFY(Window.Zoom());

	MCP_VERIFY(Test.Call("new_project", { { "discard_changes", true } }));
	QVERIFY(Dialog);
	QCOMPARE(Window.List->count(), 0);
	QVERIFY(!Window.FindAction("Undo")->isEnabled());
	Window.View->repaint();
	QTest::qWait(700);
	QCOMPARE(Window.GetStep(), QString("No step"));
	QVERIFY(!gApplication->mProject->IsModified());

	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(1, 1))));
	QTRY_COMPARE(Window.List->count(), 2);
	Window.Find<QCheckBox>("PageBreak")->click();
	MCP_VERIFY(Test.Call("open_project", { { "path", FileName }, { "discard_changes", true } }));
	QTRY_COMPARE(Window.List->count(), 6);
	QCOMPARE(Window.GetStep(), QString("Step 1 of wall.ldr"));
	QVERIFY(!Window.FindAction("Undo")->isEnabled());

	// Two in a row, and a project that can't be opened.
	MCP_VERIFY(Test.Call("new_project"));
	MCP_VERIFY(Test.Call("open_project", { { "path", FileName } }));
	QVERIFY(!Test.Call("open_project", { { "path", Test.FilePath("missing.mpd") } }).Ok);
	QTRY_COMPARE(Window.List->count(), 6);

	// The same from the menu.
	Test.Window->NewProject();
	QTRY_COMPARE(Window.List->count(), 0);
	QVERIFY(Test.Window->OpenProject(FileName));
	QTRY_COMPARE(Window.List->count(), 6);
}

void lcInstructionsWindowTests::InstructionsWindowModels()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	Window.FindAction("Follow Changes")->setChecked(false);

	// The model that is shown is replaced.
	Window.List->setCurrentRow(1);
	Window.Find<QCheckBox>("PageBreak")->click();
	QVERIFY(Window.Zoom());
	MCP_VERIFY(Test.Call("put_model", { { "name", "wall.ldr" }, { "replace", true }, { "ldraw", QString(lcWindowLine(1, 0, "3003.dat")) } }));
	Window.View->repaint();
	Window.Refresh();
	QCOMPARE(Window.List->count(), 5);
	QCOMPARE(Window.GetStep(), QString("Step 1 of wall.ldr"));

	// A new model isn't on the pages until it's used.
	MCP_VERIFY(Test.Call("add_model", { { "name", "roof.ldr" } }));
	MCP_VERIFY(Test.Call("edit_model", { { "model", "roof.ldr" }, { "ops", lcWindowOps(lcWindowAddOp(0, 1)) } }));
	Window.Refresh();
	QCOMPARE(Window.List->count(), 5);
	MCP_VERIFY(Test.Call("edit_model", { { "model", "main.ldr" }, { "ops", lcWindowOps({ { "op", "add" }, { "part", "roof.ldr" }, { "color", 16 }, { "position", QJsonArray{ 0, -300, 0 } }, { "step", 4 } }) } }));
	Window.Refresh();
	QCOMPARE(Window.List->count(), 7);
	QCOMPARE(Window.GetStep(), QString("Step 1 of wall.ldr"));

	// A model that the page of the last moment still used.
	MCP_VERIFY(Test.Call("undo", { { "model", "main.ldr" } }));
	Window.List->setCurrentRow(2);
	QTRY_COMPARE(Window.List->count(), 5);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
}

void lcInstructionsWindowTests::InstructionsWindowFollowsChanges()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	QAction* const Follow = Window.FindAction("Follow Changes");
	const auto ChangeView = [&Test](const char* Model, int Step, double Latitude) { return Test.Call("edit_instructions", { { "ops", lcWindowOps(lcWindowViewOp(Model, Step, Latitude)) } }); };

	QVERIFY(Follow->isChecked());
	QCOMPARE(Window.GetStep(), QString("Step 1 of wall.ldr"));

	MCP_VERIFY(ChangeView("main.ldr", 2, 10.0));
	QTRY_COMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
	QCOMPARE(Window.List->currentRow(), 3);
	MCP_VERIFY(Test.Edit(lcWindowOps({ { "op", "move" }, { "pieces", QJsonArray{ Test.GetIds()[2] } }, { "by", QJsonArray{ 20, 0, 0 } } })));
	QTRY_COMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
	MCP_VERIFY(Test.Call("undo", { { "model", "main.ldr" } }));
	MCP_VERIFY(ChangeView("wall.ldr", 2, 10.0));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 2 of wall.ldr"));

	// The setup of all pages has no page of its own.
	MCP_VERIFY(Test.Call("edit_instructions", { { "ops", lcWindowOps({ { "op", "page_setup" }, { "step_numbers", false } }) } }));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 2 of wall.ldr"));

	MCP_VERIFY(Test.Call("suggest_steps", { { "model", "main.ldr" }, { "apply", true } }));
	Window.Refresh();
	QVERIFY2(Window.GetStep().endsWith("of main.ldr"), qPrintable(Window.GetStep()));
	MCP_VERIFY(Test.Call("undo", { { "model", "main.ldr" } }));
	Window.Refresh();

	// Not away from what the user is doing, and not later either.
	Window.List->setCurrentRow(0);
	QTest::keyClick(Window.List, Qt::Key_Down);
	QCOMPARE(Window.List->currentRow(), 1);
	QVERIFY(Window.Dialog->IsInUse());
	MCP_VERIFY(ChangeView("main.ldr", 3, 20.0));
	Window.Refresh();
	QCOMPARE(Window.List->currentRow(), 1);
	Window.EndUse();
	QCOMPARE(Window.List->currentRow(), 1);
	QVERIFY(!Window.Dialog->IsInUse());

	// A text that isn't used yet, for as long as it's there.
	Window.Type("Latitude", "12");
	Window.EndUse();
	QVERIFY(Window.Dialog->IsInUse());
	MCP_VERIFY(ChangeView("main.ldr", 3, 21.0));
	Window.Refresh();
	QCOMPARE(Window.List->currentRow(), 1);
	QTest::keyClick(Window.Find<QDoubleSpinBox>("Latitude"), Qt::Key_Return);
	Window.EndUse();
	MCP_VERIFY(ChangeView("main.ldr", 3, 22.0));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));

	// The choice is kept.
	Follow->setChecked(false);
	MCP_VERIFY(ChangeView("main.ldr", 1, 20.0));
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
	QVERIFY(!lcInstructionsDialog(Test.Window.get(), gApplication->mProject).findChild<QAction*>("FollowChanges")->isChecked());
	Follow->setChecked(true);
	Window.Refresh();
	QCOMPARE(Window.GetStep(), QString("Step 3 of main.ldr"));
}

void lcInstructionsWindowTests::InstructionsWindowClosing()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	QPointer<lcInstructionsDialog> Dialog = lcOpenInstructionsWindow(Test);
	Dialog->setGeometry(40, 50, 760, 640);
	QCoreApplication::processEvents();
	const QSize Size = Dialog->size();

	// What was turned last is kept.
	lcWindowTest(Dialog).List->setCurrentRow(3);
	QVERIFY(lcWindowTest(Dialog).Zoom());
	Dialog->close();
	QTRY_VERIFY(!Dialog);
	QCOMPARE(lcGetWindowStep("main.ldr", 2).View->Zoom, 1.1f);

	Dialog = lcOpenInstructionsWindow(Test);
	QCOMPARE(Dialog->size(), Size);
	MCP_VERIFY(Test.Call("save_project"));

	// It closes with the main window.
	Test.Window->close();
	QTRY_VERIFY(!Dialog);

	// Or is deleted with it, while there are changes that it doesn't show yet.
	Dialog = lcOpenInstructionsWindow(Test);
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
	QVERIFY(lcWindowTest(Dialog).Zoom());
	QSettings().remove("InstructionsWindow");
}

// A close during an export ends the export first, and leaves no file.
void lcInstructionsWindowTests::InstructionsWindowExportState()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	QPointer<lcInstructionsDialog> Dialog = lcOpenInstructionsWindow(Test);
	const QString FileName = Test.FilePath("pages.pdf");
	const QString Before = Test.GetLDraw();
	QString State, Error;
	bool Answered = false;
	bool Open = false;

	// The dialogs for the options and for the file, then the progress.
	QTimer Timer;
	Timer.setInterval(5);
	connect(&Timer, &QTimer::timeout, this, [&]()
	{
		QWidget* const Modal = QApplication::activeModalWidget();

		if (QFileDialog* const FileDialog = qobject_cast<QFileDialog*>(Modal); FileDialog && !Answered)
		{
			Answered = true;
			FileDialog->selectFile(FileName);
			QMetaObject::invokeMethod(FileDialog, "accept", Qt::QueuedConnection);
		}
		else if (qobject_cast<QProgressDialog*>(Modal) && State.isEmpty())
		{
			State = Test.Call("get_project").Data.toObject()["state"].toObject()["instructions_window"].toString();
			Error = Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))).Text;
			Dialog->close();
			Open = Dialog && Dialog->isVisible();
		}
		else if (QDialog* const OptionsDialog = qobject_cast<QDialog*>(Modal); OptionsDialog && !Answered && !qobject_cast<QFileDialog*>(Modal))
			OptionsDialog->accept();
	});

	const bool NativeDialogs = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	Timer.start();
	QVERIFY(QMetaObject::invokeMethod(Dialog.data(), "ExportPdf"));
	Timer.stop();
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, NativeDialogs);

	QCOMPARE(State, QString("exporting"));
	QVERIFY(Open);
	QVERIFY2(Error.contains("Export PDF"), qPrintable(Error));
	QTRY_VERIFY(!Dialog);
	QCOMPARE(QDir(Test.FilePath("")).entryList(QDir::Files), QStringList("model.mpd"));
	QCOMPARE(Test.GetLDraw(), Before);
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(5, 4))));
}

// Returns true if the window shows what a new one would show.
static bool lcIsPageCurrent(const lcWindowTest& Window)
{
	const lcInstructions Instructions(gApplication->mProject);
	const QImage& Image = Window.View->GetImage();

	if (static_cast<int>(Instructions.GetPages().size()) != Window.List->count())
		return false;

	if (Instructions.GetPages().empty())
		return Image.isNull();

	const lcResult<QImage> Page = lcInstructionsRenderer(Instructions).RenderPage(Window.List->currentRow(), Image.width());

	return Page && lcCountDifferentPixels(Page.value().convertToFormat(QImage::Format_RGB32), Image.convertToFormat(QImage::Format_RGB32)) <= Image.width() * Image.height() / 1000;
}

void lcInstructionsWindowTests::InstructionsWindowPictures()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	QVERIFY(QTest::qWaitForWindowExposed(Window.Dialog));
	Window.FindAction("Follow Changes")->setChecked(false);
	Window.List->setCurrentRow(4);
	Window.Refresh();
	QTRY_VERIFY(!Window.View->GetImage().isNull());
	QTRY_VERIFY(lcIsPageCurrent(Window));

	const QImage Before = Window.View->GetImage();
	const QIcon Icon = Window.List->item(4)->icon();

	// A change of an earlier step can be seen on this page.
	MCP_VERIFY(Test.Edit(lcWindowOps(lcWindowAddOp(9, 1))));
	QTRY_VERIFY(Window.View->GetImage() != Before);
	QVERIFY(lcIsPageCurrent(Window));
	QTRY_VERIFY(Window.List->item(4)->icon().cacheKey() != Icon.cacheKey());

	MCP_VERIFY(Test.Call("undo"));
	QTRY_VERIFY(lcIsPageCurrent(Window));

	MCP_VERIFY(Test.Call("new_project", { { "discard_changes", true } }));
	QTRY_VERIFY(Window.View->GetImage().isNull());
	QVERIFY(lcIsPageCurrent(Window));
}

// The list has the page that the window follows to, also after the thumbnails are drawn.
void lcInstructionsWindowTests::InstructionsWindowScrollsToPage()
{
	LC_TEST_NEEDS_PICTURES();

	QByteArray Model = "0 FILE main.ldr\n";

	for (int Step = 0; Step < 60; Step++)
		Model += lcWindowLine(4, Step, "3003.dat") + "0 STEP\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Model));

	const lcWindowTest Window(lcOpenInstructionsWindow(Test));
	QVERIFY(QTest::qWaitForWindowExposed(Window.Dialog));

	for (const int Step : { 40, 10, 55 })
	{
		MCP_VERIFY(Test.Call("edit_instructions", { { "ops", lcWindowOps(lcWindowViewOp("main.ldr", Step, Step)) } }));
		QTRY_COMPARE(Window.List->currentRow(), Step - 1);
		QTRY_VERIFY(Window.List->currentItem()->data(Qt::UserRole).toBool());
		QTest::qWait(300);

		const QRect Item = Window.List->visualItemRect(Window.List->currentItem());

		QVERIFY2(Window.List->viewport()->rect().contains(Item.center()), qPrintable(QString("%1: %2").arg(Step).arg(Item.top())));
	}

	// Only the ones that can be seen are drawn.
	QVERIFY(!Window.List->item(25)->data(Qt::UserRole).toBool());
}

// Writes down what is done to the models by the tools and by the window, so that it can be done again without the window.
class lcWindowRecorder : public QObject
{
public:
	explicit lcWindowRecorder(lcMcpTestWindow& Test)
		: mTest(Test)
	{
		connect(gApplication->GetProjectNotifier(), &lcProjectNotifier::ModelChanged, this, &lcWindowRecorder::WindowChange);
	}

	// The arguments are made again for the replay, because the pieces have other ids then.
	bool Call(const char* Name, const std::function<QJsonObject()>& GetArguments)
	{
		// This is a change of its own.
		mTest.Window->FinishInstructionsChanges();

		const QJsonObject Arguments = GetArguments();

		mInTool = true;
		const lcMcpToolResult Result = mTest.Call(Name, Arguments);
		mInTool = false;
		mLastResult = Result.Text;
		UpdateRedo();

		if (Result.Ok)
			mActions.push_back([this, Name, GetArguments]() { return mTest.Call(Name, GetArguments()).Ok; });

		return Result.Ok;
	}

	bool Replay()
	{
		mInTool = true;

		return std::all_of(mActions.begin(), mActions.end(), [](const std::function<bool()>& Action) { return Action(); });
	}

	size_t GetWindowChanges() const
	{
		return mWindowChanges;
	}

	size_t GetActionCount() const
	{
		return mActions.size();
	}

	QString mLastResult;

protected:
	void UpdateRedo()
	{
		mRedo.clear();

		for (const std::unique_ptr<lcModel>& Model : gApplication->mProject->GetModels())
			mRedo[Model.get()] = { Model->GetCurrentHistoryRevision(), Model->GetNextRedoRevision() };
	}

	void WindowChange(const lcModel* Model)
	{
		if (mInTool)
			return;

		const QString Name = Model->GetFileName();
		const auto [Revision, RedoRevision] = mRedo[Model];
		const auto GetModel = [Name]() { return gApplication->mProject->GetModel(Name); };

		if (Revision && Model->HasRedoRevision(Revision))
			mActions.push_back([GetModel]() { GetModel()->UndoAction(); return true; });
		else if (RedoRevision && Model->GetCurrentHistoryRevision() == RedoRevision)
			mActions.push_back([GetModel]() { GetModel()->RedoAction(); return true; });
		else
			mActions.push_back([GetModel, Data = Model->GetInstructionsData()]() { GetModel()->SetInstructionsDataAction(Data, "Window"); return true; });

		mWindowChanges++;
		UpdateRedo();
	}

	lcMcpTestWindow& mTest;
	bool mInTool = false;
	std::map<const lcModel*, std::pair<quint64, quint64>> mRedo;
	std::vector<std::function<bool()>> mActions;
	size_t mWindowChanges = 0;
};

// Uses the window and the tools in a random order. LEOCAD_TEST_WINDOW_STEPS has the number of steps, and LEOCAD_TEST_WINDOW_SEED the first number for the order.
void lcInstructionsWindowTests::InstructionsWindowStress()
{
	const bool Pictures = qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE");
	std::unique_ptr<lcRenderTestScope> Scope = Pictures ? std::make_unique<lcRenderTestScope>() : nullptr;
	QVERIFY(!Scope || Scope->Valid);

	const int StepCount = qEnvironmentVariableIsSet("LEOCAD_TEST_WINDOW_STEPS") ? qEnvironmentVariableIntValue("LEOCAD_TEST_WINDOW_STEPS") : 300;
	const uint32_t Seed = qEnvironmentVariableIsSet("LEOCAD_TEST_WINDOW_SEED") ? qEnvironmentVariableIntValue("LEOCAD_TEST_WINDOW_SEED") : 1;
	std::mt19937 Generator(Seed);
	const auto Random = [&Generator](int Count) { return static_cast<int>(Generator() % static_cast<uint32_t>(Count)); };

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	const QString Original = Test.FilePath("original.mpd");
	QVERIFY(QFile::copy(Test.FilePath("model.mpd"), Original));

	std::unique_ptr<lcWindowRecorder> Recorder = std::make_unique<lcWindowRecorder>(Test);
	std::map<QString, int> Accepted, Refused;
	QPointer<lcInstructionsDialog> Dialog = lcOpenInstructionsWindow(Test);
	int Exports = 0, Checks = 0;

	const auto GetIds = [&Test](const QString& Model, const std::vector<int>& Indices)
	{
		const QJsonArray Pieces = Test.GetPieces({ { "model", Model } });
		QJsonArray Ids;

		for (const int Index : Indices)
			if (!Pieces.isEmpty())
				Ids.append(Pieces[Index % Pieces.size()].toObject()["id"]);

		return Ids;
	};
	const auto CallTool = [&](const char* Name, const std::function<QJsonObject()>& GetArguments)
	{
		(Recorder->Call(Name, GetArguments) ? Accepted : Refused)[Name]++;
	};
	const auto CallWith = [&](const char* Name, const QJsonObject& Arguments)
	{
		CallTool(Name, [Arguments]() { return Arguments; });
	};
	// Cancels an export after some pages, or lets it finish.
	const auto Export = [&](bool Cancel)
	{
		QTimer Timer;
		Timer.setInterval(1);
		connect(&Timer, &QTimer::timeout, this, [&]()
		{
			QWidget* const Modal = QApplication::activeModalWidget();

			if (QFileDialog* const FileDialog = qobject_cast<QFileDialog*>(Modal))
			{
				FileDialog->setOption(QFileDialog::DontConfirmOverwrite);
				FileDialog->selectFile(Test.FilePath("export.pdf"));
				QMetaObject::invokeMethod(FileDialog, "accept", Qt::QueuedConnection);
			}
			else if (QProgressDialog* const Progress = qobject_cast<QProgressDialog*>(Modal))
			{
				if (Test.Call("insert_step").Ok)
					QFAIL("A tool changed the model during an export");

				if (Cancel)
					Progress->cancel();
			}
			else if (QDialog* const Other = qobject_cast<QDialog*>(Modal))
				Other->accept();
		});

		Timer.start();
		QMetaObject::invokeMethod(Dialog.data(), "ExportPdf");
		Exports++;
	};

	const bool NativeDialogs = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	const auto Restore = qScopeGuard([NativeDialogs]() { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, NativeDialogs); });

	for (int StepIndex = 0; StepIndex < StepCount; StepIndex++)
	{
		const QString Model = Random(2) ? "main.ldr" : "wall.ldr";
		const int Step = Random(6) + 1;

		if (!Dialog)
			Dialog = lcOpenInstructionsWindow(Test);

		const lcWindowTest Window(Dialog);
		const auto Click = [&Window](const char* Name)
		{
			if (QCheckBox* const Check = Window.Find<QCheckBox>(Name); Check->isEnabled())
				Check->click();
		};

		switch (Random(27))
		{
		case 0:
		case 1:
		case 2:
			CallTool("edit_model", [Model, Op = lcWindowAddOp(Random(30), Step)]() { return QJsonObject{ { "model", Model }, { "ops", lcWindowOps(Op) } }; });
			break;

		case 3:
			CallTool("edit_model", [&GetIds, Model, Index = Random(100)]() { return QJsonObject{ { "model", Model }, { "ops", lcWindowOps({ { "op", "remove" }, { "pieces", GetIds(Model, { Index }) } }) } }; });
			break;

		case 4:
			CallTool("edit_model", [&GetIds, Model, Step, Index = Random(100)]() { return QJsonObject{ { "model", Model }, { "ops", lcWindowOps({ { "op", "set" }, { "pieces", GetIds(Model, { Index }) }, { "step", Step }, { "color", Step } }) } }; });
			break;

		case 5:
			CallWith("insert_step", { { "model", Model }, { "step", Step } });
			break;

		case 6:
			CallWith("remove_step", { { "model", Model }, { "step", Step } });
			break;

		case 7:
			CallWith("edit_instructions", { { "ops", lcWindowOps(lcWindowViewOp(qPrintable(Model), Step, Random(80))) } });
			break;

		case 8:
			CallWith("edit_instructions", { { "ops", lcWindowOps({ { "op", "callout" }, { "model", "main.ldr" }, { "submodel", "wall.ldr" }, { "callout", Random(2) == 1 } }) } });
			break;

		case 9:
			CallWith("suggest_steps", { { "model", Model }, { "apply", true } });
			break;

		case 10:
			CallWith("put_model", { { "name", "wall.ldr" }, { "replace", true }, { "ldraw", QString(lcWindowLine(Random(15), 0, "3003.dat") + "0 STEP\n" + lcWindowLine(1, 1, "3003.dat")) } });
			break;

		case 11:
			CallWith("set_active_model", { { "model", Model } });
			break;

		case 12:
			CallWith(Random(3) ? "undo" : "redo", { { "model", Model } });
			break;

		case 13:
			if (Random(4) == 0)
				CallWith("new_project", { { "discard_changes", true } });
			else
				CallWith("open_project", { { "path", Original }, { "discard_changes", true } });
			break;

		case 14:
		case 15:
			if (Window.List->count())
				Window.List->setCurrentRow(Random(Window.List->count()));
			break;

		case 16:
			Window.Zoom();
			break;

		case 17:
			// With the mouse if there is a page, also with a change in the middle.
			if (!Window.View->GetImage().isNull())
			{
				const QPoint Center = Window.View->rect().center();

				QTest::mousePress(Window.View, Qt::LeftButton, Qt::NoModifier, Center);
				lcDragMouse(Window.View, Center + QPoint(30, 5));

				if (Random(2))
					CallTool("edit_model", [Model, Op = lcWindowAddOp(Random(30), Step)]() { return QJsonObject{ { "model", Model }, { "ops", lcWindowOps(Op) } }; });

				if (Random(2))
					QTest::qWait(Random(200));

				lcDragMouse(Window.View, Center + QPoint(50 + Random(20), 20));
				QTest::mouseRelease(Window.View, Qt::LeftButton, Qt::NoModifier, Center + QPoint(50 + Random(20), 20));
			}
			break;

		case 18:
			Click(Random(2) ? "PageBreak" : "Hidden");
			break;

		case 19:
			for (QCheckBox* Check : Dialog->findChildren<QCheckBox*>())
			{
				if (!Check->property("SubModel").isNull() && Check->isVisibleTo(Dialog) && Check->isEnabled())
				{
					Check->click();
					break;
				}
			}
			break;

		case 20:
			if (Window.Find<QDoubleSpinBox>("Latitude")->isEnabled())
			{
				Window.Type("Latitude", qPrintable(QString::number(Random(80))));

				if (Random(2))
					CallWith("insert_step", { { "model", Model }, { "step", Step } });

				QTest::keyClick(Window.Find<QDoubleSpinBox>("Latitude"), Qt::Key_Return);
			}
			break;

		case 21:
			Window.Find<QSpinBox>("Rows")->setValue(Random(2) + 1);
			break;

		case 22:
			Window.Trigger("Undo");
			break;

		case 23:
			Window.Trigger("Redo");
			break;

		case 24:
			if (Random(2))
			{
				Dialog->close();
				QTRY_VERIFY(!Dialog);
			}
			else
				Window.FindAction("Move Items")->trigger();
			break;

		case 25:
			Window.FindAction("Follow Changes")->trigger();
			break;

		case 26:
			if (Pictures && Window.List->count() && Random(3) == 0)
				Export(Random(2));
			break;
		}

		if (Random(3) == 0)
			QTest::qWait(Random(20));

		if (Random(10) || !Dialog)
			continue;

		// After a quiet moment the window shows the same as a new one.
		Test.Window->FinishInstructionsChanges();

		const lcInstructions Instructions(gApplication->mProject);
		const QByteArray Message = QString("Seed %1, step %2: %3 pages").arg(Seed).arg(StepIndex).arg(Instructions.GetPages().size()).toUtf8();

		const auto IsStepShown = [&]()
		{
			if (Window.List->count() != static_cast<int>(Instructions.GetPages().size()))
				return false;

			const QString Label = Window.GetStep();

			if (!Window.List->count())
				return Label == "No step";

			const std::vector<lcInstructionsStep>& Steps = Instructions.GetPages()[Window.List->currentRow()].Steps;

			return Steps.empty() ? Label == "No step" : std::any_of(Steps.begin(), Steps.end(), [&Label](const lcInstructionsStep& PageStep)
			{
				return Label == QString("Step %1 of %2").arg(PageStep.Step).arg(PageStep.Model->GetFileName());
			});
		};

		QTRY_VERIFY2_WITH_TIMEOUT(IsStepShown(), Message, 10000);

		if (Pictures)
			QTRY_VERIFY2_WITH_TIMEOUT(lcIsPageCurrent(Window), Message, 10000);

		Checks++;
	}

	if (Dialog)
		Dialog->close();

	QTRY_VERIFY(!Dialog);

	const auto Save = [&Test](const char* Name)
	{
		const QString FileName = Test.FilePath(Name);
		QFile File(FileName);

		return Test.Call("save_project", { { "path", FileName }, { "overwrite", true } }).Ok && File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
	};

	const QByteArray Saved = Save("window.mpd");
	QVERIFY(!Saved.isEmpty());
	MCP_VERIFY(Test.Call("open_project", { { "path", Original }, { "discard_changes", true } }));
	QVERIFY(Recorder->Replay());
	const QByteArray Replayed = Save("window.mpd");
	QCOMPARE(QString(Replayed), QString(Saved));

	QStringList Counts;

	for (const auto& [Name, Count] : Accepted)
		Counts.append(QString("%1 %2 (%3 refused)").arg(Name).arg(Count).arg(Refused[Name]));

	qInfo("%d steps, %d checks, %d changes in the window, %d exports, %s", StepCount, Checks, static_cast<int>(Recorder->GetWindowChanges()), Exports, qPrintable(Counts.join(", ")));

	QVERIFY(Recorder->GetWindowChanges() > 0);
	QVERIFY(Checks > 0);
}
