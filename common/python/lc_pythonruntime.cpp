#include "lc_global.h"
#include "lc_pythonruntime.h"
#include "lc_pythonbindings.h"

struct lcPythonNamespace
{
	pybind11::str Name;
	pybind11::module_ Module;
};

class lcPythonRuntimePrivate
{
public:
	PyThreadState* ThreadState = nullptr;
	pybind11::object OutputWriterType;
	std::map<quint64, lcPythonNamespace> Namespaces;
};

// Restore the original sys entries even when setup or exception reporting fails.
class lcPythonStreamsGuard
{
public:
	explicit lcPythonStreamsGuard(const pybind11::module_& Sys)
		: mSysDict(PyModule_GetDict(Sys.ptr()))
	{
		const char* Names[] = {"stdout", "stderr", "argv"};
		for (int Index = 0; Index < 3; Index++)
		{
			PyObject* Value = PyDict_GetItemString(mSysDict, Names[Index]);
			if (!Value)
			{
				PyErr_SetString(PyExc_RuntimeError, "A required sys entry is missing.");
				throw pybind11::error_already_set();
			}
			mPrevious[Index] = pybind11::reinterpret_borrow<pybind11::object>(Value);
		}
	}

	~lcPythonStreamsGuard()
	{
		Restore();
	}

	bool Restore() noexcept
	{
		if (mRestored)
			return mSucceeded;

		const char* Names[] = {"stdout", "stderr", "argv"};
		PyObject* ErrorType;
		PyObject* ErrorValue;
		PyObject* ErrorTraceback;
		PyErr_Fetch(&ErrorType, &ErrorValue, &ErrorTraceback);
		mSucceeded = true;
		for (int Index = 0; Index < 3; Index++)
		{
			if (PyDict_SetItemString(mSysDict, Names[Index], mPrevious[Index].ptr()) < 0)
			{
				mSucceeded = false;
				PyErr_Clear();
			}
		}
		PyErr_Restore(ErrorType, ErrorValue, ErrorTraceback);
		mRestored = true;
		return mSucceeded;
	}

private:
	PyObject* mSysDict;
	pybind11::object mPrevious[3];
	bool mRestored = false;
	bool mSucceeded = false;
};

class lcPythonModuleGuard
{
public:
	explicit lcPythonModuleGuard(const lcPythonNamespace& Namespace)
		: mModules(PyImport_GetModuleDict()), mName(Namespace.Name)
	{
		PyObject* Previous = PyDict_GetItemWithError(mModules, mName.ptr());
		if (Previous)
			mPrevious = pybind11::reinterpret_borrow<pybind11::object>(Previous);
		else if (PyErr_Occurred())
			throw pybind11::error_already_set();

		if (PyDict_SetItem(mModules, mName.ptr(), Namespace.Module.ptr()) < 0)
			throw pybind11::error_already_set();
	}

	~lcPythonModuleGuard()
	{
		Restore();
	}

	bool Restore() noexcept
	{
		if (mRestored)
			return mSucceeded;

		PyObject* ErrorType;
		PyObject* ErrorValue;
		PyObject* ErrorTraceback;
		PyErr_Fetch(&ErrorType, &ErrorValue, &ErrorTraceback);
		if (mPrevious)
			mSucceeded = PyDict_SetItem(mModules, mName.ptr(), mPrevious.ptr()) == 0;
		else
			mSucceeded = PyDict_DelItem(mModules, mName.ptr()) == 0 || PyErr_ExceptionMatches(PyExc_KeyError);
		PyErr_Clear();
		PyErr_Restore(ErrorType, ErrorValue, ErrorTraceback);
		mRestored = true;
		return mSucceeded;
	}

private:
	PyObject* mModules;
	const pybind11::str& mName;
	pybind11::object mPrevious;
	bool mRestored = false;
	bool mSucceeded = false;
};

// Python may retain a writer after execution. Its shared state must release
// the host callbacks when execution ends.
class lcPythonOutputGuard
{
public:
	lcPythonOutputGuard(const lcPythonRuntime::OutputCallback& Stdout,
	                    const lcPythonRuntime::OutputCallback& Stderr)
		: mState(std::make_shared<State>())
	{
		mState->Callbacks[0] = Stdout;
		mState->Callbacks[1] = Stderr;
	}

	~lcPythonOutputGuard()
	{
		Close();
	}

	pybind11::cpp_function MakeWriter(int Index) const
	{
		const std::shared_ptr<State> OutputState = mState;
		return pybind11::cpp_function([OutputState, Index](pybind11::str Text)
		{
			if (OutputState->Closed)
				throw pybind11::value_error("I/O operation on closed output stream.");

			QCoreApplication* Application = QCoreApplication::instance();
			if (!Application || QThread::currentThread() != Application->thread())
				throw pybind11::value_error("Output is only available on the application thread.");

			const std::string Utf8Text = Text.cast<std::string>();
			const lcPythonRuntime::OutputCallback& Callback = OutputState->Callbacks[Index];
			if (Callback)
				Callback(QString::fromUtf8(Utf8Text.data(), static_cast<int>(Utf8Text.size())));
		});
	}

	void Close()
	{
		mState->Closed = true;
		mState->Callbacks[0] = lcPythonRuntime::OutputCallback();
		mState->Callbacks[1] = lcPythonRuntime::OutputCallback();
	}

private:
	struct State
	{
		lcPythonRuntime::OutputCallback Callbacks[2];
		bool Closed = false;
	};

	std::shared_ptr<State> mState;
};

class lcPythonExecutingGuard
{
public:
	explicit lcPythonExecutingGuard(bool& Executing) : mExecuting(Executing)
	{
		mExecuting = true;
	}

	~lcPythonExecutingGuard()
	{
		mExecuting = false;
	}

private:
	bool& mExecuting;
};

class lcPythonNamespaceGuard
{
public:
	lcPythonNamespaceGuard(lcPythonRuntime& Runtime, quint64 NamespaceId)
		: mRuntime(Runtime), mNamespaceId(NamespaceId)
	{
	}

	~lcPythonNamespaceGuard()
	{
		mRuntime.DestroyNamespace(mNamespaceId);
	}

private:
	lcPythonRuntime& mRuntime;
	quint64 mNamespaceId;
};

static void lcPythonDescribeException(const pybind11::error_already_set& Exception,
                                     lcPythonRuntime::ExecutionResult& Result)
{
	try
	{
		if (Exception.matches(PyExc_SystemExit))
		{
			Result.IsSystemExit = true;
			pybind11::object Code = Exception.value().attr("code");
			if (Code.is_none())
				Result.ExitCode = 0;
			else if (PyLong_Check(Code.ptr()))
			{
				int Overflow = 0;
				const long long Value = PyLong_AsLongLongAndOverflow(Code.ptr(), &Overflow);
				if (PyErr_Occurred())
					throw pybind11::error_already_set();

				if (Overflow || Value < std::numeric_limits<int>::min() || Value > std::numeric_limits<int>::max())
				{
					Result.ExitCode = 1;
					Result.Error = QStringLiteral("SystemExit code is outside the supported integer range.");
				}
				else
					Result.ExitCode = static_cast<int>(Value);
			}
			else
			{
				Result.ExitCode = 1;
				Result.Error = QString::fromStdString(pybind11::str(Code).cast<std::string>());
			}
		}
		else
			Result.Error = QString::fromStdString(Exception.what());
	}
	catch (const std::exception&)
	{
		// Formatting can itself execute Python code, including a failing __str__.
		if (Result.IsSystemExit)
			Result.ExitCode = 1;
		Result.Error = QStringLiteral("Could not format the Python exception.");
	}
}

static void lcPythonRaiseSystemExit(const pybind11::object& Code)
{
	PyErr_SetObject(PyExc_SystemExit, Code.ptr());
	throw pybind11::error_already_set();
}

static void lcPythonRaiseSystemExit()
{
	PyErr_SetNone(PyExc_SystemExit);
	throw pybind11::error_already_set();
}

static void lcPythonRegisterLeoCADModule(pybind11::module_& Module)
{
	Module.attr("__version__") = LC_VERSION_TEXT;
	Module.attr("API_VERSION") = 1;

	pybind11::object Error = pybind11::reinterpret_steal<pybind11::object>(
		PyErr_NewException("leocad.Error", PyExc_Exception, nullptr));
	Module.attr("Error") = Error;

	pybind11::register_exception<lcPythonInvalidHandle>(Module, "InvalidHandleError", Error);

#ifdef LC_PYTHON_DOCUMENT_BINDINGS
	lcPythonRegisterPiece(Module);
	lcPythonRegisterCamera(Module);
	lcPythonRegisterLight(Module);
	lcPythonRegisterModel(Module);
	lcPythonRegisterFile(Module);
#endif

	Module.def("exit", []()
	{
		lcPythonRuntime::RequestApplicationExitFromModule();
		lcPythonRaiseSystemExit();
	});
}

PYBIND11_EMBEDDED_MODULE(leocad, Module)
{
	lcPythonRegisterLeoCADModule(Module);
}

lcPythonRuntime* lcPythonRuntime::sActiveRuntime = nullptr;

lcPythonRuntime::lcPythonRuntime(const QStringList& RuntimeRoots)
	: mRuntimeRoots(RuntimeRoots), mPrivate(std::make_unique<lcPythonRuntimePrivate>())
{
}

lcPythonRuntime::~lcPythonRuntime()
{
	Shutdown();
}

bool lcPythonRuntime::IsApplicationThread()
{
	QCoreApplication* Application = QCoreApplication::instance();
	return Application && QThread::currentThread() == Application->thread();
}

QString lcPythonRuntime::FindRuntimeRoot() const
{
	for (const QString& RuntimeRoot : mRuntimeRoots)
	{
#ifdef Q_OS_WIN
		if (QFileInfo::exists(RuntimeRoot + QStringLiteral("/python313.zip")))
			return RuntimeRoot;
#else
		if (QFileInfo::exists(RuntimeRoot + QStringLiteral("/python3.13.zip")))
			return RuntimeRoot;

#ifdef LC_PYTHON_BUILD_RUNTIME_PATH
		// A distribution's ../lib may also contain a system Python.
		if (RuntimeRoot == QString::fromUtf8(LC_PYTHON_BUILD_RUNTIME_PATH) &&
		    QFileInfo::exists(RuntimeRoot + QStringLiteral("/python3.13/encodings")))
			return RuntimeRoot;
#endif
#endif
	}

	return QString();
}

bool lcPythonRuntime::Initialize(QString& Error)
{
	if (mInitialized)
		return true;

	if (mStopped)
	{
		Error = QStringLiteral("The Python interpreter has already been shut down.");
		return false;
	}

	if (!IsApplicationThread())
	{
		Error = QStringLiteral("Python must be initialized on the application thread.");
		return false;
	}

	// CPython is process-wide. A second owner must never acquire or
	// finalize another runtime's interpreter, even after shutdown.
	static bool InitializationAttempted = false;
	if (InitializationAttempted || Py_IsInitialized())
	{
		Error = QStringLiteral("The process has already started a Python interpreter.");
		return false;
	}

	const QString RuntimeRoot = FindRuntimeRoot();
	if (RuntimeRoot.isEmpty())
	{
		Error = QStringLiteral("A prepared or staged CPython runtime could not be found.");
		return false;
	}

	PyConfig Config;
	PyConfig_InitIsolatedConfig(&Config);
	Config.use_environment = 0;
	Config.user_site_directory = 0;
	Config.site_import = 0;
	Config.write_bytecode = 0;
	Config.install_signal_handlers = 0;
	Config.parse_argv = 0;
	Config.module_search_paths_set = 1;

	PyStatus Status = PyConfig_SetBytesString(&Config, &Config.program_name, "LeoCAD");
	auto AppendPath = [&Config, &Status](const QString& Path)
	{
		if (!PyStatus_Exception(Status))
		{
			const std::wstring WidePath = QDir::cleanPath(Path).toStdWString();
			Status = PyWideStringList_Append(&Config.module_search_paths, WidePath.c_str());
		}
	};

#ifdef Q_OS_WIN
	AppendPath(RuntimeRoot + QStringLiteral("/python313.zip"));
	AppendPath(RuntimeRoot + QStringLiteral("/DLLs"));
	AppendPath(RuntimeRoot);
#else
	const QString ZippedStandardLibrary = RuntimeRoot + QStringLiteral("/python3.13.zip");
	if (QFileInfo::exists(ZippedStandardLibrary))
		AppendPath(ZippedStandardLibrary);
	else
		AppendPath(RuntimeRoot + QStringLiteral("/python3.13"));

	AppendPath(RuntimeRoot + QStringLiteral("/python3.13/lib-dynload"));
#endif

	if (PyStatus_Exception(Status))
	{
		Error = QString::fromUtf8(Status.err_msg ? Status.err_msg : "Could not configure CPython paths.");
		PyConfig_Clear(&Config);
		return false;
	}

	InitializationAttempted = true;
	Status = Py_InitializeFromConfig(&Config);
	if (PyStatus_Exception(Status))
	{
		Error = QString::fromUtf8(Status.err_msg ? Status.err_msg : "Could not initialize CPython.");
		PyConfig_Clear(&Config);
		return false;
	}

	PyConfig_Clear(&Config);
	mInitialized = true;
	sActiveRuntime = this;

	bool InitializationFailed = false;
	try
	{
		pybind11::module_ Builtins = pybind11::module_::import("builtins");
		Builtins.attr("exit") = pybind11::cpp_function([](pybind11::args Arguments)
		{
			if (Arguments.size() > 1)
				throw pybind11::type_error("exit expected at most one argument");

			if (Arguments.empty())
				lcPythonRaiseSystemExit();

			lcPythonRaiseSystemExit(pybind11::reinterpret_borrow<pybind11::object>(Arguments[0]));
		});
		Builtins.attr("quit") = Builtins.attr("exit");

#ifdef LC_PYTHON_TEST_INITIALIZATION_FAILURE
		if (qEnvironmentVariableIsSet("LC_PYTHON_TEST_FAIL_INIT"))
		{
			PyErr_SetString(PyExc_RuntimeError, "Injected initialization failure");
			throw pybind11::error_already_set();
		}
#endif

		pybind11::dict Globals;
		pybind11::exec(
			"class _LeoCADOutput:\n"
			"    def __init__(self, callback):\n"
			"        self._callback = callback\n"
			"    def write(self, text):\n"
			"        self._callback(text)\n"
			"        return len(text)\n"
			"    def flush(self):\n"
			"        pass\n"
			"    def isatty(self):\n"
			"        return False\n",
			Globals);
		mPrivate->OutputWriterType = Globals["_LeoCADOutput"];
	}
	catch (const pybind11::error_already_set& Exception)
	{
		InitializationFailed = true;
		try
		{
			Error = QString::fromStdString(Exception.what());
		}
		catch (const std::exception&)
		{
			Error = QStringLiteral("Could not format the Python initialization error.");
		}
	}
	catch (const std::exception& Exception)
	{
		InitializationFailed = true;
		Error = QString::fromUtf8(Exception.what());
	}

	// The exception and all Python temporaries must be destroyed before finalization.
	if (InitializationFailed)
	{
		mPrivate->OutputWriterType = pybind11::object();
		sActiveRuntime = nullptr;
		Py_FinalizeEx();
		mInitialized = false;
		mStopped = true;
		return false;
	}

	mPrivate->ThreadState = PyEval_SaveThread();
	return true;
}

quint64 lcPythonRuntime::CreateNamespace(const QString& Name)
{
	if (!IsApplicationThread())
		throw std::runtime_error("Python namespaces must be created on the application thread.");

	QString Error;
	if (!Initialize(Error))
		throw std::runtime_error(Error.toStdString());

	pybind11::gil_scoped_acquire GIL;
	const QByteArray NameUtf8 = Name.toUtf8();
	pybind11::str ModuleName(NameUtf8.constData(), NameUtf8.size());
	PyObject* NewModule = PyModule_NewObject(ModuleName.ptr());
	if (!NewModule)
		throw pybind11::error_already_set();

	pybind11::module_ Module = pybind11::reinterpret_steal<pybind11::module_>(NewModule);
	Module.attr("__builtins__") = pybind11::module_::import("builtins").attr("__dict__");
	const quint64 NamespaceId = mNextNamespaceId++;
	mPrivate->Namespaces.emplace(NamespaceId, lcPythonNamespace{std::move(ModuleName), std::move(Module)});
	return NamespaceId;
}

bool lcPythonRuntime::DestroyNamespace(quint64 NamespaceId)
{
	if (!IsApplicationThread() || !mInitialized || mExecuting)
		return false;

	pybind11::gil_scoped_acquire GIL;
	return mPrivate->Namespaces.erase(NamespaceId) != 0;
}

lcPythonRuntime::ExecutionResult lcPythonRuntime::Execute(const QString& Source, const QString& Filename,
	                                                        const QString& NamespaceName,
	                                                        const OutputCallback& Stdout, const OutputCallback& Stderr)
{
	if (!IsApplicationThread())
	{
		ExecutionResult Result;
		Result.Error = QStringLiteral("Python execution must run on the application thread.");
		return Result;
	}

	if (mExecuting)
	{
		ExecutionResult Result;
		Result.Error = QStringLiteral("Nested Python execution is not allowed.");
		return Result;
	}

	try
	{
		const quint64 NamespaceId = CreateNamespace(NamespaceName);
		lcPythonNamespaceGuard NamespaceGuard(*this, NamespaceId);
		return Execute(Source, Filename, NamespaceId, Stdout, Stderr);
	}
	catch (const std::exception& Exception)
	{
		ExecutionResult Result;
		Result.Error = QString::fromUtf8(Exception.what());
		return Result;
	}
}

lcPythonRuntime::ExecutionResult lcPythonRuntime::Execute(const QString& Source, const QString& Filename,
	                                                        quint64 NamespaceId,
	                                                        const OutputCallback& Stdout, const OutputCallback& Stderr)
{
	ExecutionResult Result;
	if (!IsApplicationThread())
	{
		Result.Error = QStringLiteral("Python execution must run on the application thread.");
		return Result;
	}

	if (mExecuting)
	{
		Result.Error = QStringLiteral("Nested Python execution is not allowed.");
		return Result;
	}

	QString InitializationError;
	if (!Initialize(InitializationError))
	{
		Result.Error = InitializationError;
		return Result;
	}
	if (!mPrivate->Namespaces.count(NamespaceId))
	{
		Result.Error = QStringLiteral("The Python namespace does not exist.");
		return Result;
	}

	mApplicationExitRequested = false;
	{
		lcPythonExecutingGuard ExecutionGuard(mExecuting);
		pybind11::gil_scoped_acquire GIL;
		try
		{
			pybind11::module_ Sys = pybind11::module_::import("sys");
			lcPythonStreamsGuard StreamsGuard(Sys);
			const lcPythonNamespace& Namespace = mPrivate->Namespaces.at(NamespaceId);
			pybind11::dict Globals = pybind11::reinterpret_borrow<pybind11::dict>(PyModule_GetDict(Namespace.Module.ptr()));
			lcPythonOutputGuard OutputGuard(Stdout, Stderr);
			lcPythonModuleGuard ModuleGuard(Namespace);

			try
			{
				Sys.attr("stdout") = mPrivate->OutputWriterType(OutputGuard.MakeWriter(0));
				Sys.attr("stderr") = mPrivate->OutputWriterType(OutputGuard.MakeWriter(1));
				Sys.attr("argv") = pybind11::list(pybind11::make_tuple(Filename.toUtf8().constData()));

				const QByteArray FilenameUtf8 = Filename.toUtf8();
				const QByteArray SourceUtf8 = Source.toUtf8();
				Globals["__file__"] = pybind11::str(FilenameUtf8.constData());

				pybind11::object Code = pybind11::module_::import("builtins").attr("compile")(
					pybind11::str(SourceUtf8.constData(), SourceUtf8.size()),
					pybind11::str(FilenameUtf8.constData()), "exec");
				PyObject* EvalResult = PyEval_EvalCode(Code.ptr(), Globals.ptr(), Globals.ptr());
				if (!EvalResult)
					throw pybind11::error_already_set();

				pybind11::reinterpret_steal<pybind11::object>(EvalResult);
				Result.Succeeded = true;
			}
			catch (const pybind11::error_already_set& Exception)
			{
				lcPythonDescribeException(Exception, Result);
			}
			catch (const std::exception& Exception)
			{
				Result.Error = QString::fromUtf8(Exception.what());
			}

			OutputGuard.Close();
			const bool ModuleRestored = ModuleGuard.Restore();
			Result.InterpreterStateRestored = StreamsGuard.Restore() && ModuleRestored;
		}
		catch (const pybind11::error_already_set& Exception)
		{
			lcPythonDescribeException(Exception, Result);
		}
		catch (const std::exception& Exception)
		{
			Result.Error = QString::fromUtf8(Exception.what());
		}
	}

	Result.RequestsApplicationExit = mApplicationExitRequested;
	const bool QueueApplicationExit = mApplicationExitRequested;
	if (mShutdownRequested)
		Shutdown();
	if (QueueApplicationExit)
		emit PythonCloseRequested();

	return Result;
}

void lcPythonRuntime::CheckApi()
{
	if (!IsApplicationThread() || !sActiveRuntime || !sActiveRuntime->mExecuting)
		throw std::runtime_error("The LeoCAD API requires Python execution on the application thread.");
}

void lcPythonRuntime::RequestApplicationExitFromModule()
{
	CheckApi();
	sActiveRuntime->mApplicationExitRequested = true;
}

void lcPythonRuntime::Shutdown()
{
	if (!IsApplicationThread() || mStopped)
		return;

	if (!mInitialized)
	{
		mStopped = true;
		return;
	}

	if (mExecuting)
	{
		mShutdownRequested = true;
		return;
	}

	mStopped = true;
	mInitialized = false;
	PyEval_RestoreThread(mPrivate->ThreadState);
	sActiveRuntime = nullptr;
	mPrivate->ThreadState = nullptr;
	mPrivate->Namespaces.clear();
	mPrivate->OutputWriterType = pybind11::object();
	Py_FinalizeEx();
	mShutdownRequested = false;
}

bool lcPythonRuntime::IsInitialized() const
{
	return mInitialized;
}

bool lcPythonRuntime::IsExecuting() const
{
	return mExecuting;
}
