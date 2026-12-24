#include "../common/lc_global.h"
#include "lc_pythonruntime.h"
#include "lc_pythonprivate.h"

// The standalone runtime test does not link the application's document classes.
bool lcPythonCancelEdit() { return false; }
void lcPythonCheckNotEditing() { lcPythonRuntime::CheckApi(); }
void lcPythonRegisterApplication(pybind11::module_&) {}
void lcPythonRegisterCamera(pybind11::module_&) {}
void lcPythonRegisterFile(pybind11::module_&) {}
void lcPythonRegisterLight(pybind11::module_&) {}
void lcPythonRegisterModel(pybind11::module_&) {}
void lcPythonRegisterPiece(pybind11::module_&) {}

static bool lcPythonCheck(bool Condition, const char* Message)
{
	if (!Condition)
		qCritical() << Message;

	return Condition;
}

int main(int argc, char** argv)
{
	QCoreApplication Application(argc, argv);
	if (argc != 2)
	{
		qCritical() << "Usage: leocad_python_embedding_test <prepared-runtime-directory>";
		return 2;
	}

	const QStringList RuntimeRoots{QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath()};
	lcPythonRuntime Runtime(RuntimeRoots);
	if (qEnvironmentVariableIsSet("LC_PYTHON_TEST_FAIL_INIT"))
	{
		lcPythonRuntime::ExecutionResult Result = Runtime.Execute(
			QStringLiteral("pass"), QStringLiteral("init_failure.py"), QStringLiteral("test"), {}, {});
		bool Passed = lcPythonCheck(!Result.Succeeded && Result.Error.contains(QStringLiteral("Injected initialization failure")),
		                            "initialization failure was not reported");
		Passed &= lcPythonCheck(!Runtime.IsInitialized() && !Runtime.IsExecuting(),
		                        "failed initialization left the runtime active");
		Result = Runtime.Execute(QStringLiteral("pass"), QStringLiteral("retry.py"), QStringLiteral("test"), {}, {});
		Passed &= lcPythonCheck(!Result.Succeeded, "failed initialization unexpectedly retried");
		Runtime.Shutdown();
		return Passed ? 0 : 1;
	}

	QTemporaryDir SystemLibrary;
	if (!SystemLibrary.isValid() || !QDir(SystemLibrary.path()).mkpath(QStringLiteral("python3.13/encodings")))
		return 1;

	lcPythonRuntime Unbundled(QStringList{SystemLibrary.path()});
	const lcPythonRuntime::ExecutionResult UnbundledResult = Unbundled.Execute(
		QStringLiteral("pass"), QStringLiteral("unbundled.py"), QStringLiteral("test"), {}, {});
	if (!lcPythonCheck(UnbundledResult.Error.contains(QStringLiteral("could not be found")),
	                   "runtime accepted an unbundled standard library"))
		return 1;

	bool CloseRequested = false;
	bool RequestedAfterExecution = false;
	int CloseRequestCount = 0;
	QObject::connect(&Runtime, &lcPythonRuntime::PythonCloseRequested, &Application, [&]()
	{
		CloseRequested = true;
		RequestedAfterExecution = !Runtime.IsExecuting();
		CloseRequestCount++;
	});

	bool Passed = true;
	std::vector<std::pair<QString, QString>> Output;
	lcPythonRuntime::OutputCallback Stdout = [&Output](const QString& Text)
	{
		Output.emplace_back(QStringLiteral("stdout"), Text);
	};
	lcPythonRuntime::OutputCallback Stderr = [&Output](const QString& Text)
	{
		Output.emplace_back(QStringLiteral("stderr"), Text);
	};

	{
		const quint64 Namespace = Runtime.CreateNamespace(QStringLiteral("test_namespace"));
		lcPythonRuntime OtherRuntime(RuntimeRoots);
		const lcPythonRuntime::ExecutionResult OtherResult = OtherRuntime.Execute(
			QStringLiteral("pass"), QStringLiteral("second.py"), QStringLiteral("test"), {}, {});
		Passed &= lcPythonCheck(!OtherResult.Succeeded && !OtherRuntime.IsInitialized(),
		                        "second runtime acquired the live interpreter");

		const char* BootstrapTests =
			"import sys\n"
			"import os\n"
			"import leocad\n"
			"import json, ssl, sqlite3, zlib, threading\n"
			"def worker():\n"
			"    try:\n"
			"        leocad.exit()\n"
			"    except RuntimeError:\n"
			"        rejected.append(True)\n"
			"rejected = []\n"
			"thread = threading.Thread(target=worker)\n"
			"thread.start()\n"
			"thread.join()\n"
			"assert rejected == [True]\n"
			"assert sys.flags.isolated == 1\n"
			"assert sys.flags.no_user_site == 1\n"
			"assert sys.flags.no_site == 1\n"
			"assert 'site' not in sys.modules\n"
			"assert '' not in sys.path\n"
			"assert os.getcwd() not in sys.path\n"
			"assert __name__ == 'test_namespace'\n"
			"assert __file__ == 'runtime_bootstrap_test.py'\n"
			"import test_namespace\n"
			"assert globals() is vars(test_namespace)\n"
			"original_main = sys.modules['__main__']\n"
			"assert leocad.API_VERSION == 1\n"
			"assert leocad.__version__\n"
			"assert issubclass(leocad.DocumentError, leocad.Error)\n"
			"assert issubclass(leocad.InvalidHandleError, leocad.Error)\n"
			"import encodings, codeop, zipimport, importlib.machinery, importlib.util\n"
			"loader = encodings.__loader__\n"
			"assert isinstance(loader, zipimport.zipimporter)\n"
			"assert os.path.basename(loader.archive) in ('python313.zip', 'python3.13.zip')\n"
			"assert os.path.realpath(loader.archive) == os.path.realpath(sys.path[0])\n"
			"assert codeop.__loader__.archive == loader.archive\n"
			"if sys.platform == 'darwin':\n"
			"    import sysconfig\n"
			"    cpu = os.uname().machine\n"
			"    host = sysconfig.get_config_var('HOST_GNU_TYPE')\n"
			"    assert host.startswith('aarch64' if cpu == 'arm64' else 'x86_64')\n"
			"native = None\n"
			"for directory in sys.path:\n"
			"    if not os.path.isdir(directory):\n"
			"        continue\n"
			"    for filename in os.listdir(directory):\n"
			"        suffix = next((s for s in importlib.machinery.EXTENSION_SUFFIXES if filename.endswith(s)), None)\n"
			"        if not suffix or filename.startswith('_tkinter'):\n"
			"            continue\n"
			"        name = filename[:-len(suffix)]\n"
			"        if not name.isidentifier():\n"
			"            continue\n"
			"        try:\n"
			"            spec = importlib.util.spec_from_file_location(name, os.path.join(directory, filename))\n"
			"            module = importlib.util.module_from_spec(spec)\n"
			"            spec.loader.exec_module(module)\n"
			"        except (ImportError, OSError):\n"
			"            continue\n"
			"        native = module\n"
			"        break\n"
			"    if native is not None:\n"
			"        break\n"
			"assert native is not None and isinstance(native.__loader__, importlib.machinery.ExtensionFileLoader)\n";
		lcPythonRuntime::ExecutionResult Result = Runtime.Execute(
			QString::fromLatin1(BootstrapTests), QStringLiteral("runtime_bootstrap_test.py"), Namespace, Stdout, Stderr);
		if (!Result.Succeeded)
			qCritical().noquote() << Result.Error;
		Passed &= lcPythonCheck(Result.Succeeded, "isolated bootstrap or native extension import failed");

		Result = Runtime.Execute(QStringLiteral(
			"import pickle\n"
			"class Part:\n"
			"    pass\n"),
			QStringLiteral("runtime_define_part.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "could not define a class in a persistent module");
		Result = Runtime.Execute(QStringLiteral(
			"assert sys.modules[__name__] is test_namespace\n"
			"assert isinstance(pickle.loads(pickle.dumps(Part())), Part)\n"),
			QStringLiteral("runtime_persistent_pickle.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded && Result.InterpreterStateRestored,
		                        "persistent module identity or pickling failed");

		{
			pybind11::gil_scoped_acquire GIL;
			pybind11::module_ Sys = pybind11::module_::import("sys");
			pybind11::object OriginalInput = Sys.attr("stdin");
			pybind11::object HostInput = pybind11::module_::import("io").attr("StringIO")("host input\n");
			Sys.attr("stdin") = HostInput;

			Result = Runtime.Execute(QStringLiteral(
				"import sys\n"
				"try:\n"
				"    input()\n"
				"except EOFError:\n"
				"    sys.stdin = None\n"
				"else:\n"
				"    raise AssertionError('read host input')\n"),
				QStringLiteral("runtime_input_test.py"), QStringLiteral("__main__"), Stdout, Stderr);
			Passed &= lcPythonCheck(Result.Succeeded && Result.InterpreterStateRestored && PySys_GetObject("stdin") == HostInput.ptr(),
			                        "script input did not raise EOFError or restore stdin");

			Result = Runtime.ExecuteInteractive(QStringLiteral("del sys.stdin; raise ValueError('stdin deleted')"), Namespace, Stdout, Stderr);
			Passed &= lcPythonCheck(!Result.Succeeded && Result.Error.contains(QStringLiteral("stdin deleted")) &&
			                        Result.InterpreterStateRestored && PySys_GetObject("stdin") == HostInput.ptr(),
			                        "console exception did not restore the deleted stdin");
			Result = Runtime.ExecuteInteractive(QStringLiteral("input()"), Namespace, Stdout, Stderr);
			Passed &= lcPythonCheck(!Result.Succeeded && Result.Error.contains(QStringLiteral("EOFError")) &&
			                        Result.InterpreterStateRestored && PySys_GetObject("stdin") == HostInput.ptr() &&
			                        HostInput.attr("tell")().cast<int>() == 0,
			                        "console input did not raise EOFError or consumed host input");
			Sys.attr("stdin") = OriginalInput;
		}

		Result = Runtime.ExecuteInteractive(QStringLiteral("from __future__ import annotations\nfirst: MissingType = 1"),
		                                    Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "pasted future import was not applied");
		Result = Runtime.ExecuteInteractive(QStringLiteral("second: AnotherMissingType = 2"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "pasted future import did not persist in the console");
		Result = Runtime.ExecuteInteractive(QStringLiteral("from __future__ import barry_as_FLUFL"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "interactive future syntax import failed");
		Result = Runtime.ExecuteInteractive(QStringLiteral("assert 1 <> 2\nthird: ThirdMissingType = 3\nthird"),
		                                    Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "pasted commands lost interactive parser or compiler flags");

		Result = Runtime.Execute(QStringLiteral(
			"import __main__, pickle, sys\n"
			"assert 'test_namespace' not in sys.modules\n"
			"assert globals() is vars(__main__)\n"
			"class Part:\n"
			"    pass\n"
			"assert isinstance(pickle.loads(pickle.dumps(Part())), Part)\n"),
			QStringLiteral("runtime_main_pickle.py"), QStringLiteral("__main__"), Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded && Result.InterpreterStateRestored,
		                        "fresh __main__ import or pickling failed");
		Result = Runtime.Execute(QStringLiteral("assert sys.modules['__main__'] is original_main"),
		                         QStringLiteral("runtime_main_restored.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "successful execution replaced the original __main__ module");

		Result = Runtime.Execute(QStringLiteral(
			"import __main__, sys\n"
			"assert 'Part' not in globals()\n"
			"sys.modules['__main__'] = None\n"
			"raise ValueError('module replaced')\n"),
			QStringLiteral("runtime_main_exception.py"), QStringLiteral("__main__"), Stdout, Stderr);
		Passed &= lcPythonCheck(!Result.Succeeded && Result.InterpreterStateRestored &&
		                        Result.Error.contains(QStringLiteral("module replaced")),
		                        "fresh execution did not unwind after replacing __main__");
		Result = Runtime.Execute(QStringLiteral("assert sys.modules['__main__'] is original_main"),
		                         QStringLiteral("runtime_main_restored.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "exception handling replaced the original __main__ module");

		Output.clear();
		Result = Runtime.Execute(
			QStringLiteral("print('first')\nimport sys\nprint('problem', file=sys.stderr)\nprint('last')\nsys.argv = ['changed']\n"),
			QStringLiteral("runtime_output_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "stdout/stderr execution failed");
		Passed &= lcPythonCheck(Result.InterpreterStateRestored, "interpreter streams or argv were not restored");
		Passed &= lcPythonCheck(Output.size() >= 3, "output callbacks were not called");
		if (Output.size() >= 3)
		{
			Passed &= lcPythonCheck(Output[0].first == QStringLiteral("stdout"), "stdout ordering changed");
			const auto FirstStderr = std::find_if(Output.cbegin(), Output.cend(), [](const auto& Entry)
			{
				return Entry.first == QStringLiteral("stderr");
			});
			Passed &= lcPythonCheck(FirstStderr != Output.cend(), "stderr callback was not called");
			if (FirstStderr != Output.cend())
				Passed &= lcPythonCheck(std::find_if(FirstStderr + 1, Output.cend(), [](const auto& Entry)
				{
					return Entry.first == QStringLiteral("stdout");
				}) != Output.cend(), "stdout/stderr callback order changed");
		}

		Result = Runtime.Execute(QStringLiteral("raise ValueError('expected failure')"),
		                         QStringLiteral("runtime_exception_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(!Result.Succeeded && Result.Error.contains(QStringLiteral("expected failure")),
		                "Python exception was not reported");
		Passed &= lcPythonCheck(Result.Error.contains(QStringLiteral("runtime_exception_test.py")),
		                "Python traceback lost its filename");
		Passed &= lcPythonCheck(Result.InterpreterStateRestored, "interpreter state was not restored after an exception");

		const QStringList ExitCommands = {
			QStringLiteral("exit()"),
			QStringLiteral("quit(4)"),
			QStringLiteral("import sys; sys.exit(7)"),
			QStringLiteral("raise SystemExit(9)")
		};
		const int ExpectedExitCodes[] = {0, 4, 7, 9};
		for (qsizetype Index = 0; Index < ExitCommands.size(); Index++)
		{
			Result = Runtime.Execute(ExitCommands[Index], QStringLiteral("runtime_exit_test.py"),
			                         Namespace, Stdout, Stderr);
			Passed &= lcPythonCheck(Result.IsSystemExit && Result.ExitCode == ExpectedExitCodes[Index],
			                "SystemExit was not returned to the host");
		}

		const QStringList OversizedExitCommands = {
			QStringLiteral("raise SystemExit(2**80)"),
			QStringLiteral("raise SystemExit(-(2**80))"),
			QStringLiteral("raise SystemExit(2**31)")
		};
		for (const QString& Command : OversizedExitCommands)
		{
			Result = Runtime.Execute(Command, QStringLiteral("runtime_large_exit_test.py"),
			                         Namespace, Stdout, Stderr);
			Passed &= lcPythonCheck(Result.IsSystemExit && Result.ExitCode == 1 && !Result.Error.isEmpty(),
			                "oversized SystemExit was not reported");
			Passed &= lcPythonCheck(Result.InterpreterStateRestored && !Runtime.IsExecuting(),
			                "state was not restored after oversized SystemExit");
		}

		Result = Runtime.Execute(QStringLiteral(
			"class BadText:\n"
			"    def __str__(self):\n"
			"        raise RuntimeError('formatting failed')\n"
			"raise SystemExit(BadText())\n"),
			QStringLiteral("runtime_bad_exit_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.IsSystemExit && Result.ExitCode == 1 && !Result.Error.isEmpty(),
		                "failed SystemExit formatting was not reported");
		Passed &= lcPythonCheck(Result.InterpreterStateRestored && !Runtime.IsExecuting(),
		                "state was not restored after failed SystemExit formatting");

		Result = Runtime.Execute(QStringLiteral(
			"class BadError(Exception):\n"
			"    def __str__(self):\n"
			"        raise RuntimeError('formatting failed')\n"
			"raise BadError()\n"),
			QStringLiteral("runtime_bad_error_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(!Result.Succeeded && !Result.Error.isEmpty() &&
		                Result.InterpreterStateRestored && !Runtime.IsExecuting(),
		                "failed exception formatting left execution state unusable");

		Result = Runtime.Execute(QStringLiteral("raise SystemExit(2**80)"),
		                         QStringLiteral("runtime_temporary_test.py"),
		                         QStringLiteral("temporary"), Stdout, Stderr);
		Passed &= lcPythonCheck(Result.IsSystemExit && Result.InterpreterStateRestored,
		                "temporary namespace did not unwind after SystemExit");
		Result = Runtime.Execute(QStringLiteral("pass"), QStringLiteral("runtime_recovery_test.py"),
		                         Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded && !Runtime.IsExecuting(),
		                "execution did not recover after exception formatting");

		Result = Runtime.Execute(QStringLiteral(
			"import sys\n"
			"saved_stdout, saved_stderr, saved_argv = sys.stdout, sys.stderr, sys.argv\n"
			"del sys.stdout, sys.stderr, sys.argv\n"
			"del sys.modules[__name__]\n"
			"raise ValueError('streams removed')\n"),
			QStringLiteral("runtime_stream_restore_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(!Result.Succeeded && Result.InterpreterStateRestored,
		                "deleted interpreter entries were not restored correctly");
		Result = Runtime.Execute(QStringLiteral("print('callback failure')"),
		                         QStringLiteral("runtime_callback_test.py"), Namespace,
		                         [](const QString&) { throw std::runtime_error("callback failed"); }, Stderr);
		Passed &= lcPythonCheck(!Result.Succeeded && Result.InterpreterStateRestored && !Runtime.IsExecuting(),
		                "output callback failure left execution state unusable");

		std::weak_ptr<int> CallbackOwner;
		{
			std::shared_ptr<int> Owner = std::make_shared<int>(0);
			CallbackOwner = Owner;
			lcPythonRuntime::OutputCallback OwnedCallback = [Owner](const QString&)
			{
				(*Owner)++;
			};
			Result = Runtime.Execute(QStringLiteral(
				"import sys\n"
				"saved_output = sys.stdout\n"
				"saved_write = sys.stderr.write\n"
				"saved_output.write('first')\n"),
				QStringLiteral("runtime_save_output_test.py"), Namespace, OwnedCallback, OwnedCallback);
			Passed &= lcPythonCheck(Result.Succeeded && *Owner == 1, "active output callback failed");
		}
		Passed &= lcPythonCheck(CallbackOwner.expired(), "saved output retained its callback owner");
		Result = Runtime.Execute(QStringLiteral(
			"for write in (saved_output.write, saved_write):\n"
			"    try:\n"
			"        write('hello')\n"
			"    except ValueError:\n"
			"        pass\n"
			"    else:\n"
			"        raise AssertionError('saved output remained open')\n"),
			QStringLiteral("runtime_saved_output_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded && Result.InterpreterStateRestored,
		                "saved output did not close after execution");

		Result = Runtime.Execute(
			QStringLiteral("try:\n    exit(12)\nfinally:\n    cleanup_ran = True\n"),
			QStringLiteral("runtime_finally_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.IsSystemExit && Result.ExitCode == 12,
		                "exit status was not preserved through finally");
		Result = Runtime.Execute(QStringLiteral("assert cleanup_ran"),
		                         QStringLiteral("runtime_finally_check.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "finally did not run during SystemExit");

		Result = Runtime.Execute(QStringLiteral("import leocad\nfor _ in range(2):\n    try:\n        leocad.exit()\n    except SystemExit:\n        pass\n"),
		                         QStringLiteral("runtime_application_exit_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded && Result.RequestsApplicationExit,
		                "leocad.exit() did not request an application close");
		Passed &= lcPythonCheck(CloseRequested && RequestedAfterExecution,
		                "application close was not requested after execution unwound");
		Passed &= lcPythonCheck(CloseRequestCount == 1,
		                "duplicate leocad.exit() calls queued duplicate close requests");

		Result = Runtime.Execute(QStringLiteral("continued = True"),
		                         QStringLiteral("runtime_recovery_test.py"), Namespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "execution did not recover after SystemExit");

		const quint64 FreshNamespace = Runtime.CreateNamespace(QStringLiteral("fresh_namespace"));
		Result = Runtime.Execute(QStringLiteral("assert 'continued' not in globals()"),
		                         QStringLiteral("runtime_fresh_namespace_test.py"), FreshNamespace, Stdout, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded, "a fresh namespace retained previous run globals");

		lcPythonRuntime::ExecutionResult NestedResult;
		lcPythonRuntime::ExecutionResult NamedNestedResult;
		Result = Runtime.Execute(QStringLiteral("print('nested')"), QStringLiteral("runtime_nested_test.py"),
		                         Namespace, [&](const QString&)
		{
			NestedResult = Runtime.Execute(QStringLiteral("pass"), QStringLiteral("nested.py"),
			                               Namespace, Stdout, Stderr);
			NamedNestedResult = Runtime.Execute(QStringLiteral("pass"), QStringLiteral("nested.py"),
			                                    QStringLiteral("nested"), Stdout, Stderr);
		}, Stderr);
		Passed &= lcPythonCheck(Result.Succeeded && !NestedResult.Succeeded &&
		                NestedResult.Error.contains(QStringLiteral("Nested")),
		                "nested execution was not rejected");

		Passed &= lcPythonCheck(!NamedNestedResult.Succeeded && NamedNestedResult.Error.contains(QStringLiteral("Nested")),
		                        "named nested execution was not rejected");
		const quint64 ProbeNamespace = Runtime.CreateNamespace(QStringLiteral("probe"));
		Passed &= lcPythonCheck(ProbeNamespace == FreshNamespace + 1,
		                        "named nested execution allocated a namespace");
		Passed &= lcPythonCheck(Runtime.DestroyNamespace(ProbeNamespace), "probe namespace could not be destroyed");

		Passed &= lcPythonCheck(Runtime.DestroyNamespace(FreshNamespace), "fresh namespace could not be destroyed");
		Passed &= lcPythonCheck(Runtime.DestroyNamespace(Namespace), "test namespace could not be destroyed");
	}

	lcPythonRuntime::ExecutionResult WorkerResult;
	std::thread Worker([&]()
	{
		WorkerResult = Runtime.Execute(QStringLiteral("pass"), QStringLiteral("worker.py"),
		                               QStringLiteral("worker"), Stdout, Stderr);
	});
	Worker.join();
	Passed &= lcPythonCheck(!WorkerResult.Succeeded && WorkerResult.Error.contains(QStringLiteral("application thread")),
	                "off-thread execution was not rejected");

	lcPythonRuntime::ExecutionResult ShutdownResult = Runtime.Execute(
		QStringLiteral("print('shutdown requested')"), QStringLiteral("runtime_shutdown_test.py"),
		QStringLiteral("shutdown_test"), [&](const QString&)
		{
			Runtime.Shutdown();
		}, Stderr);
	Passed &= lcPythonCheck(ShutdownResult.Succeeded && !Runtime.IsInitialized(),
	                "reentrant shutdown did not finalize after execution unwound");

	Passed &= lcPythonCheck(!Runtime.IsInitialized(), "Python runtime did not finalize");

	lcPythonRuntime Restart(RuntimeRoots);
	const lcPythonRuntime::ExecutionResult RestartResult = Restart.Execute(
		QStringLiteral("pass"), QStringLiteral("restart.py"), QStringLiteral("test"), {}, {});
	Passed &= lcPythonCheck(!RestartResult.Succeeded && !Restart.IsInitialized(),
	                        "a second interpreter lifetime was allowed");

	lcPythonRuntime EmptyRuntime(QStringList{});
	EmptyRuntime.Shutdown();
	Passed &= lcPythonCheck(!EmptyRuntime.IsInitialized(), "shutdown before initialization failed");

	return Passed ? 0 : 1;
}
