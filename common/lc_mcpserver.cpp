#include "lc_global.h"
#include "lc_mcpserver.h"
#include "lc_mcpprotocol.h"
#include "lc_mcpruntime.h"
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>

constexpr int LC_MCP_READ_BUFFER_SIZE = 256 * 1024;
constexpr int LC_MCP_MAX_REJECTED_CONNECTIONS = 16; // Connections over the limit that are still receiving the error.

class lcMcpHttpConnection : public QObject
{
public:
	lcMcpHttpConnection(lcMcpHttpServer* Server, QTcpSocket* Socket);
	~lcMcpHttpConnection();

	void ScheduleRequest();
	void Reject();
	void Abort();

	bool IsRejected() const
	{
		return mRejected;
	}

protected:
	enum class lcTimeout
	{
		Start, // Waiting for the first request, a client could open connections only to use them up.
		Idle,
		Request,
		Drain,
		Disconnect
	};

	void ReadInput();
	void HandleRequest();
	void SendError(int Status);
	void Disconnect();
	void StartTimeout(lcTimeout Timeout);
	void TimeoutExpired();

	lcMcpHttpServer* mServer;
	QTcpSocket* mSocket;
	QTimer mTimer;
	lcTimeout mTimeout = lcTimeout::Start;
	lcMcpHttpParser mParser;
	qint64 mStalledBytes = 0;
	bool mRequestAccepted = false;
	bool mClosing = false;
	bool mRejected = false;
};

lcMcpHttpConnection::lcMcpHttpConnection(lcMcpHttpServer* Server, QTcpSocket* Socket)
	: mServer(Server), mSocket(Socket)
{
	mServer->mConnections.insert(this);

	mSocket->setParent(this);
	mSocket->setReadBufferSize(LC_MCP_READ_BUFFER_SIZE);
	mTimer.setSingleShot(true);

	connect(mSocket, &QTcpSocket::readyRead, this, [this]() { ReadInput(); });
	connect(mSocket, &QTcpSocket::bytesWritten, this, [this]() { ScheduleRequest(); });
	connect(mSocket, &QTcpSocket::disconnected, this, [this]() { mClosing = true; deleteLater(); });
	connect(&mTimer, &QTimer::timeout, this, [this]() { TimeoutExpired(); });

	StartTimeout(lcTimeout::Start);
}

lcMcpHttpConnection::~lcMcpHttpConnection()
{
	mServer->mConnections.erase(this);

	// Closing the socket emits signals that must not reach a partially destroyed connection.
	mSocket->disconnect(this);
}

void lcMcpHttpConnection::Reject()
{
	mRejected = true;
	SendError(503);
}

void lcMcpHttpConnection::Abort()
{
	mClosing = true;
	mSocket->abort();
	deleteLater();
}

void lcMcpHttpConnection::ReadInput()
{
	if (mClosing)
	{
		mSocket->readAll();
		return;
	}

	// Leave the data in the socket while there is a request to handle, to limit what a client can make us store.
	while (mSocket->bytesAvailable() > 0 && (mParser.GetState() == lcMcpHttpParserState::Headers || mParser.GetState() == lcMcpHttpParserState::Body))
		mParser.Append(mSocket->readAll());

	const lcMcpHttpParserState State = mParser.GetState();

	if (State == lcMcpHttpParserState::Error)
	{
		SendError(mParser.GetErrorStatus());
		return;
	}

	if (State != lcMcpHttpParserState::Headers && !mRequestAccepted)
	{
		// Reject requests without waiting for their body.
		if (const int Status = lcMcpCheckHttpRequest(mParser.GetRequest(), mServer->GetPort(), mServer->mSettings.Token))
		{
			SendError(Status);
			return;
		}

		mRequestAccepted = true;

		if (State == lcMcpHttpParserState::Body && mParser.GetRequest().GetHeader("expect").value_or(QByteArray()).toLower() == "100-continue")
			mSocket->write("HTTP/1.1 100 Continue\r\n\r\n");
	}

	if (!mParser.IsIdle() && mTimeout != lcTimeout::Request)
		StartTimeout(lcTimeout::Request);

	if (State == lcMcpHttpParserState::Complete)
		ScheduleRequest();
}

void lcMcpHttpConnection::ScheduleRequest()
{
	// Return to the event loop between requests to keep the application responsive, and to never run a tool inside a signal of the socket.
	QTimer::singleShot(0, this, [this]() { HandleRequest(); });
}

void lcMcpHttpConnection::HandleRequest()
{
	// Tools can process events. In that case the server schedules the waiting requests when the tool is done.
	if (mClosing || mServer->mProtocol->IsBusy() || mParser.GetState() != lcMcpHttpParserState::Complete || !mRequestAccepted)
		return;

	// Don't let responses pile up if the client doesn't read them, bytesWritten() will continue from here.
	if (mSocket->bytesToWrite() > 0)
		return;

	mTimer.stop();
	mRequestAccepted = false;

	const lcMcpHttpRequest Request = mParser.TakeRequest();
	const QPointer<lcMcpHttpConnection> Connection(this);
	const lcMcpHttpServer::lcResponse Response = mServer->HandleRequest(Request);

	// The client can disconnect or the server can stop if the tool processes events.
	if (!Connection || mClosing)
		return;

	const bool KeepAlive = Request.KeepAlive && Response.Status < 400;

	mSocket->write(lcMcpMakeHttpResponse(Response.Status, Response.Body, KeepAlive, Response.Headers));

	if (!KeepAlive)
	{
		Disconnect();
		return;
	}

	// Anyone can send a challenge, so it doesn't keep the connection open.
	StartTimeout(lcMcpIsChallenge(Request) ? lcTimeout::Start : lcTimeout::Idle);

	// Continue with what was received in the meantime.
	ReadInput();
}

void lcMcpHttpConnection::SendError(int Status)
{
	mClosing = true;
	mSocket->write(lcMcpMakeHttpResponse(Status, QByteArray(), false));

	if (mParser.GetState() == lcMcpHttpParserState::Complete)
		Disconnect();
	else
	{
		// Closing a socket that has unread data can discard the response before the client reads it.
		mSocket->readAll();
		StartTimeout(lcTimeout::Drain);
	}
}

void lcMcpHttpConnection::Disconnect()
{
	mClosing = true;
	StartTimeout(lcTimeout::Disconnect);
	mSocket->disconnectFromHost();
}

void lcMcpHttpConnection::StartTimeout(lcTimeout Timeout)
{
	mTimeout = Timeout;

	switch (Timeout)
	{
	case lcTimeout::Idle:
		mTimer.start(mServer->mSettings.IdleTimeout);
		break;

	case lcTimeout::Start:
	case lcTimeout::Request:
	case lcTimeout::Disconnect:
		mTimer.start(mServer->mSettings.RequestTimeout);
		break;

	case lcTimeout::Drain:
		mTimer.start(mServer->mSettings.DrainTimeout);
		break;
	}
}

void lcMcpHttpConnection::TimeoutExpired()
{
	switch (mTimeout)
	{
	case lcTimeout::Start:
	case lcTimeout::Idle:
	case lcTimeout::Disconnect:
		Abort();
		break;

	case lcTimeout::Request:
		if (mParser.GetState() != lcMcpHttpParserState::Complete)
			SendError(408);
		else if (mSocket->bytesToWrite() > 0 && mSocket->bytesToWrite() == mStalledBytes)
			Abort();
		else
		{
			// A request that is complete is only waiting for a tool, or for the client to read the previous response.
			mStalledBytes = mSocket->bytesToWrite();
			StartTimeout(lcTimeout::Request);
		}
		break;

	case lcTimeout::Drain:
		Disconnect();
		break;
	}
}

lcMcpHttpServer::lcMcpHttpServer(lcMcpProtocol* Protocol, const lcMcpHttpSettings& Settings)
	: mProtocol(Protocol), mSettings(Settings), mServer(new QTcpServer(this))
{
	// Don't listen on a proxy that was configured for the application.
	mServer->setProxy(QNetworkProxy::NoProxy);
	mSessionClock.start();

	connect(mServer, &QTcpServer::newConnection, this, [this]() { AcceptConnections(); });
	connect(mProtocol, &lcMcpProtocol::Idle, this, [this]()
	{
		for (lcMcpHttpConnection* Connection : mConnections)
			Connection->ScheduleRequest();
	});
}

lcMcpHttpServer::~lcMcpHttpServer()
{
	while (!mConnections.empty())
		delete *mConnections.begin();
}

lcResult<void> lcMcpHttpServer::Start()
{
	if (!mServer->listen(QHostAddress::LocalHost, mSettings.Port))
		return lcUnexpected(tr("Could not listen on 127.0.0.1:%1: %2").arg(QString::number(mSettings.Port), mServer->errorString()));

	return {};
}

void lcMcpHttpServer::Stop()
{
	mServer->close();
	mSessions.clear();

	for (lcMcpHttpConnection* Connection : std::vector<lcMcpHttpConnection*>(mConnections.begin(), mConnections.end()))
		Connection->Abort();
}

bool lcMcpHttpServer::IsRunning() const
{
	return mServer->isListening();
}

quint16 lcMcpHttpServer::GetPort() const
{
	return mServer->serverPort();
}

QString lcMcpHttpServer::GetUrl() const
{
	return IsRunning() ? QString::fromLatin1("http://127.0.0.1:%1/mcp").arg(GetPort()) : QString();
}

void lcMcpHttpServer::AcceptConnections()
{
	while (QTcpSocket* Socket = mServer->nextPendingConnection())
	{
		const auto RejectedCount = std::count_if(mConnections.begin(), mConnections.end(), [](const lcMcpHttpConnection* Connection) { return Connection->IsRejected(); });
		const bool Reject = static_cast<int>(mConnections.size() - RejectedCount) >= mSettings.MaxConnections;

		// Rejected connections also need some time to receive the response, but not without a limit.
		if (Reject && RejectedCount >= LC_MCP_MAX_REJECTED_CONNECTIONS)
		{
			Socket->abort();
			Socket->deleteLater();
			continue;
		}

		lcMcpHttpConnection* Connection = new lcMcpHttpConnection(this, Socket);

		if (Reject)
			Connection->Reject();
	}
}

static bool lcMcpIsInitializeRequest(const QByteArray& Body)
{
	// Avoid parsing large messages twice.
	if (!Body.contains("\"initialize\""))
		return false;

	return QJsonDocument::fromJson(Body).object().value(QLatin1String("method")).toString() == QLatin1String("initialize");
}

lcMcpHttpServer::lcResponse lcMcpHttpServer::HandleRequest(const lcMcpHttpRequest& Request)
{
	const std::optional<QByteArray> SessionId = Request.GetHeader("mcp-session-id");

	RemoveExpiredSessions();

	if (lcMcpIsChallenge(Request))
		return { 204, QByteArray(), { { LC_MCP_PROOF_HEADER, lcMcpMakeProof(mSettings.Secret, GetPort(), Request.GetHeader(LC_MCP_CHALLENGE_HEADER).value_or(QByteArray())) } } };

	if (Request.Method == "DELETE")
	{
		if (!SessionId)
			return { 400, QByteArray(), {} };

		return { mSessions.erase(*SessionId) ? 204 : 404, QByteArray(), {} };
	}

	const bool Initialize = lcMcpIsInitializeRequest(Request.Body);

	if (!Initialize)
	{
		// Sessions are optional because simple clients don't keep track of them.
		if (SessionId && !UpdateSession(*SessionId))
			return { 404, QByteArray(), {} };

		const std::optional<QByteArray> ProtocolVersion = Request.GetHeader("mcp-protocol-version");

		if (ProtocolVersion && !lcMcpProtocol::IsSupportedProtocolVersion(QString::fromLatin1(*ProtocolVersion)))
			return { 400, QByteArray(), {} };
	}

	const QPointer<lcMcpHttpServer> Server(this);

	const QByteArray Body = mProtocol->HandleBytes(Request.Body);

	if (!Server)
		return { 503, QByteArray(), {} };

	if (Body.isEmpty())
		return { 202, QByteArray(), {} };

	if (Initialize && QJsonDocument::fromJson(Body).object().contains(QLatin1String("result")))
		return { 200, Body, { { "Mcp-Session-Id", CreateSession() } } };

	return { 200, Body, {} };
}

QByteArray lcMcpHttpServer::CreateSession()
{
	if (mSessions.size() >= mSettings.MaxSessions)
	{
		// Prefer the ones that never did anything, so that a client that only initializes can't end the sessions of the others.
		mSessions.erase(std::min_element(mSessions.begin(), mSessions.end(), [](const auto& First, const auto& Second)
		{
			if (First.second.Used != Second.second.Used)
				return !First.second.Used;

			return First.second.LastRequest < Second.second.LastRequest;
		}));
	}

	// Random UUIDs come from the random number generator of the system.
	const QByteArray SessionId = QUuid::createUuid().toRfc4122().toHex();

	mSessions[SessionId] = lcSession{ mSessionClock.elapsed(), false };

	return SessionId;
}

bool lcMcpHttpServer::UpdateSession(const QByteArray& SessionId)
{
	const auto SessionIt = mSessions.find(SessionId);

	if (SessionIt == mSessions.end())
		return false;

	SessionIt->second = lcSession{ mSessionClock.elapsed(), true };

	return true;
}

void lcMcpHttpServer::RemoveExpiredSessions()
{
	const qint64 Oldest = mSessionClock.elapsed() - mSettings.SessionTimeout;

	for (auto SessionIt = mSessions.begin(); SessionIt != mSessions.end();)
	{
		if (SessionIt->second.LastRequest < Oldest)
			SessionIt = mSessions.erase(SessionIt);
		else
			SessionIt++;
	}
}
