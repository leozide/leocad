#include "lc_global.h"
#include "lc_mcp.h"
#include "lc_application.h"
#include "python/lc_pythonruntime.h"

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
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

void lcMcpReader::run()
{
	QFile Input;

	if (!Input.open(stdin, QIODevice::ReadOnly | QIODevice::Unbuffered))
	{
		qCritical().noquote() << Input.errorString();
		mSuccess = false;
		return;
	}

	while (mSuccess && !isInterruptionRequested())
	{
		constexpr qint64 Limit = 1024 * 1024;
		QByteArray Line = Input.readLine(Limit + 2);

		if (Line.isEmpty())
		{
			mSuccess = Input.error() == QFileDevice::NoError;
			break;
		}

		if (Line.size() > Limit)
		{
			qWarning("MCP request exceeds 1 MiB.");

			while (!Line.isEmpty() && !Line.endsWith('\n'))
				Line = Input.readLine(Limit + 2);

			Line.clear();
		}

		emit Request(Line);
	}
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

	// One blocking handoff at a time gives the pipe backpressure and prevents
	// nested requests while a binding pumps events waiting for part assets.
	lcMcpReader Reader;
	QObject::connect(&Reader, &lcMcpReader::Request, &Application, [&](const QByteArray& Line)
	{
		const QString Request = QString::fromUtf8(Line.constData(), Line.size());
		QString Response;
		const lcPythonRuntime::ExecutionResult Result = Runtime->Execute(QStringLiteral("serve(sys.argv[1])"), Dispatcher.fileName(), Namespace,
			{ Request.toUtf8() == Line ? Request : QString() }, [&Response](const QString& Text) { Response += Text; }, lcMcpDiagnostic);

		if (!Result.Succeeded || !Result.InterpreterStateRestored)
		{
			qCritical().noquote() << Result.Error;
			Reader.mSuccess = false;
		}
		else if (Response == QLatin1String("exit"))
			Reader.requestInterruption();
		else if (!Response.isEmpty())
		{
			const QByteArray Bytes = Response.toUtf8() + '\n';
			Reader.mSuccess = Output.write(Bytes) == Bytes.size() && Output.flush();
		}
	}, Qt::BlockingQueuedConnection);

	QObject::connect(&Reader, &QThread::finished, &Application, &QCoreApplication::quit, Qt::QueuedConnection);
	Application.setQuitOnLastWindowClosed(false);
	Reader.start();
	Application.exec();
	Reader.wait();
	Runtime->DestroyNamespace(Namespace);
	return Reader.mSuccess ? 0 : 1;
}
