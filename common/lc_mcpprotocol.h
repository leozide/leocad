#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <memory>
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

// A tool that goes on after the function that started it has returned, so that the event loop can run. Deleting it stops the tool, which must not leave
// something half done.
class lcMcpTask : public QObject
{
	Q_OBJECT

public:
	struct lcProgress
	{
		int Done;
		int Total;
	};

	// Does the rest at once and returns the result instead of sending the signal, for callers that can't wait for it. Doesn't process events.
	virtual lcMcpToolResult Run() = 0;

	virtual std::optional<lcProgress> GetProgress() const
	{
		return std::nullopt;
	}

	// Ends the tool with an error, which must not leave something half done either.
	void Stop(const QString& Error);

signals:
	// Sent once, and never before the function that started the tool has returned. The receiver can delete the task later.
	void Finished(const lcMcpToolResult& Result);

protected:
	virtual void Cancel() = 0;
	void Finish(const lcMcpToolResult& Result);

	bool mFinished = false;
};

struct lcMcpStartedTool
{
	lcMcpToolResult Result;
	std::unique_ptr<lcMcpTask> Task; // Null if the tool is done, the result isn't used otherwise.
};

class lcMcpToolProvider
{
public:
	virtual ~lcMcpToolProvider() = default;

	virtual QJsonArray ListTools() const = 0;
	virtual bool HasTool(const QString& Name) const = 0;
	virtual lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) = 0;

	// The same for a caller that can wait for a task.
	virtual lcMcpStartedTool StartTool(const QString& Name, const QJsonObject& Arguments);

	// Returns true if a tool that is running will probably be done in a moment, and it's better to wait for it than to return an error.
	virtual bool MustWait(const QString& Name, const QJsonObject& Arguments) const;

	// Called instead of CallTool() from the function that is set below.
	virtual lcMcpToolResult CallToolWhilePolling(const QString& Name, const QJsonObject& Arguments);

	// A tool that can't return to the event loop for a long time has to call this function in between. It answers messages that don't need the project, and
	// returns false if the tool has to stop because its client canceled it or is gone.
	void SetPollFunction(const std::function<bool()>& PollFunction)
	{
		mPollFunction = PollFunction;
	}

protected:
	std::function<bool()> mPollFunction;
};

// Checks a value against a subset of JSON Schema: type (a name or a list of names), required, properties,
// additionalProperties: false, enum, minimum, maximum, maxLength, items and maxItems.
// Returns an empty string if the value is valid, or an error that names the path of the first offending value.
QString lcMcpValidateSchema(const QJsonValue& Value, const QJsonObject& Schema, const QString& Path = QString());

class lcMcpProtocol;

// A message or a batch that is being handled. Belongs to the transport, and stops a tool that is still running when it's deleted.
class lcMcpCall : public QObject
{
	Q_OBJECT

public:
	// The protocol is borrowed and must outlive the call. A client can only cancel its own calls, and nothing if it's empty.
	lcMcpCall(lcMcpProtocol* Protocol, const QByteArray& Client);
	~lcMcpCall();

	lcMcpCall(const lcMcpCall&) = delete;
	lcMcpCall& operator=(const lcMcpCall&) = delete;

	// Must not be called while the protocol is busy. The signals can be sent before this returns, and the call can be deleted in the last one.
	void Start(const QByteArray& Json);

signals:
	// The reply comes later, other messages can be handled until then.
	void Running();

	// The reply is empty if there is nothing to send back.
	void Finished(const QByteArray& Reply);

protected:
	friend class lcMcpProtocol;

	enum class lcState
	{
		New,
		Waiting, // For another tool.
		Running,
		Finished
	};

	lcMcpProtocol* mProtocol;
	QByteArray mClient;
	QJsonValue mId;
	QString mToolName;
	QJsonObject mArguments;
	std::unique_ptr<lcMcpTask> mTask;
	lcState mState = lcState::New;
};

// Only knows the calls that aren't finished, so a single instance can serve any number of sessions and transports.
// It handles one message at a time. Tools can process events, so all transports must check IsBusy() before they
// handle a message, and keep it until Idle() is emitted if it returns true. Tools that run as a task don't make it busy.
// Batches are handled as a whole, their tools never run as a task.
class lcMcpProtocol : public QObject
{
	Q_OBJECT

public:
	// The tool provider is borrowed and must outlive the protocol.
	lcMcpProtocol(lcMcpToolProvider* ToolProvider, const QString& ServerVersion, const QString& Instructions);
	~lcMcpProtocol();

	lcMcpProtocol(const lcMcpProtocol&) = delete;
	lcMcpProtocol& operator=(const lcMcpProtocol&) = delete;

	// Returns the response, or nothing if the message was a notification or a response.
	std::optional<QJsonObject> HandleMessage(const QJsonObject& Message);

	bool IsBusy() const
	{
		return mBusy;
	}

	// Returns true while Polled() is sent. The transports can call HandlePolledBytes() then, although the protocol is busy.
	bool IsPolling() const
	{
		return mPolling;
	}

	// Parses and handles a message or a batch, returns an empty array if there is nothing to send back. Waits for all tools.
	QByteArray HandleBytes(const QByteArray& Json);

	// The same in the middle of a tool. Only answers what doesn't need the project, and returns an error for everything else.
	QByteArray HandlePolledBytes(const QByteArray& Json, const QByteArray& Client);

	// Ends all calls of a client without a reply.
	void CancelCalls(const QByteArray& Client);

	static bool IsSupportedProtocolVersion(const QString& ProtocolVersion);
	static QJsonObject MakeError(const QJsonValue& Id, lcJsonRpcError Code, const QString& Message);

	// Makes the reply to a message or a batch that could not be handled, empty if it only has notifications and responses.
	static QByteArray MakeErrorReply(const QByteArray& Json, lcJsonRpcError Code, const QString& Message);

signals:
	void Idle();

	// A tool that blocks the event loop gives the transports the chance to look at their connections. The receiver must not process events.
	void Polled();

protected:
	friend class lcMcpCall;

	void StartCall(lcMcpCall* Call, const QByteArray& Json);
	void RemoveCall(lcMcpCall* Call);
	void CancelCalls(const QByteArray& Client, const std::optional<QJsonValue>& Id);
	void EndCall(lcMcpCall* Call);
	void StartWaitingCall();

	// Runs a function that returns the reply to a call, or nothing if there is none yet.
	void RunCall(lcMcpCall* Call, const std::function<std::optional<QByteArray>()>& Function);
	std::optional<QByteArray> StartCallTool(lcMcpCall* Call);
	bool Poll();

	QByteArray HandleDocument(const QJsonDocument& Document);
	bool GetToolCall(const QJsonObject& Message, QString& Name, QJsonObject& Arguments) const;
	static QByteArray ToBytes(const QJsonObject& Response);
	static QByteArray MakeParseError(const QJsonParseError& ParseError);
	static QJsonObject MakeResult(const QJsonValue& Id, const QJsonObject& Result);
	static QJsonObject MakeToolResult(const QJsonValue& Id, const lcMcpToolResult& ToolResult);

	QJsonObject Initialize(const QJsonValue& Id, const QJsonObject& Params) const;
	QJsonObject CallTool(const QJsonValue& Id, const QJsonObject& Params);

	lcMcpToolProvider* mToolProvider;
	QString mServerVersion;
	QString mInstructions;
	bool mBusy = false;
	bool mPolling = false;
	std::vector<lcMcpCall*> mCalls; // The ones that aren't finished, in the order they arrived.
	QPointer<lcMcpCall> mCurrentCall; // The one that makes the protocol busy, or null if it's gone.
	bool mCurrentCanceled = false;
	QTimer mWaitTimer;
};
