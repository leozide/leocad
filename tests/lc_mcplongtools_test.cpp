#include "lc_global.h"
#include "lc_mcplongtools_test.h"
#include "camera.h"
#include "lc_mcptestproject.h"
#include "lc_piecedata.h"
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

// Keeps all threads of the pool busy, so that a tool that needs one takes as long as the test wants.
class lcMcpLongThreads
{
public:
	lcMcpLongThreads()
	{
		// The thread that waits for work to end would also count, so don't use more than one.
		mPreviousCount = QThreadPool::globalInstance()->maxThreadCount();
		QThreadPool::globalInstance()->waitForDone();
		QThreadPool::globalInstance()->setMaxThreadCount(1);

		mFuture = QtConcurrent::run([this]() { mRelease.acquire(); });
	}

	~lcMcpLongThreads()
	{
		Release();
		QThreadPool::globalInstance()->setMaxThreadCount(mPreviousCount);
	}

	void Release()
	{
		if (!mReleased)
			mRelease.release();

		mReleased = true;
		mFuture.waitForFinished();
	}

protected:
	QSemaphore mRelease;
	QFuture<void> mFuture;
	int mPreviousCount;
	bool mReleased = false;
};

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
			return GetResult()["content"].toArray()[0].toObject()["text"].toString();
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

	lcMcpLongThreads Threads;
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
		const lcMcpLongThreads Threads;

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
	Project* const CurrentProject = gApplication->mProject;
	const auto RemovePiece = [](lcModel* Model)
	{
		Model->SetSelectionAndFocusAction({ Model->GetPieces()[0].get() }, nullptr, 0, lcSelectionMode::Single);
		Model->DeleteSelectedObjects();
	};

	lcMcpLongThreads Threads;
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
		gApplication->SetProject(new Project());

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

	const lcMcpLongThreads Threads;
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
	const lcAssetState State = PieceData->mState;
	const auto Restore = qScopeGuard([&]() { PieceData->mState = State; });

	PieceData->mState = lcAssetState::Loading;
	const auto Check = Test.Start("check_model");
	QTest::qWait(100);
	QVERIFY(!Check->Finished);
	QVERIFY(Test.GetState().contains("tool"));
	PieceData->mState = State;
	QVERIFY(Test.Wait([&]() { return Check->Finished; }));
	QVERIFY2(!Check->GetResult()["isError"].toBool(), qPrintable(Check->GetText()));
}

// The steps of the pieces of the first model, and what it can undo.
static QString lcGetLongSteps(lcMcpLongWindow& Test)
{
	const lcModel* const Model = gApplication->mProject->GetModels()[0].get();
	QStringList Steps;

	for (const QJsonValue Piece : Test.GetPieces({ { "model", "main.ldr" } }))
		Steps.append(QString("%1:%2").arg(QString::number(Piece.toObject()["id"].toInt()), QString::number(Piece.toObject()["step"].toInt())));

	Steps.sort();
	Steps.append(Model->CanUndo() ? Model->GetUndoDescription() : QString("nothing"));

	return Steps.join(' ');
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

	lcMcpLongThreads Threads;
	const auto Suggest = Test.Start("suggest_steps", Arguments);
	QTest::qWait(50);
	QVERIFY(!Suggest->Finished);
	QCOMPARE(Test.GetState()["tool"].toObject()["name"], QJsonValue("suggest_steps"));
	QCOMPARE(lcGetLongSteps(Test), Before);
	QTest::qWait(500);
	MCP_ERROR(Test.Add(), "LeoCAD is busy with suggest_steps");

	// Another model can be changed in the window, and this one can be looked at.
	gApplication->mProject->SetActiveModel(1, true);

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
		const lcMcpLongThreads Threads;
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
	lcMcpLongThreads Threads;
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
