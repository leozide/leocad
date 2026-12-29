#pragma once

#include "lc_mcphttp.h"
#include "lc_result.h"
#include <QElapsedTimer>
#include <QMutex>
#include <QTcpSocket>
#include <QThread>
#include <QWaitCondition>
#include <atomic>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class lcMcpCall;
class lcMcpProtocol;

// The stdio transport of MCP: each line of standard input is a message, and each line of standard output is a reply.

constexpr int LC_MCP_MAX_LINE_SIZE = 4 * 1024 * 1024; // The same as the body of an HTTP request, because lines can be forwarded.

struct lcMcpLine
{
	QByteArray Text; // Without the end of the line, empty if the line was too long.
	bool TooLong = false;
};

// Splits data that can be fragmented at any position into lines, ignores the empty ones.
class lcMcpLineParser
{
public:
	explicit lcMcpLineParser(int MaxSize = LC_MCP_MAX_LINE_SIZE)
		: mMaxSize(MaxSize)
	{
	}

	std::vector<lcMcpLine> Append(const char* Data, int Size);

	// Returns the last line if it doesn't have an end of line.
	std::optional<lcMcpLine> Finish();

protected:
	void AppendFragment(const char* Data, int Size);

	int mMaxSize;
	QByteArray mBuffer;
	bool mTooLong = false;
};

// Hands lines over from the thread that reads them, all functions are thread-safe.
class lcMcpLineQueue
{
public:
	// Waits while too much data is queued, returns false if the queue was cancelled.
	bool Push(lcMcpLine Line);
	std::optional<lcMcpLine> Pop();

	// No more lines will be added.
	void Close();
	void Cancel();

	// Returns true if the queue was closed and all lines were removed.
	bool IsFinished() const;

protected:
	mutable QMutex mMutex;
	QWaitCondition mCondition;
	std::deque<lcMcpLine> mLines;
	qint64 mSize = 0;
	bool mClosed = false;
	bool mCancelled = false;
};

// Keeps standard output for MCP and sends everything else that is written to it to standard error, including output from other libraries.
// Must be called before anything else can use standard output.
lcResult<void> lcMcpCaptureStdOut();

// Base class for the threads that wait for a pipe.
class lcMcpPipeThread : public QThread
{
	Q_OBJECT

public:
	lcMcpPipeThread();
	~lcMcpPipeThread();

	bool IsValid() const;

	// Interrupts a thread that is waiting for the pipe. Returns false if it's still running, in that case it can't be deleted.
	bool Interrupt();

protected:
	void run() override;
	virtual void Run() = 0;

	// Return 0 or false after errors and after Interrupt().
	int Read(char* Data, int Size);
	bool Write(const char* Data, int Size);

	std::atomic<bool> mInterrupted{ false };

#ifdef Q_OS_WIN
	std::atomic<quint32> mThreadId{ 0 };
#else
	bool WaitForPipe(int File, short Events);

	int mWakePipe[2] = { -1, -1 };
#endif
};

class lcMcpInputThread : public lcMcpPipeThread
{
	Q_OBJECT

public:
	explicit lcMcpInputThread(const std::shared_ptr<lcMcpLineQueue>& Queue)
		: mQueue(Queue)
	{
	}

signals:
	void QueueChanged();

protected:
	void Run() override;

	std::shared_ptr<lcMcpLineQueue> mQueue;
};

// Writes in its own thread because a client that doesn't read would block the user interface.
class lcMcpOutputThread : public lcMcpPipeThread
{
	Q_OBJECT

public:
	void WriteData(const QByteArray& Data);

	// Stops the thread after it wrote what is pending.
	void Finish();

signals:
	void DataWritten(bool Success);

protected:
	void Run() override;

	QMutex mMutex;
	QWaitCondition mCondition;
	QByteArray mPending;
	bool mFinish = false;
};

// Decides what to do with the messages from standard input.
class lcMcpMessageHandler : public QObject
{
	Q_OBJECT

public:
	virtual bool IsReady() const
	{
		return true;
	}

	// Must emit Replied() once, with an empty reply if there is nothing to send. It can be emitted later. Or Running(), and then RepliedLater() once.
	virtual void HandleMessage(const QByteArray& Message) = 0;

	// Returns the reply to a message that arrives while a tool blocks the event loop, see Polled().
	virtual QByteArray HandlePolledMessage(const QByteArray& Message)
	{
		Q_UNUSED(Message);

		return QByteArray();
	}

	// Stops everything that is running, without a reply.
	virtual void Cancel()
	{
	}

signals:
	void Replied(const QByteArray& Reply);
	void Ready();

	// The last message started something that takes longer. The next one can be handled now, and its reply can be the first one.
	void Running();
	void RepliedLater(const QByteArray& Reply);

	// A tool blocks the event loop, HandlePolledMessage() can be used now.
	void Polled();
};

// Handles messages in this process.
class lcMcpLocalHandler : public lcMcpMessageHandler
{
	Q_OBJECT

public:
	// The protocol is borrowed and must outlive the handler.
	explicit lcMcpLocalHandler(lcMcpProtocol* Protocol);
	~lcMcpLocalHandler();

	bool IsReady() const override;
	void HandleMessage(const QByteArray& Message) override;
	QByteArray HandlePolledMessage(const QByteArray& Message) override;
	void Cancel() override;

protected:
	lcMcpProtocol* mProtocol;
	std::unique_ptr<lcMcpCall> mCall; // The last message, null if it has a reply or is running.
	std::vector<std::unique_ptr<lcMcpCall>> mRunningCalls;
};

enum class lcMcpHttpClientError
{
	None,
	Refused, // Nothing uses the port.
	NotConnected,
	NotVerified, // The server isn't the instance of LeoCAD that wrote the runtime file, or it's not ready to answer.
	NoResponse, // The connection was closed or lost before the end of the response.
	InvalidResponse
};

// Sends a single request to the instance of LeoCAD that wrote the runtime file of a port. Any program can use the port after LeoCAD is closed, so the server
// has to prove that it knows the secret in the file first. The token and the request are only sent after that, on the same connection.
// Unlike QNetworkAccessManager, it never sends a request twice and doesn't follow redirects.
class lcMcpHttpClient : public QObject
{
	Q_OBJECT

public:
	lcMcpHttpClient(quint16 Port, QObject* Parent);
	~lcMcpHttpClient();

	// Only checks the server.
	void Verify();
	void Send(const QByteArray& Method, const QByteArray& Body, const std::vector<std::pair<QByteArray, QByteArray>>& Headers);

	bool IsFinished() const
	{
		return mFinished;
	}

	lcMcpHttpClientError GetError() const
	{
		return mError;
	}

	QString GetErrorString() const
	{
		return mSocket.errorString();
	}

	const lcMcpHttpResponse& GetResponse() const
	{
		return mParser.GetResponse();
	}

signals:
	// The server started something that takes longer, see LC_MCP_PROGRESS_HEADER.
	void Processing();
	void Finished();

protected:
	void ReadInput();
	void HandleProof();
	void SocketError(QAbstractSocket::SocketError Error);
	void Finish(lcMcpHttpClientError Error);

	quint16 mPort;
	QTcpSocket mSocket;
	QByteArray mChallenge;
	QByteArray mMethod; // Empty if there is no request.
	QByteArray mBody;
	std::vector<std::pair<QByteArray, QByteArray>> mHeaders;
	lcMcpHttpResponseParser mParser;
	lcMcpHttpClientError mError = lcMcpHttpClientError::None;
	bool mConnected = false;
	bool mVerified = false;
	bool mFinished = false;
};

enum class lcMcpProbeStatus
{
	Found,
	Nobody, // The port is free.
	Other, // The port is used by something that can't be used as a proxy.
	Busy // The port is used by a program that accepts connections but doesn't answer.
};

struct lcMcpProbeResult
{
	lcMcpProbeStatus Status;
	QString Message; // Empty if the status is Found or Nobody.
};

// Forwards messages to the HTTP server of another instance of LeoCAD that belongs to the same user.
class lcMcpProxyHandler : public lcMcpMessageHandler
{
	Q_OBJECT

public:
	explicit lcMcpProxyHandler(quint16 Port);

	void HandleMessage(const QByteArray& Message) override;

	// Closes the connections, which stops the tools.
	void Cancel() override;

	// Checks if the server is LeoCAD. Writes to the log each time the interval expires, because LeoCAD doesn't answer while it's busy.
	lcMcpProbeResult Probe(int Timeout, int LogInterval);

	// Tells the server that the session is over, doesn't wait longer than the timeout.
	void EndSession(int Timeout);

protected:
	std::vector<std::pair<QByteArray, QByteArray>> MakeHeaders() const;
	void ForwardMessage(const QByteArray& Message);
	void HandleReply(const lcMcpHttpClient& Client, const QByteArray& Message);
	void SendReply(const lcMcpHttpClient& Client, const QByteArray& Reply);
	void SetSession(const lcMcpHttpResponse& Response);
	static bool WaitForClient(const lcMcpHttpClient& Client, int Timeout);

	quint16 mPort;
	QString mUrl;
	QByteArray mSessionId;
	QByteArray mProtocolVersion;
	std::set<lcMcpHttpClient*> mClients;
	std::set<const lcMcpHttpClient*> mRunningClients; // The ones that the next messages don't wait for.
};

// Used if the server is busy when this process starts. Rejects messages until it answers, and forwards them from then on.
class lcMcpRetryHandler : public lcMcpMessageHandler
{
	Q_OBJECT

public:
	// The handler is borrowed and must outlive this object. The error is the message of its first probe.
	lcMcpRetryHandler(lcMcpProxyHandler* ProxyHandler, const QString& Error, int ProbeTimeout = 2000, int ProbeInterval = 5000);

	void HandleMessage(const QByteArray& Message) override;
	void Cancel() override;

	bool IsConnected() const
	{
		return mConnected;
	}

protected:
	lcMcpProxyHandler* mProxyHandler;
	QString mError;
	int mProbeTimeout;
	int mProbeInterval; // In milliseconds. The messages between two probes are rejected at once.
	QElapsedTimer mLastProbe;
	bool mConnected = false;
};

// Handles the messages from standard input in the order they arrive. The next message waits until the reply to the previous one was written, or until the handler
// says that it's running. Everything that is still running some time after the client closed its end of the pipe is stopped.
class lcMcpStdio : public QObject
{
	Q_OBJECT

public:
	// The handler is borrowed and must outlive this object.
	explicit lcMcpStdio(lcMcpMessageHandler* Handler, int CloseTimeout = 1000);
	~lcMcpStdio();

	// Requires a call to lcMcpCaptureStdOut() first.
	lcResult<void> Start();

signals:
	// The client is gone and there is nothing left to do.
	void Closed();

protected:
	virtual void Write(const QByteArray& Data);

	void ScheduleLine();
	void HandleLine();
	void Poll();
	bool IsCloseTimeoutExpired();
	static QByteArray MakeTooLongReply();
	void SendReply(const QByteArray& Reply);
	void SendLaterReply(const QByteArray& Reply);
	void Close();
	void WriteFinished(bool Success);

	lcMcpMessageHandler* mHandler;
	std::shared_ptr<lcMcpLineQueue> mQueue;
	std::unique_ptr<lcMcpInputThread> mInputThread;
	std::unique_ptr<lcMcpOutputThread> mOutputThread;
	bool mHandlingLine = false;
	bool mWritingReply = false; // To the last line.
	bool mClosed = false;
	int mRunningCount = 0;
	int mCloseTimeout; // In milliseconds, so that a script can send its messages and then wait for the replies of tools that are fast.
	QElapsedTimer mCloseTimer; // Invalid if the client is still there, or if nothing is running.
};
