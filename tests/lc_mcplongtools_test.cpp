#include "lc_global.h"
#include "lc_mcplongtools_test.h"
#include "camera.h"
#include "lc_commands.h"
#include "lc_instructions.h"
#include "lc_instructionsdialog.h"
#include "lc_instructionsrenderer.h"
#include "lc_mcpruntime.h"
#include "lc_mcptask.h"
#include "lc_mcptestproject.h"
#include "lc_mcptestthreads.h"
#include "lc_piecedata.h"
#include "lc_rendertestproject.h"
#include "lc_view.h"
#include "piece.h"

static const char gMcpLongModel[] =
	"0 FILE main.ldr\n"
	"0 !LEOCAD CAMERA FOV 30 ZNEAR 25 ZFAR 50000\n"
	"0 !LEOCAD CAMERA POSITION 200 -200 -200 TARGET_POSITION 0 0 0 UP_VECTOR 0 -1 0\n"
	"0 !LEOCAD CAMERA NAME Front\n"
	"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"1 4 0 -48 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"1 4 10 -48 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"1 14 0 -80 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"1 14 0 -500 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"1 16 200 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n"
	"0 FILE sub.ldr\n"
	"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"1 2 0 -16 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"0 FILE other.ldr\n"
	"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"0 FILE gone.ldr\n"
	"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3024.dat\n";

// Calls tools like the transports do it.
struct lcMcpLongWindow : public lcMcpTestWindow
{
	struct lcCall
	{
		lcCall(lcMcpProtocol* Protocol, const QByteArray& Client)
			: Call(std::make_unique<lcMcpCall>(Protocol, Client))
		{
		}

		QJsonObject GetResult() const
		{
			return QJsonDocument::fromJson(Reply).object()["result"].toObject();
		}

		QString GetText() const
		{
			return GetResult()["content"].toArray().at(0).toObject()["text"].toString();
		}

		std::unique_ptr<lcMcpCall> Call;
		QByteArray Reply;
		bool Finished = false;
	};

	std::unique_ptr<lcCall> Start(const char* Name, const QJsonObject& Arguments = QJsonObject(), const QByteArray& Client = "client")
	{
		std::unique_ptr<lcCall> Call = std::make_unique<lcCall>(&Protocol, Client);

		QObject::connect(Call->Call.get(), &lcMcpCall::Finished, Call->Call.get(), [Call = Call.get()](const QByteArray& Reply)
		{
			Call->Reply = Reply;
			Call->Finished = true;
		});

		const QJsonObject Params{ { "name", Name }, { "arguments", Arguments } };
		Call->Call->Start(QJsonDocument(QJsonObject{ { "jsonrpc", "2.0" }, { "id", ++LastId }, { "method", "tools/call" }, { "params", Params } }).toJson());

		return Call;
	}

	static bool Wait(const std::function<bool()>& Condition, int Timeout = 20000)
	{
		QElapsedTimer Timer;
		Timer.start();

		while (!Condition())
		{
			if (Timer.elapsed() > Timeout)
				return false;

			QTest::qWait(1);
		}

		return true;
	}

	QJsonObject GetState()
	{
		return Call("get_project").Data.toObject()["state"].toObject();
	}

	lcMcpToolResult Add()
	{
		return Edit({ QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, -900, 0 } } } });
	}

	lcMcpProtocol Protocol{ &Test.Commands, "1.0", QString() };
	int LastId = 0;
};

static const char gMcpLongBusy[] = "LeoCAD is busy with check_model";

// The answer is the same as before, and all tools that read work until then.
void lcMcpLongToolsTests::McpLongCheckModel()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const lcMcpToolResult Expected = Test.Call("check_model");
	QVERIFY(Expected.Ok);
	QCOMPARE(Expected.Data.toObject()["overlap_count"].toInt(), 1);
	QVERIFY(Expected.Data.toObject()["loose_count"].toInt() > 0);

	lcMcpTestThreads Threads;
	const auto Check = Test.Start("check_model");
	QVERIFY(!Test.Protocol.IsBusy());
	QTest::qWait(50);
	QVERIFY(!Check->Finished);

	const QJsonObject State = Test.GetState();
	QCOMPARE(State["accepts_changes"], QJsonValue(false));
	QCOMPARE(State["reason"], QJsonValue("tool"));
	QCOMPARE(State["tool"].toObject()["name"], QJsonValue("check_model"));
	QVERIFY(State["tool"].toObject()["seconds"].toDouble() > 0.0);
	QVERIFY(State["message"].toString().startsWith(gMcpLongBusy));

	const std::vector<std::pair<const char*, QJsonObject>> Calls
	{
		{ "search_parts", { { "query", "brick" } } }, { "get_part", { { "part", "3001.dat" } } }, { "list_colors", {} }, { "list_models", {} }, { "get_model", {} }, { "get_ldraw", {} }, { "get_parts_list", {} },
		{ "list_connectors", { { "part", "3001.dat" } } }, { "list_part_faces", { { "part", "3001.dat" } } }, { "get_instructions", {} }
	};

	for (const auto& [Name, Arguments] : Calls)
		MCP_VERIFY(Test.Call(Name, Arguments));

	// The others and another check wait for a moment, and then they fail.
	const auto Change = Test.Start("set_active_model", { { "model", "sub.ldr" } });
	const auto Other = Test.Start("check_model", { { "model", "sub.ldr" } }, "other");
	QVERIFY(!Change->Finished && !Other->Finished);
	QVERIFY(Test.Wait([&]() { return Change->Finished && Other->Finished; }, 2000));
	QVERIFY2(Change->GetText().startsWith(gMcpLongBusy), qPrintable(Change->GetText()));
	QVERIFY2(Other->GetText().startsWith(gMcpLongBusy), qPrintable(Other->GetText()));
	MCP_ERROR(Test.Add(), gMcpLongBusy);
	MCP_ERROR(Test.Call("undo"), gMcpLongBusy);
	MCP_ERROR(Test.Call("save_project", { { "path", Test.FilePath("a.mpd") } }), gMcpLongBusy);
	QVERIFY(!Check->Finished);

	Threads.Release();
	QVERIFY(Test.Wait([&]() { return Check->Finished; }));
	QCOMPARE(Check->GetText(), Expected.Text);
	QCOMPARE(Check->GetResult()["structuredContent"].toObject(), Expected.Data.toObject());
	QVERIFY(!Test.GetState().contains("tool"));
	MCP_VERIFY(Test.Add());
}

void lcMcpLongToolsTests::McpLongCheckModelCancel()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	{
		const lcMcpTestThreads Threads;

		for (const bool Notification : { false, true })
		{
			auto Check = Test.Start("check_model");
			const int Id = Test.LastId;
			QTest::qWait(20);
			QVERIFY(Test.GetState().contains("tool"));

			if (Notification)
			{
				lcMcpCall Cancel(&Test.Protocol, "client");
				Cancel.Start(QJsonDocument(QJsonObject{ { "jsonrpc", "2.0" }, { "method", "notifications/cancelled" }, { "params", QJsonObject{ { "requestId", Id } } } }).toJson());
				QVERIFY(Check->Finished);
				QCOMPARE(Check->Reply, QByteArray());
			}
			else
				Check.reset();

			// Nobody waits for the thread.
			QVERIFY(!Test.GetState().contains("tool"));
			MCP_VERIFY(Test.Add());
		}
	}

	// The work of the ones that were canceled is over now.
	MCP_VERIFY(Test.Call("check_model"));
}

void lcMcpLongToolsTests::McpLongCheckModelChanges_data()
{
	QTest::addColumn<QString>("Error");

	QTest::newRow("piece") << "The model was changed in LeoCAD";
	QTest::newRow("submodel") << "The model was changed in LeoCAD";
	QTest::newRow("other") << QString();
	QTest::newRow("camera") << QString();
	QTest::newRow("selection") << QString();
	QTest::newRow("undone") << "The model was changed in LeoCAD";
	QTest::newRow("removed") << "The model was removed from the project";
	QTest::newRow("closed") << "The project was closed";
}

// What the user can do in the window while the check runs.
void lcMcpLongToolsTests::McpLongCheckModelChanges()
{
	QFETCH(QString, Error);

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const QByteArray Tag = QTest::currentDataTag();
	Project* const CurrentProject = lcGetActiveProject();
	const auto RemovePiece = [](lcModel* Model)
	{
		Model->SetSelectionAndFocusAction({ Model->GetPieces()[0].get() }, nullptr, 0, lcSelectionMode::Single);
		Model->DeleteSelectedObjects();
	};

	lcMcpTestThreads Threads;
	const auto Check = Test.Start("check_model", { { "model", Tag == "removed" ? "gone.ldr" : "main.ldr" } });
	QTest::qWait(20);

	if (Tag == "piece")
		RemovePiece(Test.GetModel());
	else if (Tag == "submodel")
		RemovePiece(CurrentProject->GetModel("sub.ldr"));
	else if (Tag == "other")
		RemovePiece(CurrentProject->GetModel("other.ldr"));
	else if (Tag == "camera")
	{
		Test.GetModel()->SetSelectionAndFocusAction({ Test.GetModel()->GetCameras()[0].get() }, nullptr, 0, lcSelectionMode::Single);
		Test.GetModel()->DeleteSelectedObjects();
	}
	else if (Tag == "selection")
		Test.GetModel()->SetSelectionAndFocusAction({ Test.GetModel()->GetPieces()[0].get() }, nullptr, 0, lcSelectionMode::Single);
	else if (Tag == "undone")
	{
		RemovePiece(Test.GetModel());
		Test.GetModel()->UndoAction();
	}
	else if (Tag == "removed")
	{
		// Only the dialog with the submodels can remove one.
		const Project Other;
		emit gApplication->GetProjectNotifier()->ModelsChanged(&Other);
	}
	else
		gApplication->SetProject(gApplication->CreateProject());

	QTest::qWait(20);
	QCOMPARE(Check->Finished, !Error.isEmpty());
	QCOMPARE(Test.GetState().contains("tool"), Error.isEmpty());
	Threads.Release();
	QVERIFY(Test.Wait([&]() { return Check->Finished; }));

	if (Error.isEmpty())
	{
		QVERIFY(!Check->GetResult()["isError"].toBool());
		QVERIFY(Check->GetText().contains("Overlapping pairs: 1"));
	}
	else
		QVERIFY2(Check->GetText().startsWith(Error), qPrintable(Check->GetText()));
}

// Calls that are sent at the same time work if the first one is fast.
void lcMcpLongToolsTests::McpLongCheckModelTwice()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const auto First = Test.Start("check_model");
	const auto Second = Test.Start("check_model", { { "model", "sub.ldr" } });
	const auto Third = Test.Start("edit_model", { { "ops", QJsonArray{ QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, -900, 0 } } } } } });

	QVERIFY(Test.Wait([&]() { return First->Finished && Second->Finished && Third->Finished; }));

	for (const auto* Call : { &First, &Second, &Third })
		QVERIFY2(!(*Call)->GetResult()["isError"].toBool(), qPrintable((*Call)->GetText()));
}

void lcMcpLongToolsTests::McpLongToolInWindow()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const lcMcpTestThreads Threads;
	QToolButton* const Button = Test.Window->findChild<QToolButton*>("mcpCancel");
	QVERIFY(Button);
	QVERIFY(Button->isHidden());

	auto Check = Test.Start("check_model");
	QTest::qWait(50);
	QVERIFY(Button->isHidden());
	QVERIFY(Test.Wait([&]() { return !Button->isHidden(); }, 3000));
	QVERIFY(!Check->Finished);
	Button->click();
	QVERIFY(Check->Finished);
	QVERIFY2(Check->GetText().contains("The user canceled this"), qPrintable(Check->GetText()));
	QVERIFY(Button->isHidden());

	// It's also gone with the client.
	Check = Test.Start("check_model");
	QVERIFY(Test.Wait([&]() { return !Button->isHidden(); }, 3000));
	Check.reset();
	QVERIFY(Button->isHidden());
}

// The window can be used until the parts are there.
void lcMcpLongToolsTests::McpLongToolLoading()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	Test.GetModel()->WaitForAssets();
	lcPieceData* const PieceData = Test.GetModel()->GetPieces()[0]->mPieceData.Get();
	const lcAssetState State = PieceData->GetAssetState();
	const auto Restore = qScopeGuard([&]() { PieceData->SetAssetState(State); });

	PieceData->SetAssetState(lcAssetState::Loading);
	const auto Check = Test.Start("check_model");
	QTest::qWait(100);
	QVERIFY(!Check->Finished);
	QVERIFY(Test.GetState().contains("tool"));
	PieceData->SetAssetState(State);
	QVERIFY(Test.Wait([&]() { return Check->Finished; }));
	QVERIFY2(!Check->GetResult()["isError"].toBool(), qPrintable(Check->GetText()));
}

// The steps of the pieces of the first model, and what it can undo.
static QString lcGetLongSteps(lcMcpLongWindow& Test)
{
	const lcModel* const Model = lcGetActiveProject()->GetModels()[0].get();
	QStringList Steps;

	for (const QJsonValue Piece : Test.GetPieces({ { "model", "main.ldr" } }))
		Steps.append(QString("%1:%2").arg(QString::number(Piece.toObject()["id"].toInt()), QString::number(Piece.toObject()["step"].toInt())));

	Steps.sort();
	Steps.append(Model->CanUndo() ? Model->GetUndoDescription() : QString("nothing"));

	return Steps.join(' ');
}

// Qt converts large pictures on the threads of the global pool and waits for them. On a computer with one core there is only one.
void lcMcpLongToolsTests::McpLongToolThreads()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	QThreadPool* const Pool = QThreadPool::globalInstance();
	const int PreviousCount = Pool->maxThreadCount();
	QVERIFY(Pool->waitForDone(10000));
	Pool->setMaxThreadCount(1);

	QSemaphore Started, Release;
	lcMcpModelWork Work;
	Work.Read = [&Started, &Release](const std::shared_ptr<const std::atomic<bool>>&) { return [&Started, &Release]() { Started.release(); Release.acquire(); }; };
	Work.GetResult = []() { return lcMcpToolResult::Success(QString()); };
	Work.RunGuarded = [](const std::function<lcMcpToolResult()>& Function) { return Function(); };

	lcMcpModelTask Task(Test.GetModel(), "test", Work);
	bool Finished = false;
	connect(&Task, &lcMcpTask::Finished, &Task, [&Finished]() { Finished = true; });
	Task.Start();

	const bool Running = Test.Wait([&Started]() { return Started.available() > 0; });
	const int ActiveCount = Pool->activeThreadCount();

	Release.release();
	QVERIFY(Test.Wait([&Finished]() { return Finished; }));
	Pool->setMaxThreadCount(PreviousCount);
	QVERIFY(Running);
	QCOMPARE(ActiveCount, 0);
}

void lcMcpLongToolsTests::McpLongSuggestSteps()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const QJsonObject Arguments{ { "apply", true }, { "max_per_step", 1 } };
	const QString Before = lcGetLongSteps(Test);
	const lcMcpToolResult Expected = Test.Call("suggest_steps", Arguments);
	QVERIFY(Expected.Ok);
	const QString After = lcGetLongSteps(Test);
	QVERIFY(Before != After);
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(lcGetLongSteps(Test), Before);

	lcMcpTestThreads Threads;
	const auto Suggest = Test.Start("suggest_steps", Arguments);
	QTest::qWait(50);
	QVERIFY(!Suggest->Finished);
	QCOMPARE(Test.GetState()["tool"].toObject()["name"], QJsonValue("suggest_steps"));
	QCOMPARE(lcGetLongSteps(Test), Before);
	QTest::qWait(500);
	MCP_ERROR(Test.Add(), "LeoCAD is busy with suggest_steps");

	// Another model can be changed in the window, and this one can be looked at.
	lcGetActiveProject()->SetActiveModel(1, true);

	Threads.Release();
	QVERIFY(Test.Wait([&]() { return Suggest->Finished; }));
	QCOMPARE(Suggest->GetText(), Expected.Text);
	QCOMPARE(Suggest->GetResult()["structuredContent"].toObject(), Expected.Data.toObject());
	QCOMPARE(lcGetLongSteps(Test), After);
	MCP_VERIFY(Test.Call("undo", { { "model", "main.ldr" } }));
	QCOMPARE(lcGetLongSteps(Test), Before);
}

void lcMcpLongToolsTests::McpLongSuggestStepsCancel()
{
	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const QString Before = lcGetLongSteps(Test);

	{
		const lcMcpTestThreads Threads;
		auto Suggest = Test.Start("suggest_steps", { { "apply", true } });
		QTest::qWait(50);
		QVERIFY(Test.GetState().contains("tool"));
		Suggest.reset();
		QVERIFY(!Test.GetState().contains("tool"));
	}

	QTest::qWait(50);
	QCOMPARE(lcGetLongSteps(Test), Before);
}

void lcMcpLongToolsTests::McpLongSuggestStepsChanges_data()
{
	QTest::addColumn<bool>("Apply");
	QTest::addColumn<QString>("Error");

	QTest::newRow("piece") << true << "The model was changed in LeoCAD";
	QTest::newRow("step") << true << "The model was changed in LeoCAD";
	QTest::newRow("step, only reads") << false << "The model was changed in LeoCAD";
	QTest::newRow("selection") << true << QString();
	QTest::newRow("dialog") << true << "The suggested steps weren't applied, nothing was changed.";
	QTest::newRow("dialog, only reads") << false << QString();
}

void lcMcpLongToolsTests::McpLongSuggestStepsChanges()
{
	QFETCH(bool, Apply);
	QFETCH(QString, Error);

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(gMcpLongModel));

	const QByteArray Tag = QTest::currentDataTag();
	lcModel* const Model = Test.GetModel();
	QDialog Dialog;
	lcMcpTestThreads Threads;
	const auto Suggest = Test.Start("suggest_steps", { { "apply", Apply } });
	QTest::qWait(20);

	if (Tag.startsWith("dialog"))
	{
		Dialog.setModal(true);
		Dialog.show();
	}
	else
	{
		Model->SetSelectionAndFocusAction({ Model->GetPieces()[0].get() }, nullptr, 0, lcSelectionMode::Single);

		if (Tag == "piece")
			Model->DeleteSelectedObjects();
		else if (Tag != "selection")
			Model->InsertStepAction(1);
	}

	QTest::qWait(20);
	const QString Before = lcGetLongSteps(Test);
	Threads.Release();
	QVERIFY(Test.Wait([&]() { return Suggest->Finished; }));
	QVERIFY2(Suggest->GetText().contains(Error), qPrintable(Suggest->GetText()));
	QCOMPARE(Suggest->GetResult()["isError"].toBool(), !Error.isEmpty());
	QCOMPARE(lcGetLongSteps(Test) != Before, Apply && Error.isEmpty());
}

// Loads files with a protocol that looks at its connections all the time.
struct lcMcpLongLoad : public lcMcpLongWindow
{
	struct lcCommands : public lcMcpCommands
	{
		lcCommands()
		{
			mPollDelay = 0;
			mPollInterval = 0;
		}
	};

	bool Prepare(const QByteArray& Tool)
	{
		QFile File(FilePath("large.mpd"));
		const auto MakeModel = [](const char* ModelName, int Color)
		{
			return QByteArray("0 FILE ") + ModelName + "\n" + QByteArray("1 " + QByteArray::number(Color) + " 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n").repeated(600);
		};
		const QByteArray Text = MakeModel("sub.ldr", 1) + MakeModel("new.ldr", 2) + MakeModel("last.ldr", 3);

		if (!Load(gMcpLongModel) || !File.open(QIODevice::WriteOnly) || File.write(Text) != Text.size())
			return false;

		Name = Tool;
		Arguments = Tool == "put_model" ? QJsonObject{ { "name", "sub.ldr" }, { "ldraw", QString::fromLatin1(MakeModel("sub.ldr", 1)) } } : QJsonObject{ { "path", File.fileName() } };

		Arguments[Tool == "open_project" ? "discard_changes" : "replace"] = true;

		return true;
	}

	QByteArray Handle(const QByteArray& Method, const QJsonObject& Params)
	{
		return LoadProtocol.HandlePolledBytes(QJsonDocument(QJsonObject{ { "jsonrpc", "2.0" }, { "id", "polled" }, { "method", QString::fromLatin1(Method) }, { "params", Params } }).toJson(), "other");
	}

	// Returns nothing if there was no reply.
	std::optional<QJsonObject> Run()
	{
		std::optional<QJsonObject> Result;
		Current = std::make_unique<lcMcpCall>(&LoadProtocol, "client");

		QObject::connect(Current.get(), &lcMcpCall::Finished, Current.get(), [&Result](const QByteArray& Reply)
		{
			if (!Reply.isEmpty())
				Result = QJsonDocument::fromJson(Reply).object()["result"].toObject();
		});

		Current->Start(QJsonDocument(QJsonObject{ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/call" }, { "params", QJsonObject{ { "name", QString::fromLatin1(Name) }, { "arguments", Arguments } } } }).toJson());
		Current.reset();

		return Result;
	}

	lcCommands Commands;
	lcMcpProtocol LoadProtocol{ &Commands, "1.0", QString() };
	std::unique_ptr<lcMcpCall> Current;
	QByteArray Name;
	QJsonObject Arguments;
};

void lcMcpLongToolsTests::McpLongLoad_data()
{
	QTest::addColumn<QByteArray>("Tool");

	for (const char* const Tool : { "open_project", "import_models", "put_model" })
		QTest::newRow(Tool) << QByteArray(Tool);
}

// The window can't be used while a file is loaded, but clients can find out that LeoCAD is busy.
void lcMcpLongToolsTests::McpLongLoad()
{
	QFETCH(QByteArray, Tool);

	lcMcpLongLoad Test;
	QVERIFY(Test.Prepare(Tool));

	int Count = 0;
	QStringList Errors;
	const auto Check = [&Errors](const QByteArray& Reply, const QByteArray& Text)
	{
		if (!Reply.contains(Text))
			Errors.append(QString::fromUtf8(Reply));
	};

	connect(&Test.LoadProtocol, &lcMcpProtocol::Polled, this, [&]()
	{
		Count++;
		Check(Test.Handle("ping", QJsonObject()), "\"result\":{}");
		Check(Test.Handle("tools/list", QJsonObject()), "check_model");
		Check(Test.Handle("tools/call", { { "name", "get_project" }, { "arguments", QJsonObject() } }), "\"tool\":{\"name\":\"" + Tool + "\"");

		for (const char* const Other : { "get_model", "edit_model", "check_model", "open_project" })
			Check(Test.Handle("tools/call", { { "name", Other }, { "arguments", QJsonObject() } }), "LeoCAD is busy with " + Tool);
	});

	const std::optional<QJsonObject> Result = Test.Run();
	QVERIFY(Result);
	QVERIFY2(!(*Result)["isError"].toBool(), qPrintable(QJsonDocument(*Result).toJson()));
	QVERIFY2(Errors.isEmpty(), qPrintable(Errors.join('\n')));
	QVERIFY2(Count >= 2, qPrintable(QString::number(Count)));
	QCOMPARE(lcGetActiveProject()->GetModel("sub.ldr")->GetPieces().size(), size_t(600));
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(Tool == "open_project" ? 3 : Tool == "import_models" ? 6 : 4));
}

void lcMcpLongToolsTests::McpLongLoadCancel_data()
{
	McpLongLoad_data();
}

// Stops at each of the places where this is possible.
void lcMcpLongToolsTests::McpLongLoadCancel()
{
	QFETCH(QByteArray, Tool);

	lcMcpLongLoad Test;
	QVERIFY(Test.Prepare(Tool));
	MCP_VERIFY(Test.Add());

	Project* const CurrentProject = lcGetActiveProject();
	const auto GetState = [&]()
	{
		QString State = Test.Call("get_project").Text + Test.Call("list_models").Text;

		for (const std::unique_ptr<lcModel>& Model : CurrentProject->GetModels())
			State += Test.GetLDraw({ { "model", Model->GetFileName() } }) + (Model->CanUndo() ? Model->GetUndoDescription() : QString("nothing"));

		return State;
	};
	const QString Before = GetState();
	int Count = 0;
	int StopCount = 0;

	connect(&Test.LoadProtocol, &lcMcpProtocol::Polled, this, [&]()
	{
		if (++Count != StopCount)
			return;

		// By a notification or by a connection that was closed.
		if (StopCount % 2)
			Test.LoadProtocol.HandlePolledBytes("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":1}}", "client");
		else
			Test.Current.reset();
	});

	for (StopCount = 1; StopCount < 100; StopCount++)
	{
		Count = 0;

		const std::optional<QJsonObject> Result = Test.Run();

		if (Count < StopCount)
		{
			QVERIFY(Result);
			QVERIFY(!(*Result)["isError"].toBool());
			break;
		}

		QVERIFY(!Result);
		QCOMPARE(Count, StopCount);
		QCOMPARE(lcGetActiveProject(), CurrentProject);
		QCOMPARE(GetState(), Before);
	}

	QVERIFY2(StopCount > 2 && StopCount < 100, qPrintable(QString::number(StopCount)));
	QCOMPARE(lcGetActiveProject()->GetModel("sub.ldr")->GetPieces().size(), size_t(600));
}

// A step with one brick for each page.
static QByteArray lcMakeLongPages(int Count)
{
	QByteArray Text = "0 FILE main.ldr\n0 !LEOCAD INSTRUCTIONS PAGE SIZE 210 297 MARGINS 10 10 10 10 ROWS 1 COLUMNS 1 DIRECTION HORIZONTAL\n";

	for (int Step = 0; Step < Count; Step++)
		Text += "1 " + QByteArray::number(Step % 15) + ' ' + QByteArray::number(Step % 3 * 80) + ' ' + QByteArray::number(Step / 3 * -24) + " 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 STEP\n";

	return Text + "0 FILE other.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";
}

static std::map<QString, QByteArray> lcReadLongFolder(const QString& Path)
{
	std::map<QString, QByteArray> Files;

	for (const QFileInfo& Info : QDir(Path).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
	{
		QFile File(Info.filePath());
		Files[Info.fileName()] = Info.isFile() && File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
	}

	return Files;
}

void lcMcpLongToolsTests::McpLongExport_data()
{
	QTest::addColumn<QString>("Format");

	QTest::newRow("pdf") << "pdf";
	QTest::newRow("png") << "png";
}

// The files are the same as the ones that are made at once, whatever is drawn in between.
void lcMcpLongToolsTests::McpLongExport()
{
	LC_TEST_NEEDS_PICTURES();

	QFETCH(QString, Format);

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(lcMakeLongPages(12)));

	QTemporaryDir Expected, Actual;
	const auto GetArguments = [&Format](const QTemporaryDir& Folder) { return QJsonObject{ { "format", Format }, { "path", Folder.filePath("house." + Format) }, { "dpi", 72 } }; };
	const lcMcpToolResult Result = Test.Call("export_instructions", GetArguments(Expected));
	MCP_VERIFY(Result);
	const int PageCount = Result.Data.toObject()["pages"].toInt();
	QVERIFY(PageCount >= 12);

	// This window draws the pages too.
	Test.Window->HandleCommand(LC_FILE_INSTRUCTIONS);
	lcInstructionsDialog* const Dialog = Test.Window->GetInstructionsWindow();
	QVERIFY(Dialog);

	const auto Export = Test.Start("export_instructions", GetArguments(Actual));
	std::set<int> Done;
	QString Error;
	int Count = 0;

	QVERIFY(Test.Wait([&]()
	{
		if (Export->Finished)
			return true;

		const QJsonObject Tool = Test.GetState()["tool"].toObject();

		if (Tool["name"] == QJsonValue("export_instructions") && Tool["total"].toInt() == PageCount)
			Done.insert(Tool["done"].toInt());

		// These use the same context and other steps of the same model.
		const lcMcpToolResult Snapshot = Test.Call("get_snapshot", { { "width", 100 + Count % 7 }, { "height", 80 }, { "step", 1 + Count % 12 }, { "model", "main.ldr" } });
		const lcMcpToolResult Page = Test.Call("get_instructions_page", { { "page", 1 + Count % PageCount }, { "width", 200 } });
		const lcMcpToolResult Other = Test.Call("check_model");

		if (!Snapshot.Ok || !Page.Ok || !Other.Text.startsWith("LeoCAD is busy with export_instructions"))
			Error = Snapshot.Text + Page.Text + Other.Text;

		// The user looks at another step, another model, and the parts.
		if (Count % 3 == 0)
			Test.GetModel()->SetCurrentStep(1 + Count % 12, true);
		else if (Count % 3 == 1)
			lcGetActiveProject()->SetActiveModel(Count % 2, true);
		else
		{
			Test.Window->grab();
			Dialog->grab();
		}

		Count++;

		return !Error.isEmpty();
	}, 60000));

	QVERIFY2(Error.isEmpty(), qPrintable(Error));
	QVERIFY2(!Export->GetResult()["isError"].toBool(), qPrintable(Export->GetText()));
	QVERIFY2(Done.size() > 5, qPrintable(QString::number(Done.size())));
	QCOMPARE(Export->GetResult()["structuredContent"].toObject()["pages"].toInt(), PageCount);

	std::map<QString, QByteArray> ExpectedFiles = lcReadLongFolder(Expected.path()), ActualFiles = lcReadLongFolder(Actual.path());
	QCOMPARE(ActualFiles.size(), Format == "pdf" ? size_t(1) : static_cast<size_t>(PageCount));

	for (auto& [Name, Data] : ExpectedFiles)
	{
		// These have the time and a random number.
		for (QByteArray* const File : { &Data, &ActualFiles[Name] })
			for (const char* const Pattern : { "D:[0-9]{14}[-+Z0-9']*", "[0-9-]{10}T[0-9:]{8}[-+Z0-9:]*", "/ID \\[[^\\]]*\\]", "uuid:[-0-9a-f]*" })
				*File = QString::fromLatin1(File->constData(), File->size()).remove(QRegularExpression(Pattern)).toLatin1();

		QCOMPARE(ActualFiles[Name].size(), Data.size());

		const auto Difference = std::mismatch(Data.begin(), Data.end(), ActualFiles[Name].begin());
		const int Position = static_cast<int>(Difference.first - Data.begin());
		QVERIFY2(Difference.first == Data.end(), qPrintable(QString("%1 at %2: '%3' and not '%4'").arg(Name, QString::number(Position), QString::fromLatin1(ActualFiles[Name].mid(qMax(Position - 60, 0), 120).toPercentEncoding()), QString::fromLatin1(Data.mid(qMax(Position - 60, 0), 120).toPercentEncoding()))));
	}
}

void lcMcpLongToolsTests::McpLongExportCancel_data()
{
	McpLongExport_data();
}

// Whatever was in the folder is still there, and nothing else.
void lcMcpLongToolsTests::McpLongExportCancel()
{
	LC_TEST_NEEDS_PICTURES();

	QFETCH(QString, Format);

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(lcMakeLongPages(4)));

	QTemporaryDir Folder;
	const QJsonObject Arguments{ { "format", Format }, { "path", Folder.filePath("house." + Format) }, { "dpi", 72 }, { "overwrite", true } };

	for (const QString& Name : { QString("house.pdf"), QString("house-002.png") })
	{
		QFile File(Folder.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly) && File.write("old") == 3);
	}

	const std::map<QString, QByteArray> Before = lcReadLongFolder(Folder.path());

	for (int Page = 0; Page < 4; Page++)
	{
		auto Export = Test.Start("export_instructions", Arguments);
		QVERIFY(Test.Wait([&]() { return Test.GetState()["tool"].toObject()["done"].toInt() == Page; }));
		QVERIFY(!Export->Finished);
		Export.reset();
		QVERIFY(lcReadLongFolder(Folder.path()) == Before);
		QVERIFY(!Test.GetState().contains("tool"));
	}

	MCP_VERIFY(Test.Add());
}

void lcMcpLongToolsTests::McpLongExportChanges_data()
{
	QTest::addColumn<bool>("Stops");

	QTest::newRow("piece") << true;
	QTest::newRow("other model") << true;
	QTest::newRow("instructions") << true;
	QTest::newRow("closed") << true;
	QTest::newRow("selection") << false;
	QTest::newRow("drag") << true;
	QTest::newRow("canceled drag") << true; // It also counts as a change.
	QTest::newRow("window exports") << false;
}

// What the user can do in the window while the pages are drawn.
void lcMcpLongToolsTests::McpLongExportChanges()
{
	LC_TEST_NEEDS_PICTURES();

	QFETCH(bool, Stops);

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(lcMakeLongPages(6)));

	const QByteArray Tag = QTest::currentDataTag();
	lcModel* const Model = Test.GetModel();
	lcView* const View = Test.Window->GetActiveView();
	QTemporaryDir Folder;
	const auto Export = Test.Start("export_instructions", { { "format", "png" }, { "path", Folder.filePath("house.png") }, { "dpi", 72 } });
	const auto GetDone = [&Test]() { return Test.GetState()["tool"].toObject()["done"].toInt(); };

	QVERIFY(Test.Wait([&]() { return GetDone() == 2; }));

	if (Tag == "closed")
		gApplication->SetProject(gApplication->CreateProject());
	else if (Tag == "window exports")
	{
		const lcMcpProjectUse Use("Export");
		QTest::qWait(300);
		QCOMPARE(GetDone(), 2);
	}
	else if (Tag == "instructions")
	{
		lcInstructionsModelData Data = Model->GetInstructionsData();
		Data.mSettings.Rows = 2;
		Model->SetInstructionsDataAction(Data, "Rows");
	}
	else
	{
		lcModel* const ChangedModel = Tag == "other model" ? lcGetActiveProject()->GetModel("other.ldr") : Model;
		ChangedModel->SetSelectionAndFocusAction({ ChangedModel->GetPieces()[0].get() }, nullptr, 0, lcSelectionMode::Single);

		if (Tag == "piece" || Tag == "other model")
			ChangedModel->DeleteSelectedObjects();
		else if (Tag.endsWith("drag"))
		{
			// No page is drawn with a piece that is being moved.
			QVERIFY(Model->BeginMouseTool(lcTool::Move, View));
			Model->UpdateMoveTool(lcVector3(200.0f, 0.0f, 0.0f), false, false, false);
			const int Done = GetDone();
			QTest::qWait(300);
			QVERIFY(!Export->Finished);
			QCOMPARE(GetDone(), Done);
			Model->EndMouseTool(lcTool::Move, View, Tag == "drag");
		}
	}

	QVERIFY(Test.Wait([&]() { return Export->Finished; }));
	QVERIFY2(Export->GetResult()["isError"].toBool() == Stops, qPrintable(Export->GetText()));
	QCOMPARE(lcReadLongFolder(Folder.path()).size(), size_t(Stops ? 0 : 7));

	if (Stops)
		QVERIFY2(Export->GetText().startsWith("The project was changed in LeoCAD before export_instructions was done"), qPrintable(Export->GetText()));
}

void lcMcpLongToolsTests::McpLongExportAnswers_data()
{
	QTest::addColumn<int>("Delay");

	QTest::newRow("fast") << 0;
	QTest::newRow("slow") << 30; // The window needs this long to draw itself.
}

// A message takes several turns of the event loop, for the connection, the request and the reply. They don't wait for a page each.
void lcMcpLongToolsTests::McpLongExportAnswers()
{
	LC_TEST_NEEDS_PICTURES();

	QFETCH(int, Delay);

	constexpr int TurnCount = 8;

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(lcMakeLongPages(40)));

	QTemporaryDir Folder;
	const auto Export = Test.Start("export_instructions", { { "format", "png" }, { "path", Folder.filePath("house.png") }, { "dpi", 72 } });
	const auto GetDone = [&Test]() { return Test.GetState()["tool"].toObject()["done"].toInt(); };

	QVERIFY(Test.Wait([&]() { return GetDone() == 2; }));

	QEventLoop Loop;
	int Turn = 0;
	const std::function<void()> Continue = [&]()
	{
		QThread::msleep(Delay);

		if (++Turn == TurnCount)
			Loop.quit();
		else
			QTimer::singleShot(0, &Loop, Continue);
	};

	Continue();
	Loop.exec();

	QVERIFY(!Export->Finished);
	QVERIFY2(GetDone() <= 4, qPrintable(QString::number(GetDone())));
}

// The limit is for the work, a user who drags something for minutes doesn't end the export.
void lcMcpLongToolsTests::McpLongExportTime()
{
	LC_TEST_NEEDS_PICTURES();

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(lcMakeLongPages(3)));

	QTemporaryDir Folder;
	const lcInstructions Instructions(lcGetActiveProject());
	lcInstructionsRenderer Renderer(Instructions);
	lcInstructionsExportOptions Options;
	Options.Dpi = 72;
	Options.LastPage = 3;
	Options.MaxTime = 3000;
	lcInstructionsExport Export(Renderer, lcInstructionsExport::lcFormat::Png, Folder.filePath("house.png"), Options);

	QVERIFY(Export.Start());
	QVERIFY(Export.Continue());
	QTest::qWait(3100);

	while (!Export.IsFinished())
	{
		const lcResult<void> Result = Export.Continue();
		QVERIFY2(Result, Result ? "" : qPrintable(Result.error()));
	}

	QCOMPARE(QDir(Folder.path()).entryList(QDir::Files), QStringList({ "house-001.png", "house-002.png", "house-003.png" }));
}

void lcMcpLongToolsTests::McpQuestionAnswers_data()
{
	QTest::addColumn<QString>("Type");
	QTest::addColumn<int>("Button");
	QTest::addColumn<QString>("Close");
	QTest::addColumn<QString>("Meanwhile");

	const std::vector<std::pair<QString, std::vector<QMessageBox::StandardButton>>> Types
	{
		{ "unsaved", { QMessageBox::Discard, QMessageBox::No, QMessageBox::Save } },
		{ "saved", { QMessageBox::Yes, QMessageBox::No } },
		{ "recovery", { QMessageBox::Open, QMessageBox::Discard, QMessageBox::Cancel } }
	};

	const std::map<QMessageBox::StandardButton, QString> Names
	{
		{ QMessageBox::Discard, "discard" }, { QMessageBox::No, "no" }, { QMessageBox::Save, "save" }, { QMessageBox::Yes, "yes" }, { QMessageBox::Open, "open" }, { QMessageBox::Cancel, "cancel" }
	};

	for (const auto& [Type, Buttons] : Types)
	{
		for (const QString& Meanwhile : { QString("nothing"), QString("export"), QString("suggest"), QString("replaced before"), QString("replaced after"), QString("answered twice") })
		{
			for (const QMessageBox::StandardButton Button : Buttons)
				QTest::newRow(qPrintable(QString("%1, %2, %3").arg(Type, Names.at(Button), Meanwhile))) << Type << static_cast<int>(Button) << QString() << Meanwhile;

			// The last button is also the answer of these.
			for (const QString& Close : { QString("escape"), QString("window") })
				QTest::newRow(qPrintable(QString("%1, %2, %3").arg(Type, Close, Meanwhile))) << Type << static_cast<int>(Type == "recovery" ? QMessageBox::Cancel : QMessageBox::No) << Close << Meanwhile;
		}
	}
}

// What the answers of the questions that don't block do, whatever a client or the project does at that time.
void lcMcpLongToolsTests::McpQuestionAnswers()
{
	QFETCH(QString, Type);
	QFETCH(int, Button);
	QFETCH(QString, Close);
	QFETCH(QString, Meanwhile);

	std::unique_ptr<lcRenderTestScope> Scope;

	if (Meanwhile == "export")
	{
		if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
			QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

		Scope = std::make_unique<lcRenderTestScope>();
		QVERIFY(Scope->Valid);
	}

	const bool NativeDialogs = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	const auto Restore = qScopeGuard([NativeDialogs]() { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, NativeDialogs); });

	const QByteArray OtherText("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	const bool Recovery = Type == "recovery";
	const bool Loads = Button == QMessageBox::Yes || Button == QMessageBox::Open || (Button == QMessageBox::Discard && !Recovery);
	const bool Saves = Button == QMessageBox::Save;

	lcMcpLongWindow Test;
	QVERIFY(Test.Load(lcMakeLongPages(6)));
	lcGetActiveProject()->UpdateFileWatcher();

	const QString FileName = lcGetActiveProject()->GetFileName();
	const QString CopyFileName = Test.FilePath("copy.mpd");
	const QDir RecoveryFolder(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
	const auto RemoveRecovery = qScopeGuard([&]()
	{
		if (Recovery)
			for (const QString& Name : RecoveryFolder.entryList({ "mcp-recovery-20260101-000000-*.mpd" }, QDir::Files))
				QFile::remove(RecoveryFolder.filePath(Name));
	});

	if (Type == "unsaved")
		MCP_VERIFY(Test.Add());

	if (Recovery)
	{
		if (!lcApplication::GetMcpRecoveryFiles().isEmpty())
			QSKIP("There are files of another program.");

		QVERIFY(RecoveryFolder.mkpath("."));
		QVERIFY(lcMcpReplaceFile(RecoveryFolder.filePath("mcp-recovery-20260101-000000-1.mpd"), OtherText));
		gApplication->OfferMcpRecovery();
	}
	else
		QVERIFY(lcMcpReplaceFile(FileName, OtherText));

	QTRY_COMPARE(lcMcpGetQuestions().size(), 1);

	const QPointer<QMessageBox> Question = lcMcpGetQuestions().first();
	size_t PieceCount = Test.GetModel()->GetPieces().size();
	std::unique_ptr<lcMcpTestThreads> Threads;
	std::unique_ptr<lcMcpLongWindow::lcCall> Tool;

	if (Meanwhile == "export")
	{
		Tool = Test.Start("export_instructions", { { "format", "pdf" }, { "path", Test.FilePath("house.pdf") }, { "dpi", 72 } });
		QVERIFY(Test.Wait([&]() { return Test.GetState()["tool"].toObject()["done"].toInt() == 2; }));
	}
	else if (Meanwhile == "suggest")
	{
		Threads = std::make_unique<lcMcpTestThreads>();
		Tool = Test.Start("suggest_steps", { { "apply", true } });
		QTest::qWait(50);
		QVERIFY(!Tool->Finished);
	}
	else if (Meanwhile == "replaced before")
	{
		MCP_VERIFY(Test.Call("new_project", { { "discard_changes", true } }));
		PieceCount = 0;

		if (!Recovery)
		{
			// The question is about a project that is gone.
			QTRY_VERIFY(!Question);
			QTest::qWait(300);
			QVERIFY(lcMcpGetQuestions().isEmpty());
			QCOMPARE(Test.GetModel()->GetPieces().size(), size_t(0));
			return;
		}
	}

	// The user chooses a file when the tool is done.
	int FileDialogCount = 0;
	QPointer<QFileDialog> AcceptedDialog;
	QTimer Responder;

	connect(&Responder, &QTimer::timeout, &Responder, [&]()
	{
		QMessageBox* const ReplaceQuestion = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());

		// The dialog of Qt can select the old file again while it's still reading the folder.
		if (ReplaceQuestion && qobject_cast<QFileDialog*>(ReplaceQuestion->parentWidget()))
		{
			FileDialogCount--;
			AcceptedDialog = nullptr;
			ReplaceQuestion->reject();
			return;
		}

		QFileDialog* const FileDialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());

		if (!FileDialog || FileDialog == AcceptedDialog)
			return;

		if (Threads)
			Threads->Release();

		QLineEdit* const Edit = FileDialog->findChild<QLineEdit*>("fileNameEdit");

		if ((Tool && !Tool->Finished) || !Edit)
			return;

		FileDialogCount++;
		AcceptedDialog = FileDialog;
		FileDialog->selectFile(CopyFileName);
		Edit->setText(CopyFileName);
		QMetaObject::invokeMethod(FileDialog, "accept", Qt::QueuedConnection);
	});

	Responder.start(10);

	bool Pressing = false;
	const auto Press = [&]()
	{
		if (Close == "escape")
			QTest::keyClick(Question, Qt::Key_Escape);
		else if (Close == "window")
			Question->close();
		else
			Question->button(static_cast<QMessageBox::StandardButton>(Button))->click();
	};

	// The function returns before anything happens, so that no dialog runs the events while the box is in use.
	QTimer::singleShot(0, Question, [&]()
	{
		Pressing = true;
		Press();

		if (Meanwhile == "answered twice")
			Press();

		if (Meanwhile == "replaced after")
		{
			gApplication->SetProject(gApplication->CreateProject());
			PieceCount = 0;
		}

		Pressing = false;
	});

	QTRY_VERIFY(!Question);
	QVERIFY(!Pressing);
	QTRY_VERIFY(!QApplication::activeModalWidget());

	if (Threads && !Saves)
	{
		QTest::qWait(20);
		Threads->Release();
	}

	QVERIFY(Test.Wait([&]() { return !Tool || Tool->Finished; }));
	QTest::qWait(20);
	QVERIFY(!QApplication::activeModalWidget());
	QVERIFY(lcMcpGetQuestions().isEmpty());

	const bool Ignored = Meanwhile == "replaced after" && !Recovery;

	QCOMPARE(FileDialogCount, Saves && !Ignored ? 1 : 0);
	QCOMPARE(QFile::exists(CopyFileName), Saves && !Ignored);
	QCOMPARE(lcGetActiveProject()->GetModels()[0]->GetPieces().size(), Loads && !Ignored ? size_t(1) : PieceCount);
	QCOMPARE(lcApplication::GetMcpRecoveryFiles().size(), Recovery && Button == QMessageBox::Cancel ? 1 : 0);

	if (!Recovery)
	{
		QFile File(FileName);
		QVERIFY(File.open(QIODevice::ReadOnly));
		QCOMPARE(File.readAll(), OtherText);
		QVERIFY(!Test.Call("get_project").Data.toObject()["file_changed"].toBool());
		QCOMPARE(lcGetActiveProject()->IsModified(), !Loads && !Saves && !Ignored);
		QCOMPARE(lcGetActiveProject()->GetFileName(), Ignored ? QString() : Saves ? CopyFileName : FileName);
	}

	if (!Tool)
		return;

	// Another name for the file doesn't change the pages. The steps can't change while a dialog is open.
	const bool Fails = Loads || (Saves && Meanwhile == "suggest");

	QVERIFY2(Tool->GetResult()["isError"].toBool() == Fails, qPrintable(Tool->GetText()));

	if (Meanwhile == "export")
		QCOMPARE(QFile::exists(Test.FilePath("house.pdf")), !Fails);
	else if (Saves)
		QVERIFY2(Tool->GetText().contains("The suggested steps weren't applied, nothing was changed."), qPrintable(Tool->GetText()));
}
