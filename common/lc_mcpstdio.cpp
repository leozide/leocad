#include "lc_global.h"
#include "lc_mcpstdio.h"
#include "lc_mcphttp.h"
#include "lc_mcpprotocol.h"
#include "lc_mcpruntime.h"
#include <QHostAddress>
#include <QNetworkProxy>
#include <stdio.h>

#ifdef Q_OS_WIN
#include <windows.h>
#include <io.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <unistd.h>
#endif

static_assert(LC_MCP_MAX_LINE_SIZE <= LC_MCP_HTTP_MAX_BODY_SIZE, "All lines must fit in an HTTP request.");

constexpr int LC_MCP_PIPE_BUFFER_SIZE = 64 * 1024;
constexpr int LC_MCP_THREAD_TIMEOUT = 2000;

#ifdef Q_OS_WIN
static HANDLE gMcpOutput = INVALID_HANDLE_VALUE;
#else
static int gMcpOutput = -1;
#endif

// No session of an HTTP client can have this name.
static const char gMcpStdioClient[] = "stdio";

static void lcMcpLog(const QString& Message)
{
	QTextStream(stderr, QIODevice::WriteOnly) << QLatin1String("MCP: ") << Message << QLatin1Char('\n');
}

void lcMcpLineParser::AppendFragment(const char* Data, int Size)
{
	// Leave space for a carriage return.
	if (mTooLong || Size > mMaxSize + 1 - mBuffer.size())
	{
		mTooLong = true;
		mBuffer = QByteArray();
	}
	else
		mBuffer.append(Data, Size);
}

std::vector<lcMcpLine> lcMcpLineParser::Append(const char* Data, int Size)
{
	std::vector<lcMcpLine> Lines;
	const char* const End = Data + Size;

	while (Data != End)
	{
		const char* LineEnd = std::find(Data, End, '\n');

		AppendFragment(Data, static_cast<int>(LineEnd - Data));

		if (LineEnd == End)
			break;

		if (std::optional<lcMcpLine> Line = Finish())
			Lines.push_back(std::move(*Line));

		Data = LineEnd + 1;
	}

	return Lines;
}

std::optional<lcMcpLine> lcMcpLineParser::Finish()
{
	lcMcpLine Line;

	std::swap(Line.Text, mBuffer);
	std::swap(Line.TooLong, mTooLong);

	if (Line.Text.endsWith('\r'))
		Line.Text.chop(1);

	if (Line.Text.size() > mMaxSize)
	{
		Line.Text = QByteArray();
		Line.TooLong = true;
	}

	if (!Line.TooLong && Line.Text.trimmed().isEmpty())
		return std::nullopt;

	return Line;
}

bool lcMcpLineQueue::Push(lcMcpLine Line)
{
	QMutexLocker Lock(&mMutex);

	while (mSize >= LC_MCP_MAX_LINE_SIZE && !mCancelled)
		mCondition.wait(&mMutex);

	if (mCancelled)
		return false;

	mSize += Line.Text.size() + 1;
	mLines.push_back(std::move(Line));

	return true;
}

std::optional<lcMcpLine> lcMcpLineQueue::Pop()
{
	QMutexLocker Lock(&mMutex);

	if (mLines.empty())
		return std::nullopt;

	lcMcpLine Line = std::move(mLines.front());

	mLines.pop_front();
	mSize -= Line.Text.size() + 1;
	mCondition.wakeAll();

	return Line;
}

void lcMcpLineQueue::Close()
{
	QMutexLocker Lock(&mMutex);

	mClosed = true;
}

void lcMcpLineQueue::Cancel()
{
	QMutexLocker Lock(&mMutex);

	mCancelled = true;
	mCondition.wakeAll();
}

bool lcMcpLineQueue::IsFinished() const
{
	QMutexLocker Lock(&mMutex);

	return mClosed && mLines.empty();
}

lcResult<void> lcMcpCaptureStdOut()
{
	fflush(stdout);

#ifdef Q_OS_WIN
	const HANDLE Process = GetCurrentProcess();

	if (!DuplicateHandle(Process, GetStdHandle(STD_OUTPUT_HANDLE), Process, &gMcpOutput, 0, FALSE, DUPLICATE_SAME_ACCESS))
	{
		gMcpOutput = INVALID_HANDLE_VALUE;
		return lcUnexpected(QLatin1String("Standard output is not available."));
	}

	// Redirect both the C runtime and the libraries that use the handle.
	if (_fileno(stdout) >= 0 && (_fileno(stderr) < 0 || _dup2(_fileno(stderr), _fileno(stdout)) != 0))
	{
		FILE* File;

		if (freopen_s(&File, "NUL", "w", stdout) != 0)
			return lcUnexpected(QLatin1String("Could not redirect standard output."));
	}

	SetStdHandle(STD_OUTPUT_HANDLE, GetStdHandle(STD_ERROR_HANDLE));
#else
	gMcpOutput = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);

	if (gMcpOutput == -1)
		return lcUnexpected(QLatin1String("Standard output is not available."));

	if (dup2(STDERR_FILENO, STDOUT_FILENO) == -1)
	{
		const int File = open("/dev/null", O_WRONLY);

		if (File == -1 || dup2(File, STDOUT_FILENO) == -1)
			return lcUnexpected(QLatin1String("Could not redirect standard output."));
	}

	// The client can close standard output or standard error at any time. Writes return an error instead.
	std::signal(SIGPIPE, SIG_IGN);
#endif

	return {};
}

lcMcpPipeThread::lcMcpPipeThread()
{
#ifndef Q_OS_WIN
	if (pipe(mWakePipe) == 0)
	{
		fcntl(mWakePipe[0], F_SETFD, FD_CLOEXEC);
		fcntl(mWakePipe[1], F_SETFD, FD_CLOEXEC);
	}
#endif
}

lcMcpPipeThread::~lcMcpPipeThread()
{
#ifndef Q_OS_WIN
	if (IsValid())
	{
		close(mWakePipe[0]);
		close(mWakePipe[1]);
	}
#endif
}

bool lcMcpPipeThread::IsValid() const
{
#ifdef Q_OS_WIN
	return true;
#else
	return mWakePipe[0] != -1;
#endif
}

void lcMcpPipeThread::run()
{
#ifdef Q_OS_WIN
	mThreadId = GetCurrentThreadId();
#endif

	Run();
}

#ifdef Q_OS_WIN

bool lcMcpPipeThread::Interrupt()
{
	mInterrupted = true;

	QElapsedTimer Timer;
	Timer.start();

	// The thread can be about to start another operation, so cancel until it's done.
	while (!wait(20))
	{
		if (Timer.elapsed() > LC_MCP_THREAD_TIMEOUT)
			return false;

		if (const HANDLE Thread = OpenThread(THREAD_TERMINATE, FALSE, mThreadId))
		{
			CancelSynchronousIo(Thread);
			CloseHandle(Thread);
		}
	}

	return true;
}

int lcMcpPipeThread::Read(char* Data, int Size)
{
	DWORD BytesRead = 0;

	// Writing an empty message to a pipe completes a read without data.
	while (!mInterrupted)
	{
		if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), Data, static_cast<DWORD>(Size), &BytesRead, nullptr))
			return 0;

		if (BytesRead > 0 || GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_PIPE)
			return static_cast<int>(BytesRead);
	}

	return 0;
}

bool lcMcpPipeThread::Write(const char* Data, int Size)
{
	while (Size > 0)
	{
		DWORD BytesWritten = 0;

		if (mInterrupted || !WriteFile(gMcpOutput, Data, static_cast<DWORD>(qMin(Size, LC_MCP_PIPE_BUFFER_SIZE)), &BytesWritten, nullptr))
			return false;

		Data += BytesWritten;
		Size -= static_cast<int>(BytesWritten);
	}

	return true;
}

#else

bool lcMcpPipeThread::Interrupt()
{
	mInterrupted = true;

	// The byte stays in the pipe, so the thread can't miss it.
	while (write(mWakePipe[1], "", 1) == -1 && errno == EINTR)
	{
	}

	// The thread can only block in a read if another process takes the data that was available.
	return wait(LC_MCP_THREAD_TIMEOUT);
}

bool lcMcpPipeThread::WaitForPipe(int File, short Events)
{
	pollfd Files[2] = { { File, Events, 0 }, { mWakePipe[0], POLLIN, 0 } };

	while (poll(Files, 2, -1) == -1)
		if (errno != EINTR && errno != EAGAIN)
			return false;

	// Errors are reported by the operation that follows. This includes POLLNVAL, which some systems return for devices.
	return !mInterrupted;
}

int lcMcpPipeThread::Read(char* Data, int Size)
{
	while (WaitForPipe(STDIN_FILENO, POLLIN))
	{
		const ssize_t BytesRead = read(STDIN_FILENO, Data, static_cast<size_t>(Size));

		if (BytesRead >= 0)
			return static_cast<int>(BytesRead);

		if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
			break;
	}

	return 0;
}

bool lcMcpPipeThread::Write(const char* Data, int Size)
{
	while (Size > 0)
	{
		if (!WaitForPipe(gMcpOutput, POLLOUT))
			return false;

		// A pipe that is ready has space for this size, larger writes can block.
		const ssize_t BytesWritten = write(gMcpOutput, Data, static_cast<size_t>(qMin<int>(Size, PIPE_BUF)));

		if (BytesWritten >= 0)
		{
			Data += BytesWritten;
			Size -= static_cast<int>(BytesWritten);
		}
		else if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
			return false;
	}

	return true;
}

#endif

void lcMcpInputThread::Run()
{
	lcMcpLineParser Parser;
	std::vector<char> Buffer(LC_MCP_PIPE_BUFFER_SIZE);

	while (const int Size = Read(Buffer.data(), static_cast<int>(Buffer.size())))
	{
		for (lcMcpLine& Line : Parser.Append(Buffer.data(), Size))
		{
			if (!mQueue->Push(std::move(Line)))
				return;

			emit QueueChanged();
		}
	}

	if (std::optional<lcMcpLine> Line = Parser.Finish())
		if (!mQueue->Push(std::move(*Line)))
			return;

	mQueue->Close();
	emit QueueChanged();
}

void lcMcpOutputThread::WriteData(const QByteArray& Data)
{
	QMutexLocker Lock(&mMutex);

	mPending += Data;
	mCondition.wakeAll();
}

void lcMcpOutputThread::Finish()
{
	QMutexLocker Lock(&mMutex);

	mFinish = true;
	mCondition.wakeAll();
}

void lcMcpOutputThread::Run()
{
	for (;;)
	{
		QByteArray Data;

		{
			QMutexLocker Lock(&mMutex);

			while (mPending.isEmpty() && !mFinish)
				mCondition.wait(&mMutex);

			if (mPending.isEmpty())
				return;

			std::swap(Data, mPending);
		}

		const bool Success = Write(Data.constData(), static_cast<int>(Data.size()));

		emit DataWritten(Success);

		if (!Success)
			return;
	}
}

lcMcpLocalHandler::lcMcpLocalHandler(lcMcpProtocol* Protocol)
	: mProtocol(Protocol)
{
	connect(mProtocol, &lcMcpProtocol::Idle, this, &lcMcpMessageHandler::Ready);
	connect(mProtocol, &lcMcpProtocol::Polled, this, &lcMcpMessageHandler::Polled);
}

lcMcpLocalHandler::~lcMcpLocalHandler()
{
}

bool lcMcpLocalHandler::IsReady() const
{
	return !mProtocol->IsBusy();
}

void lcMcpLocalHandler::HandleMessage(const QByteArray& Message)
{
	mCall = std::make_unique<lcMcpCall>(mProtocol, gMcpStdioClient);

	connect(mCall.get(), &lcMcpCall::Running, this, [this]()
	{
		mRunningCalls.push_back(std::move(mCall));
		emit Running();
	});

	connect(mCall.get(), &lcMcpCall::Finished, this, [this, Call = mCall.get()](const QByteArray& Reply)
	{
		// It's the sender of the signal.
		if (mCall.get() == Call)
		{
			mCall.release()->deleteLater();
			emit Replied(Reply);
			return;
		}

		const auto CallIt = std::find_if(mRunningCalls.begin(), mRunningCalls.end(), [Call](const std::unique_ptr<lcMcpCall>& Running) { return Running.get() == Call; });

		CallIt->release()->deleteLater();
		mRunningCalls.erase(CallIt);
		emit RepliedLater(Reply);
	});

	mCall->Start(Message);
}

QByteArray lcMcpLocalHandler::HandlePolledMessage(const QByteArray& Message)
{
	return mProtocol->HandlePolledBytes(Message, gMcpStdioClient);
}

void lcMcpLocalHandler::Cancel()
{
	mCall.reset();
	mRunningCalls.clear();
}

lcMcpHttpClient::lcMcpHttpClient(quint16 Port, QObject* Parent)
	: QObject(Parent), mPort(Port)
{
	mSocket.setProxy(QNetworkProxy::NoProxy);

	connect(&mSocket, &QTcpSocket::connected, this, [this]()
	{
		mConnected = true;
		mSocket.write(lcMcpMakeHttpRequest("GET", mPort, QByteArray(), !mMethod.isEmpty(), { { LC_MCP_CHALLENGE_HEADER, mChallenge } }));
	});

	connect(&mSocket, &QTcpSocket::readyRead, this, &lcMcpHttpClient::ReadInput);
#if (QT_VERSION >= QT_VERSION_CHECK(5, 15, 0))
	connect(&mSocket, &QTcpSocket::errorOccurred, this, &lcMcpHttpClient::SocketError);
#else
	connect(&mSocket, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), this, &lcMcpHttpClient::SocketError);
#endif
}

lcMcpHttpClient::~lcMcpHttpClient()
{
	mSocket.disconnect(this);
}

void lcMcpHttpClient::Verify()
{
	mChallenge = lcMcpCreateToken();
	mSocket.connectToHost(QHostAddress(QHostAddress::LocalHost), mPort);
}

void lcMcpHttpClient::Send(const QByteArray& Method, const QByteArray& Body, const std::vector<std::pair<QByteArray, QByteArray>>& Headers)
{
	mMethod = Method;
	mBody = Body;
	mHeaders = Headers;

	Verify();
}

void lcMcpHttpClient::ReadInput()
{
	const bool WasProcessing = mParser.IsProcessing();
	const lcMcpHttpParserState State = mParser.Append(mSocket.readAll());

	if (mVerified && mParser.IsProcessing() && !WasProcessing)
		emit Processing();

	if (State == lcMcpHttpParserState::Complete)
	{
		if (mVerified)
			Finish(lcMcpHttpClientError::None);
		else
			HandleProof();
	}
	else if (State == lcMcpHttpParserState::Error)
		Finish(mVerified ? lcMcpHttpClientError::InvalidResponse : lcMcpHttpClientError::NotVerified);
}

void lcMcpHttpClient::HandleProof()
{
	// Read the file now: an instance that just started writes it before it answers, and one that started again has another token.
	const std::optional<lcMcpRuntimeInfo> RuntimeInfo = lcMcpReadRuntimeFile(mPort);

	if (!RuntimeInfo || mParser.GetResponse().GetHeader(LC_MCP_PROOF_HEADER) != lcMcpMakeProof(RuntimeInfo->Secret, mPort, mChallenge))
	{
		Finish(lcMcpHttpClientError::NotVerified);
		return;
	}

	if (mMethod.isEmpty())
	{
		Finish(lcMcpHttpClientError::None);
		return;
	}

	if (!RuntimeInfo->Token.isEmpty())
		mHeaders.emplace_back("Authorization", "Bearer " + RuntimeInfo->Token);

	mVerified = true;
	mParser = lcMcpHttpResponseParser();
	mSocket.write(lcMcpMakeHttpRequest(mMethod, mPort, mBody, false, mHeaders));
	mBody.clear();
}

void lcMcpHttpClient::SocketError(QAbstractSocket::SocketError Error)
{
	if (!mConnected)
	{
		Finish(Error == QAbstractSocket::ConnectionRefusedError ? lcMcpHttpClientError::Refused : lcMcpHttpClientError::NotConnected);
		return;
	}

	if (mSocket.bytesAvailable() > 0)
		ReadInput();

	// The request wasn't sent yet.
	if (!mVerified)
	{
		Finish(lcMcpHttpClientError::NotVerified);
		return;
	}

	// The end of the connection can be the end of the response.
	const bool Complete = Error == QAbstractSocket::RemoteHostClosedError && mParser.Finish() == lcMcpHttpParserState::Complete;

	Finish(Complete ? lcMcpHttpClientError::None : lcMcpHttpClientError::NoResponse);
}

void lcMcpHttpClient::Finish(lcMcpHttpClientError Error)
{
	if (mFinished)
		return;

	mFinished = true;
	mError = Error;

	// The socket can be the sender of the signal that is being handled, and the receiver can delete this object later.
	mSocket.disconnect(this);
	mSocket.disconnectFromHost();

	emit Finished();
}

// Returns true if a document has the reply to a message, or the ones to a batch.
static bool lcMcpIsReply(const QByteArray& Message, const QJsonDocument& Reply)
{
	const auto GetEntries = [](const QJsonDocument& Document)
	{
		return Document.isArray() ? Document.array() : QJsonArray{ Document.object() };
	};

	const QJsonArray Requests = GetEntries(QJsonDocument::fromJson(Message));
	QJsonArray Ids;

	// Errors have a null id if the request doesn't have a valid one.
	if (Requests.isEmpty())
		Ids.append(QJsonValue::Null);

	for (const QJsonValue Request : Requests)
	{
		const QJsonValue Id = Request.toObject().value(QLatin1String("id"));

		Ids.append(Id.isString() || Id.isDouble() ? Id : QJsonValue(QJsonValue::Null));
	}

	const QJsonArray Entries = GetEntries(Reply);

	return !Entries.isEmpty() && std::all_of(Entries.begin(), Entries.end(), [&Ids](const QJsonValue& Entry) { return Ids.contains(Entry.toObject().value(QLatin1String("id"))); });
}

lcMcpProxyHandler::lcMcpProxyHandler(quint16 Port)
	: mPort(Port), mUrl(QString::fromLatin1("http://127.0.0.1:%1/mcp").arg(Port))
{
}

std::vector<std::pair<QByteArray, QByteArray>> lcMcpProxyHandler::MakeHeaders() const
{
	std::vector<std::pair<QByteArray, QByteArray>> Headers{ { "Accept", "application/json, text/event-stream" } };

	if (!mSessionId.isEmpty())
		Headers.emplace_back("Mcp-Session-Id", mSessionId);

	if (!mProtocolVersion.isEmpty())
		Headers.emplace_back("MCP-Protocol-Version", mProtocolVersion);

	Headers.emplace_back(LC_MCP_PROGRESS_HEADER, "1");

	return Headers;
}

bool lcMcpProxyHandler::WaitForClient(const lcMcpHttpClient& Client, int Timeout)
{
	QEventLoop EventLoop;
	QTimer Timer;

	connect(&Client, &lcMcpHttpClient::Finished, &EventLoop, &QEventLoop::quit);
	connect(&Timer, &QTimer::timeout, &EventLoop, &QEventLoop::quit);

	Timer.setSingleShot(true);
	Timer.start(Timeout);

	if (!Client.IsFinished())
		EventLoop.exec();

	return Client.IsFinished();
}

lcMcpProbeResult lcMcpProxyHandler::Probe(int Timeout, int LogInterval)
{
	lcMcpHttpClient Client(mPort, nullptr);
	QElapsedTimer Timer;

	Timer.start();
	Client.Verify();

	while (!WaitForClient(Client, static_cast<int>(std::max<qint64>(0, std::min<qint64>(LogInterval, Timeout - Timer.elapsed())))))
	{
		if (Timer.elapsed() < Timeout)
		{
			lcMcpLog(QString::fromLatin1("Port %1 is in use, waiting for an answer.").arg(mPort));
			continue;
		}

		if (const std::optional<lcMcpRuntimeInfo> RuntimeInfo = lcMcpReadRuntimeFile(mPort))
			return { lcMcpProbeStatus::Busy, QString::fromLatin1("LeoCAD (process %1) is running at port %2 but it doesn't answer. It could be busy or waiting for the user, try again later.").arg(QString::number(RuntimeInfo->ProcessId), QString::number(mPort)) };

		return { lcMcpProbeStatus::Busy, QString::fromLatin1("The program that uses port %1 doesn't answer. If it's not LeoCAD, use another port with the option --mcp-port.").arg(mPort) };
	}

	if (Client.GetError() == lcMcpHttpClientError::None)
		return { lcMcpProbeStatus::Found, QString() };

	if (Client.GetError() == lcMcpHttpClientError::Refused)
		return { lcMcpProbeStatus::Nobody, QString() };

	if (Client.GetResponse().Status == 503 && lcMcpReadRuntimeFile(mPort))
		return { lcMcpProbeStatus::Busy, QString::fromLatin1("LeoCAD at port %1 has too many connections, try again later.").arg(mPort) };

	return { lcMcpProbeStatus::Other, QString::fromLatin1("The server at %1 is not an instance of LeoCAD that was started by this user.").arg(mUrl) };
}

void lcMcpProxyHandler::EndSession(int Timeout)
{
	if (!mSessionId.isEmpty())
	{
		lcMcpHttpClient Client(mPort, nullptr);

		Client.Send("DELETE", QByteArray(), MakeHeaders());
		WaitForClient(Client, Timeout);
	}

	mSessionId.clear();
	mProtocolVersion.clear();
}

void lcMcpProxyHandler::SetSession(const lcMcpHttpResponse& Response)
{
	// Only the reply to an initialize request has a session.
	const QByteArray SessionId = Response.GetHeader("mcp-session-id").value_or(QByteArray());

	if (SessionId.isEmpty())
		return;

	mSessionId = SessionId;
	mProtocolVersion = QJsonDocument::fromJson(Response.Body).object().value(QLatin1String("result")).toObject().value(QLatin1String("protocolVersion")).toString().toLatin1();
}

void lcMcpProxyHandler::HandleMessage(const QByteArray& Message)
{
	ForwardMessage(Message);
}

void lcMcpProxyHandler::ForwardMessage(const QByteArray& Message)
{
	// There is no timeout because tools can take a long time, clients have their own.
	lcMcpHttpClient* Client = new lcMcpHttpClient(mPort, this);

	mClients.insert(Client);

	connect(Client, &lcMcpHttpClient::Processing, this, [this, Client]()
	{
		if (mRunningClients.insert(Client).second)
			emit Running();
	});

	connect(Client, &lcMcpHttpClient::Finished, this, [this, Client, Message]()
	{
		Client->deleteLater();
		mClients.erase(Client);
		HandleReply(*Client, Message);
	});

	Client->Send("POST", Message, MakeHeaders());
}

void lcMcpProxyHandler::Cancel()
{
	// The connections are only closed by the destructor, and this isn't called by one of their signals.
	for (lcMcpHttpClient* Client : mClients)
		delete Client;

	mClients.clear();
	mRunningClients.clear();
}

void lcMcpProxyHandler::SendReply(const lcMcpHttpClient& Client, const QByteArray& Reply)
{
	if (mRunningClients.erase(&Client))
		emit RepliedLater(Reply);
	else
		emit Replied(Reply);
}

void lcMcpProxyHandler::HandleReply(const lcMcpHttpClient& Client, const QByteArray& Message)
{
	const lcMcpHttpResponse& Response = Client.GetResponse();
	const lcMcpHttpClientError ClientError = Client.GetError();
	QString Error;

	if (ClientError == lcMcpHttpClientError::None && Response.Status == 404 && !mSessionId.isEmpty())
	{
		// The message was rejected because LeoCAD was started again or forgot the session, which it doesn't need.
		lcMcpLog(QString::fromLatin1("The session at %1 has ended, continuing without it.").arg(mUrl));
		mSessionId.clear();
		ForwardMessage(Message);
		return;
	}

	if (ClientError == lcMcpHttpClientError::Refused || ClientError == lcMcpHttpClientError::NotConnected)
		Error = QString::fromLatin1("Could not reach LeoCAD at %1, it was probably closed: %2. Start LeoCAD and its MCP server again, or restart this MCP server to open a new window.").arg(mUrl, Client.GetErrorString());
	else if (ClientError == lcMcpHttpClientError::NotVerified && Response.Status == 503)
		Error = QString::fromLatin1("LeoCAD at %1 has too many connections, try again later.").arg(mUrl);
	else if (ClientError == lcMcpHttpClientError::NotVerified)
		Error = QString::fromLatin1("The server at %1 is not the instance of LeoCAD that was started by this user, the message was not sent. LeoCAD was probably closed, start it and its MCP server again.").arg(mUrl);
	else if (ClientError == lcMcpHttpClientError::NoResponse)
		Error = QString::fromLatin1("Lost the connection to LeoCAD at %1 before the reply arrived: %2. The request is not repeated because it could have been completed, check the project before trying again.").arg(mUrl, Client.GetErrorString());
	else if (ClientError == lcMcpHttpClientError::InvalidResponse)
		Error = QString::fromLatin1("LeoCAD at %1 sent an invalid reply.").arg(mUrl);
	else if (Response.Status >= 300)
		Error = QString::fromLatin1("LeoCAD at %1 rejected the message: HTTP status %2.").arg(mUrl, QString::number(Response.Status));
	else if (Response.Status != 200)
	{
		SendReply(Client, QByteArray());
		return;
	}
	else
	{
		QByteArray Reply = Response.Body;
		const QJsonDocument Document = QJsonDocument::fromJson(Reply);

		if (lcMcpIsReply(Message, Document))
		{
			if (Reply.contains('\n') || Reply.contains('\r'))
				Reply = Document.toJson(QJsonDocument::Compact);

			SetSession(Response);

			SendReply(Client, Reply);
			return;
		}

		Error = QString::fromLatin1("LeoCAD at %1 sent an invalid reply.").arg(mUrl);
	}

	lcMcpLog(Error);
	SendReply(Client, lcMcpProtocol::MakeErrorReply(Message, lcJsonRpcError::ServerError, Error));
}

lcMcpRetryHandler::lcMcpRetryHandler(lcMcpProxyHandler* ProxyHandler, const QString& Error, int ProbeTimeout, int ProbeInterval)
	: mProxyHandler(ProxyHandler), mError(Error), mProbeTimeout(ProbeTimeout), mProbeInterval(ProbeInterval)
{
	connect(mProxyHandler, &lcMcpMessageHandler::Replied, this, &lcMcpMessageHandler::Replied);
	connect(mProxyHandler, &lcMcpMessageHandler::Running, this, &lcMcpMessageHandler::Running);
	connect(mProxyHandler, &lcMcpMessageHandler::RepliedLater, this, &lcMcpMessageHandler::RepliedLater);
}

void lcMcpRetryHandler::Cancel()
{
	mProxyHandler->Cancel();
}

void lcMcpRetryHandler::HandleMessage(const QByteArray& Message)
{
	if (!mConnected && (!mLastProbe.isValid() || mLastProbe.hasExpired(mProbeInterval)))
	{
		const lcMcpProbeResult Result = mProxyHandler->Probe(mProbeTimeout, mProbeTimeout);

		mLastProbe.start();

		// The proxy checks the server again for each message, and has a better error if there is none.
		mConnected = Result.Status == lcMcpProbeStatus::Found || Result.Status == lcMcpProbeStatus::Nobody;

		if (!mConnected)
			mError = Result.Message;
		else if (Result.Status == lcMcpProbeStatus::Found)
			lcMcpLog(QLatin1String("LeoCAD answers now, forwarding to it."));
	}

	if (mConnected)
		mProxyHandler->HandleMessage(Message);
	else
		emit Replied(lcMcpProtocol::MakeErrorReply(Message, lcJsonRpcError::ServerError, mError));
}

lcMcpStdio::lcMcpStdio(lcMcpMessageHandler* Handler, int CloseTimeout)
	: mHandler(Handler), mQueue(std::make_shared<lcMcpLineQueue>()), mCloseTimeout(CloseTimeout)
{
	connect(mHandler, &lcMcpMessageHandler::Replied, this, &lcMcpStdio::SendReply);
	connect(mHandler, &lcMcpMessageHandler::Ready, this, &lcMcpStdio::ScheduleLine);
	connect(mHandler, &lcMcpMessageHandler::RepliedLater, this, &lcMcpStdio::SendLaterReply);
	connect(mHandler, &lcMcpMessageHandler::Polled, this, &lcMcpStdio::Poll);

	connect(mHandler, &lcMcpMessageHandler::Running, this, [this]()
	{
		mRunningCount++;
		mHandlingLine = false;
		ScheduleLine();
	});
}

lcMcpStdio::~lcMcpStdio()
{
	mQueue->Cancel();

	// A thread that doesn't stop is left to the end of the process, the only thing that it still uses is the queue.
	if (mInputThread && !mInputThread->Interrupt())
		mInputThread.release();

	if (mOutputThread)
	{
		mOutputThread->Finish();

		if (!mOutputThread->wait(LC_MCP_THREAD_TIMEOUT) && !mOutputThread->Interrupt())
			mOutputThread.release();
	}
}

lcResult<void> lcMcpStdio::Start()
{
	mInputThread = std::make_unique<lcMcpInputThread>(mQueue);
	mOutputThread = std::make_unique<lcMcpOutputThread>();

	if (!mInputThread->IsValid() || !mOutputThread->IsValid())
	{
		mInputThread.reset();
		mOutputThread.reset();

		return lcUnexpected(QLatin1String("Could not create a pipe."));
	}

	// These connections are queued because the signals come from another thread.
	connect(mInputThread.get(), &lcMcpInputThread::QueueChanged, this, &lcMcpStdio::HandleLine);
	connect(mOutputThread.get(), &lcMcpOutputThread::DataWritten, this, &lcMcpStdio::WriteFinished);

	mInputThread->start();
	mOutputThread->start();

	return {};
}

void lcMcpStdio::Write(const QByteArray& Data)
{
	mOutputThread->WriteData(Data);
}

void lcMcpStdio::ScheduleLine()
{
	// Return to the event loop between messages to keep the application responsive.
	QTimer::singleShot(0, this, &lcMcpStdio::HandleLine);
}

void lcMcpStdio::HandleLine()
{
	// Tools can process events, and the other transports use the same tools. The handler tells when it's ready again.
	if (mHandlingLine || mClosed || !mHandler->IsReady())
		return;

	const std::optional<lcMcpLine> Line = mQueue->Pop();

	if (Line)
	{
		mHandlingLine = true;

		if (!Line->TooLong)
		{
			mHandler->HandleMessage(Line->Text);
			return;
		}

		SendReply(MakeTooLongReply());
	}
	else if (mQueue->IsFinished())
	{
		if (!mRunningCount || IsCloseTimeoutExpired())
			Close();
	}
}

bool lcMcpStdio::IsCloseTimeoutExpired()
{
	if (!mCloseTimer.isValid())
	{
		mCloseTimer.start();
		QTimer::singleShot(mCloseTimeout + 1, this, &lcMcpStdio::HandleLine);
	}

	return mCloseTimer.hasExpired(mCloseTimeout);
}

void lcMcpStdio::Close()
{
	if (mClosed)
		return;

	// Nobody reads the replies.
	mClosed = true;
	mHandler->Cancel();
	emit Closed();
}

void lcMcpStdio::Poll()
{
	while (const std::optional<lcMcpLine> Line = mClosed ? std::nullopt : mQueue->Pop())
	{
		const QByteArray Reply = Line->TooLong ? MakeTooLongReply() : mHandler->HandlePolledMessage(Line->Text);

		if (!Reply.isEmpty())
			Write(Reply + '\n');
	}

	// The tool that polls can also belong to another client.
	if (mQueue->IsFinished() && mHandlingLine && IsCloseTimeoutExpired())
	{
		mHandler->Cancel();
		mRunningCount = 0;
		mHandlingLine = false;
		ScheduleLine();
	}
}

QByteArray lcMcpStdio::MakeTooLongReply()
{
	const QString Error = QString::fromLatin1("Invalid request: messages can't be longer than %1 bytes").arg(LC_MCP_MAX_LINE_SIZE);

	lcMcpLog(Error);

	return QJsonDocument(lcMcpProtocol::MakeError(QJsonValue::Null, lcJsonRpcError::InvalidRequest, Error)).toJson(QJsonDocument::Compact);
}

void lcMcpStdio::SendReply(const QByteArray& Reply)
{
	mWritingReply = true;

	if (Reply.isEmpty())
		WriteFinished(true);
	else
		Write(Reply + '\n');
}

void lcMcpStdio::SendLaterReply(const QByteArray& Reply)
{
	mRunningCount--;

	if (Reply.isEmpty())
		ScheduleLine();
	else
		Write(Reply + '\n');
}

void lcMcpStdio::WriteFinished(bool Success)
{
	// It can also be a reply that nobody waited for.
	if (mWritingReply)
		mHandlingLine = false;

	mWritingReply = false;

	if (Success)
		ScheduleLine();
	else
		Close();
}
