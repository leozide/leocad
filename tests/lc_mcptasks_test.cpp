#include "lc_global.h"
#include "lc_tests.h"
#include "lc_mcphttp.h"
#include "lc_mcpprotocol.h"
#include "lc_mcpruntime.h"
#include "lc_mcpserver.h"
#include "lc_mcpteststdio.h"
#include <QHostAddress>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <thread>

// Tools that go on while the event loop runs, and tools that block it but look at the connections.

class lcMcpTasksTestProvider;

class lcMcpTasksTestTask : public lcMcpTask
{
public:
	explicit lcMcpTasksTestTask(lcMcpTasksTestProvider* Provider);
	~lcMcpTasksTestTask();

	lcMcpToolResult Run() override
	{
		return lcMcpToolResult::Success("run");
	}

	void Complete()
	{
		Finish(lcMcpToolResult::Success("task"));
	}

protected:
	void Cancel() override
	{
	}

	lcMcpTasksTestProvider* mProvider;
};

// The "task" tool ends when the test wants it, and the "blocking" tool when the function of the test returns true or when its client is gone.
class lcMcpTasksTestProvider : public lcMcpToolProvider
{
public:
	QJsonArray ListTools() const override
	{
		return QJsonArray{ QJsonObject{ { "name", "task" } } };
	}

	bool HasTool(const QString& Name) const override
	{
		return Name == "task" || Name == "blocking" || Name == "change" || Name == "read";
	}

	lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) override
	{
		Calls.append(Name);

		if (Name == "task")
			return StartTool(Name, Arguments).Task->Run();

		if (Name == "blocking")
		{
			while (!IsBlockingDone())
			{
				if (!mPollFunction())
				{
					Stopped++;
					return lcMcpToolResult::Error("stopped");
				}

				QThread::msleep(1);
			}
		}

		return Task && Name == "change" ? lcMcpToolResult::Error("busy") : lcMcpToolResult::Success(Name);
	}

	lcMcpStartedTool StartTool(const QString& Name, const QJsonObject& Arguments) override
	{
		if (Name != "task")
			return lcMcpStartedTool{ CallTool(Name, Arguments), nullptr };

		std::unique_ptr<lcMcpTasksTestTask> NewTask = std::make_unique<lcMcpTasksTestTask>(this);

		Started++;
		Task = NewTask.get();

		return lcMcpStartedTool{ lcMcpToolResult(), std::move(NewTask) };
	}

	bool MustWait(const QString& Name, const QJsonObject& Arguments) const override
	{
		Q_UNUSED(Arguments);

		return Task && Wait && Name != "read";
	}

	lcMcpToolResult CallToolWhilePolling(const QString& Name, const QJsonObject& Arguments) override
	{
		Q_UNUSED(Arguments);

		return lcMcpToolResult::Error("polled " + Name);
	}

	std::function<bool()> IsBlockingDone;
	QStringList Calls;
	lcMcpTasksTestTask* Task = nullptr;
	bool Wait = false;
	int Started = 0;
	int Stopped = 0;
	int Deleted = 0;
};

lcMcpTasksTestTask::lcMcpTasksTestTask(lcMcpTasksTestProvider* Provider)
	: mProvider(Provider)
{
}

lcMcpTasksTestTask::~lcMcpTasksTestTask()
{
	mProvider->Deleted++;

	if (mProvider->Task == this)
		mProvider->Task = nullptr;
}

// The replies of a call and how often it said that it's running.
struct lcMcpTasksTestCall
{
	lcMcpTasksTestCall(lcMcpProtocol* Protocol, const QByteArray& Client, const QByteArray& Json)
		: Call(std::make_unique<lcMcpCall>(Protocol, Client))
	{
		QObject::connect(Call.get(), &lcMcpCall::Running, Call.get(), [this]() { RunningCount++; });
		QObject::connect(Call.get(), &lcMcpCall::Finished, Call.get(), [this](const QByteArray& Reply) { Replies.append(Reply); });
		Call->Start(Json);
	}

	std::unique_ptr<lcMcpCall> Call;
	int RunningCount = 0;
	QList<QByteArray> Replies;
};

static QByteArray MakeToolCall(int Id, const char* Name)
{
	return QByteArray(R"({"jsonrpc":"2.0","id":)") + QByteArray::number(Id) + R"(,"method":"tools/call","params":{"name":")" + Name + R"("}})";
}

static QByteArray MakeCancel(int Id)
{
	return QByteArray(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":)") + QByteArray::number(Id) + "}}";
}

static QByteArray MakePing(int Id)
{
	return QByteArray(R"({"jsonrpc":"2.0","id":)") + QByteArray::number(Id) + R"(,"method":"ping"})";
}

static QString GetText(const QByteArray& Reply)
{
	return QJsonDocument::fromJson(Reply).object()["result"].toObject()["content"].toArray()[0].toObject()["text"].toString();
}

void lcTests::McpTaskReplies()
{
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());

	const lcMcpTasksTestCall Task(&Protocol, "a", MakeToolCall(1, "task"));
	QVERIFY(!Protocol.IsBusy());
	QCOMPARE(Task.RunningCount, 1);
	QVERIFY(Task.Replies.isEmpty());

	// Others have their reply at once.
	const lcMcpTasksTestCall Ping(&Protocol, "a", MakePing(2));
	QCOMPARE(Ping.RunningCount, 0);
	QCOMPARE(Ping.Replies, (QList<QByteArray>{ R"({"id":2,"jsonrpc":"2.0","result":{}})" }));

	const lcMcpTasksTestCall Read(&Protocol, "b", MakeToolCall(3, "read"));
	QCOMPARE(static_cast<int>(Read.Replies.size()), 1);
	QCOMPARE(GetText(Read.Replies[0]), QString("read"));

	for (const char* Invalid : { "{", R"({"jsonrpc":"2.0","id":1,"method":"tools/call"})", R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"x"}})", R"({"jsonrpc":"1.0","id":1,"method":"tools/call","params":{"name":"task"}})" })
	{
		const lcMcpTasksTestCall Error(&Protocol, "a", Invalid);
		QCOMPARE(static_cast<int>(Error.Replies.size()), 1);
		QVERIFY(QJsonDocument::fromJson(Error.Replies[0]).object().contains("error"));
	}

	Provider.Task->Complete();
	QCOMPARE(static_cast<int>(Task.Replies.size()), 1);
	QCOMPARE(GetText(Task.Replies[0]), QString("task"));
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QCOMPARE(Provider.Deleted, 1);

	// The error of someone else that ends the tool.
	const lcMcpTasksTestCall Stopped(&Protocol, "a", MakeToolCall(4, "task"));
	Provider.Task->Stop("stopped");
	Provider.Task->Complete();
	QCOMPARE(static_cast<int>(Stopped.Replies.size()), 1);
	QCOMPARE(GetText(Stopped.Replies[0]), QString("stopped"));
	QVERIFY(QJsonDocument::fromJson(Stopped.Replies[0]).object()["result"].toObject()["isError"].toBool());

	// Those who can't wait get the result.
	QCOMPARE(GetText(Protocol.HandleBytes(MakeToolCall(5, "task"))), QString("run"));
	const lcMcpTasksTestCall Batch(&Protocol, "a", '[' + MakeToolCall(6, "task") + ',' + MakePing(7) + ']');
	QCOMPARE(static_cast<int>(Batch.Replies.size()), 1);
	QCOMPARE(static_cast<int>(QJsonDocument::fromJson(Batch.Replies[0]).array().size()), 2);
}

// Two calls at the same time work as before if the first one is fast.
void lcTests::McpTaskWaiting()
{
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());

	Provider.Wait = true;
	const lcMcpTasksTestCall Task(&Protocol, "a", MakeToolCall(1, "task"));
	const lcMcpTasksTestCall First(&Protocol, "a", MakeToolCall(2, "change"));
	std::unique_ptr<lcMcpTasksTestCall> Gone = std::make_unique<lcMcpTasksTestCall>(&Protocol, "b", MakeToolCall(3, "change"));
	const lcMcpTasksTestCall Second(&Protocol, "b", MakeToolCall(4, "change"));
	const lcMcpTasksTestCall Canceled(&Protocol, "b", MakeToolCall(5, "change"));

	QTest::qWait(150);
	QVERIFY(First.Replies.isEmpty() && Second.Replies.isEmpty());
	QCOMPARE(First.RunningCount, 0);
	Gone.reset();
	Protocol.CancelCalls("c");
	const lcMcpTasksTestCall Cancel(&Protocol, "b", MakeCancel(5));
	QCOMPARE(Canceled.Replies, QList<QByteArray>{ QByteArray() });

	Provider.Task->Complete();
	QVERIFY(lcMcpStdioWaitFor([&Second]() { return !Second.Replies.isEmpty(); }));
	QCOMPARE(First.Replies, (QList<QByteArray>{ Protocol.HandleBytes(MakeToolCall(2, "change")) }));
	QCOMPARE(Provider.Calls, (QStringList{ "change", "change", "change" }));

	// It gets the error of the provider if it takes too long.
	const lcMcpTasksTestCall Long(&Protocol, "a", MakeToolCall(6, "task"));
	const lcMcpTasksTestCall Third(&Protocol, "a", MakeToolCall(7, "change"));
	QTest::qWait(100);
	QVERIFY(Third.Replies.isEmpty());
	Provider.Wait = false;
	QVERIFY(lcMcpStdioWaitFor([&Third]() { return !Third.Replies.isEmpty(); }));
	QCOMPARE(GetText(Third.Replies[0]), QString("busy"));
	QVERIFY(Long.Replies.isEmpty());
}

void lcTests::McpTaskCancel()
{
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());

	std::unique_ptr<lcMcpTasksTestCall> Task = std::make_unique<lcMcpTasksTestCall>(&Protocol, "a", MakeToolCall(1, "task"));

	// Other clients also count from 1, and some can't be told apart.
	for (const QByteArray Client : { "b", "" })
		QCOMPARE(lcMcpTasksTestCall(&Protocol, Client, MakeCancel(1)).Replies, QList<QByteArray>{ QByteArray() });

	const lcMcpTasksTestCall OtherId(&Protocol, "a", MakeCancel(2));
	const lcMcpTasksTestCall NoId(&Protocol, "a", R"({"jsonrpc":"2.0","method":"notifications/cancelled"})");
	QVERIFY(Task->Replies.isEmpty());
	QVERIFY(Provider.Task);

	const lcMcpTasksTestCall Cancel(&Protocol, "a", MakeCancel(1));
	QCOMPARE(Task->Replies, QList<QByteArray>{ QByteArray() });
	QVERIFY(!Provider.Task);
	const lcMcpTasksTestCall Again(&Protocol, "a", MakeCancel(1));
	QCOMPARE(static_cast<int>(Task->Replies.size()), 1);

	// The transport is gone.
	Task = std::make_unique<lcMcpTasksTestCall>(&Protocol, "", MakeToolCall(1, "task"));
	QVERIFY(Provider.Task);
	Task.reset();
	QVERIFY(!Provider.Task);

	// The session is over.
	Task = std::make_unique<lcMcpTasksTestCall>(&Protocol, "a", MakeToolCall(1, "task"));
	Protocol.CancelCalls("b");
	QVERIFY(Provider.Task);
	Protocol.CancelCalls("a");
	QVERIFY(!Provider.Task);
	QCOMPARE(Provider.Deleted, 3);
}

struct lcMcpTasksTestClient
{
	explicit lcMcpTasksTestClient(quint16 Port)
		: Port(Port)
	{
		Socket.setProxy(QNetworkProxy::NoProxy);
		Socket.connectToHost(QHostAddress(QHostAddress::LocalHost), Port);
	}

	void Send(const QByteArray& Body, const QByteArray& Session = QByteArray(), const QByteArray& Method = "POST")
	{
		std::vector<std::pair<QByteArray, QByteArray>> Headers{ { "Accept", "application/json, text/event-stream" } };

		if (!Session.isEmpty())
			Headers.emplace_back("Mcp-Session-Id", Session);

		if (Progress)
			Headers.emplace_back(LC_MCP_PROGRESS_HEADER, "1");

		Parser = lcMcpHttpResponseParser();
		Socket.write(lcMcpMakeHttpRequest(Method, Port, Body, true, Headers));
	}

	// Doesn't wait.
	bool HasResponse()
	{
		return Parser.Append(Socket.readAll()) == lcMcpHttpParserState::Complete;
	}

	QByteArray Read()
	{
		return lcMcpStdioWaitFor([this]() { return HasResponse(); }) ? Parser.GetResponse().Body : QByteArray("no response");
	}

	quint16 Port;
	bool Progress = false;
	QTcpSocket Socket;
	lcMcpHttpResponseParser Parser;
};

struct lcMcpTasksTestServer
{
	lcMcpTasksTestServer()
	{
		Settings.Port = 0;
		Settings.Secret = "secret";
		Server = std::make_unique<lcMcpHttpServer>(&Protocol, Settings);
		Started = Server->Start() && lcMcpWriteRuntimeFile(Server->GetPort(), QByteArray(), Settings.Secret);
	}

	QByteArray CreateSession()
	{
		lcMcpTasksTestClient Client(Server->GetPort());

		Client.Send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})");
		Client.Read();

		return Client.Parser.GetResponse().GetHeader("mcp-session-id").value_or(QByteArray());
	}

	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol{ &Provider, "1.2", QString() };
	lcMcpHttpSettings Settings;
	std::unique_ptr<lcMcpHttpServer> Server;
	bool Started = false;
};

void lcTests::McpTaskServer()
{
	lcMcpTasksTestServer Test;
	QVERIFY(Test.Started);

	const QByteArray Session = Test.CreateSession();
	const QByteArray OtherSession = Test.CreateSession();
	lcMcpTasksTestClient First(Test.Server->GetPort());
	lcMcpTasksTestClient Second(Test.Server->GetPort());

	QVERIFY(!Session.isEmpty());
	First.Send(MakeToolCall(1, "task"), Session);
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));

	Second.Send(MakePing(1));
	QCOMPARE(QJsonDocument::fromJson(Second.Read()).object()["id"].toInt(), 1);
	Second.Send(MakeToolCall(2, "read"));
	QCOMPARE(GetText(Second.Read()), QString("read"));
	Second.Send(MakeToolCall(3, "change"));
	QCOMPARE(GetText(Second.Read()), QString("busy"));

	// The next request of the same connection waits for its response.
	First.Socket.write(lcMcpMakeHttpRequest("POST", First.Port, MakePing(4), true, { { "Accept", "application/json, text/event-stream" } }));
	QTest::qWait(50);
	QVERIFY(!First.HasResponse());
	QVERIFY(!First.Parser.IsProcessing());

	// Not of this client.
	Second.Send(MakeCancel(1), OtherSession);
	Second.Read();
	QCOMPARE(Second.Parser.GetResponse().Status, 202);
	QVERIFY(Test.Provider.Task);

	Test.Provider.Task->Complete();
	QByteArray Responses;
	QVERIFY(lcMcpStdioWaitFor([&First, &Responses]() { Responses += First.Socket.readAll(); return Responses.contains("\"id\":4"); }));
	QVERIFY(Responses.indexOf("\"id\":1") < Responses.indexOf("\"id\":4"));

	// Other connections of the same client.
	First.Send(MakeToolCall(1, "task"), Session);
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));
	Second.Send(MakeCancel(1), Session);
	QCOMPARE(Second.Read(), QByteArray());
	QCOMPARE(First.Read(), QByteArray());
	QCOMPARE(First.Parser.GetResponse().Status, 202);
	QVERIFY(!Test.Provider.Task);

	First.Send(MakeToolCall(1, "task"), Session);
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));
	Second.Send(QByteArray(), Session, "DELETE");
	Second.Read();
	QCOMPARE(Second.Parser.GetResponse().Status, 204);
	QCOMPARE(First.Read(), QByteArray());
	QVERIFY(!Test.Provider.Task);

	// Only for clients that ask for it.
	First.Progress = true;
	First.Send(MakeToolCall(1, "task"));
	QVERIFY(lcMcpStdioWaitFor([&First]() { First.HasResponse(); return First.Parser.IsProcessing(); }));
	Test.Provider.Task->Complete();
	QCOMPARE(GetText(First.Read()), QString("task"));
}

void lcTests::McpTaskServerDisconnect()
{
	lcMcpTasksTestServer Test;
	QVERIFY(Test.Started);

	for (const bool Abort : { false, true })
	{
		lcMcpTasksTestClient Client(Test.Server->GetPort());

		Client.Send(MakeToolCall(1, "task"));
		QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));

		if (Abort)
			Client.Socket.abort();
		else
			Client.Socket.disconnectFromHost();

		QVERIFY(lcMcpStdioWaitFor([&Test]() { return !Test.Provider.Task; }, 1000));
	}

	// The server stops, for example because of the preferences.
	lcMcpTasksTestClient Client(Test.Server->GetPort());
	Client.Send(MakeToolCall(1, "task"));
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));
	Test.Server.reset();
	QVERIFY(!Test.Provider.Task);
	QVERIFY(!Test.Protocol.IsBusy());
}

// The event loop doesn't run while the tool blocks it, so another thread has to be the client.
static QList<QByteArray> lcMcpTasksTestExchange(quint16 Port, const QList<QByteArray>& Messages, const QByteArray& Session)
{
	QList<QByteArray> Replies;

	for (const QByteArray& Message : Messages)
	{
		QTcpSocket Socket;
		lcMcpHttpResponseParser Parser;

		Socket.setProxy(QNetworkProxy::NoProxy);
		Socket.connectToHost(QHostAddress(QHostAddress::LocalHost), Port);
		Socket.waitForConnected(5000);
		Socket.write(lcMcpMakeHttpRequest("POST", Port, Message, false, { { "Accept", "application/json, text/event-stream" }, { "Mcp-Session-Id", Session } }));

		while (Parser.Append(Socket.readAll()) != lcMcpHttpParserState::Complete)
			if (!Socket.waitForReadyRead(5000))
				break;

		Replies.append(Parser.GetResponse().Body);
	}

	return Replies;
}

void lcTests::McpTaskServerPolling()
{
	lcMcpTasksTestServer Test;
	QVERIFY(Test.Started);

	const QByteArray Session = Test.CreateSession();
	const quint16 Port = Test.Server->GetPort();
	QList<QByteArray> Messages{ MakePing(1), R"({"jsonrpc":"2.0","id":2,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})", R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})",
		MakeToolCall(4, "change"), '[' + MakePing(5) + ']', "{", MakeCancel(6) };
	QList<QByteArray> Replies;
	std::atomic<bool> Done{ false };
	std::thread Thread;

	const auto StartThread = [&]()
	{
		Thread = std::thread([&]()
		{
			Replies = lcMcpTasksTestExchange(Port, Messages, Session);
			Done = true;
		});
	};

	Test.Provider.IsBlockingDone = [&Test, &Done, &StartThread, &Thread]()
	{
		if (!Thread.joinable())
			StartThread();

		return Test.Provider.Calls.size() == 1 && Done;
	};

	lcMcpTasksTestClient Client(Port);
	Client.Send(MakeToolCall(9, "blocking"), Session);
	QCOMPARE(GetText(Client.Read()), QString("blocking"));
	Thread.join();

	QCOMPARE(static_cast<int>(Replies.size()), 7);
	QCOMPARE(QJsonDocument::fromJson(Replies[0]).object()["id"].toInt(), 1);
	QCOMPARE(QJsonDocument::fromJson(Replies[1]).object()["result"].toObject()["protocolVersion"].toString(), QString("2025-06-18"));
	QCOMPARE(static_cast<int>(QJsonDocument::fromJson(Replies[2]).object()["result"].toObject()["tools"].toArray().size()), 1);
	QCOMPARE(GetText(Replies[3]), QString("polled change"));
	QVERIFY(QJsonDocument::fromJson(Replies[4]).array()[0].toObject()["error"].toObject()["message"].toString().contains("busy"));
	QVERIFY(QJsonDocument::fromJson(Replies[5]).object().contains("error"));
	QCOMPARE(Replies[6], QByteArray());
	QCOMPARE(Test.Provider.Calls, QStringList{ "blocking" });

	// Connections that are closed don't count, although the event loop didn't delete them.
	Test.Provider.Calls.clear();
	Messages.clear();
	Done = false;

	for (int Id = 0; Id < 3 * lcMcpHttpSettings().MaxConnections; Id++)
		Messages.append(MakePing(Id));

	Test.Provider.IsBlockingDone = [&Done]() { return Done.load(); };
	Client.Send(MakeToolCall(9, "blocking"), Session);
	StartThread();
	QCOMPARE(GetText(Client.Read()), QString("blocking"));
	Thread.join();
	QCOMPARE(static_cast<int>(Replies.count(QByteArray())), 0);
	QCOMPARE(QJsonDocument::fromJson(Replies.back()).object()["id"].toInt(), 3 * lcMcpHttpSettings().MaxConnections - 1);

	// Its own client cancels it.
	Test.Provider.Calls.clear();
	Test.Provider.IsBlockingDone = []() { return false; };
	Messages = { MakeCancel(9) };
	Client.Send(MakeToolCall(9, "blocking"), Session);
	StartThread();
	QCOMPARE(Client.Read(), QByteArray());
	QCOMPARE(Client.Parser.GetResponse().Status, 202);
	QCOMPARE(Test.Provider.Stopped, 1);
	Thread.join();

	// Its client is gone.
	Thread = std::thread([Port]()
	{
		QTcpSocket Socket;
		Socket.setProxy(QNetworkProxy::NoProxy);
		Socket.connectToHost(QHostAddress(QHostAddress::LocalHost), Port);
		Socket.waitForConnected(5000);
		Socket.write(lcMcpMakeHttpRequest("POST", Port, MakeToolCall(1, "blocking"), false, { { "Accept", "application/json, text/event-stream" } }));
		Socket.waitForBytesWritten(5000);
		QThread::msleep(100);
	});
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Stopped == 2; }));
	Thread.join();
	QVERIFY(!Test.Protocol.IsBusy());
}

void lcTests::McpTaskStdio()
{
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpLocalHandler Handler(&Protocol);
	lcMcpTestStdio Stdio(&Handler);

	Stdio.Send(MakePing(1));
	Stdio.Send(MakeToolCall(2, "task"));
	Stdio.Send(MakePing(3));
	Stdio.Send(MakeToolCall(4, "change"));
	Stdio.Send(MakeToolCall(5, "read"));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 4; }));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 1, 3, 4, 5 }));
	QCOMPARE(GetText(Stdio.Output[2]), QString("busy"));

	Provider.Task->Complete();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 5; }));
	QCOMPARE(GetText(Stdio.Output[4]), QString("task"));

	// Messages that wait keep the order.
	Provider.Wait = true;
	Stdio.Output.clear();
	Stdio.Send(MakeToolCall(6, "task"));
	Stdio.Send(MakeToolCall(7, "change"));
	Stdio.Send(MakePing(8));
	QTest::qWait(100);
	QVERIFY(Stdio.Output.isEmpty());
	Provider.Task->Complete();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 3; }));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 6, 7, 8 }));

	// There is no reply to something that was canceled.
	Stdio.Output.clear();
	Stdio.Send(MakeToolCall(9, "task"));
	Stdio.Send(MakeCancel(9));
	Stdio.Send(MakePing(10));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return !Stdio.Output.isEmpty(); }));
	QCOMPARE(Stdio.GetIds(), QList<int>{ 10 });
	QVERIFY(!Provider.Task);

	Stdio.Close();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }, 500));
}

void lcTests::McpTaskStdioClosed()
{
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());

	{
		lcMcpLocalHandler Handler(&Protocol);
		lcMcpTestStdio Stdio(&Handler, 200);

		// A script gets the reply of a tool that is fast.
		Stdio.Send(MakeToolCall(1, "task"));
		Stdio.Close();
		QTest::qWait(50);
		QCOMPARE(Stdio.ClosedCount, 0);
		Provider.Task->Complete();
		QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }, 100));
		QCOMPARE(Stdio.GetIds(), QList<int>{ 1 });
	}

	{
		lcMcpLocalHandler Handler(&Protocol);
		lcMcpTestStdio Stdio(&Handler, 200);

		Stdio.Send(MakeToolCall(1, "task"));
		Stdio.Close();
		QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }, 1000));
		QVERIFY(!Provider.Task);
		QVERIFY(Stdio.Output.isEmpty());
	}

	{
		// Nobody reads the replies.
		lcMcpLocalHandler Handler(&Protocol);
		lcMcpTestStdio Stdio(&Handler, 200);

		Stdio.Send(MakeToolCall(1, "task"));
		QVERIFY(lcMcpStdioWaitFor([&Provider]() { return Provider.Task; }));
		Stdio.Broken = true;
		Stdio.Send(MakePing(2));
		QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }, 100));
		QVERIFY(!Provider.Task);
	}
}

void lcTests::McpTaskStdioPolling()
{
	lcMcpTasksTestProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpLocalHandler Handler(&Protocol);
	lcMcpTestStdio Stdio(&Handler, 200);

	Provider.IsBlockingDone = [&Stdio]() { return Stdio.Output.size() == 3; };
	Stdio.Send(MakeToolCall(1, "blocking"));
	Stdio.Send(MakePing(2));
	Stdio.SendTooLong();
	Stdio.Send(MakeToolCall(3, "change"));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 4; }));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 2, -1, 3, 1 }));
	QCOMPARE(GetText(Stdio.Output[2]), QString("polled change"));

	Provider.IsBlockingDone = []() { return false; };
	Stdio.Output.clear();
	Stdio.Send(MakeToolCall(4, "blocking"));
	Stdio.Send(MakeCancel(4));
	Stdio.Send(MakePing(5));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return !Stdio.Output.isEmpty(); }));
	QCOMPARE(Provider.Stopped, 1);
	QCOMPARE(Stdio.GetIds(), QList<int>{ 5 });

	Stdio.Send(MakeToolCall(6, "blocking"));
	Stdio.Close();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }));
	QCOMPARE(Provider.Stopped, 2);
	QCOMPARE(static_cast<int>(Stdio.Output.size()), 1);
}

void lcTests::McpTaskProxy()
{
	lcMcpTasksTestServer Test;
	QVERIFY(Test.Started);

	lcMcpProxyHandler Handler(Test.Server->GetPort());
	lcMcpTestStdio Stdio(&Handler);

	Stdio.Send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
	Stdio.Send(MakeToolCall(2, "task"));
	Stdio.Send(MakePing(3));
	Stdio.Send(MakeToolCall(4, "change"));
	Stdio.Send(MakeToolCall(5, "read"));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 4; }));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 1, 3, 4, 5 }));
	QCOMPARE(GetText(Stdio.Output[2]), QString("busy"));
	Test.Provider.Task->Complete();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 5; }));
	QCOMPARE(GetText(Stdio.Output[4]), QString("task"));

	Stdio.Output.clear();
	Stdio.Send(MakeToolCall(6, "task"));
	Stdio.Send(MakeCancel(6));
	Stdio.Send(MakePing(7));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return !Stdio.Output.isEmpty(); }));
	QCOMPARE(Stdio.GetIds(), QList<int>{ 7 });
	QVERIFY(!Test.Provider.Task);

	// A tool that never returned to the event loop until the end.
	Test.Provider.IsBlockingDone = []() { return true; };
	Stdio.Output.clear();
	Stdio.Send(MakeToolCall(8, "blocking"));
	Stdio.Send(MakePing(9));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.Output.size() == 2; }));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 8, 9 }));

	Stdio.Close();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }, 500));
}

void lcTests::McpTaskProxyClosed()
{
	lcMcpTasksTestServer Test;
	QVERIFY(Test.Started);

	lcMcpProxyHandler Handler(Test.Server->GetPort());
	lcMcpTestStdio Stdio(&Handler, 200);

	Stdio.Send(MakeToolCall(1, "task"));
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));
	Stdio.Close();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount == 1; }, 1000));
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return !Test.Provider.Task; }, 1000));
	QVERIFY(Stdio.Output.isEmpty());

	// LeoCAD was closed in the middle of it.
	lcMcpTestStdio Other(&Handler);
	Other.Send(MakeToolCall(2, "task"));
	QVERIFY(lcMcpStdioWaitFor([&Test]() { return Test.Provider.Task; }));
	QTest::qWait(50);
	Test.Server.reset();
	QVERIFY(lcMcpStdioWaitFor([&Other]() { return !Other.Output.isEmpty(); }));
	QVERIFY(QJsonDocument::fromJson(Other.Output[0]).object()["error"].toObject()["message"].toString().contains("Lost the connection"));
}
