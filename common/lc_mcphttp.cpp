#include "lc_global.h"
#include "lc_mcphttp.h"

static bool lcMcpIsHttpToken(const QByteArray& Text)
{
	return !Text.isEmpty() && std::all_of(Text.begin(), Text.end(), [](char Character)
	{
		return (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z') || (Character >= '0' && Character <= '9') ||
		       (Character != 0 && strchr("!#$%&'*+-.^_`|~", Character));
	});
}

std::optional<QByteArray> lcMcpHttpMessage::GetHeader(const char* Name) const
{
	for (const auto& [HeaderName, Value] : Headers)
		if (HeaderName == Name)
			return Value;

	return std::nullopt;
}

lcMcpHttpParserState lcMcpHttpParser::Append(const QByteArray& Data)
{
	if (mState != lcMcpHttpParserState::Error)
	{
		mBuffer += Data;
		Parse();
	}

	return mState;
}

lcMcpHttpRequest lcMcpHttpParser::TakeRequest()
{
	Q_ASSERT(mState == lcMcpHttpParserState::Complete);

	lcMcpHttpRequest Request = std::move(mRequest);

	Request.Body = mBuffer.mid(mHeaderSize, mBodySize);
	mBuffer.remove(0, mHeaderSize + mBodySize);

	mRequest = lcMcpHttpRequest();
	mState = lcMcpHttpParserState::Headers;
	mScanOffset = 0;
	mLineStart = 0;
	mHeaderSize = 0;
	mBodySize = 0;

	Parse();

	return Request;
}

void lcMcpHttpParser::Parse()
{
	while (mState == lcMcpHttpParserState::Headers && mScanOffset < mBuffer.size())
	{
		const char Character = mBuffer.at(mScanOffset);
		const char Previous = mScanOffset > 0 ? mBuffer.at(mScanOffset - 1) : 0;
		const bool Control = static_cast<uchar>(Character) < 0x20 || Character == 0x7f;

		// Lines must end with CR LF, neither character is valid on its own.
		if ((Character == '\n') != (Previous == '\r') || (Control && Character != '\r' && Character != '\n' && Character != '\t'))
			mErrorStatus = 400;
		else if (mScanOffset >= LC_MCP_HTTP_MAX_HEADER_SIZE)
			mErrorStatus = 431;

		mScanOffset++;

		if (!mErrorStatus && Character == '\n')
		{
			if (mScanOffset - mLineStart == 2)
			{
				mHeaderSize = mScanOffset;
				mErrorStatus = ParseHeaders(mBuffer.left(mHeaderSize - 2));
				mState = lcMcpHttpParserState::Body;
			}

			mLineStart = mScanOffset;
		}

		if (mErrorStatus)
		{
			mState = lcMcpHttpParserState::Error;
			mBuffer.clear();
		}
	}

	if (mState == lcMcpHttpParserState::Body && mBuffer.size() - mHeaderSize >= mBodySize)
		mState = lcMcpHttpParserState::Complete;
}

int lcMcpHttpParser::ParseHeaders(const QByteArray& Block)
{
	bool RequestLine = true;

	for (int LineStart = 0; LineStart < Block.size();)
	{
		const int LineEnd = static_cast<int>(Block.indexOf('\r', LineStart));
		const QByteArray Line = Block.mid(LineStart, LineEnd - LineStart);
		const int Status = RequestLine ? ParseRequestLine(Line) : ParseHeaderLine(Line);

		if (Status)
			return Status;

		RequestLine = false;
		LineStart = LineEnd + 2;
	}

	return RequestLine ? 400 : CheckHeaders();
}

int lcMcpHttpParser::ParseRequestLine(const QByteArray& Line)
{
	const QList<QByteArray> Parts = Line.split(' ');

	if (Parts.size() != 3)
		return 400;

	const QByteArray& Target = Parts[1];
	const QByteArray& Version = Parts[2];

	const bool ValidTarget = std::all_of(Target.begin(), Target.end(), [](char Character)
	{
		return Character > 0x20 && Character < 0x7f;
	});

	if (!lcMcpIsHttpToken(Parts[0]) || !ValidTarget || (!Target.startsWith('/') && Target != "*"))
		return 400;

	if (Version != "HTTP/1.1" && Version != "HTTP/1.0")
		return Version.startsWith("HTTP/") ? 505 : 400;

	const int Query = static_cast<int>(Target.indexOf('?'));

	mRequest.Method = Parts[0];
	mRequest.Path = Query < 0 ? Target : Target.left(Query);
	mVersion11 = Version == "HTTP/1.1";

	return 0;
}

int lcMcpHttpParser::ParseHeaderLine(const QByteArray& Line)
{
	const int Colon = static_cast<int>(Line.indexOf(':'));

	// This also rejects continuation lines and spaces before the colon.
	if (Colon < 0 || !lcMcpIsHttpToken(Line.left(Colon)))
		return 400;

	mRequest.Headers.emplace_back(Line.left(Colon).toLower(), Line.mid(Colon + 1).trimmed());

	return 0;
}

int lcMcpHttpParser::CheckHeaders()
{
	for (const char* Name : { "host", "origin", "authorization", "content-type", "content-length", "mcp-session-id", "mcp-protocol-version" })
	{
		const auto Count = std::count_if(mRequest.Headers.begin(), mRequest.Headers.end(), [Name](const std::pair<QByteArray, QByteArray>& Header)
		{
			return Header.first == Name;
		});

		if (Count > 1)
			return 400;
	}

	if (mVersion11 && !mRequest.GetHeader("host"))
		return 400;

	const std::optional<QByteArray> ContentLength = mRequest.GetHeader("content-length");

	if (mRequest.GetHeader("transfer-encoding"))
		return ContentLength ? 400 : 501;

	if (ContentLength)
	{
		if (ContentLength->isEmpty())
			return 400;

		// Clamp the size instead of letting it overflow, and look at every character before reporting that it's too large.
		for (const char Character : *ContentLength)
		{
			if (Character < '0' || Character > '9')
				return 400;

			mBodySize = std::min(mBodySize * 10 + (Character - '0'), LC_MCP_HTTP_MAX_BODY_SIZE + 1);
		}

		if (mBodySize > LC_MCP_HTTP_MAX_BODY_SIZE)
			return 413;
	}
	else if (mRequest.Method == "POST")
		return 411;

	mRequest.KeepAlive = mVersion11;

	for (const auto& [Name, Value] : mRequest.Headers)
		if (Name == "connection")
			for (const QByteArray& Option : Value.toLower().split(','))
				if (Option.trimmed() == "close")
					mRequest.KeepAlive = false;

	return 0;
}

lcMcpHttpParserState lcMcpHttpResponseParser::Append(const QByteArray& Data)
{
	if (mState == lcMcpHttpParserState::Complete || mState == lcMcpHttpParserState::Error)
		return mState;

	mBuffer += Data;

	while (mState == lcMcpHttpParserState::Headers)
	{
		const int HeaderSize = static_cast<int>(mBuffer.left(LC_MCP_HTTP_MAX_HEADER_SIZE).indexOf("\r\n\r\n"));

		if (HeaderSize < 0)
		{
			// Don't wait for the end of something that isn't HTTP.
			const QByteArray Prefix("HTTP/1.");

			if (mBuffer.size() >= LC_MCP_HTTP_MAX_HEADER_SIZE || mBuffer.left(Prefix.size()) != Prefix.left(static_cast<int>(mBuffer.size())))
				mState = lcMcpHttpParserState::Error;

			return mState;
		}

		if (!ParseHeaders(mBuffer.left(HeaderSize)))
		{
			mState = lcMcpHttpParserState::Error;
			return mState;
		}

		mBuffer.remove(0, HeaderSize + 4);

		// Informational responses are followed by the real one.
		if (mResponse.Status >= 200)
			mState = lcMcpHttpParserState::Body;
		else if (mResponse.Status == 102)
			mProcessing = true;
	}

	if (mBuffer.size() > LC_MCP_HTTP_MAX_RESPONSE_SIZE)
		mState = lcMcpHttpParserState::Error;
	else if (mBodySize >= 0 && mBuffer.size() >= mBodySize)
	{
		mResponse.Body = mBuffer.left(mBodySize);
		mState = lcMcpHttpParserState::Complete;
	}

	return mState;
}

lcMcpHttpParserState lcMcpHttpResponseParser::Finish()
{
	if (mState == lcMcpHttpParserState::Body && mBodySize < 0)
	{
		mResponse.Body = mBuffer;
		mState = lcMcpHttpParserState::Complete;
	}
	else if (mState != lcMcpHttpParserState::Complete)
		mState = lcMcpHttpParserState::Error;

	return mState;
}

bool lcMcpHttpResponseParser::ParseHeaders(const QByteArray& Block)
{
	const QList<QByteArray> Lines = Block.split('\n');
	const QByteArray StatusLine = Lines.first().trimmed();
	bool Ok = false;

	mResponse = lcMcpHttpResponse();
	mResponse.Status = StatusLine.mid(9, 3).toInt(&Ok);

	if (!Ok || mResponse.Status < 100 || !StatusLine.startsWith("HTTP/1.") || StatusLine.mid(8, 1) != " ")
		return false;

	for (int LineIndex = 1; LineIndex < Lines.size(); LineIndex++)
	{
		const QByteArray& Line = Lines[LineIndex];
		const int Colon = static_cast<int>(Line.indexOf(':'));

		if (Colon < 0 || !lcMcpIsHttpToken(Line.left(Colon)))
			return false;

		mResponse.Headers.emplace_back(Line.left(Colon).toLower(), Line.mid(Colon + 1).trimmed());
	}

	// LeoCAD never uses it.
	if (mResponse.GetHeader("transfer-encoding"))
		return false;

	const std::optional<QByteArray> ContentLength = mResponse.GetHeader("content-length");

	if (mResponse.Status == 204 || mResponse.Status == 304)
		mBodySize = 0;
	else if (ContentLength)
	{
		mBodySize = ContentLength->toInt(&Ok);

		return Ok && mBodySize >= 0 && mBodySize <= LC_MCP_HTTP_MAX_RESPONSE_SIZE;
	}

	return true;
}

static bool lcMcpIsLocalHost(const QByteArray& Host, quint16 Port)
{
	const QByteArray Suffix = ':' + QByteArray::number(Port);
	const QByteArray Name = Host.toLower();

	return Name == "127.0.0.1" + Suffix || Name == "localhost" + Suffix || Name == "[::1]" + Suffix;
}

static bool lcMcpIsLocalOrigin(const QByteArray& Origin, quint16 Port)
{
	const QByteArray Suffix = ':' + QByteArray::number(Port);

	return Origin == "http://127.0.0.1" + Suffix || Origin == "http://localhost" + Suffix;
}

static bool lcMcpIsAuthorized(const QByteArray& Authorization, const QByteArray& Token)
{
	const QByteArray Scheme = "bearer ";

	if (Authorization.left(Scheme.size()).toLower() != Scheme)
		return false;

	// Compare hashes, so that the time doesn't depend on the length of the token or on how much of it is right.
	const QByteArray Hash = QCryptographicHash::hash(Authorization.mid(Scheme.size()).trimmed(), QCryptographicHash::Sha256);
	const QByteArray TokenHash = QCryptographicHash::hash(Token, QCryptographicHash::Sha256);
	int Difference = 0;

	for (int Index = 0; Index < TokenHash.size(); Index++)
		Difference |= Hash.at(Index) ^ TokenHash.at(Index);

	return Difference == 0;
}

bool lcMcpIsChallenge(const lcMcpHttpRequest& Request)
{
	return Request.Method == "GET" && Request.Path == "/mcp" && Request.GetHeader(LC_MCP_CHALLENGE_HEADER);
}

int lcMcpCheckHttpRequest(const lcMcpHttpRequest& Request, quint16 Port, const QByteArray& Token)
{
	// Web pages can't change these headers, so these checks keep out other sites, including the ones that rebind their name to this address.
	if (!lcMcpIsLocalHost(Request.GetHeader("host").value_or(QByteArray()), Port))
		return 403;

	const std::optional<QByteArray> Origin = Request.GetHeader("origin");

	if (Origin && !lcMcpIsLocalOrigin(*Origin, Port))
		return 403;

	if (lcMcpIsChallenge(Request))
		return 0;

	if (!Token.isEmpty() && !lcMcpIsAuthorized(Request.GetHeader("authorization").value_or(QByteArray()), Token))
		return 401;

	if (Request.Path != "/mcp")
		return 404;

	if (Request.Method == "DELETE")
		return 0;

	// There are no events to send from the server, and OPTIONS isn't supported to deny CORS requests.
	if (Request.Method != "POST")
		return 405;

	const QByteArray ContentType = Request.GetHeader("content-type").value_or(QByteArray());

	return ContentType.split(';').first().trimmed().toLower() == "application/json" ? 0 : 415;
}

static QByteArray lcMcpGetHttpReason(int Status)
{
	switch (Status)
	{
	case 200:
		return "OK";
	case 202:
		return "Accepted";
	case 204:
		return "No Content";
	case 400:
		return "Bad Request";
	case 401:
		return "Unauthorized";
	case 403:
		return "Forbidden";
	case 404:
		return "Not Found";
	case 405:
		return "Method Not Allowed";
	case 408:
		return "Request Timeout";
	case 411:
		return "Length Required";
	case 413:
		return "Payload Too Large";
	case 415:
		return "Unsupported Media Type";
	case 431:
		return "Request Header Fields Too Large";
	case 501:
		return "Not Implemented";
	case 503:
		return "Service Unavailable";
	case 505:
		return "HTTP Version Not Supported";
	default:
		return "Error";
	}
}

QByteArray lcMcpMakeHttpResponse(int Status, const QByteArray& Body, bool KeepAlive, const std::vector<std::pair<QByteArray, QByteArray>>& Headers)
{
	const QByteArray Reason = lcMcpGetHttpReason(Status);
	const bool Error = Status >= 400;
	const QByteArray Content = Error ? Reason + '\n' : Body;
	QByteArray Response = "HTTP/1.1 " + QByteArray::number(Status) + ' ' + Reason + "\r\n";

	if (!Content.isEmpty())
		Response += Error ? "Content-Type: text/plain\r\n" : "Content-Type: application/json\r\n";

	if (Status != 204)
		Response += "Content-Length: " + QByteArray::number(Content.size()) + "\r\n";

	if (Status == 401)
		Response += "WWW-Authenticate: Bearer\r\n";
	else if (Status == 405)
		Response += "Allow: POST, DELETE\r\n";

	for (const auto& [Name, Value] : Headers)
		Response += Name + ": " + Value + "\r\n";

	Response += "Cache-Control: no-store\r\n";

	if (!KeepAlive)
		Response += "Connection: close\r\n";

	return Response + "\r\n" + Content;
}

QByteArray lcMcpMakeHttpRequest(const QByteArray& Method, quint16 Port, const QByteArray& Body, bool KeepAlive, const std::vector<std::pair<QByteArray, QByteArray>>& Headers)
{
	QByteArray Request = Method + " /mcp HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(Port) + "\r\n";

	if (!KeepAlive)
		Request += "Connection: close\r\n";

	for (const auto& [Name, Value] : Headers)
		Request += Name + ": " + Value + "\r\n";

	if (Method == "POST")
		Request += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(Body.size()) + "\r\n";

	return Request + "\r\n" + Body;
}
