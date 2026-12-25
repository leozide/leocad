#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <optional>
#include <vector>

// JSON-RPC 2.0 and Model Context Protocol messages, independent of the transport and of the application.

enum class lcJsonRpcError
{
	ParseError = -32700,
	InvalidRequest = -32600,
	MethodNotFound = -32601,
	InvalidParams = -32602,
	ServerError = -32000 // The first code of the range that is left to implementations.
};

struct lcMcpImage
{
	QString MimeType;
	QByteArray Bytes;
};

struct lcMcpToolResult
{
	static lcMcpToolResult Success(const QString& Text, const QJsonValue& Data = QJsonValue());
	static lcMcpToolResult Error(const QString& Text);

	bool Ok = false;
	QString Text;
	std::vector<lcMcpImage> Images;
	QJsonValue Data; // Sent as structured content when it's an object.
};

class lcMcpToolProvider
{
public:
	virtual ~lcMcpToolProvider() = default;

	virtual QJsonArray ListTools() const = 0;
	virtual bool HasTool(const QString& Name) const = 0;
	virtual lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) = 0;
};

// Checks a value against a subset of JSON Schema: type (a name or a list of names), required, properties,
// additionalProperties: false, enum, minimum, maximum, maxLength, items and maxItems.
// Returns an empty string if the value is valid, or an error that names the path of the first offending value.
QString lcMcpValidateSchema(const QJsonValue& Value, const QJsonObject& Schema, const QString& Path = QString());

// Doesn't keep any state between messages, so a single instance can serve any number of sessions and transports.
// It handles one message at a time. Tools can process events, so all transports must check IsBusy() before they
// handle a message, and keep it until Idle() is emitted if it returns true.
class lcMcpProtocol : public QObject
{
	Q_OBJECT

public:
	// The tool provider is borrowed and must outlive the protocol.
	lcMcpProtocol(lcMcpToolProvider* ToolProvider, const QString& ServerVersion, const QString& Instructions);

	lcMcpProtocol(const lcMcpProtocol&) = delete;
	lcMcpProtocol& operator=(const lcMcpProtocol&) = delete;

	// Returns the response, or nothing if the message was a notification or a response.
	std::optional<QJsonObject> HandleMessage(const QJsonObject& Message);

	bool IsBusy() const
	{
		return mBusy;
	}

	// Parses and handles a message or a batch, returns an empty array if there is nothing to send back.
	QByteArray HandleBytes(const QByteArray& Json);

	static bool IsSupportedProtocolVersion(const QString& ProtocolVersion);
	static QJsonObject MakeError(const QJsonValue& Id, lcJsonRpcError Code, const QString& Message);

	// Makes the reply to a message or a batch that could not be handled, empty if it only has notifications and responses.
	static QByteArray MakeErrorReply(const QByteArray& Json, lcJsonRpcError Code, const QString& Message);

signals:
	void Idle();

protected:
	QByteArray HandleJson(const QByteArray& Json);
	static QJsonObject MakeResult(const QJsonValue& Id, const QJsonObject& Result);

	QJsonObject Initialize(const QJsonValue& Id, const QJsonObject& Params) const;
	QJsonObject CallTool(const QJsonValue& Id, const QJsonObject& Params);

	lcMcpToolProvider* mToolProvider;
	QString mServerVersion;
	QString mInstructions;
	bool mBusy = false;
};
