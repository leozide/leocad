#pragma once

class lcPythonRuntimePrivate;

class lcPythonRuntime : public QObject
{
	Q_OBJECT
public:
	using OutputCallback = std::function<void(const QString&)>;

	struct ExecutionResult
	{
		bool Succeeded = false;
		bool IsSystemExit = false;
		bool RequestsApplicationExit = false;
		bool InterpreterStateRestored = false;
		int ExitCode = 0;
		QString Error;
	};

	explicit lcPythonRuntime(const QStringList& RuntimeRoots);
	~lcPythonRuntime();

	lcPythonRuntime(const lcPythonRuntime&) = delete;
	lcPythonRuntime(lcPythonRuntime&&) = delete;
	lcPythonRuntime& operator=(const lcPythonRuntime&) = delete;
	lcPythonRuntime& operator=(lcPythonRuntime&&) = delete;

	quint64 CreateNamespace(const QString& Name);
	bool DestroyNamespace(quint64 NamespaceId);
	ExecutionResult Execute(const QString& Source, const QString& Filename, const QString& NamespaceName,
	                        const OutputCallback& Stdout, const OutputCallback& Stderr);
	ExecutionResult Execute(const QString& Source, const QString& Filename, quint64 NamespaceId,
	                        const OutputCallback& Stdout, const OutputCallback& Stderr);
	void Shutdown();
	bool IsInitialized() const;
	bool IsExecuting() const;
	static void RequestApplicationExitFromModule();

signals:
	void PythonCloseRequested();

private:
	bool Initialize(QString& Error);
	bool IsApplicationThread() const;
	QString FindRuntimeRoot() const;
	void RequestApplicationExit();

	QStringList mRuntimeRoots;
	std::unique_ptr<lcPythonRuntimePrivate> mPrivate;
	quint64 mNextNamespaceId = 1;
	bool mInitialized = false;
	bool mStopped = false;
	bool mExecuting = false;
	bool mApplicationExitRequested = false;
	bool mShutdownRequested = false;

	static lcPythonRuntime* sActiveRuntime;
};
