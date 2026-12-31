#include "lc_global.h"
#include "lc_mcp.h"
#include "lc_application.h"
#include "python/lc_pythonruntime.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <QSocketNotifier>
#include <cerrno>
#include <unistd.h>
#endif

bool lcPrepareMcpOutput(int Argc, char** Argv, QFile& Output)
{
	for (int Index = 1; Index < Argc; Index++)
	{
		if (!strcmp(Argv[Index], "--"))
			break;

		if (strcmp(Argv[Index], "--mcp"))
			continue;

		// Keep the original pipe private. Even direct writes during Qt startup,
		// Python finalization and static destruction must go to stderr.
#ifdef Q_OS_WIN
		const int Pipe = _dup(_fileno(stdout));
		const bool Redirected = Pipe >= 0 && _dup2(_fileno(stderr), _fileno(stdout)) == 0 && _setmode(Pipe, _O_BINARY) != -1;
#else
		const int Pipe = dup(STDOUT_FILENO);
		const bool Redirected = Pipe >= 0 && dup2(STDERR_FILENO, STDOUT_FILENO) != -1;
#endif
		if (!Redirected || !Output.open(Pipe, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle))
		{
			fprintf(stderr, "Cannot reserve MCP stdout.\n");
			return false;
		}

		qInstallMessageHandler([](QtMsgType Type, const QMessageLogContext& Context, const QString& Message)
		{
			fprintf(stderr, "%s\n", qFormatLogMessage(Type, Context, Message).toUtf8().constData());
		});
		break;
	}

	return true;
}

static void lcMcpDiagnostic(const QString& Message)
{
	const QByteArray Bytes = Message.toUtf8();
	fwrite(Bytes.constData(), 1, Bytes.size(), stderr);
}

int lcRunMcp(lcApplication& Application, QFile& Output)
{
	QFile Exporter(QStringLiteral(":/export_api.py"));
	QFile Dispatcher(QStringLiteral(":/mcp.py"));

	if (!Output.isOpen() || !Exporter.open(QIODevice::ReadOnly) || !Dispatcher.open(QIODevice::ReadOnly))
	{
		qCritical("Cannot open MCP transport or dispatcher.");
		return 1;
	}

	lcPythonRuntime* Runtime = Application.GetPythonRuntime();
	quint64 Namespace;

	try
	{
		Namespace = Runtime->CreateNamespace(QStringLiteral("_leocad_mcp"));
	}
	catch (const std::exception& Error)
	{
		qCritical("%s", Error.what());
		return 1;
	}

	for (QFile* Script : { &Exporter, &Dispatcher })
	{
		const lcPythonRuntime::ExecutionResult Init = Runtime->Execute(QString::fromUtf8(Script->readAll()), Script->fileName(), Namespace,
		                                                              lcMcpDiagnostic, lcMcpDiagnostic);

		if (!Init.Succeeded || !Init.InterpreterStateRestored)
		{
			qCritical().noquote() << Init.Error;
			return 1;
		}
	}

	bool Success = true;
	bool Done = false;
	auto Dispatch = [&](const QByteArray& Line)
	{
		const QString Request = QString::fromUtf8(Line.constData(), Line.size());
		QString Response;
		const lcPythonRuntime::ExecutionResult Result = Runtime->Execute(QStringLiteral("serve(sys.argv[1])"), Dispatcher.fileName(), Namespace,
			{ Request.toUtf8() == Line ? Request : QString() }, [&Response](const QString& Text) { Response += Text; }, lcMcpDiagnostic);

		if (!Result.Succeeded || !Result.InterpreterStateRestored)
		{
			qCritical().noquote() << Result.Error;
			Success = false;
		}
		else if (Response == QLatin1String("exit"))
			Done = true;
		else if (!Response.isEmpty())
		{
			const QByteArray Bytes = Response.toUtf8() + '\n';
			Success = Output.write(Bytes) == Bytes.size() && Output.flush();
		}
	};

	// The client can leave stdin open even halfway through a request. Only
	// consume available bytes, and never wait for a reader thread on Quit.
	QByteArray Line;
	bool Oversized = false;
	char Buffer[16384];
	auto Consume = [&](int Count)
	{
		for (int Index = 0; Index < Count && Success && !Done; Index++)
		{
			if (!Oversized)
			{
				Line.append(Buffer[Index]);
				if (Line.size() > 1024 * 1024)
				{
					qWarning("MCP request exceeds 1 MiB.");
					Line.clear();
					Oversized = true;
				}
			}

			if (Buffer[Index] == '\n')
			{
				Dispatch(Line);
				Line.clear();
				Oversized = false;
			}
		}

		if (Success && Count == 0 && (Oversized || !Line.isEmpty()))
			Dispatch(Line);

		if (Count == 0 || Done || !Success)
			Application.quit();
	};

	// Dispatch can pump nested events while loading parts. Re-arm input
	// only after the current batch has finished on either platform.
#ifdef Q_OS_WIN
	// Windows socket notifiers cannot watch inherited synchronous pipes.
	const HANDLE Stdin = GetStdHandle(STD_INPUT_HANDLE);
	const DWORD InputType = GetFileType(Stdin);
	QTimer Input;
	Input.setSingleShot(true);
	QObject::connect(&Input, &QTimer::timeout, &Input, [&]()
	{
		DWORD Available = sizeof(Buffer);
		DWORD Count = 0;
		DWORD Error = ERROR_SUCCESS;
		if (InputType == FILE_TYPE_PIPE)
		{
			if (!PeekNamedPipe(Stdin, nullptr, 0, nullptr, &Available, nullptr))
				Error = GetLastError();
			else if (!Available)
			{
				Input.start(15);
				return;
			}
		}
		else if (InputType != FILE_TYPE_DISK)
			Error = ERROR_INVALID_HANDLE;

		if (!Error && !ReadFile(Stdin, Buffer, qMin<DWORD>(Available, sizeof(Buffer)), &Count, nullptr))
			Error = GetLastError();

		if (Error)
		{
			if (Error != ERROR_BROKEN_PIPE && Error != ERROR_HANDLE_EOF)
			{
				qWarning("Cannot read MCP input (Windows error %lu)", Error);
				Success = false;
			}
			Count = 0;
		}

		Consume(int(Count));
		if (Count && Success && !Done)
			Input.start(0);
	});
	Input.start(0);
#else
	QSocketNotifier Input(STDIN_FILENO, QSocketNotifier::Read);
	QObject::connect(&Input, &QSocketNotifier::activated, &Input, [&]()
	{
		Input.setEnabled(false);
		const ssize_t Count = read(STDIN_FILENO, Buffer, sizeof(Buffer));
		if (Count >= 0)
			Consume(int(Count));
		else if (errno != EINTR && errno != EAGAIN)
		{
			qErrnoWarning("Cannot read MCP input");
			Success = false;
			Application.quit();
		}

		if (Count && Success && !Done)
			Input.setEnabled(true);
	});
#endif
	Application.setQuitOnLastWindowClosed(false);
	QObject::connect(&Application, &QCoreApplication::aboutToQuit, &Input, [&]()
	{
		Done = true;
		Input.disconnect();
	});
	Application.exec();
	Runtime->DestroyNamespace(Namespace);
	return Success ? 0 : 1;
}
