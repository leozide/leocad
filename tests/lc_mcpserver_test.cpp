#include "lc_global.h"
#include "lc_tests.h"
#include "lc_mcphttp.h"
#include "lc_mcpprotocol.h"
#include "lc_mcpruntime.h"
#include "lc_mcpserver.h"
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>

static const QByteArray gInitialize = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})";
static const QByteArray gListTools = R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})";
static const QByteArray gCallTool = R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"echo"}})";

static QByteArray MakePost(const QByteArray& Body, quint16 Port, const QByteArray& Headers = QByteArray())
{
	return "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(Port) + "\r\nContent-Type: application/json\r\n" + Headers +
	       "Content-Length: " + QByteArray::number(Body.size()) + "\r\n\r\n" + Body;
}

void lcTests::McpHttpParser()
{
	const QByteArray First = "POST /mcp?a=b HTTP/1.1\r\nHost: localhost:1\r\nX-Empty:\r\nx-SPACES: \t a b \t\r\nContent-Length: 5\r\n\r\n12\r\n5";
	const QByteArray Second = "GET / HTTP/1.1\r\nHOST: h\r\nConnection: foo, Close\r\n\r\n";
	const QByteArray Third = "DELETE /mcp HTTP/1.0\r\n\r\n";

	const auto CheckFirst = [](const lcMcpHttpRequest& Request)
	{
		QCOMPARE(Request.Method, QByteArray("POST"));
		QCOMPARE(Request.Path, QByteArray("/mcp"));
		QCOMPARE(Request.Body, QByteArray("12\r\n5"));
		QCOMPARE(Request.GetHeader("host").value_or("none"), QByteArray("localhost:1"));
		QCOMPARE(Request.GetHeader("x-empty").value_or("none"), QByteArray());
		QCOMPARE(Request.GetHeader("x-spaces").value_or("none"), QByteArray("a b"));
		QVERIFY(!Request.GetHeader("origin"));
		QVERIFY(Request.KeepAlive);
	};

	// All at once.
	lcMcpHttpParser Parser;
	QVERIFY(Parser.IsIdle());
	QCOMPARE(Parser.Append(First + Second + Third), lcMcpHttpParserState::Complete);
	CheckFirst(Parser.TakeRequest());
	QCOMPARE(Parser.GetState(), lcMcpHttpParserState::Complete);

	lcMcpHttpRequest Request = Parser.TakeRequest();
	QCOMPARE(Request.Method, QByteArray("GET"));
	QCOMPARE(Request.Body, QByteArray());
	QVERIFY(!Request.KeepAlive);
	QCOMPARE(Parser.GetState(), lcMcpHttpParserState::Complete);

	Request = Parser.TakeRequest();
	QCOMPARE(Request.Method, QByteArray("DELETE"));
	QVERIFY(!Request.KeepAlive);
	QVERIFY(Parser.IsIdle());

	// One byte at a time.
	int Complete = 0;

	for (const char Byte : First + First)
	{
		if (Parser.Append(QByteArray(1, Byte)) != lcMcpHttpParserState::Complete)
		{
			QVERIFY(Parser.GetState() != lcMcpHttpParserState::Error);
			QVERIFY(!Parser.IsIdle());
			continue;
		}

		CheckFirst(Parser.TakeRequest());
		QVERIFY(Parser.IsIdle());
		Complete++;
	}

	QCOMPARE(Complete, 2);

	// Split at every position.
	for (int Position = 0; Position <= First.size(); Position++)
	{
		lcMcpHttpParser Split;
		Split.Append(First.left(Position));
		QCOMPARE(Split.Append(First.mid(Position)), lcMcpHttpParserState::Complete);
		CheckFirst(Split.TakeRequest());
	}

	// The headers are available before the body.
	QCOMPARE(Parser.Append(First.left(First.size() - 1)), lcMcpHttpParserState::Body);
	QCOMPARE(Parser.GetRequest().GetHeader("host").value_or("none"), QByteArray("localhost:1"));
}

void lcTests::McpHttpParserErrors_data()
{
	QTest::addColumn<QByteArray>("Data");
	QTest::addColumn<int>("Status");

	const auto Row = [](const char* Name, const QByteArray& Data, int Status)
	{
		QTest::newRow(Name) << Data << Status;
	};

	const auto Post = [](const QByteArray& Headers)
	{
		return "POST /mcp HTTP/1.1\r\nHost: h\r\n" + Headers + "\r\n";
	};

	Row("empty line", "\r\n", 400);
	Row("no version", "GET /mcp\r\n\r\n", 400);
	Row("extra part", "GET /mcp HTTP/1.1 x\r\nHost: h\r\n\r\n", 400);
	Row("two spaces", "GET  /mcp HTTP/1.1\r\nHost: h\r\n\r\n", 400);
	Row("tab", "GET\t/mcp HTTP/1.1\r\nHost: h\r\n\r\n", 400);
	Row("bad method", "G(T /mcp HTTP/1.1\r\nHost: h\r\n\r\n", 400);
	Row("absolute target", "GET http://127.0.0.1/mcp HTTP/1.1\r\nHost: h\r\n\r\n", 400);
	Row("authority target", "CONNECT h:80 HTTP/1.1\r\nHost: h\r\n\r\n", 400);
	Row("target not ascii", "GET /\xc3\xa4 HTTP/1.1\r\nHost: h\r\n\r\n", 400);
	Row("other protocol", "GET /mcp ICY/1.1\r\nHost: h\r\n\r\n", 400);
	Row("version 2", "GET /mcp HTTP/2.0\r\nHost: h\r\n\r\n", 505);
	Row("lower case version", "GET /mcp http/1.1\r\nHost: h\r\n\r\n", 400);
	Row("tls", QByteArray("\x16\x03\x01\x02\x00", 5), 400);

	Row("bare lf", "GET /mcp HTTP/1.1\nHost: h\n\n", 400);
	Row("bare lf in header", Post("A: b\nContent-Length: 0\r\n"), 400);
	Row("bare cr in header", Post("A: b\rContent-Length: 0\r\n"), 400);
	Row("double cr", Post("A: b\r\r\n"), 400);
	Row("null in header", Post(QByteArray("A: b\0c\r\n", 8)), 400);
	Row("no colon", Post("A\r\n"), 400);
	Row("no name", Post(": b\r\n"), 400);
	Row("space before colon", Post("Content-Length : 0\r\n"), 400);
	Row("continuation line", Post("A: b\r\n c\r\n"), 400);

	Row("no host", "GET /mcp HTTP/1.1\r\n\r\n", 400);
	Row("two hosts", Post("Host: h\r\nContent-Length: 0\r\n"), 400);
	Row("two origins", Post("Origin: a\r\nOrigin: b\r\nContent-Length: 0\r\n"), 400);
	Row("two tokens", Post("Authorization: a\r\nauthorization: b\r\nContent-Length: 0\r\n"), 400);

	Row("no length", Post(""), 411);
	Row("same length twice", Post("Content-Length: 1\r\nContent-Length: 1\r\n"), 400);
	Row("different lengths", Post("Content-Length: 1\r\ncontent-length: 2\r\n"), 400);
	Row("length list", Post("Content-Length: 1, 1\r\n"), 400);
	Row("empty length", Post("Content-Length:\r\n"), 400);
	Row("negative length", Post("Content-Length: -1\r\n"), 400);
	Row("signed length", Post("Content-Length: +1\r\n"), 400);
	Row("hexadecimal length", Post("Content-Length: 0x1\r\n"), 400);
	Row("large body", Post("Content-Length: 4194305\r\n"), 413);
	Row("32 bit overflow", Post("Content-Length: 4294967297\r\n"), 413);
	Row("64 bit overflow", Post("Content-Length: 18446744073709551617\r\n"), 413);
	Row("overflow and garbage", Post("Content-Length: 18446744073709551617x\r\n"), 400);
	Row("chunked", Post("Transfer-Encoding: chunked\r\n"), 501);
	Row("chunked and length", Post("Transfer-Encoding: chunked\r\nContent-Length: 1\r\n"), 400);
}

void lcTests::McpHttpParserErrors()
{
	QFETCH(QByteArray, Data);
	QFETCH(int, Status);

	lcMcpHttpParser Whole;
	QCOMPARE(Whole.Append(Data), lcMcpHttpParserState::Error);
	QCOMPARE(Whole.GetErrorStatus(), Status);

	// The parser doesn't recover.
	QCOMPARE(Whole.Append("GET / HTTP/1.1\r\nHost: h\r\n\r\n"), lcMcpHttpParserState::Error);

	lcMcpHttpParser Fragments;

	for (const char Byte : Data)
		Fragments.Append(QByteArray(1, Byte));

	QCOMPARE(Fragments.GetState(), lcMcpHttpParserState::Error);
	QCOMPARE(Fragments.GetErrorStatus(), Status);
}

void lcTests::McpHttpParserLimits()
{
	const QByteArray Start = "GET / HTTP/1.1\r\nHost: h\r\nA: ";
	const QByteArray Fill(LC_MCP_HTTP_MAX_HEADER_SIZE - Start.size() - 4, 'x');

	QCOMPARE(lcMcpHttpParser().Append(Start + Fill + "\r\n\r\n"), lcMcpHttpParserState::Complete);

	lcMcpHttpParser Large;
	QCOMPARE(Large.Append(Start + Fill + "x\r\n\r\n"), lcMcpHttpParserState::Error);
	QCOMPARE(Large.GetErrorStatus(), 431);

	// Doesn't wait for the end of the line.
	lcMcpHttpParser Endless;
	QCOMPARE(Endless.Append(QByteArray(LC_MCP_HTTP_MAX_HEADER_SIZE, 'x')), lcMcpHttpParserState::Headers);
	QCOMPARE(Endless.Append("x"), lcMcpHttpParserState::Error);
	QCOMPARE(Endless.GetErrorStatus(), 431);

	lcMcpHttpParser Body;
	QCOMPARE(Body.Append("POST / HTTP/1.1\r\nHost: h\r\nContent-Length: 4194304\r\n\r\n"), lcMcpHttpParserState::Body);
	QCOMPARE(Body.Append(QByteArray(LC_MCP_HTTP_MAX_BODY_SIZE, 'x')), lcMcpHttpParserState::Complete);
	QCOMPARE(static_cast<int>(Body.TakeRequest().Body.size()), LC_MCP_HTTP_MAX_BODY_SIZE);
	QVERIFY(Body.IsIdle());
}

void lcTests::McpHttpPolicy_data()
{
	QTest::addColumn<QByteArray>("Start");
	QTest::addColumn<QByteArray>("Token");
	QTest::addColumn<int>("Status");

	const QByteArray Type = "Content-Type: application/json\r\n";
	const QByteArray Local = "Host: 127.0.0.1:3845\r\n";

	const auto Host = [&Type](const char* Name, const QByteArray& Value, int Status)
	{
		QTest::newRow(qPrintable(QString("host ") + Name)) << "POST /mcp HTTP/1.1\r\nHost: " + Value + "\r\n" + Type << QByteArray() << Status;
	};

	Host("address", "127.0.0.1:3845", 0);
	Host("name", "localhost:3845", 0);
	Host("upper case", "LOCALHOST:3845", 0);
	Host("ipv6", "[::1]:3845", 0);
	Host("empty", "", 403);
	Host("without port", "127.0.0.1", 403);
	Host("wrong port", "127.0.0.1:3846", 403);
	Host("longer port", "127.0.0.1:38450", 403);
	Host("padded port", "127.0.0.1:03845", 403);
	Host("other name", "example.com:3845", 403);
	Host("suffix", "localhost.example.com:3845", 403);
	Host("prefix", "evil-localhost:3845", 403);
	Host("trailing dot", "localhost.:3845", 403);
	Host("user", "localhost:3845@example.com", 403);
	Host("user before", "example.com@localhost:3845", 403);
	Host("other loopback address", "127.0.0.2:3845", 403);
	Host("any address", "0.0.0.0:3845", 403);
	Host("list", "localhost:3845, example.com", 403);

	const auto Origin = [&Type, &Local](const char* Name, const QByteArray& Value, int Status)
	{
		QTest::newRow(qPrintable(QString("origin ") + Name)) << "POST /mcp HTTP/1.1\r\n" + Local + Type + "Origin: " + Value + "\r\n" << QByteArray() << Status;
	};

	Origin("address", "http://127.0.0.1:3845", 0);
	Origin("name", "http://localhost:3845", 0);
	Origin("empty", "", 403);
	Origin("null", "null", 403);
	Origin("https", "https://localhost:3845", 403);
	Origin("without port", "http://localhost", 403);
	Origin("wrong port", "http://localhost:8080", 403);
	Origin("other site", "https://example.com", 403);
	Origin("suffix", "http://localhost:3845.example.com", 403);
	Origin("path", "http://localhost:3845/", 403);
	Origin("user", "http://localhost:3845@example.com", 403);

	const auto Token = [&Type, &Local](const char* Name, const QByteArray& Header, int Status)
	{
		QTest::newRow(qPrintable(QString("token ") + Name)) << "POST /mcp HTTP/1.1\r\n" + Local + Type + Header << QByteArray("secret") << Status;
	};

	Token("missing", "", 401);
	Token("right", "Authorization: Bearer secret\r\n", 0);
	Token("scheme case", "Authorization: bearer secret\r\n", 0);
	Token("wrong", "Authorization: Bearer secreT\r\n", 401);
	Token("shorter", "Authorization: Bearer secre\r\n", 401);
	Token("longer", "Authorization: Bearer secrets\r\n", 401);
	Token("empty", "Authorization: Bearer \r\n", 401);
	Token("no scheme", "Authorization: secret\r\n", 401);
	Token("other scheme", "Authorization: Basic secret\r\n", 401);
	Token("no space", "Authorization: Bearersecret\r\n", 401);
	Token("foreign origin", "Authorization: Bearer secret\r\nOrigin: https://example.com\r\n", 403);

	const auto Row = [&Local](const char* Name, const QByteArray& RequestLine, const QByteArray& Headers, int Status)
	{
		QTest::newRow(Name) << RequestLine + "\r\n" + Local + Headers << QByteArray() << Status;
	};

	Row("content type with charset", "POST /mcp HTTP/1.1", "Content-Type: Application/JSON; charset=utf-8\r\n", 0);
	Row("no content type", "POST /mcp HTTP/1.1", "", 415);
	Row("form", "POST /mcp HTTP/1.1", "Content-Type: application/x-www-form-urlencoded\r\n", 415);
	Row("text", "POST /mcp HTTP/1.1", "Content-Type: text/plain; application/json\r\n", 415);
	Row("json suffix", "POST /mcp HTTP/1.1", "Content-Type: application/json-seq\r\n", 415);
	Row("query", "POST /mcp?a HTTP/1.1", Type, 0);
	Row("delete", "DELETE /mcp HTTP/1.1", "", 0);
	Row("get", "GET /mcp HTTP/1.1", "", 405);
	Row("options", "OPTIONS /mcp HTTP/1.1", "", 405);
	Row("put", "PUT /mcp HTTP/1.1", Type, 405);
	Row("lower case method", "post /mcp HTTP/1.1", Type, 405);
	Row("root", "POST / HTTP/1.1", Type, 404);
	Row("other path", "POST /mcp/ HTTP/1.1", Type, 404);
	Row("server options", "OPTIONS * HTTP/1.1", "", 404);
}

void lcTests::McpHttpPolicy()
{
	QFETCH(QByteArray, Start);
	QFETCH(QByteArray, Token);
	QFETCH(int, Status);

	lcMcpHttpParser Parser;
	QCOMPARE(Parser.Append(Start + "Content-Length: 0\r\n\r\n"), lcMcpHttpParserState::Complete);
	QCOMPARE(lcMcpCheckHttpRequest(Parser.GetRequest(), 3845, Token), Status);
}

void lcTests::McpHttpResponses()
{
	QCOMPARE(lcMcpMakeHttpResponse(200, "{}", true, { { "A", "b" } }),
	         QByteArray("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 2\r\nA: b\r\nCache-Control: no-store\r\n\r\n{}"));
	QCOMPARE(lcMcpMakeHttpResponse(202, "", true), QByteArray("HTTP/1.1 202 Accepted\r\nContent-Length: 0\r\nCache-Control: no-store\r\n\r\n"));
	QVERIFY(lcMcpMakeHttpResponse(401, "", false).contains("\r\nWWW-Authenticate: Bearer\r\n"));
	QVERIFY(lcMcpMakeHttpResponse(405, "", false).contains("\r\nAllow: POST, DELETE\r\n"));
	QVERIFY(lcMcpMakeHttpResponse(403, "", false).contains("\r\nConnection: close\r\n"));
	QVERIFY(!lcMcpMakeHttpResponse(204, "", true).contains("Content-Length"));
}

void lcTests::McpHttpResponseParser()
{
	const QByteArray Informational = "HTTP/1.1 100 Continue\r\n\r\n";
	const QByteArray Response = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nMcp-Session-Id: a:b\r\n\r\nHello";

	for (int Size = 1; Size <= Response.size(); Size++)
	{
		lcMcpHttpResponseParser Parser;
		const QByteArray Data = Informational + Response;

		for (int Offset = 0; Offset < Data.size(); Offset += Size)
		{
			QVERIFY(Parser.GetResponse().Body.isEmpty());
			Parser.Append(Data.mid(Offset, Size));
		}

		QCOMPARE(static_cast<int>(Parser.Append(QByteArray())), static_cast<int>(lcMcpHttpParserState::Complete));
		QCOMPARE(Parser.GetResponse().Status, 200);
		QCOMPARE(Parser.GetResponse().Body, QByteArray("Hello"));
		QCOMPARE(Parser.GetResponse().GetHeader("mcp-session-id").value_or(QByteArray()), QByteArray("a:b"));
	}

	// Without a length the body ends with the connection.
	lcMcpHttpResponseParser Closed;
	QCOMPARE(static_cast<int>(Closed.Append("HTTP/1.0 200 OK\r\n\r\nabc")), static_cast<int>(lcMcpHttpParserState::Body));
	QCOMPARE(static_cast<int>(Closed.Finish()), static_cast<int>(lcMcpHttpParserState::Complete));
	QCOMPARE(Closed.GetResponse().Body, QByteArray("abc"));

	lcMcpHttpResponseParser Incomplete;
	Incomplete.Append(Response.left(Response.size() - 1));
	QCOMPARE(static_cast<int>(Incomplete.Finish()), static_cast<int>(lcMcpHttpParserState::Error));
	QVERIFY(Incomplete.GetResponse().Body.isEmpty());

	lcMcpHttpResponseParser NoBody;
	QCOMPARE(static_cast<int>(NoBody.Append("HTTP/1.1 204 No Content\r\n\r\n")), static_cast<int>(lcMcpHttpParserState::Complete));

	for (const char* Invalid : { "SSH-2.0-OpenSSH\r\n", "HTTP/2", "HTTP/1.1 abc\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: 999999999\r\n\r\n", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n", "HTTP/1.1 200 OK\r\nabc\r\n\r\n" })
		QCOMPARE(static_cast<int>(lcMcpHttpResponseParser().Append(Invalid)), static_cast<int>(lcMcpHttpParserState::Error));

	lcMcpHttpResponseParser LargeHeader;
	QCOMPARE(static_cast<int>(LargeHeader.Append("HTTP/1.1 200 OK\r\nA: " + QByteArray(LC_MCP_HTTP_MAX_HEADER_SIZE, 'x'))), static_cast<int>(lcMcpHttpParserState::Error));
}

class lcMcpServerTestToolProvider : public lcMcpToolProvider
{
public:
	QJsonArray ListTools() const override
	{
		return QJsonArray{ QJsonObject{ { "name", "echo" } } };
	}

	bool HasTool(const QString& Name) const override
	{
		return Name == "echo";
	}

	lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) override
	{
		Q_UNUSED(Name);
		Q_UNUSED(Arguments);

		Calls++;
		Depth++;
		MaxDepth = std::max(MaxDepth, Depth);

		if (Callback)
			Callback();

		Depth--;

		return lcMcpToolResult::Success(Text);
	}

	std::function<void()> Callback;
	QString Text = "Done";
	int Calls = 0;
	int Depth = 0;
	int MaxDepth = 0;
};

struct lcMcpTestResponse
{
	int Status = 0;
	QByteArray Headers;
	QByteArray Body;

	QByteArray GetHeader(const QByteArray& Name) const
	{
		for (const QByteArray& Line : Headers.split('\n'))
			if (Line.startsWith(Name + ": "))
				return Line.mid(Name.size() + 2).trimmed();

		return QByteArray();
	}
};

// The same as QTest::qWaitFor(), which requires Qt 5.10.
template<typename Function>
static bool lcMcpWaitFor(const Function& Condition, int Timeout = 5000)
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

// The server runs in the same thread as the clients, so everything waits with the event loop.
struct lcMcpTestClient
{
	explicit lcMcpTestClient(quint16 Port)
	{
		Socket.setProxy(QNetworkProxy::NoProxy);
		Socket.connectToHost(QHostAddress(QHostAddress::LocalHost), Port);
	}

	bool WaitConnected()
	{
		return lcMcpWaitFor([this]() { return Socket.state() == QAbstractSocket::ConnectedState; });
	}

	bool WaitClosed(int Timeout = 5000)
	{
		return lcMcpWaitFor([this]() { return Socket.state() == QAbstractSocket::UnconnectedState; }, Timeout);
	}

	// Returns a response with status 0 if it doesn't arrive.
	lcMcpTestResponse Read()
	{
		lcMcpTestResponse Response;

		const bool Received = lcMcpWaitFor([this, &Response]()
		{
			Buffer += Socket.readAll();

			const int HeaderSize = static_cast<int>(Buffer.indexOf("\r\n\r\n")) + 4;

			if (HeaderSize < 4)
				return false;

			Response.Headers = Buffer.left(HeaderSize);
			const int BodySize = Response.GetHeader("Content-Length").toInt();

			if (Buffer.size() < HeaderSize + BodySize)
				return false;

			Response.Body = Buffer.mid(HeaderSize, BodySize);
			Buffer.remove(0, HeaderSize + BodySize);

			return true;
		});

		if (Received)
			Response.Status = Response.Headers.mid(9, 3).toInt();

		return Response;
	}

	lcMcpTestResponse Send(const QByteArray& Data)
	{
		if (!WaitConnected())
			return lcMcpTestResponse();

		Socket.write(Data);

		return Read();
	}

	QTcpSocket Socket;
	QByteArray Buffer;
};

struct lcMcpTestHttpServer
{
	explicit lcMcpTestHttpServer(lcMcpHttpSettings Settings = lcMcpHttpSettings())
	{
		Settings.Port = 0;
		Server = std::make_unique<lcMcpHttpServer>(&Protocol, Settings);
		Started = static_cast<bool>(Server->Start());
	}

	quint16 GetPort() const
	{
		return Server->GetPort();
	}

	// Sends a request in its own connection.
	lcMcpTestResponse Send(const QByteArray& Data) const
	{
		return lcMcpTestClient(GetPort()).Send(Data);
	}

	lcMcpTestResponse Post(const QByteArray& Body, const QByteArray& Headers = QByteArray()) const
	{
		return Send(MakePost(Body, GetPort(), Headers));
	}

	lcMcpServerTestToolProvider Provider;
	lcMcpProtocol Protocol{ &Provider, "1.2", "Read this first" };
	std::unique_ptr<lcMcpHttpServer> Server;
	bool Started = false;
};

void lcTests::McpServerRequests()
{
	lcMcpTestHttpServer Test;
	QVERIFY(Test.Started);
	QVERIFY(Test.Server->IsRunning());
	QVERIFY(Test.GetPort() != 0);
	QCOMPARE(Test.Server->GetUrl(), QString("http://127.0.0.1:%1/mcp").arg(Test.GetPort()));

	// All requests use the same connection.
	lcMcpTestClient Client(Test.GetPort());

	lcMcpTestResponse Response = Client.Send(MakePost(gInitialize, Test.GetPort()));
	QCOMPARE(Response.Status, 200);
	QCOMPARE(Response.GetHeader("Content-Type"), QByteArray("application/json"));
	QCOMPARE(QJsonDocument::fromJson(Response.Body).object()["result"].toObject()["protocolVersion"].toString(), QString("2025-06-18"));
	const QByteArray Session = "Mcp-Session-Id: " + Response.GetHeader("Mcp-Session-Id") + "\r\nMCP-Protocol-Version: 2025-06-18\r\n";
	QCOMPARE(Response.GetHeader("Mcp-Session-Id").size(), 32);

	Response = Client.Send(MakePost(R"({"jsonrpc":"2.0","method":"notifications/initialized"})", Test.GetPort(), Session));
	QCOMPARE(Response.Status, 202);
	QCOMPARE(Response.Body, QByteArray());

	Response = Client.Send(MakePost(gListTools, Test.GetPort(), Session));
	QCOMPARE(Response.Status, 200);
	QCOMPARE(QJsonDocument::fromJson(Response.Body).object()["result"].toObject()["tools"].toArray().size(), 1);
	QVERIFY(Response.GetHeader("Mcp-Session-Id").isEmpty());

	// The session is optional.
	Response = Client.Send(MakePost(gCallTool, Test.GetPort()));
	QCOMPARE(Response.Status, 200);
	QCOMPARE(Test.Provider.Calls, 1);

	// Errors of the protocol are not errors of the transport, and don't create a session.
	Response = Client.Send(MakePost("{", Test.GetPort()));
	QCOMPARE(Response.Status, 200);
	QCOMPARE(QJsonDocument::fromJson(Response.Body).object()["error"].toObject()["code"].toInt(), -32700);

	Response = Client.Send(MakePost(R"({"jsonrpc":"2.0","id":1,"method":"initialize"})", Test.GetPort()));
	QCOMPARE(Response.Status, 200);
	QVERIFY(Response.GetHeader("Mcp-Session-Id").isEmpty());

	// The client asked to close the connection.
	QVERIFY(Client.Socket.state() == QAbstractSocket::ConnectedState);
	Response = Client.Send(MakePost(gListTools, Test.GetPort(), "Connection: close\r\n"));
	QCOMPARE(Response.Status, 200);
	QCOMPARE(Response.GetHeader("Connection"), QByteArray("close"));
	QVERIFY(Client.WaitClosed());

	Test.Server->Stop();
	QVERIFY(!Test.Server->IsRunning());
	QVERIFY(Test.Server->GetUrl().isEmpty());
}

void lcTests::McpServerRejectsRequests_data()
{
	QTest::addColumn<QByteArray>("Request");
	QTest::addColumn<int>("Status");

	const QByteArray Type = "Content-Type: application/json\r\n";
	const QByteArray Local = "Host: 127.0.0.1:PORT\r\n";

	QTest::newRow("get") << "GET /mcp HTTP/1.1\r\n" + Local + "\r\n" << 405;
	QTest::newRow("options") << "OPTIONS /mcp HTTP/1.1\r\n" + Local + "Origin: http://localhost:PORT\r\nAccess-Control-Request-Method: POST\r\n\r\n" << 405;
	QTest::newRow("path") << "GET / HTTP/1.1\r\n" + Local + "\r\n" << 404;
	QTest::newRow("host") << "POST /mcp HTTP/1.1\r\nHost: example.com:PORT\r\n" + Type + "Content-Length: 2\r\n\r\n{}" << 403;
	QTest::newRow("origin") << "POST /mcp HTTP/1.1\r\n" + Local + Type + "Origin: https://example.com\r\nContent-Length: 2\r\n\r\n{}" << 403;
	QTest::newRow("host before body") << "POST /mcp HTTP/1.1\r\nHost: example.com:PORT\r\n" + Type + "Content-Length: 100\r\n\r\n{" << 403;
	QTest::newRow("content type") << "POST /mcp HTTP/1.1\r\n" + Local + "Content-Type: text/plain\r\nContent-Length: 2\r\n\r\n{}" << 415;
	QTest::newRow("large body") << "POST /mcp HTTP/1.1\r\n" + Local + Type + "Content-Length: 5000000\r\n\r\n" + QByteArray(5000000, ' ') << 413;
	QTest::newRow("large header") << "POST /mcp HTTP/1.1\r\n" + Local + "A: " + QByteArray(100000, 'x') + "\r\n\r\n" << 431;
	QTest::newRow("chunked") << "POST /mcp HTTP/1.1\r\n" + Local + Type + "Transfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n" << 501;
	QTest::newRow("not http") << QByteArray("hello\r\n\r\n") << 400;
	QTest::newRow("protocol version") << "POST /mcp HTTP/1.1\r\n" + Local + Type + "MCP-Protocol-Version: 1999-01-01\r\nContent-Length: 2\r\n\r\n{}" << 400;
	QTest::newRow("unknown session") << "POST /mcp HTTP/1.1\r\n" + Local + Type + "Mcp-Session-Id: 123\r\nContent-Length: 2\r\n\r\n{}" << 404;
	QTest::newRow("delete unknown session") << "DELETE /mcp HTTP/1.1\r\n" + Local + "Mcp-Session-Id: 123\r\n\r\n" << 404;
	QTest::newRow("delete without session") << "DELETE /mcp HTTP/1.1\r\n" + Local + "\r\n" << 400;
}

void lcTests::McpServerRejectsRequests()
{
	QFETCH(QByteArray, Request);
	QFETCH(int, Status);

	lcMcpHttpSettings Settings;
	Settings.DrainTimeout = 200;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);
	Request.replace("PORT", QByteArray::number(Test.GetPort()));

	lcMcpTestClient Client(Test.GetPort());
	const lcMcpTestResponse Response = Client.Send(Request);

	QCOMPARE(Response.Status, Status);
	QCOMPARE(Response.GetHeader("Connection"), QByteArray("close"));
	QVERIFY(!Response.Headers.toLower().contains("access-control"));
	QVERIFY(Client.WaitClosed());

	QCOMPARE(Test.Provider.Calls, 0);
	QCOMPARE(Test.Post(gListTools).Status, 200);
}

void lcTests::McpServerSessions()
{
	lcMcpHttpSettings Settings;
	Settings.MaxSessions = 2;
	Settings.SessionTimeout = 1000;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const auto Initialize = [&Test]()
	{
		return "Mcp-Session-Id: " + Test.Post(gInitialize).GetHeader("Mcp-Session-Id") + "\r\n";
	};

	const QByteArray First = Initialize();
	QTest::qWait(5);
	const QByteArray Second = Initialize();
	QVERIFY(First != Second);
	QTest::qWait(5);
	QCOMPARE(Test.Post(gListTools, First).Status, 200);
	QTest::qWait(5);

	// The third session replaces the one that was not used for the longest time.
	const QByteArray Third = Initialize();
	QCOMPARE(Test.Post(gListTools, Second).Status, 404);
	QCOMPARE(Test.Post(gListTools, First).Status, 200);
	QCOMPARE(Test.Post(gListTools, Third).Status, 200);

	// A client can always start again.
	QCOMPARE(Test.Post(gInitialize, Second).Status, 200);

	const QByteArray Last = Initialize();
	const QByteArray Delete = "DELETE /mcp HTTP/1.1\r\nHost: localhost:" + QByteArray::number(Test.GetPort()) + "\r\n" + Last + "\r\n";
	QCOMPARE(Test.Send(Delete).Status, 204);
	QCOMPARE(Test.Send(Delete).Status, 404);
	QCOMPARE(Test.Post(gListTools, Last).Status, 404);

	const QByteArray Expired = Initialize();
	QTest::qWait(1200);
	QCOMPARE(Test.Post(gListTools, Expired).Status, 404);
}

void lcTests::McpServerSessionFlood()
{
	lcMcpHttpSettings Settings;
	Settings.MaxSessions = 3;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const auto Initialize = [&Test]()
	{
		return "Mcp-Session-Id: " + Test.Post(gInitialize).GetHeader("Mcp-Session-Id") + "\r\n";
	};

	const QByteArray First = Initialize();
	const QByteArray Second = Initialize();
	QCOMPARE(Test.Post(gListTools, First).Status, 200);
	QCOMPARE(Test.Post(gListTools, Second).Status, 200);
	QTest::qWait(5);

	// Sessions that only sent the first message are replaced before the ones that are used.
	for (int SessionIndex = 0; SessionIndex < 10; SessionIndex++)
		QVERIFY(Initialize().size() > 20);

	QCOMPARE(Test.Post(gListTools, First).Status, 200);
	QCOMPARE(Test.Post(gListTools, Second).Status, 200);
}

void lcTests::McpServerToken()
{
	lcMcpHttpSettings Settings;
	Settings.Token = "secret";

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const lcMcpTestResponse Response = Test.Post(gCallTool);
	QCOMPARE(Response.Status, 401);
	QCOMPARE(Response.GetHeader("WWW-Authenticate"), QByteArray("Bearer"));
	QCOMPARE(Test.Post(gCallTool, "Authorization: Bearer wrong\r\n").Status, 401);
	QCOMPARE(Test.Provider.Calls, 0);
	QCOMPARE(Test.Post(gCallTool, "Authorization: Bearer secret\r\n").Status, 200);
	QCOMPARE(Test.Provider.Calls, 1);
}

void lcTests::McpServerFragmentsAndPipelining()
{
	lcMcpTestHttpServer Test;
	QVERIFY(Test.Started);

	lcMcpTestClient Client(Test.GetPort());
	QVERIFY(Client.WaitConnected());

	for (const char Byte : MakePost(gCallTool, Test.GetPort()))
	{
		Client.Socket.write(&Byte, 1);
		QCoreApplication::processEvents();
	}

	QCOMPARE(Client.Read().Status, 200);
	QCOMPARE(Test.Provider.Calls, 1);

	QByteArray Requests;

	for (int Id = 0; Id < 20; Id++)
		Requests += MakePost(R"({"jsonrpc":"2.0","method":"ping","id":)" + QByteArray::number(Id) + '}', Test.GetPort());

	Client.Socket.write(Requests);

	for (int Id = 0; Id < 20; Id++)
		QCOMPARE(QJsonDocument::fromJson(Client.Read().Body).object()["id"].toInt(-1), Id);

	// A body that is larger than the read buffer, sent after waiting for permission.
	const QByteArray Large = MakePost(gListTools + QByteArray(3000000, ' '), Test.GetPort(), "Expect: 100-continue\r\n");
	const int HeaderSize = static_cast<int>(Large.indexOf("\r\n\r\n")) + 4;
	QCOMPARE(Client.Send(Large.left(HeaderSize)).Status, 100);
	QCOMPARE(Client.Send(Large.mid(HeaderSize)).Status, 200);
}

void lcTests::McpServerDisconnects()
{
	lcMcpTestHttpServer Test;
	QVERIFY(Test.Started);

	const QByteArray Request = MakePost(gCallTool, Test.GetPort());

	for (const int Size : { 0, 1, 40, static_cast<int>(Request.size()) - 1, static_cast<int>(Request.size()) })
	{
		lcMcpTestClient Client(Test.GetPort());
		QVERIFY(Client.WaitConnected());
		Client.Socket.write(Request.left(Size));
		Client.Socket.flush();
		Client.Socket.abort();
		QTest::qWait(10);
		QCOMPARE(Test.Post(gListTools).Status, 200);
	}

	// The client goes away while its tool is running.
	{
		lcMcpTestClient Client(Test.GetPort());
		QVERIFY(Client.WaitConnected());
		const int Calls = Test.Provider.Calls;

		Test.Provider.Callback = [&Client]()
		{
			Client.Socket.abort();
			QTest::qWait(50);
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		};

		Client.Socket.write(Request);
		QVERIFY(lcMcpWaitFor([&Test, Calls]() { return Test.Provider.Calls > Calls && !Test.Provider.Depth; }));
		Test.Provider.Callback = nullptr;
		QCOMPARE(Test.Post(gListTools).Status, 200);
	}

	// The server is stopped while a tool is running.
	{
		lcMcpTestClient Client(Test.GetPort());
		QVERIFY(Client.WaitConnected());

		Test.Provider.Callback = [&Test]()
		{
			Test.Server->Stop();
			QTest::qWait(10);
		};

		Client.Socket.write(Request);
		QVERIFY(Client.WaitClosed());
		QVERIFY(lcMcpWaitFor([&Test]() { return !Test.Provider.Depth; }));
		QVERIFY(!Test.Server->IsRunning());
	}

	// The server is replaced by one with another token while a tool is running, like the preferences do.
	{
		lcMcpTestHttpServer Restarted;
		QVERIFY(Restarted.Started);

		lcMcpHttpSettings Settings;
		Settings.Port = Restarted.GetPort();
		Settings.Token = "secret";

		lcMcpTestClient Client(Settings.Port);
		QVERIFY(Client.WaitConnected());

		Restarted.Provider.Callback = [&Restarted, &Settings]()
		{
			Restarted.Server.reset();
			Restarted.Server = std::make_unique<lcMcpHttpServer>(&Restarted.Protocol, Settings);
			Restarted.Started = static_cast<bool>(Restarted.Server->Start());
			QTest::qWait(10);
		};

		Client.Socket.write(MakePost(gCallTool, Settings.Port));
		QVERIFY(Client.WaitClosed());
		QVERIFY(lcMcpWaitFor([&Restarted]() { return !Restarted.Provider.Depth; }));
		QVERIFY(Restarted.Started);
		QCOMPARE(Restarted.Provider.Calls, 1);
		QCOMPARE(Restarted.Post(gListTools).Status, 401);
		QCOMPARE(Restarted.Post(gListTools, "Authorization: Bearer secret\r\n").Status, 200);
	}
}

void lcTests::McpServerTimeoutsAndLimits()
{
	lcMcpHttpSettings Settings;
	Settings.Token = "token";
	Settings.MaxConnections = 2;
	Settings.StartTimeout = 300;
	Settings.RequestTimeout = 300;
	Settings.IdleTimeout = 1000;
	Settings.DrainTimeout = 100;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const QByteArray Authorization("Authorization: Bearer token\r\n");

	// Sending more data doesn't extend the time for a request.
	lcMcpTestClient Slow(Test.GetPort());
	QVERIFY(Slow.WaitConnected());
	QElapsedTimer Timer;
	Timer.start();

	for (const char Byte : MakePost(gCallTool, Test.GetPort(), Authorization))
	{
		Slow.Socket.write(&Byte, 1);
		QTest::qWait(20);

		if (Slow.Socket.bytesAvailable() || Timer.elapsed() > 2000)
			break;
	}

	QCOMPARE(Slow.Read().Status, 408);
	QVERIFY(Slow.WaitClosed());
	QCOMPARE(Test.Provider.Calls, 0);

	// Connections without requests stay open for longer.
	lcMcpTestClient Idle(Test.GetPort());
	QCOMPARE(Idle.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
	QTest::qWait(500);
	QCOMPARE(Idle.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);

	lcMcpTestClient Second(Test.GetPort());
	QCOMPARE(Second.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);

	lcMcpTestClient Third(Test.GetPort());
	QCOMPARE(Third.Read().Status, 503);
	QVERIFY(Third.WaitClosed());

	QVERIFY(Idle.WaitClosed());
	QVERIFY(Second.WaitClosed());
	QCOMPARE(Test.Post(gListTools, Authorization).Status, 200);
}

void lcTests::McpServerSilentClients()
{
	lcMcpHttpSettings Settings;
	Settings.Token = "token";
	Settings.MaxConnections = 2;
	Settings.StartTimeout = 300;
	Settings.IdleTimeout = 60000;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const QByteArray Authorization("Authorization: Bearer token\r\n");

	// A client that was served can wait for longer than one that never sent anything.
	lcMcpTestClient Served(Test.GetPort());
	QCOMPARE(Served.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
	lcMcpTestClient Silent(Test.GetPort());
	QVERIFY(Silent.WaitConnected());
	QVERIFY(Silent.WaitClosed(2000));
	QCOMPARE(Silent.Socket.readAll(), QByteArray());
	QCOMPARE(Test.Post(gListTools, Authorization).Status, 200);
	QCOMPARE(Served.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
}

// Without a token every program is a client, so a connection isn't kept for one that does nothing.
void lcTests::McpServerWithoutToken()
{
	lcMcpHttpSettings Settings;
	Settings.MaxConnections = 4;
	Settings.StartTimeout = 1000;
	Settings.IdleTimeout = 60000;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const QByteArray Post = MakePost(gListTools, Test.GetPort());
	std::vector<std::unique_ptr<lcMcpTestClient>> Clients;

	const auto AddClient = [&]()
	{
		Clients.push_back(std::make_unique<lcMcpTestClient>(Test.GetPort()));
		QCOMPARE(Clients.back()->Send(Post).Status, 200);
	};

	// One client sends a large request, and all other ones keep their connections open.
	lcMcpTestClient Slow(Test.GetPort());
	QVERIFY(Slow.WaitConnected());
	Slow.Socket.write(Post.left(Post.size() - 5));

	for (int ClientIndex = 0; ClientIndex < 3; ClientIndex++)
		AddClient();

	// The first one has waited for less time than the second one now.
	QCOMPARE(Clients[0]->Send(Post).Status, 200);

	QElapsedTimer Timer;
	Timer.start();
	QCOMPARE(Test.Post(gListTools).Status, 200);
	QVERIFY2(Timer.elapsed() < Settings.StartTimeout, qPrintable(QString::number(Timer.elapsed())));
	QVERIFY(Clients[1]->WaitClosed());
	QCOMPARE(Clients[0]->Send(Post).Status, 200);
	Slow.Socket.write(Post.right(5));
	QCOMPARE(Slow.Read().Status, 200);

	// A client that waits for a tool isn't closed for others.
	lcMcpTestClient Running(Test.GetPort());
	int Statuses = 0;

	Test.Provider.Callback = [&]()
	{
		for (int ClientIndex = 0; ClientIndex < 10; ClientIndex++)
		{
			Clients.push_back(std::make_unique<lcMcpTestClient>(Test.GetPort()));
			Statuses += Clients.back()->WaitConnected();
		}
	};

	Running.Socket.write(MakePost(gCallTool, Test.GetPort()));
	QCOMPARE(Running.Read().Status, 200);
	QCOMPARE(Statuses, 10);

	// The connections that nobody uses are closed soon.
	lcMcpTestClient Idle(Test.GetPort());
	QCOMPARE(Idle.Send(Post).Status, 200);
	QVERIFY(Idle.WaitClosed(3000));
	QCOMPARE(Test.Post(gListTools).Status, 200);
}

// Any program on this computer can open connections, but it can't keep the clients out that have the token.
void lcTests::McpServerUntrustedClients()
{
	lcMcpHttpSettings Settings;
	Settings.Token = "token";

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const QByteArray Authorization("Authorization: Bearer token\r\n");
	const QByteArray Challenge = "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(Test.GetPort()) + "\r\nLeoCAD-Challenge: abc\r\n\r\n";
	const QByteArray WrongPost = MakePost(gListTools, Test.GetPort(), "Authorization: Bearer wrong\r\n");

	// These clients are served, one of them is still sending the body of a request, and one waits for a tool.
	lcMcpTestClient Idle(Test.GetPort());
	QCOMPARE(Idle.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
	lcMcpTestClient Slow(Test.GetPort());
	QVERIFY(Slow.WaitConnected());
	const QByteArray SlowPost = MakePost(gListTools, Test.GetPort(), Authorization);
	Slow.Socket.write(SlowPost.left(SlowPost.size() - 5));
	lcMcpTestClient Running(Test.GetPort());

	std::vector<std::unique_ptr<lcMcpTestClient>> Others;
	std::vector<int> Statuses;

	const auto Flood = [&]()
	{
		for (int ClientIndex = 0; ClientIndex < 40; ClientIndex++)
		{
			Others.push_back(std::make_unique<lcMcpTestClient>(Test.GetPort()));
			QVERIFY(Others.back()->WaitConnected());

			// Some don't send anything, others a part of a request, a challenge or a wrong token.
			if (ClientIndex % 4 == 1)
				Others.back()->Socket.write(WrongPost.left(60));
			else if (ClientIndex % 4 == 2)
				Others.back()->Socket.write(Challenge);
			else if (ClientIndex % 4 == 3)
				Others.back()->Socket.write(WrongPost);
		}
	};

	Test.Provider.Callback = [&]() { Flood(); };
	Running.Socket.write(MakePost(gCallTool, Test.GetPort(), Authorization));
	QCOMPARE(Running.Read().Status, 200);
	QCOMPARE(static_cast<int>(Others.size()), 40);

	QElapsedTimer Timer;
	Timer.start();

	for (int Round = 0; Round < 5; Round++)
	{
		Flood();
		QCOMPARE(Test.Post(gListTools, Authorization).Status, 200);
	}

	// Without waiting for a timeout.
	QVERIFY2(Timer.elapsed() < Settings.StartTimeout, qPrintable(QString::number(Timer.elapsed())));

	Slow.Socket.write(SlowPost.right(5));
	QCOMPARE(Slow.Read().Status, 200);
	QCOMPARE(Idle.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);

	// Nobody is thrown out if all connections belong to clients with the token.
	std::vector<std::unique_ptr<lcMcpTestClient>> Clients;

	for (int ClientIndex = 0; ClientIndex < Settings.MaxConnections - 3; ClientIndex++)
	{
		Clients.push_back(std::make_unique<lcMcpTestClient>(Test.GetPort()));
		QCOMPARE(Clients.back()->Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
	}

	QCOMPARE(Test.Post(gListTools, Authorization).Status, 503);

	for (const std::unique_ptr<lcMcpTestClient>& Client : Clients)
		QCOMPARE(Client->Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
}

// The time to send the headers is short, but a client doesn't lose it to a tool that blocks the event loop.
void lcTests::McpServerUntrustedWhileBusy()
{
	lcMcpHttpSettings Settings;
	Settings.StartTimeout = 200;
	Settings.MaxConnections = 2;
	Settings.Token = "token";

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const QByteArray Post = MakePost(gListTools, Test.GetPort(), "Authorization: Bearer token\r\n");

	for (int Round = 0; Round < 10; Round++)
	{
		lcMcpTestClient Client(Test.GetPort());
		QVERIFY(Client.WaitConnected());
		QTest::qWait(20);
		Client.Socket.write(Post);
		Client.Socket.flush();
		QThread::msleep(250);
		QCOMPARE(Client.Read().Status, 200);
	}

	// A client with the token has the usual time for the rest of its request.
	lcMcpTestClient Slow(Test.GetPort());
	QVERIFY(Slow.WaitConnected());
	Slow.Socket.write(Post.left(Post.size() - 5));
	QTest::qWait(400);
	Slow.Socket.write(Post.right(5));
	QCOMPARE(Slow.Read().Status, 200);

	// Others don't, whatever they send.
	lcMcpTestClient Partial(Test.GetPort());
	QVERIFY(Partial.WaitConnected());
	QElapsedTimer Timer;
	Timer.start();

	for (int ByteIndex = 0; ByteIndex < 60 && !Partial.Socket.bytesAvailable(); ByteIndex++)
	{
		Partial.Socket.write(Post.mid(ByteIndex, 1));
		QTest::qWait(20);
	}

	QCOMPARE(Partial.Read().Status, 408);
	QVERIFY2(Timer.elapsed() < 1000, qPrintable(QString::number(Timer.elapsed())));
}

void lcTests::McpServerChallenge()
{
	lcMcpHttpSettings Settings;
	Settings.StartTimeout = 300;
	Settings.IdleTimeout = 60000;
	Settings.Token = "token";
	Settings.Secret = "secret";

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);
	const QByteArray Port = QByteArray::number(Test.GetPort());
	const auto MakeChallenge = [](const QByteArray& Headers)
	{
		return "GET /mcp HTTP/1.1\r\n" + Headers + "LeoCAD-Challenge: abc\r\n\r\n";
	};

	// The answer depends on everything, and the connection can be used for a request that has a token.
	lcMcpTestClient Client(Test.GetPort());
	const lcMcpTestResponse Response = Client.Send(MakeChallenge("Host: 127.0.0.1:" + Port + "\r\n"));
	QCOMPARE(Response.Status, 204);
	QCOMPARE(Response.GetHeader("leocad-proof"), lcMcpMakeProof("secret", Test.GetPort(), "abc"));
	QVERIFY(!Response.Headers.contains("token"));
	QVERIFY(!Response.Headers.contains("secret"));
	QVERIFY(lcMcpMakeProof("secret", 1, "abc") != lcMcpMakeProof("secret", 2, "abc"));
	QVERIFY(lcMcpMakeProof("secret", 1, "abc") != lcMcpMakeProof("other", 1, "abc"));
	QVERIFY(lcMcpMakeProof("secret", 1, "abc") != lcMcpMakeProof("secret", 1, "abd"));
	QCOMPARE(Client.Send(MakePost(gListTools, Test.GetPort(), "Authorization: Bearer token\r\n")).Status, 200);

	// It's not a way around the token, and other sites can't use it.
	lcMcpTestClient NoToken(Test.GetPort());
	QCOMPARE(NoToken.Send(MakeChallenge("Host: 127.0.0.1:" + Port + "\r\n")).Status, 204);
	QCOMPARE(NoToken.Send(MakePost(gListTools, Test.GetPort())).Status, 401);
	QCOMPARE(Test.Send(MakeChallenge("Host: example.com:" + Port + "\r\n")).Status, 403);
	QCOMPARE(Test.Send(MakeChallenge("Host: 127.0.0.1:" + Port + "\r\nOrigin: https://example.com\r\n")).Status, 403);

	// Anyone can send it, so the connection doesn't stay open for long.
	lcMcpTestClient Waiting(Test.GetPort());
	QCOMPARE(Waiting.Send(MakeChallenge("Host: 127.0.0.1:" + Port + "\r\n")).Status, 204);
	QVERIFY(Waiting.WaitClosed(2000));
}

void lcTests::McpServerFullWithRequest()
{
	lcMcpHttpSettings Settings;
	Settings.Token = "token";
	Settings.MaxConnections = 1;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);

	const QByteArray Authorization("Authorization: Bearer token\r\n");

	lcMcpTestClient First(Test.GetPort());
	QCOMPARE(First.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);

	// The client must receive the response although its request is still being sent.
	for (int ClientIndex = 0; ClientIndex < 20; ClientIndex++)
	{
		lcMcpTestClient Client(Test.GetPort());
		QCOMPARE(Client.Send(MakePost(gListTools + QByteArray(3000000, ' '), Test.GetPort(), Authorization)).Status, 503);
	}

	QCOMPARE(First.Send(MakePost(gListTools, Test.GetPort(), Authorization)).Status, 200);
}

void lcTests::McpServerStalledClient()
{
	lcMcpHttpSettings Settings;
	Settings.MaxConnections = 1;
	Settings.RequestTimeout = 200;

	lcMcpTestHttpServer Test(Settings);
	QVERIFY(Test.Started);
	Test.Provider.Text = QString(16 * 1024 * 1024, 'x');

	// The client sends two requests and never reads the first response, so the second one has to wait.
	lcMcpTestClient Stalled(Test.GetPort());
	Stalled.Socket.setReadBufferSize(1);
	QVERIFY(Stalled.WaitConnected());
	Stalled.Socket.write(MakePost(gCallTool, Test.GetPort()) + MakePost(gCallTool, Test.GetPort()));
	QVERIFY(lcMcpWaitFor([&Test]() { return Test.Provider.Calls == 1; }));

	// Its connection can be used by others after a while.
	QVERIFY(lcMcpWaitFor([&Test]() { return Test.Post(gListTools).Status == 200; }));
	QCOMPARE(Test.Provider.Calls, 1);
}

void lcTests::McpServerNestedEvents()
{
	lcMcpTestHttpServer Test;
	QVERIFY(Test.Started);

	lcMcpTestClient First(Test.GetPort());
	lcMcpTestClient Second(Test.GetPort());
	QVERIFY(First.WaitConnected());
	QVERIFY(Second.WaitConnected());

	// Process the events of the second request while the first one is running.
	Test.Provider.Callback = [&Test, &Second]()
	{
		if (Test.Provider.Calls == 1)
			Second.Socket.write(MakePost(gCallTool, Test.GetPort()));

		QTest::qWait(100);
	};

	QCOMPARE(First.Send(MakePost(gCallTool, Test.GetPort())).Status, 200);
	QCOMPARE(Second.Read().Status, 200);
	QCOMPARE(Test.Provider.Calls, 2);
	QCOMPARE(Test.Provider.MaxDepth, 1);
}

void lcTests::McpServerPortInUse()
{
	QTcpServer Other;
	QVERIFY(Other.listen(QHostAddress::LocalHost));

	lcMcpServerTestToolProvider Provider;
	lcMcpProtocol Protocol(&Provider, "1.2", QString());
	lcMcpHttpSettings Settings;
	Settings.Port = Other.serverPort();

	lcMcpHttpServer Server(&Protocol, Settings);
	const lcResult<void> Result = Server.Start();
	QVERIFY(!Result);
	QVERIFY(Result.error().contains(QString::number(Settings.Port)));
	QVERIFY(!Server.IsRunning());
}
