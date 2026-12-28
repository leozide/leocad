#pragma once

// The part of HTTP/1.1 that is needed by the MCP server and by the proxy for other clients: writing and parsing requests and responses, and deciding which requests to accept.
// Doesn't use sockets, so it can be tested on its own.

#include <QByteArray>
#include <optional>
#include <utility>
#include <vector>

constexpr int LC_MCP_HTTP_MAX_HEADER_SIZE = 16 * 1024; // Request line and headers, including the empty line.
constexpr int LC_MCP_HTTP_MAX_BODY_SIZE = 4 * 1024 * 1024;
constexpr int LC_MCP_HTTP_MAX_RESPONSE_SIZE = 256 * 1024 * 1024; // The largest images and models are much smaller.

struct lcMcpHttpMessage
{
	// Returns nothing if the header is missing, the name must be in lower case.
	std::optional<QByteArray> GetHeader(const char* Name) const;

	std::vector<std::pair<QByteArray, QByteArray>> Headers; // Names are in lower case.
	QByteArray Body;
};

struct lcMcpHttpRequest : lcMcpHttpMessage
{
	QByteArray Method;
	QByteArray Path; // Without the query.
	bool KeepAlive = true;
};

struct lcMcpHttpResponse : lcMcpHttpMessage
{
	int Status = 0;
};

enum class lcMcpHttpParserState
{
	Headers, // Waiting for the end of the headers.
	Body, // The headers are complete, waiting for the rest of the body.
	Complete,
	Error // The connection can't be used for other requests.
};

// Parses the requests of a connection from data that can be split at any position and can include more than one request.
class lcMcpHttpParser
{
public:
	lcMcpHttpParserState Append(const QByteArray& Data);

	// Removes a complete request and starts parsing the data that follows it, use GetState() to check for another request.
	lcMcpHttpRequest TakeRequest();

	lcMcpHttpParserState GetState() const
	{
		return mState;
	}

	// The body is empty until the request is taken.
	const lcMcpHttpRequest& GetRequest() const
	{
		return mRequest;
	}

	// Returns the HTTP status code to send if the state is Error.
	int GetErrorStatus() const
	{
		return mErrorStatus;
	}

	// Returns true if no part of a request was received.
	bool IsIdle() const
	{
		return mState == lcMcpHttpParserState::Headers && mBuffer.isEmpty();
	}

protected:
	void Parse();
	int ParseHeaders(const QByteArray& Block);
	int ParseRequestLine(const QByteArray& Line);
	int ParseHeaderLine(const QByteArray& Line);
	int CheckHeaders();

	lcMcpHttpParserState mState = lcMcpHttpParserState::Headers;
	int mErrorStatus = 0;
	QByteArray mBuffer;
	int mScanOffset = 0;
	int mLineStart = 0;
	int mHeaderSize = 0;
	int mBodySize = 0;
	bool mVersion11 = true;
	lcMcpHttpRequest mRequest;
};

// Parses the response to the only request of a connection from data that can be split at any position.
class lcMcpHttpResponseParser
{
public:
	lcMcpHttpParserState Append(const QByteArray& Data);

	// Must be called when the server closes the connection, which can be the end of the body.
	lcMcpHttpParserState Finish();

	// Returns true if the server sent the status 102 before the response.
	bool IsProcessing() const
	{
		return mProcessing;
	}

	// The body is empty until the state is Complete.
	const lcMcpHttpResponse& GetResponse() const
	{
		return mResponse;
	}

protected:
	bool ParseHeaders(const QByteArray& Block);

	lcMcpHttpParserState mState = lcMcpHttpParserState::Headers;
	QByteArray mBuffer;
	int mBodySize = -1; // Up to the end of the connection if it's negative.
	bool mProcessing = false;
	lcMcpHttpResponse mResponse;
};

// Headers of the request that asks the server to prove that it's the instance of LeoCAD that wrote the runtime file, and of its answer.
constexpr char LC_MCP_CHALLENGE_HEADER[] = "leocad-challenge";
constexpr char LC_MCP_PROOF_HEADER[] = "leocad-proof";

// Header of the requests that want the status 102 if the reply takes longer, so that the client can send others in the meantime. Its value isn't used.
constexpr char LC_MCP_PROGRESS_HEADER[] = "leocad-progress";

// Returns true for that request. It's accepted without a token, because the client must not send one before it knows the server.
bool lcMcpIsChallenge(const lcMcpHttpRequest& Request);

// Checks everything that doesn't depend on the body or the session: Host, Origin, bearer token, path, method and content type.
// An empty token disables the token check. Returns 0 if the request can be handled or the HTTP status code of the error.
int lcMcpCheckHttpRequest(const lcMcpHttpRequest& Request, quint16 Port, const QByteArray& Token);

// Uses the reason phrase as the body of errors. Header values must not include data from the request.
QByteArray lcMcpMakeHttpResponse(int Status, const QByteArray& Body, bool KeepAlive, const std::vector<std::pair<QByteArray, QByteArray>>& Headers = {});

// Makes a request for the MCP server at a port of this computer.
QByteArray lcMcpMakeHttpRequest(const QByteArray& Method, quint16 Port, const QByteArray& Body, bool KeepAlive, const std::vector<std::pair<QByteArray, QByteArray>>& Headers = {});
