#include "lc_global.h"
#include "lc_tests.h"
#include "lc_mcpprotocol.h"

class lcMcpTestToolProvider : public lcMcpToolProvider
{
public:
	QJsonArray ListTools() const override
	{
		return QJsonArray{ QJsonObject{ { "name", "echo" }, { "inputSchema", QJsonObject{ { "type", "object" } } } } };
	}

	bool HasTool(const QString& Name) const override
	{
		return Name == "echo" || Name == "fail" || Name == "image";
	}

	lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) override
	{
		Calls.append(Name);

		if (Name == "fail")
			return lcMcpToolResult::Error("It broke");

		if (Name == "image")
		{
			lcMcpToolResult Result = lcMcpToolResult::Success("Two images", QJsonArray{ 1 });
			Result.Images.push_back(lcMcpImage{ "image/png", QByteArray("\x00\xff\x10png", 6) });
			Result.Images.push_back(lcMcpImage{ "image/jpeg", QByteArray("jpg") });
			return Result;
		}

		return lcMcpToolResult::Success("Echo", Arguments);
	}

	QStringList Calls;
};

struct lcMcpTestServer
{
	lcMcpTestToolProvider Provider;
	lcMcpProtocol Protocol{ &Provider, "1.2", "Read this first" };

	QJsonDocument Handle(const QByteArray& Json)
	{
		return QJsonDocument::fromJson(Protocol.HandleBytes(Json));
	}
};

void lcTests::McpInvalidMessages_data()
{
	QTest::addColumn<QByteArray>("Message");
	QTest::addColumn<int>("Code");
	QTest::addColumn<QJsonValue>("Id");

	const QJsonValue Null(QJsonValue::Null);

	QTest::newRow("empty") << QByteArray() << -32700 << Null;
	QTest::newRow("truncated") << QByteArray("{\"jsonrpc\":\"2.0\",") << -32700 << Null;
	QTest::newRow("empty batch") << QByteArray("[]") << -32600 << Null;
	QTest::newRow("empty object") << QByteArray("{}") << -32600 << Null;
	QTest::newRow("no version") << QByteArray(R"({"id":1,"method":"ping"})") << -32600 << QJsonValue(1);
	QTest::newRow("wrong version") << QByteArray(R"({"jsonrpc":"1.0","id":1,"method":"ping"})") << -32600 << QJsonValue(1);
	QTest::newRow("no method") << QByteArray(R"({"jsonrpc":"2.0","id":"a"})") << -32600 << QJsonValue("a");
	QTest::newRow("numeric method") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":2})") << -32600 << QJsonValue(1);
	QTest::newRow("null id") << QByteArray(R"({"jsonrpc":"2.0","id":null,"method":"ping"})") << -32600 << Null;
	QTest::newRow("object id") << QByteArray(R"({"jsonrpc":"2.0","id":{},"method":"ping"})") << -32600 << Null;
	QTest::newRow("unknown method") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"resources/list"})") << -32601 << QJsonValue(1);
	QTest::newRow("array params") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":[]})") << -32602 << QJsonValue(1);
	QTest::newRow("initialize without version") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"initialize"})") << -32602 << QJsonValue(1);
	QTest::newRow("call without name") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{}})") << -32602 << QJsonValue(1);
	QTest::newRow("call with array arguments") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"echo","arguments":[]}})") << -32602 << QJsonValue(1);
	QTest::newRow("unknown tool") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"other"}})") << -32602 << QJsonValue(1);
}

void lcTests::McpInvalidMessages()
{
	QFETCH(QByteArray, Message);
	QFETCH(int, Code);
	QFETCH(QJsonValue, Id);

	lcMcpTestServer Server;
	const QJsonObject Response = Server.Handle(Message).object();

	QCOMPARE(Response["jsonrpc"].toString(), QString("2.0"));
	QVERIFY(Response.contains("id"));
	QCOMPARE(Response["id"], Id);
	QCOMPARE(Response["error"].toObject()["code"].toInt(), Code);
	QVERIFY(!Response["error"].toObject()["message"].toString().isEmpty());
	QVERIFY(!Response.contains("result"));
	QVERIFY(Server.Provider.Calls.isEmpty());
}

void lcTests::McpNotificationsGetNoReply()
{
	lcMcpTestServer Server;

	QVERIFY(Server.Protocol.HandleBytes(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").isEmpty());
	QVERIFY(Server.Protocol.HandleBytes(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":1}})").isEmpty());
	QVERIFY(Server.Protocol.HandleBytes(R"({"jsonrpc":"2.0","method":"unknown"})").isEmpty());
	QVERIFY(Server.Protocol.HandleBytes(R"({"jsonrpc":"2.0","method":"tools/call","params":{"name":"echo"}})").isEmpty());
	QVERIFY(Server.Protocol.HandleBytes(R"({"jsonrpc":"2.0","id":7,"result":{}})").isEmpty());
	QVERIFY(!Server.Protocol.HandleMessage(QJsonObject{ { "jsonrpc", "2.0" }, { "method", "notifications/initialized" } }));
	QVERIFY(Server.Provider.Calls.isEmpty());
}

void lcTests::McpBatches()
{
	lcMcpTestServer Server;
	const QJsonDocument Response = Server.Handle(R"([{"jsonrpc":"2.0","id":1,"method":"ping"},{"jsonrpc":"2.0","method":"notifications/initialized"},5,{"jsonrpc":"2.0","id":"b","method":"nope"}])");

	QVERIFY(Response.isArray());

	const QJsonArray Responses = Response.array();

	QCOMPARE(Responses.size(), 3);
	QCOMPARE(Responses[0].toObject()["id"].toInt(), 1);
	QVERIFY(Responses[0].toObject()["result"].isObject());
	QVERIFY(Responses[1].toObject()["id"].isNull());
	QCOMPARE(Responses[1].toObject()["error"].toObject()["code"].toInt(), -32600);
	QCOMPARE(Responses[2].toObject()["id"].toString(), QString("b"));
	QCOMPARE(Responses[2].toObject()["error"].toObject()["code"].toInt(), -32601);

	QVERIFY(Server.Protocol.HandleBytes(R"([{"jsonrpc":"2.0","method":"notifications/initialized"}])").isEmpty());
}

void lcTests::McpInitialize_data()
{
	QTest::addColumn<QString>("Requested");
	QTest::addColumn<QString>("Expected");

	for (const char* Version : { "2025-06-18", "2025-03-26", "2024-11-05" })
		QTest::newRow(Version) << QString(Version) << QString(Version);

	QTest::newRow("newer") << QString("2099-01-01") << QString("2025-06-18");
	QTest::newRow("older") << QString("2024-10-07") << QString("2025-06-18");
}

void lcTests::McpInitialize()
{
	QFETCH(QString, Requested);
	QFETCH(QString, Expected);

	lcMcpTestServer Server;
	const QJsonObject Params{ { "protocolVersion", Requested }, { "capabilities", QJsonObject() } };
	const std::optional<QJsonObject> Response = Server.Protocol.HandleMessage(QJsonObject{ { "jsonrpc", "2.0" }, { "id", "init" }, { "method", "initialize" }, { "params", Params } });

	QVERIFY(Response);
	QCOMPARE((*Response)["id"].toString(), QString("init"));

	const QJsonObject Result = (*Response)["result"].toObject();

	QCOMPARE(Result["protocolVersion"].toString(), Expected);
	QCOMPARE(Result["capabilities"].toObject(), (QJsonObject{ { "tools", QJsonObject() } }));
	QCOMPARE(Result["serverInfo"].toObject(), (QJsonObject{ { "name", "leocad" }, { "version", "1.2" } }));
	QCOMPARE(Result["instructions"].toString(), QString("Read this first"));
	QCOMPARE(lcMcpProtocol::IsSupportedProtocolVersion(Requested), Requested == Expected);
}

void lcTests::McpPingAndToolsList()
{
	lcMcpTestServer Server;
	const QJsonObject Ping = Server.Handle(R"({"jsonrpc":"2.0","id":1,"method":"ping"})").object();

	QVERIFY(Ping["result"].isObject());
	QVERIFY(Ping["result"].toObject().isEmpty());

	const QJsonObject List = Server.Handle(R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})").object();

	QCOMPARE(List["id"].toInt(), 2);
	QCOMPARE(List["result"].toObject()["tools"].toArray(), Server.Provider.ListTools());
}

void lcTests::McpToolCalls()
{
	lcMcpTestServer Server;
	const QJsonObject Success = Server.Handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"echo","arguments":{"a":[1,"b"]}}})").object()["result"].toObject();

	QCOMPARE(Success["isError"], QJsonValue(false));
	QCOMPARE(Success["content"].toArray(), (QJsonArray{ QJsonObject{ { "type", "text" }, { "text", "Echo" } } }));
	QCOMPARE(Success["structuredContent"].toObject(), (QJsonObject{ { "a", QJsonArray{ 1, "b" } } }));

	// Arguments are optional.
	const QJsonObject NoArguments = Server.Handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"echo"}})").object()["result"].toObject();

	QCOMPARE(NoArguments["isError"], QJsonValue(false));

	// The model has to see why a tool failed, so that isn't a protocol error.
	const QJsonObject Response = Server.Handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"fail","arguments":{}}})").object();
	const QJsonObject Failure = Response["result"].toObject();

	QVERIFY(!Response.contains("error"));
	QCOMPARE(Failure["isError"], QJsonValue(true));
	QCOMPARE(Failure["content"].toArray(), (QJsonArray{ QJsonObject{ { "type", "text" }, { "text", "It broke" } } }));
	QVERIFY(!Failure.contains("structuredContent"));
	QCOMPARE(Server.Provider.Calls, (QStringList{ "echo", "echo", "fail" }));
}

void lcTests::McpToolImages()
{
	lcMcpTestServer Server;
	const QJsonObject Result = Server.Handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"image"}})").object()["result"].toObject();
	const QJsonArray Content = Result["content"].toArray();

	QCOMPARE(Content.size(), 3);
	QCOMPARE(Content[0].toObject()["type"].toString(), QString("text"));
	QCOMPARE(Content[1].toObject(), (QJsonObject{ { "type", "image" }, { "mimeType", "image/png" }, { "data", "AP8QcG5n" } }));
	QCOMPARE(Content[2].toObject(), (QJsonObject{ { "type", "image" }, { "mimeType", "image/jpeg" }, { "data", "anBn" } }));

	// Structured content must be an object.
	QVERIFY(!Result.contains("structuredContent"));
}

void lcTests::McpSchemaValidation_data()
{
	QTest::addColumn<QByteArray>("Schema");
	QTest::addColumn<QByteArray>("Value");
	QTest::addColumn<QString>("Error");

	// Values are wrapped in an array because a JSON document can't be a scalar in all Qt versions.
	const auto Row = [](const char* Name, const char* Schema, const char* Value, const char* Error)
	{
		QTest::newRow(Name) << QByteArray(Schema) << '[' + QByteArray(Value) + ']' << QString(Error);
	};

	Row("no constraints", "{}", "5", "");
	Row("object", R"({"type":"object"})", "{}", "");
	Row("not an object", R"({"type":"object"})", "[]", "arguments: must be of type object");
	Row("array", R"({"type":"array"})", "[]", "");
	Row("not an array", R"({"type":"array"})", "{}", "arguments: must be of type array");
	Row("string", R"({"type":"string"})", "\"a\"", "");
	Row("not a string", R"({"type":"string"})", "1", "arguments: must be of type string");
	Row("boolean", R"({"type":"boolean"})", "false", "");
	Row("not a boolean", R"({"type":"boolean"})", "0", "arguments: must be of type boolean");
	Row("number", R"({"type":"number"})", "1.5", "");
	Row("not a number", R"({"type":"number"})", "\"1\"", "arguments: must be of type number");
	Row("integer", R"({"type":"integer"})", "-3", "");
	Row("whole number", R"({"type":"integer"})", "3.0", "");
	Row("not an integer", R"({"type":"integer"})", "1.5", "arguments: must be of type integer");
	Row("integer too large", R"({"type":"integer"})", "1e300", "arguments: must be of type integer");
	Row("null", R"({"type":"integer"})", "null", "arguments: must be of type integer");
	Row("first type", R"({"type":["integer","string"]})", "4", "");
	Row("second type", R"({"type":["integer","string"]})", "\"Red\"", "");
	Row("no type", R"({"type":["integer","string"]})", "true", "arguments: must be of type integer or string");

	Row("required", R"({"required":["a"]})", R"({"a":null})", "");
	Row("missing", R"({"required":["a"]})", R"({"b":1})", "a: is required");
	Row("unknown allowed", R"({"properties":{"a":{}}})", R"({"b":1})", "");
	Row("unknown", R"({"properties":{"a":{},"c":{}},"additionalProperties":false})", R"({"b":1})", "b: is not a known property, expected one of: a, c");
	Row("no properties", R"({"properties":{},"additionalProperties":false})", R"({"b":1})", "b: is not a known property, none are accepted here");

	Row("enum", R"({"enum":["obj","dae",3]})", "\"dae\"", "");
	Row("enum number", R"({"enum":["obj","dae",3]})", "3", "");
	Row("not in enum", R"({"enum":["obj","dae",3]})", "\"stl\"", "arguments: must be one of \"obj\", \"dae\", 3");

	Row("minimum", R"({"minimum":1})", "1", "");
	Row("too small", R"({"minimum":1})", "0.5", "arguments: must be at least 1");
	Row("maximum", R"({"maximum":4294967294})", "4294967294", "");
	Row("too large", R"({"maximum":4294967294})", "4294967295", "arguments: must be at most 4294967294");
	Row("max length", R"({"maxLength":3})", "\"abc\"", "");
	Row("too long", R"({"maxLength":3})", "\"abcd\"", "arguments: must have at most 3 characters");
	Row("max items", R"({"maxItems":2})", "[1,2]", "");
	Row("too many items", R"({"maxItems":2})", "[1,2,3]", "arguments: must have at most 2 items");

	Row("property path", R"({"properties":{"limit":{"type":"integer","maximum":200}}})", R"({"limit":201})", "limit: must be at most 200");

	const char* Nested = R"({"properties":{"ops":{"type":"array","items":{"type":"object","required":["op"],"properties":{"op":{"enum":["add"]},"position":{"items":{"type":"number"}}}}}}})";
	Row("nested", Nested, R"({"ops":[{"op":"add","position":[0,-24,0]}]})", "");
	Row("nested required", Nested, R"({"ops":[{"op":"add"},{}]})", "ops[1].op: is required");
	Row("nested enum", Nested, R"({"ops":[{"op":"sub"}]})", "ops[0].op: must be one of \"add\"");
	Row("nested items", Nested, R"({"ops":[{"op":"add","position":[0,"x",0]}]})", "ops[0].position[1]: must be of type number");
}

void lcTests::McpSchemaValidation()
{
	QFETCH(QByteArray, Schema);
	QFETCH(QByteArray, Value);
	QFETCH(QString, Error);

	const QJsonDocument SchemaDocument = QJsonDocument::fromJson(Schema);
	const QJsonDocument ValueDocument = QJsonDocument::fromJson(Value);

	QVERIFY(SchemaDocument.isObject());
	QCOMPARE(ValueDocument.array().size(), 1);
	QCOMPARE(lcMcpValidateSchema(ValueDocument.array().at(0), SchemaDocument.object()), Error);
}
