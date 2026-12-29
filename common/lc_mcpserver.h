#pragma once

#include "lc_mcphttp.h"
#include "lc_result.h"

class QTcpServer;
class QTcpSocket;
class lcMcpHttpConnection;
class lcMcpProtocol;

constexpr int LC_MCP_DEFAULT_PORT = 3845;
constexpr int LC_MCP_MIN_PORT = 1024;
constexpr int LC_MCP_MAX_PORT = 65535;

struct lcMcpHttpSettings
{
	quint16 Port = LC_MCP_DEFAULT_PORT; // 0 uses any free port.
	QByteArray Token; // Requires clients to send this bearer token if it's not empty.
	QByteArray Secret; // Used to answer the challenges of other processes, see lcMcpMakeProof().

	int MaxConnections = 16;
	int StartTimeout = 5 * 1000; // Time that a client has to show the token, until the end of the headers of a request, in milliseconds. Also the time between requests without a token.
	int RequestTimeout = 30 * 1000; // Time to receive a complete request of a client that is trusted.
	int IdleTimeout = 5 * 60 * 1000; // Time to keep a connection open between requests.
	int DrainTimeout = 2 * 1000; // Time to discard the rest of a rejected request, so that the client can read the response.

	size_t MaxSessions = 64;
	qint64 SessionTimeout = 24 * 60 * 60 * 1000;
};

// Serves the Streamable HTTP transport of MCP at /mcp, for local clients only.
// Everything runs in the thread of the server, requests from different connections are handled one at a time. Others can be answered while a tool runs as a
// task, or when it polls. A tool stops if its client closes the connection, or closes its session with DELETE.
// The server can be deleted while a tool is running, but not inside a signal of one of its sockets.
class lcMcpHttpServer : public QObject
{
	Q_DECLARE_TR_FUNCTIONS(lcMcpHttpServer)

public:
	// The protocol is borrowed and must outlive the server.
	lcMcpHttpServer(lcMcpProtocol* Protocol, const lcMcpHttpSettings& Settings);
	~lcMcpHttpServer();

	lcMcpHttpServer(const lcMcpHttpServer&) = delete;
	lcMcpHttpServer& operator=(const lcMcpHttpServer&) = delete;

	lcResult<void> Start();
	void Stop();

	bool IsRunning() const;
	quint16 GetPort() const;
	QString GetUrl() const;

	const lcMcpHttpSettings& GetSettings() const
	{
		return mSettings;
	}

protected:
	friend class lcMcpHttpConnection;

	struct lcResponse
	{
		int Status;
		QByteArray Body;
		std::vector<std::pair<QByteArray, QByteArray>> Headers;
	};

	void AcceptConnections();

	// Makes room for a new connection by closing the one that waits for the longest time without showing the token. Returns false if all of them did.
	bool CloseUntrustedConnection();

	// Answers the messages that arrived while a tool blocks the event loop.
	void Poll();

	// Returns the response to a request, or nothing if its body is a message for the protocol.
	std::optional<lcResponse> HandleRequest(const lcMcpHttpRequest& Request);

	// Returns the response with the reply of the protocol.
	lcResponse MakeResponse(bool Initialize, const QByteArray& Reply);

	QByteArray CreateSession();
	bool UpdateSession(const QByteArray& SessionId);
	void RemoveExpiredSessions();

	lcMcpProtocol* mProtocol;
	lcMcpHttpSettings mSettings;
	QTcpServer* mServer;
	std::set<lcMcpHttpConnection*> mConnections;
	quint64 mNextConnectionOrder = 1;

	// The protocol has no state, so sessions only exist to tell clients when they have to initialize again.
	struct lcSession
	{
		qint64 LastRequest;
		bool Used; // The client sent something after the initialize request.
	};

	std::map<QByteArray, lcSession> mSessions;
	QElapsedTimer mSessionClock;
};
