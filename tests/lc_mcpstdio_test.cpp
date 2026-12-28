#include "lc_global.h"
#include "lc_tests.h"
#include "lc_mcpprotocol.h"
#include "lc_mcpruntime.h"
#include "lc_mcpserver.h"
#include "lc_mcpstdio.h"
#include <QTcpServer>
#include <QTcpSocket>

#ifdef Q_OS_UNIX
#include <csignal>
#endif

class lcMcpStdioTestToolProvider : public lcMcpToolProvider
{
public:
	QJsonArray ListTools() const override
	{
		return QJsonArray();
	}

	bool HasTool(const QString& Name) const override
	{
		Q_UNUSED(Name);

		return true;
	}

	lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) override
	{
		Q_UNUSED(Arguments);

		Calls.append(Name);
		Depth++;
		MaxDepth = std::max(MaxDepth, Depth);

		if (Callback)
			Callback();

		Depth--;

		return lcMcpToolResult::Success("Two\nlines");
	}

	std::function<void()> Callback;
	QStringList Calls;
	int Depth = 0;
	int MaxDepth = 0;
};

// Replaces the threads that use the standard streams.
class lcMcpTestStdio : public lcMcpStdio
{
public:
	explicit lcMcpTestStdio(lcMcpMessageHandler* Handler)
		: lcMcpStdio(Handler)
	{
		connect(this, &lcMcpStdio::Closed, this, [this]() { ClosedCount++; });
	}

	void Send(const QByteArray& Text)
	{
		QVERIFY(mQueue->Push({ Text, false }));
		ScheduleLine();
	}

	void SendTooLong()
	{
		QVERIFY(mQueue->Push({ QByteArray(), true }));
		ScheduleLine();
	}

	void Close()
	{
		mQueue->Close();
		ScheduleLine();
	}

	// Returns the ids of the replies.
	QList<int> GetIds() const
	{
		QList<int> Ids;

		for (const QByteArray& Line : Output)
			Ids.append(QJsonDocument::fromJson(Line).object()["id"].toInt(-1));

		return Ids;
	}

	QList<QByteArray> Output;
	bool Broken = false;
	int ClosedCount = 0;

protected:
	void Write(const QByteArray& Data) override
	{
		Output.append(Data);
		WriteFinished(!Broken);
	}
};

// Uses a directory for the runtime files that is only used by the test.
struct lcMcpTestRuntimeDirectory
{
	lcMcpTestRuntimeDirectory()
	{
		for (const char* Name : { "XDG_RUNTIME_DIR", "XDG_DATA_HOME" })
		{
			Values[Name] = qgetenv(Name);
			qputenv(Name, QFile::encodeName(Directory.path()));
		}
	}

	~lcMcpTestRuntimeDirectory()
	{
		for (const auto& [Name, Value] : Values)
		{
			if (Value.isNull())
				qunsetenv(Name);
			else
				qputenv(Name, Value);
		}
	}

	QTemporaryDir Directory;
	std::map<const char*, QByteArray> Values;
};

static QByteArray MakeCall(int Id, const char* Name = "tool")
{
	return QString(R"({"jsonrpc":"2.0","id":%1,"method":"tools/call","params":{"name":"%2"}})").arg(QString::number(Id), Name).toLatin1();
}

template<typename Function>
static bool lcMcpStdioWaitFor(const Function& Condition, int Timeout = 5000)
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

void lcTests::McpErrorReplies()
{
	const auto Make = [](const QByteArray& Json)
	{
		return QJsonDocument::fromJson(lcMcpProtocol::MakeErrorReply(Json, lcJsonRpcError::ServerError, "Gone"));
	};

	QCOMPARE(Make(MakeCall(5)).object()["id"], QJsonValue(5));
	QCOMPARE(Make(MakeCall(5)).object()["error"].toObject()["code"], QJsonValue(-32000));
	QCOMPARE(Make(R"({"id":"a","method":"ping"})").object()["id"], QJsonValue("a"));
	QCOMPARE(Make("{").object()["id"], QJsonValue(QJsonValue::Null));

	// Notifications and responses don't get a reply.
	QVERIFY(lcMcpProtocol::MakeErrorReply(R"({"method":"notifications/initialized"})", lcJsonRpcError::ServerError, "Gone").isEmpty());
	QVERIFY(lcMcpProtocol::MakeErrorReply(R"({"id":1,"result":{}})", lcJsonRpcError::ServerError, "Gone").isEmpty());
	QVERIFY(lcMcpProtocol::MakeErrorReply(R"([{"method":"a"}])", lcJsonRpcError::ServerError, "Gone").isEmpty());

	const QJsonArray Batch = Make("[" + MakeCall(1) + R"(,{"method":"a"},)" + MakeCall(2) + "]").array();
	QCOMPARE(Batch.size(), 2);
	QCOMPARE(Batch[1].toObject()["id"], QJsonValue(2));
}

void lcTests::McpStdioLines_data()
{
	QTest::addColumn<QByteArray>("Data");
	QTest::addColumn<QStringList>("Lines");

	QTest::newRow("nothing") << QByteArray() << QStringList();
	QTest::newRow("one line") << QByteArray("abc\n") << QStringList{ "abc" };
	QTest::newRow("two lines") << QByteArray("abc\nde\n") << QStringList{ "abc", "de" };
	QTest::newRow("crlf") << QByteArray("abc\r\nde\r\n") << QStringList{ "abc", "de" };
	QTest::newRow("cr inside") << QByteArray("a\rb\n") << QStringList{ "a\rb" };
	QTest::newRow("empty lines") << QByteArray("\n\r\n  \t\nabc\n\n\nde\n\n") << QStringList{ "abc", "de" };
	QTest::newRow("no end of line") << QByteArray("abc\nde") << QStringList{ "abc", "de" };
	QTest::newRow("no end of line with cr") << QByteArray("abc\r") << QStringList{ "abc" };
	QTest::newRow("longest") << QByteArray("12345678\n12345678\r\n12345678") << QStringList{ "12345678", "12345678", "12345678" };
	QTest::newRow("too long") << QByteArray("123456789\nabc\n") << QStringList{ "too long", "abc" };
	QTest::newRow("too long with cr") << QByteArray("123456789\r\nabc\n") << QStringList{ "too long", "abc" };
	QTest::newRow("much too long") << QByteArray(100, 'x') + "\nabc\n" + QByteArray(50, 'y') + "\nde" << QStringList{ "too long", "abc", "too long", "de" };
	QTest::newRow("too long at the end") << QByteArray("abc\n123456789") << QStringList{ "abc", "too long" };
}

void lcTests::McpStdioLines()
{
	QFETCH(QByteArray, Data);
	QFETCH(QStringList, Lines);

	const int DataSize = static_cast<int>(Data.size());

	for (int FragmentSize = 1; FragmentSize <= DataSize + 1; FragmentSize++)
	{
		lcMcpLineParser Parser(8);
		QStringList Result;

		const auto Add = [&Result](const lcMcpLine& Line)
		{
			QVERIFY(!Line.TooLong || Line.Text.isEmpty());
			Result.append(Line.TooLong ? QString("too long") : QString::fromLatin1(Line.Text));
		};

		for (int Offset = 0; Offset < DataSize; Offset += FragmentSize)
			for (const lcMcpLine& Line : Parser.Append(Data.constData() + Offset, std::min(FragmentSize, DataSize - Offset)))
				Add(Line);

		if (const std::optional<lcMcpLine> Line = Parser.Finish())
			Add(*Line);

		QCOMPARE(Result, Lines);
		QVERIFY(!Parser.Finish());
	}
}

void lcTests::McpStdioLineLimit()
{
	lcMcpLineParser Parser;
	const QByteArray Longest(LC_MCP_MAX_LINE_SIZE, 'x');

	QVERIFY(Parser.Append(Longest.constData(), LC_MCP_MAX_LINE_SIZE).empty());
	std::vector<lcMcpLine> Lines = Parser.Append("\n", 1);
	QCOMPARE(static_cast<int>(Lines.size()), 1);
	QCOMPARE(Lines[0].Text, Longest);

	QVERIFY(Parser.Append(Longest.constData(), LC_MCP_MAX_LINE_SIZE).empty());
	Lines = Parser.Append("x\nabc\n", 6);
	QCOMPARE(static_cast<int>(Lines.size()), 2);
	QVERIFY(Lines[0].TooLong);
	QCOMPARE(Lines[1].Text, QByteArray("abc"));
}

void lcTests::McpStdioQueue()
{
	lcMcpLineQueue Queue;
	QVERIFY(!Queue.Pop());
	QVERIFY(!Queue.IsFinished());

	// The second line has to wait, the third one is cancelled.
	std::atomic<int> Pushed{ 0 };
	std::atomic<bool> Cancelled{ false };

	const std::unique_ptr<QThread> Thread(new QThread());
	QObject Worker;
	Worker.moveToThread(Thread.get());
	connect(Thread.get(), &QThread::started, &Worker, [&Queue, &Pushed, &Cancelled, &Thread]()
	{
		while (Queue.Push({ QByteArray(LC_MCP_MAX_LINE_SIZE, 'x'), false }))
			Pushed++;

		Cancelled = true;
		Thread->quit();
	}, Qt::DirectConnection);
	Thread->start();

	QVERIFY(lcMcpStdioWaitFor([&Pushed]() { return Pushed == 1; }));
	QTest::qWait(50);
	QCOMPARE(Pushed.load(), 1);

	QVERIFY(Queue.Pop());
	QVERIFY(lcMcpStdioWaitFor([&Pushed]() { return Pushed == 2; }));
	QVERIFY(!Cancelled);

	Queue.Cancel();
	QVERIFY(Thread->wait(5000));
	QVERIFY(Cancelled);
	QCOMPARE(Pushed.load(), 2);

	Queue.Close();
	QVERIFY(!Queue.IsFinished());
	QVERIFY(Queue.Pop());
	QVERIFY(Queue.IsFinished());
}

void lcTests::McpStdioMessages()
{
	lcMcpStdioTestToolProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpLocalHandler Handler(&Protocol);
	lcMcpTestStdio Stdio(&Handler);

	Stdio.Send(MakeCall(1));
	Stdio.Send(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	Stdio.SendTooLong();
	Stdio.Send("{");
	Stdio.Send(MakeCall(2));
	Stdio.Close();

	// Everything is handled before the end is reported.
	QVERIFY(Stdio.Output.isEmpty());
	QCOMPARE(Stdio.ClosedCount, 0);
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount > 0; }));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 1, -1, -1, 2 }));
	QCOMPARE(QJsonDocument::fromJson(Stdio.Output[1]).object()["error"].toObject()["code"].toInt(), -32600);
	QCOMPARE(QJsonDocument::fromJson(Stdio.Output[2]).object()["error"].toObject()["code"].toInt(), -32700);

	for (const QByteArray& Line : Stdio.Output)
		QCOMPARE(static_cast<int>(Line.indexOf('\n')), static_cast<int>(Line.size()) - 1);

	QTest::qWait(10);
	QCOMPARE(Stdio.ClosedCount, 1);
}

void lcTests::McpStdioNestedEvents()
{
	lcMcpStdioTestToolProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpLocalHandler Handler(&Protocol);
	lcMcpTestStdio Stdio(&Handler);

	Provider.Callback = [&Provider, &Stdio]()
	{
		if (Provider.Calls.size() == 1)
		{
			Stdio.Send(MakeCall(2, "second"));
			Stdio.Send(MakeCall(3, "third"));
			Stdio.Close();
		}

		QTest::qWait(20);
	};

	Stdio.Send(MakeCall(1, "first"));
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount > 0; }));
	QCOMPARE(Provider.Calls, (QStringList{ "first", "second", "third" }));
	QCOMPARE(Provider.MaxDepth, 1);
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 1, 2, 3 }));
}

void lcTests::McpStdioAndServer()
{
	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpStdioTestToolProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpHttpSettings Settings;
	Settings.Port = 0;
	Settings.Secret = "secret";
	lcMcpHttpServer Server(&Protocol, Settings);
	QVERIFY(static_cast<bool>(Server.Start()));
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Server.GetPort(), Settings.Token, Settings.Secret)));

	lcMcpLocalHandler LocalHandler(&Protocol);
	lcMcpTestStdio Local(&LocalHandler);
	lcMcpProxyHandler ProxyHandler(Server.GetPort());
	lcMcpTestStdio Proxy(&ProxyHandler);

	// Each transport gets a message while a tool runs for the other one.
	Provider.Callback = [&Provider, &Local, &Proxy]()
	{
		if (Provider.Calls.size() == 1)
			Proxy.Send(MakeCall(2, "server"));
		else if (Provider.Calls.size() == 2)
			Local.Send(MakeCall(3, "stdio"));

		QTest::qWait(100);
	};

	Local.Send(MakeCall(1, "stdio"));
	QVERIFY(lcMcpStdioWaitFor([&Local, &Proxy]() { return Local.Output.size() == 2 && Proxy.Output.size() == 1; }));
	QCOMPARE(Provider.Calls, (QStringList{ "stdio", "server", "stdio" }));
	QCOMPARE(Provider.MaxDepth, 1);
	QVERIFY(!Protocol.IsBusy());
}

void lcTests::McpStdioClosedOutput()
{
	lcMcpStdioTestToolProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpLocalHandler Handler(&Protocol);
	lcMcpTestStdio Stdio(&Handler);

	Stdio.Broken = true;
	Stdio.Send(MakeCall(1));
	Stdio.Send(MakeCall(2));
	Stdio.Close();
	QTest::qWait(20);

	QCOMPARE(Stdio.ClosedCount, 1);
	QCOMPARE(static_cast<int>(Provider.Calls.size()), 1);
}

void lcTests::McpProxy()
{
	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpStdioTestToolProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpHttpSettings Settings;
	Settings.Port = 0;
	Settings.Token = "token";
	Settings.Secret = "secret";

	std::unique_ptr<lcMcpHttpServer> Server = std::make_unique<lcMcpHttpServer>(&Protocol, Settings);
	QVERIFY(static_cast<bool>(Server->Start()));
	Settings.Port = Server->GetPort();

	lcMcpProxyHandler Handler(Settings.Port);
	QCOMPARE(static_cast<int>(Handler.Probe(5000, 1000).Status), static_cast<int>(lcMcpProbeStatus::Other));

	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Settings.Port, Settings.Token, "other")));
	QCOMPARE(static_cast<int>(Handler.Probe(5000, 1000).Status), static_cast<int>(lcMcpProbeStatus::Other));

	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Settings.Port, Settings.Token, Settings.Secret)));
	QCOMPARE(static_cast<int>(Handler.Probe(5000, 1000).Status), static_cast<int>(lcMcpProbeStatus::Found));

	lcMcpTestStdio Stdio(&Handler);
	const auto WaitForReplies = [&Stdio](int Count)
	{
		return lcMcpStdioWaitFor([&Stdio, Count]() { return Stdio.Output.size() == Count; });
	};

	Stdio.Send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
	Stdio.Send(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	Stdio.Send(MakeCall(2));
	Stdio.Send(MakeCall(3));
	QVERIFY(WaitForReplies(3));
	QCOMPARE(Stdio.GetIds(), (QList<int>{ 1, 2, 3 }));

	// A new server doesn't know the session, and has another token.
	Settings.Token = "changed";
	Settings.Secret = "changed too";
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Settings.Port, Settings.Token, Settings.Secret)));
	Server.reset();
	Server = std::make_unique<lcMcpHttpServer>(&Protocol, Settings);
	QVERIFY(static_cast<bool>(Server->Start()));
	Stdio.Send(MakeCall(4));
	QVERIFY(WaitForReplies(4));
	QVERIFY(QJsonDocument::fromJson(Stdio.Output[3]).object().contains("result"));
	QCOMPARE(static_cast<int>(Provider.Calls.size()), 3);

	Server.reset();
	Stdio.Send(MakeCall(5));
	Stdio.Send(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	Stdio.Close();
	QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return Stdio.ClosedCount > 0; }));
	QCOMPARE(static_cast<int>(Stdio.Output.size()), 5);

	const QJsonObject Reply = QJsonDocument::fromJson(Stdio.Output[4]).object();
	QCOMPARE(Reply["id"], QJsonValue(5));
	QCOMPARE(Reply["error"].toObject()["code"].toInt(), -32000);
	QVERIFY(Reply["error"].toObject()["message"].toString().contains("Could not reach LeoCAD"));

	const lcMcpProbeResult Nothing = Handler.Probe(5000, 1000);
	QCOMPARE(static_cast<int>(Nothing.Status), static_cast<int>(lcMcpProbeStatus::Nobody));
	QVERIFY(Nothing.Message.isEmpty());
}

// Answers all requests with the same response, after proving that it wrote the runtime file if it has a secret.
struct lcMcpTestRawServer
{
	lcMcpTestRawServer()
	{
		Listening = Server.listen(QHostAddress::LocalHost);

		QObject::connect(&Server, &QTcpServer::newConnection, &Server, [this]()
		{
			QTcpSocket* Socket = Server.nextPendingConnection();

			QObject::connect(Socket, &QTcpSocket::readyRead, Socket, [this, Socket]()
			{
				const QByteArray Request = Socket->readAll();

				if (!Request.contains("\r\n\r\n"))
					return;

				const QByteArray Header = "leocad-challenge: ";
				const int Start = static_cast<int>(Request.indexOf(Header)) + static_cast<int>(Header.size());

				if (Request.contains(Header) && !Secret.isEmpty())
				{
					Socket->write("HTTP/1.1 204 No Content\r\nleocad-proof: " + lcMcpMakeProof(Secret, Server.serverPort(), Request.mid(Start, static_cast<int>(Request.indexOf("\r\n", Start)) - Start)) + "\r\n\r\n");
					return;
				}

				Requests.append(Request);
				Socket->write(Response);

				if (Close)
					Socket->disconnectFromHost();
			});
		});
	}

	static QByteArray MakeResponse(const QByteArray& Status, const QByteArray& Body)
	{
		return "HTTP/1.1 " + Status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(Body.size()) + "\r\n\r\n" + Body;
	}

	QTcpServer Server;
	QByteArray Secret;
	QList<QByteArray> Requests;
	QByteArray Response;
	bool Listening = false;
	bool Close = true;
};

static const char gMcpServerInfo[] = R"({"jsonrpc":"2.0","id":0,"result":{"protocolVersion":"2025-06-18","serverInfo":{"name":"leocad"}}})";

void lcTests::McpProxyErrors()
{
	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpTestRawServer Test;
	QVERIFY(Test.Listening);
	Test.Secret = "secret";
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Test.Server.serverPort(), "token", Test.Secret)));

	const auto GetReply = [&Test]()
	{
		lcMcpProxyHandler Handler(Test.Server.serverPort());
		lcMcpTestStdio Stdio(&Handler);

		Test.Requests.clear();
		Stdio.Send(MakeCall(7));
		lcMcpStdioWaitFor([&Stdio]() { return !Stdio.Output.isEmpty(); });

		// Another request would arrive after the reply.
		QTest::qWait(20);

		return Stdio.Output.value(0);
	};

	const auto GetErrorCode = [&GetReply]()
	{
		const QJsonObject Reply = QJsonDocument::fromJson(GetReply()).object();

		return Reply["id"] == QJsonValue(7) ? Reply["error"].toObject()["code"].toInt() : 0;
	};

	const QList<QByteArray> Responses =
	{
		lcMcpTestRawServer::MakeResponse("500 Internal Server Error", "Failed"),
		lcMcpTestRawServer::MakeResponse("200 OK", "<html>\n</html>"),
		lcMcpTestRawServer::MakeResponse("200 OK", "{\"jsonrpc\""),
		// The connection is lost in the middle of the response, or before it.
		lcMcpTestRawServer::MakeResponse("200 OK", QByteArray(100, ' ')).left(100),
		QByteArray(),
		// Redirects aren't followed.
		"HTTP/1.1 307 Temporary Redirect\r\nLocation: http://127.0.0.1:" + QByteArray::number(Test.Server.serverPort()) + "/other\r\nContent-Length: 0\r\n\r\n"
	};

	for (const QByteArray& Response : Responses)
	{
		Test.Response = Response;
		QCOMPARE(GetErrorCode(), -32000);

		// The first one could have changed the project, so it's never sent again.
		QCOMPARE(static_cast<int>(Test.Requests.size()), 1);
	}

	// Replies must be a single line.
	Test.Response = lcMcpTestRawServer::MakeResponse("200 OK", "{\r\n\"id\":\n7}\n");
	QCOMPARE(GetReply(), QByteArray("{\"id\":7}\n"));
	QVERIFY(Test.Requests[0].contains("Authorization: Bearer token\r\n"));

	// Nothing is sent to a program that uses the port after LeoCAD was closed.
	Test.Secret.clear();
	QCOMPARE(GetErrorCode(), -32000);
	QCOMPARE(static_cast<int>(Test.Requests.size()), 1);
	QVERIFY(!Test.Requests[0].contains("token"));
	QVERIFY(!Test.Requests[0].contains("tools/call"));
}

void lcTests::McpProxyReplyIds()
{
	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpTestRawServer Test;
	QVERIFY(Test.Listening);
	Test.Secret = "secret";
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Test.Server.serverPort(), QByteArray(), Test.Secret)));

	struct lcReply
	{
		const char* Message;
		const char* Reply;
		const char* Expected; // The reply if it's empty, or the start of the error.
	};

	const lcReply Replies[] =
	{
		{ R"({"id":7,"method":"ping"})", R"({"id":7,"result":{}})", "" },
		{ R"({"id":7,"method":"ping"})", R"({"id":8,"result":{}})", R"({"error":{"code":-32000)" },
		{ R"({"id":7,"method":"ping"})", R"({"id":"7","result":{}})", R"({"error":{"code":-32000)" },
		{ R"({"id":7,"method":"ping"})", R"({"id":null,"error":{}})", R"({"error":{"code":-32000)" },
		{ R"({"id":7,"method":"ping"})", R"({"result":{}})", R"({"error":{"code":-32000)" },
		{ R"({"id":7,"method":"ping"})", "[]", R"({"error":{"code":-32000)" },
		{ R"([{"id":1,"method":"ping"},{"id":"a","method":"ping"}])", R"([{"id":"a","result":{}},{"id":1,"result":{}}])", "" },
		{ R"([{"id":1,"method":"ping"},{"id":"a","method":"ping"}])", R"([{"id":1,"result":{}},{"id":2,"result":{}}])", R"([{"error":{"code":-32000)" },
		{ "{", R"({"id":null,"error":{}})", "" },
		{ "[]", R"({"id":null,"error":{}})", "" }
	};

	for (const lcReply& Reply : Replies)
	{
		lcMcpProxyHandler Handler(Test.Server.serverPort());
		lcMcpTestStdio Stdio(&Handler);

		Test.Response = lcMcpTestRawServer::MakeResponse("200 OK", Reply.Reply);
		Stdio.Send(Reply.Message);
		QVERIFY(lcMcpStdioWaitFor([&Stdio]() { return !Stdio.Output.isEmpty(); }));

		if (!*Reply.Expected)
			QCOMPARE(Stdio.Output[0], QByteArray(Reply.Reply) + '\n');
		else
		{
			QVERIFY2(Stdio.Output[0].startsWith(Reply.Expected), Stdio.Output[0].constData());
			QVERIFY2(Reply.Message[0] == '[' || Stdio.GetIds() == QList<int>{ 7 }, Stdio.Output[0].constData());
		}
	}
}

// LeoCAD can be busy when the proxy starts.
void lcTests::McpProxyRetry()
{
	constexpr int ProbeInterval = 300;
	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpTestRawServer Test;
	QVERIFY(Test.Listening);
	Test.Close = false;
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Test.Server.serverPort(), QByteArray(), "secret")));

	lcMcpProxyHandler ProxyHandler(Test.Server.serverPort());
	lcMcpRetryHandler Handler(&ProxyHandler, "Not now", 50, ProbeInterval);
	QByteArray Reply;
	int ReplyCount = 0;

	QObject::connect(&Handler, &lcMcpMessageHandler::Replied, &Handler, [&](const QByteArray& Data)
	{
		Reply = Data;
		ReplyCount++;
	});

	const auto Send = [&](int Id)
	{
		const int Count = ReplyCount;
		Handler.HandleMessage(R"({"jsonrpc":"2.0","method":"ping","id":)" + QByteArray::number(Id) + "}");

		return lcMcpStdioWaitFor([&]() { return ReplyCount > Count; }) ? QJsonDocument::fromJson(Reply).object() : QJsonObject();
	};

	// Still busy. Messages without an id have no reply.
	QJsonObject Object = Send(1);
	QCOMPARE(Object["id"].toInt(), 1);
	QCOMPARE(Object["error"].toObject()["code"].toInt(), -32000);
	QVERIFY(Object["error"].toObject()["message"].toString().contains("doesn't answer"));
	QCOMPARE(static_cast<int>(Test.Requests.size()), 1);
	Handler.HandleMessage(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	QCOMPARE(ReplyCount, 2);
	QVERIFY(Reply.isEmpty());

	// It answers now, but it's not asked for each message.
	Test.Secret = "secret";
	Test.Close = true;
	Test.Response = lcMcpTestRawServer::MakeResponse("200 OK", R"({"jsonrpc":"2.0","id":3,"result":{}})");
	QVERIFY(Send(2).contains("error"));
	QVERIFY(!Handler.IsConnected());
	QCOMPARE(static_cast<int>(Test.Requests.size()), 1);

	QTest::qWait(ProbeInterval + 50);
	Object = Send(3);
	QVERIFY2(Object["result"].isObject(), Reply.constData());
	QVERIFY(Handler.IsConnected());
	QCOMPARE(static_cast<int>(Test.Requests.size()), 2);
	QVERIFY(Test.Requests[1].contains("\"ping\""));

	// Nobody else gets a message.
	Test.Secret.clear();
	QVERIFY(Send(4).contains("error"));
	QVERIFY(!Test.Requests[2].contains("\"ping\""));
}

void lcTests::McpProxyProbe()
{
	const lcMcpTestRuntimeDirectory RuntimeDirectory;
	lcMcpTestRawServer Test;
	QVERIFY(Test.Listening);

	const quint16 Port = Test.Server.serverPort();
	const auto Probe = [Port](int Timeout = 5000)
	{
		return static_cast<int>(lcMcpProxyHandler(Port).Probe(Timeout, 50).Status);
	};

	const int Found = static_cast<int>(lcMcpProbeStatus::Found);
	const int Other = static_cast<int>(lcMcpProbeStatus::Other);
	const int Busy = static_cast<int>(lcMcpProbeStatus::Busy);

	// Any program can say that it's LeoCAD, but it can't write the file.
	Test.Response = lcMcpTestRawServer::MakeResponse("200 OK", gMcpServerInfo);
	QCOMPARE(Probe(), Other);

	// The file can also be there because LeoCAD crashed. The answer to a challenge is the only proof.
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Port, "sekrit", "hidden")));
	QCOMPARE(Probe(), Other);
	Test.Secret = "wrong";
	QCOMPARE(Probe(), Other);
	Test.Secret = "hidden";
	QCOMPARE(Probe(), Found);
	Test.Secret.clear();

	const QByteArray Unauthorized = "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Bearer\r\nContent-Length: 0\r\n\r\n";
	const QByteArray Redirect = "HTTP/1.1 307 Temporary Redirect\r\nLocation: http://127.0.0.1:" + QByteArray::number(Port) + "/other\r\nContent-Length: 0\r\n\r\n";

	for (const QByteArray& Response : { lcMcpTestRawServer::MakeResponse("200 OK", "{}"), lcMcpTestRawServer::MakeResponse("200 OK", R"({"result":{"serverInfo":{"name":"other"}}})"), lcMcpTestRawServer::MakeResponse("200 OK", "hello"), QByteArray("SSH-2.0\r\n"), Unauthorized, Redirect, QByteArray() })
	{
		Test.Response = Response;
		QCOMPARE(Probe(), Other);
	}

	QCOMPARE(static_cast<int>(Test.Requests.size()), 9);

	for (const QByteArray& Request : Test.Requests)
	{
		QVERIFY(!Request.contains("sekrit"));
		QVERIFY(!Request.contains("hidden"));
	}

	// A server that has too many connections closes them before it reads the challenge.
	Test.Response = lcMcpTestRawServer::MakeResponse("503 Service Unavailable", "Busy");
	QCOMPARE(Probe(), Busy);
	lcMcpRemoveRuntimeFile(Port);
	QCOMPARE(Probe(), Other);

	// A server that doesn't answer isn't the same as a port that nobody uses.
	Test.Response.clear();
	Test.Close = false;
	QCOMPARE(Probe(200), Busy);
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(Port, QByteArray(), "secret")));
	const lcMcpProbeResult Result = lcMcpProxyHandler(Port).Probe(200, 50);
	QCOMPARE(static_cast<int>(Result.Status), Busy);
	QVERIFY(Result.Message.contains(QString::number(QCoreApplication::applicationPid())));

	Test.Server.close();
	QCOMPARE(Probe(), static_cast<int>(lcMcpProbeStatus::Nobody));
}

void lcTests::McpRuntimeFile()
{
	const lcMcpTestRuntimeDirectory RuntimeDirectory;

	QVERIFY(lcMcpCreateToken().size() >= 32);
	QVERIFY(lcMcpCreateToken() != lcMcpCreateToken());

	const qint64 OwnId = QCoreApplication::applicationPid();
	const qint64 OwnStartTime = lcMcpGetProcessStartTime(OwnId);
	QVERIFY(OwnStartTime > 0);
	QCOMPARE(lcMcpGetProcessStartTime(OwnId), OwnStartTime);

	for (const qint64 Id : { qint64(0), qint64(-1), qint64(1) << 40 })
		QCOMPARE(lcMcpGetProcessStartTime(Id), qint64(0));

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
	const QString FileName = lcMcpGetRuntimeFileName(1234);
	QVERIFY(FileName.startsWith(RuntimeDirectory.Directory.path()));
	QVERIFY(!lcMcpReadRuntimeFile(1234));

	const QFileDevice::Permissions OtherUsers = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;

	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(1234, "first", "secret")));
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(1234, "second", "secret2")));
	QCOMPARE(lcMcpReadRuntimeFile(1234)->Token, QByteArray("second"));
	QCOMPARE(lcMcpReadRuntimeFile(1234)->Secret, QByteArray("secret2"));
	QCOMPARE(lcMcpReadRuntimeFile(1234)->ProcessId, OwnId);
	QVERIFY(!lcMcpReadRuntimeFile(1235));
	QCOMPARE(QFile::permissions(FileName) & OtherUsers, QFileDevice::Permissions());
	QCOMPARE(QFile::permissions(QFileInfo(FileName).path()) & OtherUsers, QFileDevice::Permissions());

	// Other users could have read the token.
	QVERIFY(QFile::setPermissions(FileName, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadOther));
	QVERIFY(!lcMcpReadRuntimeFile(1234));

	// Writing replaces a link instead of following it.
	const QString Target = RuntimeDirectory.Directory.filePath("target");
	QVERIFY(QFile::rename(FileName, Target));
	QVERIFY(QFile::setPermissions(Target, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
	QVERIFY(QFile::link(Target, FileName));
	QVERIFY(!lcMcpReadRuntimeFile(1234));
	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(1234, "third", "secret")));
	QVERIFY(!QFileInfo(FileName).isSymLink());
	QCOMPARE(lcMcpReadRuntimeFile(1234)->Token, QByteArray("third"));

	lcMcpRemoveRuntimeFile(1234);
	QVERIFY(!QFileInfo(FileName).exists());

	// A file from a process that is gone, or that has something else. Another process can have the same id, also one of another user.
	QProcess Process;
	Process.start("true", QStringList());
	QVERIFY(Process.waitForStarted());
	const qint64 ProcessId = Process.processId();
	QVERIFY(Process.waitForFinished());

	const QByteArray OwnLines = QByteArray::number(OwnId) + '\n' + QByteArray::number(OwnStartTime);

	for (const QByteArray& Data : { QByteArray::number(ProcessId) + "\n1\nsecret\ntoken\n", QByteArray::number(ProcessId) + "\n0\nsecret\ntoken\n", QByteArray("1\n0\nsecret\ntoken\n"), QByteArray("1\n1\nsecret\ntoken\n"),
	                                QByteArray::number(OwnId) + '\n' + QByteArray::number(OwnStartTime - 1) + "\nsecret\ntoken\n", OwnLines + "\n\ntoken\n", OwnLines + "\nsecret\ntoken",
	                                QByteArray("token"), QByteArray("-1\n0\nsecret\ntoken\n"), QByteArray(10000, '1'), QByteArray() })
	{
		QFile File(FileName);
		QVERIFY(File.open(QIODevice::WriteOnly));
		QVERIFY(File.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner));
		File.write(Data);
		File.close();
		QVERIFY(!lcMcpReadRuntimeFile(1234));

		// Nobody needs it anymore.
		QCOMPARE(QFileInfo(FileName).exists(), Data.isEmpty());
	}

	QVERIFY(static_cast<bool>(lcMcpWriteRuntimeFile(1234, "fourth", "secret")));
	QCOMPARE(lcMcpReadRuntimeFile(1234)->Token, QByteArray("fourth"));

	// Others could replace the file.
	QVERIFY(QFile::setPermissions(QFileInfo(FileName).path(), QFile::permissions(QFileInfo(FileName).path()) | QFileDevice::WriteOther));
	QVERIFY(lcMcpGetRuntimeFileName(1234).isEmpty());
	QVERIFY(!lcMcpWriteRuntimeFile(1234, "fifth", "secret"));
	QVERIFY(!lcMcpReadRuntimeFile(1234));
#endif
}

void lcTests::McpSignals()
{
#ifndef Q_OS_UNIX
	QSKIP("Only for systems with signals.");
#else
	struct sigaction Previous = {};
	QCOMPARE(sigaction(SIGHUP, nullptr, &Previous), 0);
	std::signal(SIGHUP, SIG_IGN);

	int Count = 0;

	{
		lcMcpSignalHandler Handler;
		connect(&Handler, &lcMcpSignalHandler::QuitRequested, this, [&Count]() { Count++; });

		QVERIFY(!lcMcpIsQuitRequested());
		QCOMPARE(raise(SIGTERM), 0);
		QCOMPARE(Count, 0);

		// Something that takes long can stop before the event loop runs.
		QVERIFY(lcMcpIsQuitRequested());
		QVERIFY(lcMcpStdioWaitFor([&Count]() { return Count == 1; }));

		// Several signals are the same as one.
		QCOMPARE(raise(SIGINT), 0);
		QCOMPARE(raise(SIGTERM), 0);
		QVERIFY(lcMcpStdioWaitFor([&Count]() { return Count == 2; }));

		// This one was ignored before.
		QCOMPARE(raise(SIGHUP), 0);
		QTest::qWait(20);
		QCOMPARE(Count, 2);
	}

	QVERIFY(!lcMcpIsQuitRequested());

	struct sigaction Current = {};
	QCOMPARE(sigaction(SIGTERM, nullptr, &Current), 0);
	QVERIFY(Current.sa_handler == SIG_DFL);
	sigaction(SIGHUP, &Previous, nullptr);
#endif
}
