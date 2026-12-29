#include "lc_global.h"
#include "lc_mcpruntime.h"
#include <QMessageAuthenticationCode>
#include <QSocketNotifier>
#include <atomic>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef Q_OS_MACOS
#include <sys/sysctl.h>
#endif

constexpr int LC_MCP_MAX_RUNTIME_FILE_SIZE = 4096;

QByteArray lcMcpCreateToken()
{
	// Random UUIDs come from the random number generator of the system, each one has 122 random bits.
	return QUuid::createUuid().toRfc4122().toHex() + QUuid::createUuid().toRfc4122().toHex();
}

QByteArray lcMcpMakeProof(const QByteArray& Secret, quint16 Port, const QByteArray& Challenge)
{
	// The port keeps other programs from getting the answer from a server at another port.
	return QMessageAuthenticationCode::hash("leocad-mcp:" + QByteArray::number(Port) + ':' + Challenge, Secret, QCryptographicHash::Sha256).toHex();
}

std::vector<const lcMcpProjectUse*> lcMcpProjectUse::mCurrent;

lcMcpProjectUse::lcMcpProjectUse(const QString& Title)
	: mTitle(Title)
{
	mTimer.start();
	mCurrent.push_back(this);
}

lcMcpProjectUse::~lcMcpProjectUse()
{
	mCurrent.erase(std::remove(mCurrent.begin(), mCurrent.end(), this), mCurrent.end());
}

const lcMcpProjectUse* lcMcpProjectUse::GetCurrent()
{
	return !mCurrent.empty() ? mCurrent.front() : nullptr;
}

#ifdef Q_OS_WIN

qint64 lcMcpGetProcessStartTime(qint64 ProcessId)
{
	const HANDLE Process = ProcessId > 0 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, static_cast<DWORD>(ProcessId)) : nullptr;

	if (!Process)
		return 0;

	FILETIME StartTime, ExitTime, KernelTime, UserTime;
	const bool Running = WaitForSingleObject(Process, 0) == WAIT_TIMEOUT && GetProcessTimes(Process, &StartTime, &ExitTime, &KernelTime, &UserTime);

	CloseHandle(Process);

	return Running ? (static_cast<qint64>(StartTime.dwHighDateTime) << 32) | StartTime.dwLowDateTime : 0;
}

// The folders in the profile of a user are not accessible to other users.
static QString lcMcpGetRuntimeDirectory()
{
	const QString Directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QLatin1String("/mcp");

	return QDir().mkpath(Directory) ? Directory : QString();
}

static bool lcMcpWritePrivateFile(const QString& FileName, const QByteArray& Data)
{
	QSaveFile File(FileName);

	return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size() && File.commit();
}

static QByteArray lcMcpReadPrivateFile(const QString& FileName)
{
	QFile File(FileName);

	return File.open(QIODevice::ReadOnly) ? File.read(LC_MCP_MAX_RUNTIME_FILE_SIZE) : QByteArray();
}

#else

qint64 lcMcpGetProcessStartTime(qint64 ProcessId)
{
	// This also fails for the processes of other users.
	if (ProcessId <= 0 || ProcessId > std::numeric_limits<pid_t>::max() || kill(static_cast<pid_t>(ProcessId), 0) != 0)
		return 0;

#if defined(Q_OS_LINUX)
	QFile File(QString::fromLatin1("/proc/%1/stat").arg(ProcessId));

	if (!File.open(QIODevice::ReadOnly))
		return 0;

	// The second field is the name of the program in parentheses, which can have any character. The state is the third one.
	const QByteArray Data = File.readAll();
	const QList<QByteArray> Fields = Data.mid(Data.lastIndexOf(')') + 2).split(' ');

	return Fields.size() > 19 && Fields[0] != "Z" && Fields[0] != "X" ? Fields[19].toLongLong() : 0;
#elif defined(Q_OS_MACOS)
	int Name[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(ProcessId) };
	struct kinfo_proc Info = {};
	size_t Size = sizeof(Info);

	if (sysctl(Name, 4, &Info, &Size, nullptr, 0) != 0 || Size != sizeof(Info) || Info.kp_proc.p_stat == SZOMB)
		return 0;

	return static_cast<qint64>(Info.kp_proc.p_starttime.tv_sec) * 1000000 + Info.kp_proc.p_starttime.tv_usec;
#else
	return 0;
#endif
}

static QString lcMcpGetRuntimeDirectory()
{
	QString Parent;

#ifndef Q_OS_MACOS
	// Qt uses a directory in /tmp if the variable is missing.
	if (!qEnvironmentVariableIsEmpty("XDG_RUNTIME_DIR"))
		Parent = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
	else
	{
		// Some clients start their servers with only a few variables, but this is where the other instances look.
		const QString UserDirectory = QString::fromLatin1("/run/user/%1").arg(geteuid());

		if (access(QFile::encodeName(UserDirectory).constData(), W_OK | X_OK) == 0)
			Parent = UserDirectory;
	}
#endif

	if (Parent.isEmpty())
		Parent = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);

	if (Parent.isEmpty() || !QDir().mkpath(Parent))
		return QString();

	const QString Directory = Parent + QLatin1String("/leocad-mcp");
	const QByteArray Path = QFile::encodeName(Directory);
	struct stat Info;

	if (mkdir(Path.constData(), 0700) != 0 && errno != EEXIST)
		return QString();

	// The directory can already exist, don't trust one that others can change.
	if (lstat(Path.constData(), &Info) != 0 || !S_ISDIR(Info.st_mode) || Info.st_uid != geteuid() || (Info.st_mode & (S_IWGRP | S_IWOTH)))
		return QString();

	return Directory;
}

static bool lcMcpWritePrivateFile(const QString& FileName, const QByteArray& Data)
{
	// Rename a complete file, so that nobody can read a part of it. A file with this name can only be left from a process that had the same id.
	const QByteArray Path = QFile::encodeName(FileName);
	const QByteArray TempPath = Path + '.' + QByteArray::number(static_cast<qint64>(getpid()));

	unlink(TempPath.constData());

	const int File = open(TempPath.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, S_IRUSR | S_IWUSR);

	if (File == -1)
		return false;

	const bool Written = write(File, Data.constData(), static_cast<size_t>(Data.size())) == static_cast<ssize_t>(Data.size());

	if (close(File) == 0 && Written && rename(TempPath.constData(), Path.constData()) == 0)
		return true;

	unlink(TempPath.constData());

	return false;
}

static QByteArray lcMcpReadPrivateFile(const QString& FileName)
{
	const int File = open(QFile::encodeName(FileName).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);

	if (File == -1)
		return QByteArray();

	QByteArray Data(LC_MCP_MAX_RUNTIME_FILE_SIZE, 0);
	struct stat Info;
	ssize_t Size = -1;

	if (fstat(File, &Info) == 0 && S_ISREG(Info.st_mode) && Info.st_uid == geteuid() && !(Info.st_mode & (S_IRWXG | S_IRWXO)))
		Size = read(File, Data.data(), static_cast<size_t>(Data.size()));

	close(File);
	Data.resize(Size > 0 ? static_cast<int>(Size) : 0);

	return Data;
}

#endif

QString lcMcpGetRuntimeFileName(quint16 Port)
{
	const QString Directory = lcMcpGetRuntimeDirectory();

	return Directory.isEmpty() ? QString() : QString::fromLatin1("%1/%2").arg(Directory, QString::number(Port));
}

lcResult<void> lcMcpWriteRuntimeFile(quint16 Port, const QByteArray& Token, const QByteArray& Secret)
{
	const qint64 ProcessId = QCoreApplication::applicationPid();
	const qint64 StartTime = lcMcpGetProcessStartTime(ProcessId);
	const QString FileName = lcMcpGetRuntimeFileName(Port);

	if (FileName.isEmpty())
		return lcUnexpected(QLatin1String("There is no directory that only this user can write to."));

	if (!StartTime)
		return lcUnexpected(QLatin1String("The start time of this process is not known."));

	if (!lcMcpWritePrivateFile(FileName, QByteArray::number(ProcessId) + '\n' + QByteArray::number(StartTime) + '\n' + Secret + '\n' + Token + '\n'))
		return lcUnexpected(QString::fromLatin1("Could not write the file '%1'.").arg(FileName));

	return {};
}

static lcMcpRuntimeInfo lcMcpParseRuntimeFile(const QByteArray& Data)
{
	const QList<QByteArray> Lines = Data.split('\n');
	lcMcpRuntimeInfo Info;

	// The last line also has an end.
	if (Lines.size() == 5)
	{
		Info.ProcessId = Lines[0].toLongLong();
		Info.StartTime = Lines[1].toLongLong();
		Info.Secret = Lines[2];
		Info.Token = Lines[3];
	}

	return Info;
}

void lcMcpRemoveRuntimeFile(quint16 Port)
{
	const QString FileName = lcMcpGetRuntimeFileName(Port);

	if (!FileName.isEmpty() && lcMcpParseRuntimeFile(lcMcpReadPrivateFile(FileName)).ProcessId == QCoreApplication::applicationPid())
		QFile::remove(FileName);
}

std::optional<lcMcpRuntimeInfo> lcMcpReadRuntimeFile(quint16 Port)
{
	const QString FileName = lcMcpGetRuntimeFileName(Port);

	if (FileName.isEmpty())
		return std::nullopt;

	const QByteArray Data = lcMcpReadPrivateFile(FileName);
	const lcMcpRuntimeInfo Info = lcMcpParseRuntimeFile(Data);

	if (!Info.Secret.isEmpty() && Info.StartTime && Info.StartTime == lcMcpGetProcessStartTime(Info.ProcessId))
		return Info;

	// Keep a file that was replaced by a new instance in the meantime, and one that others could have changed.
	if (!Data.isEmpty() && lcMcpReadPrivateFile(FileName) == Data)
		QFile::remove(FileName);

	return std::nullopt;
}

// The exit status of a process that was ended by the request, or 0.
static std::atomic<int> gMcpQuitStatus{ 0 };

bool lcMcpIsQuitRequested()
{
	return gMcpQuitStatus != 0;
}

int lcMcpGetQuitStatus()
{
	return gMcpQuitStatus;
}

#ifdef Q_OS_WIN

static std::atomic<lcMcpSignalHandler*> gMcpSignalHandler{ nullptr };

static BOOL WINAPI lcMcpConsoleHandler(DWORD Type)
{
	// This is called in another thread.
	lcMcpSignalHandler* Handler = gMcpSignalHandler;

	if (!Handler)
		return FALSE;

	gMcpQuitStatus = static_cast<int>(STATUS_CONTROL_C_EXIT);
	QMetaObject::invokeMethod(Handler, "QuitRequested", Qt::QueuedConnection);

	// Windows ends the process when this returns for the other types, so leave some time to save the project.
	if (Type != CTRL_C_EVENT && Type != CTRL_BREAK_EVENT)
		Sleep(4000);

	return TRUE;
}

lcMcpSignalHandler::lcMcpSignalHandler()
{
	gMcpSignalHandler = this;
	SetConsoleCtrlHandler(lcMcpConsoleHandler, TRUE);
}

lcMcpSignalHandler::~lcMcpSignalHandler()
{
	SetConsoleCtrlHandler(lcMcpConsoleHandler, FALSE);
	gMcpSignalHandler = nullptr;
	gMcpQuitStatus = 0;
}

void lcMcpSignalHandler::HandleSignal()
{
}

#else

static std::atomic<int> gMcpSignalPipe{ -1 };
static int gMcpSignalReadPipe = -1;
static constexpr int gMcpSignals[] = { SIGHUP, SIGINT, SIGTERM };

extern "C" void lcMcpHandleSignal(int Signal)
{
	// Only a few functions are allowed here, the rest is done when the event loop finds the byte. The pipe doesn't block if it's full.
	const int Error = errno;
	gMcpQuitStatus = 128 + Signal;
	const ssize_t Written = write(gMcpSignalPipe, "", 1);

	static_cast<void>(Written);
	errno = Error;
}

lcMcpSignalHandler::lcMcpSignalHandler()
{
	int Pipe[2];

	if (pipe(Pipe) != 0)
		return;

	for (const int File : Pipe)
	{
		fcntl(File, F_SETFD, FD_CLOEXEC);
		fcntl(File, F_SETFL, O_NONBLOCK);
	}

	gMcpSignalReadPipe = Pipe[0];
	gMcpSignalPipe = Pipe[1];

	mNotifier = std::make_unique<QSocketNotifier>(gMcpSignalReadPipe, QSocketNotifier::Read);
	connect(mNotifier.get(), &QSocketNotifier::activated, this, [this]() { HandleSignal(); });

	for (const int Signal : gMcpSignals)
	{
		struct sigaction Action = {};
		struct sigaction Previous = {};

		// Programs like nohup ignore a signal for the programs that they start.
		if (sigaction(Signal, nullptr, &Previous) != 0 || Previous.sa_handler == SIG_IGN)
			continue;

		Action.sa_handler = lcMcpHandleSignal;
		Action.sa_flags = SA_RESTART;
		sigemptyset(&Action.sa_mask);
		sigaction(Signal, &Action, nullptr);
	}
}

lcMcpSignalHandler::~lcMcpSignalHandler()
{
	if (!mNotifier)
		return;

	for (const int Signal : gMcpSignals)
	{
		struct sigaction Current = {};

		if (sigaction(Signal, nullptr, &Current) == 0 && Current.sa_handler == lcMcpHandleSignal)
			std::signal(Signal, SIG_DFL);
	}

	mNotifier.reset();
	close(gMcpSignalPipe.exchange(-1));
	close(gMcpSignalReadPipe);
	gMcpQuitStatus = 0;
}

void lcMcpSignalHandler::HandleSignal()
{
	char Buffer[16];

	while (read(gMcpSignalReadPipe, Buffer, sizeof(Buffer)) > 0)
	{
	}

	emit QuitRequested();
}

#endif
