#include "lc_global.h"
#include "lc_application.h"
#include "lc_commandline.h"
#include "lc_mainwindow.h"
#include "python/lc_pythonruntime.h"
#include "python/lc_pythondockwidget.h"
#include "project.h"

static bool lcPythonCloseCheck(bool Condition, const char* Message)
{
	if (!Condition)
		qCritical() << Message;

	return Condition;
}

static bool lcPythonCloseRun(lcApplication& Application, QMessageBox::StandardButton Answer)
{
	int AnswerCount = 0;
	QTimer DialogTimer;
	QObject::connect(&DialogTimer, &QTimer::timeout, [&]()
	{
		QMessageBox* Dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
		if (Dialog)
		{
			AnswerCount++;
			QAbstractButton* Button = Dialog->button(Answer);
			if (Button)
				Button->click();
			else
				Dialog->reject();
		}
	});
	DialogTimer.start(20);

	bool Requested = false;
	if (Answer == QMessageBox::Cancel)
	{
		lcPythonDockWidget* Dock = gMainWindow->findChild<lcPythonDockWidget*>(QStringLiteral("PythonConsoleDock"));
		QPlainTextEdit* Input = Dock ? Dock->findChild<QPlainTextEdit*>(QStringLiteral("PythonInput")) : nullptr;
		if (Input)
		{
			Dock->show();
			Input->setPlainText(QStringLiteral("leocad.exit()"));
			QKeyEvent Enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
			QApplication::sendEvent(Input, &Enter);
			Requested = true;
		}
	}
	else
	{
		const lcPythonRuntime::ExecutionResult Result = Application.GetPythonRuntime()->Execute(
			QStringLiteral("import leocad; leocad.exit()"), QStringLiteral("close_test.py"),
			QStringLiteral("close_test"), {}, {});
		Requested = Result.IsSystemExit && Result.RequestsApplicationExit;
	}
	if (Answer == QMessageBox::Cancel)
		Application.GetPythonRuntime()->Execute(QStringLiteral("import leocad; leocad.exit()"),
		                                        QStringLiteral("duplicate.py"), QStringLiteral("close_test"), {}, {});

	// Deliver the queued close and let the modal dialog process the timer.
	QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
	DialogTimer.stop();

	return lcPythonCloseCheck(Requested,
	                          "Python did not request a close") &&
	       lcPythonCloseCheck(AnswerCount == (Answer == QMessageBox::NoButton ? 0 : 1),
	                          "Unexpected save prompt state");
}

static bool lcPythonConsoleSubmit(lcPythonDockWidget* Dock, QPlainTextEdit* Input, const QString& Source)
{
	Input->setPlainText(Source);
	QKeyEvent Enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	QApplication::sendEvent(Input, &Enter);
	return !Dock->widget()->isEnabled() ? false : true;
}

static bool lcPythonConsoleTest(lcApplication& Application, const QTemporaryDir& Directory)
{
	lcPythonDockWidget* Dock = gMainWindow->findChild<lcPythonDockWidget*>(QStringLiteral("PythonConsoleDock"));
	if (!lcPythonCloseCheck(Dock && Dock->isHidden(), "Console must start hidden"))
		return false;

	QPlainTextEdit* Input = Dock->findChild<QPlainTextEdit*>(QStringLiteral("PythonInput"));
	QPlainTextEdit* Transcript = Dock->findChild<QPlainTextEdit*>(QStringLiteral("PythonTranscript"));
	if (!Input || !Transcript)
		return false;

	Dock->toggleViewAction()->trigger();
	QByteArray State = gMainWindow->saveState();
	Dock->hide();
	gMainWindow->addDockWidget(Qt::TopDockWidgetArea, Dock);
	bool Passed = lcPythonCloseCheck(gMainWindow->restoreState(State) &&
		gMainWindow->dockWidgetArea(Dock) == Qt::BottomDockWidgetArea && !Dock->isHidden(),
		"Console layout restoration failed");
	Dock->hide();
	Dock->toggleViewAction()->trigger();

	Dock->setFloating(true);
	Passed &= lcPythonCloseCheck(Dock->isFloating() && Dock->isAreaAllowed(Qt::BottomDockWidgetArea),
	                             "Floating console cannot dock at the bottom");
	Dock->setFloating(false);
	Passed &= lcPythonCloseCheck(!Dock->isFloating() && gMainWindow->dockWidgetArea(Dock) == Qt::BottomDockWidgetArea,
	                             "Console did not return to the bottom");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("help(leocad.File.open)"));
	Passed &= lcPythonCloseCheck(Transcript->toPlainText().contains(QStringLiteral("Replace contents in place")),
	                             "Console help did not display the bound method documentation");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("value = 41"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("value + 1"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("pasted_value = 17\nprint('paste-ok')\npasted_value + 1"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("for i in range(2):"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("    print(i)"));
	lcPythonConsoleSubmit(Dock, Input, QString());
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("1 / 0"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("import sys; print('out', end=''); print('err', file=sys.stderr)"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("exit(3)"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("value + 2"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("from __future__ import annotations"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("first: MissingType = 1"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("second: AnotherMissingType = 2\n__annotations__"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("old = leocad.get_current_file()"));
	const QString BeforeSwitch = Transcript->toPlainText();
	gMainWindow->NewProject();
	Passed &= lcPythonCloseCheck(Transcript->toPlainText() == BeforeSwitch, "Project switch wrote to the console");
	const std::weak_ptr<Project> Retained = Application.GetProject();
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("retained = leocad.get_current_file(); other = leocad.File()"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("model = retained.main_model"));
	const QString Switch = QStringLiteral("assert leocad.set_current_file(other)");
	const QString BeforePythonSwitch = Transcript->toPlainText();
	lcPythonConsoleSubmit(Dock, Input, Switch);
	Passed &= lcPythonCloseCheck(Transcript->toPlainText() == BeforePythonSwitch + QStringLiteral(">>> ") + Switch + QLatin1Char('\n') &&
	                            Application.GetProject() != Retained.lock(), "Python switch failed or emitted a notification");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("assert model.name and leocad.set_current_file(retained)"));
	Passed &= lcPythonCloseCheck(Application.GetProject() == Retained.lock(), "Console lost its retained file");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("assert leocad.set_current_file(other)"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("old.title"));
	QString Text = Transcript->toPlainText();
	Passed &= lcPythonCloseCheck(Text.contains(QStringLiteral("42")) && Text.contains(QStringLiteral("43")) &&
		Text.contains(QStringLiteral("paste-ok\n18")) &&
		Text.contains(QStringLiteral("{'first': 'MissingType', 'second': 'AnotherMissingType'}")) &&
		Text.contains(QStringLiteral("0\n1")) && Text.contains(QStringLiteral("ZeroDivisionError")) &&
		Text.contains(QStringLiteral("outerr")) && Text.contains(QStringLiteral("SystemExit (3)")) &&
		Text.contains(QStringLiteral("old.title")) && !Text.contains(QStringLiteral("InvalidHandleError")),
		"Console output or retained file access failed");

	QKeyEvent Up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
	QKeyEvent Down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
	QApplication::sendEvent(Input, &Up);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == QStringLiteral("old.title"), "History recall failed");

	const QString Multiline = QStringLiteral("for _ in range(0):\n    pass\n");
	const QString Draft = QStringLiteral("draft before\n");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("history_before = 1"));
	lcPythonConsoleSubmit(Dock, Input, Multiline);
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("history_after = 1"));
	Input->setPlainText(Draft);
	Input->moveCursor(QTextCursor::End);
	QApplication::sendEvent(Input, &Up);
	const int DraftPosition = Input->textCursor().position();
	Passed &= lcPythonCloseCheck(Input->toPlainText() == Draft && Input->textCursor().blockNumber() == 0,
	                             "Up did not move within a multiline draft");
	QApplication::sendEvent(Input, &Up);
	QApplication::sendEvent(Input, &Up);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == Multiline, "Multiline history recall failed");
	QApplication::sendEvent(Input, &Down);
	QApplication::sendEvent(Input, &Down);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == Multiline && Input->textCursor().atEnd(),
	                             "Down did not move to the trailing blank line of multiline history");
	QApplication::sendEvent(Input, &Down);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == QStringLiteral("history_after = 1"),
	                             "Down could not advance from multiline history");
	QApplication::sendEvent(Input, &Down);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == Draft && Input->textCursor().position() == DraftPosition,
	                             "History did not restore the multiline draft and cursor");
	QApplication::sendEvent(Input, &Up);
	QApplication::sendEvent(Input, &Up);
	QApplication::sendEvent(Input, &Up);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == QStringLiteral("history_before = 1"),
	                             "Up could not advance from multiline history");

	const std::weak_ptr<Project> Displayed = Application.GetProject();
	Passed &= lcPythonCloseCheck(!Retained.expired() && Retained.lock() != Displayed.lock(), "Background file did not survive commands");
	QAction* Reset = Dock->findChild<QAction*>(QStringLiteral("PythonConsoleReset"));
	if (Reset)
		Reset->trigger();
	Passed &= lcPythonCloseCheck(Retained.expired() && !Displayed.expired() && Application.GetProject() == Displayed.lock(),
	                            "Reset failed to release background files or changed the displayed file");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("value"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("third: ResetMissingType = 3"));
	Text = Transcript->toPlainText();
	Passed &= lcPythonCloseCheck(Reset && Text.contains(QStringLiteral("name 'value' is not defined")) &&
	                             Text.contains(QStringLiteral("name 'ResetMissingType' is not defined")),
	                             "Reset did not clear variables and future imports");

	const QString Path = Directory.filePath(QString::fromUtf8("脚本 é.py"));
	QFile Script(Path);
	if (!Script.open(QIODevice::WriteOnly))
		return false;
	Script.write(R"PY(import leocad
import sys
from pathlib import Path
assert sys.argv == [__file__, '--name', 'two words']
assert 'temporary' not in globals()
temporary = leocad.File()
original = leocad.get_current_file()
path = Path(__file__).with_suffix('.ldr')
assert temporary.save_as(path)
with leocad.File(path) as other:
    assert other != temporary and leocad.get_current_file() == original
    assert leocad.set_current_file(other)
assert other.main_model.name and leocad.set_current_file(original)
other.close()
created = leocad.new_file()
assert created == leocad.get_current_file()
assert leocad.save_file_as(path.with_name("script-copy.ldr"))
assert leocad.save_file()
loaded = leocad.open_file(path)
assert loaded == leocad.get_current_file() and loaded != temporary
assert leocad.set_current_file(original)
print('script-ok')
)PY");
	Script.close();

	for (const QString& Option : { QStringLiteral("-script"), QStringLiteral("--script") })
	{
		const lcCommandLineOptions Options({ QStringLiteral("leocad"), Option, Path, QStringLiteral("--"),
		                                    QStringLiteral("--name"), QStringLiteral("two words") });

		if (!lcPythonCloseCheck(Options.mParseOK && !Options.mExit && !Options.HasExportRequest() &&
		                        Options.mProjectName.isEmpty() && Options.mScriptName == Path, "Script argument parsing failed"))
			return false;

		gMainWindow->RunPythonScript(Options.mScriptName, Options.mScriptArguments);
	}
	Text = Transcript->toPlainText();
	Passed &= lcPythonCloseCheck(Text.count(QStringLiteral("script-ok")) == 2 && Application.GetProject() == Displayed.lock() &&
		!Text.contains(QStringLiteral("AssertionError")), "Unicode script or fresh globals failed");

	for (int Index = 0; Index < 110; Index++)
		lcPythonConsoleSubmit(Dock, Input, QStringLiteral("history_entry = %1").arg(Index));
	for (int Index = 0; Index < 110; Index++)
		QApplication::sendEvent(Input, &Up);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == QStringLiteral("history_entry = 10"),
	                             "History did not evict its oldest entries");
	const QString Comment = QStringLiteral("# ") + QString(510, QLatin1Char('p')) + QLatin1Char('\n');
	const QString Large = Comment.repeated(260);
	const QString Latest = Large + QStringLiteral("history_large = 2\n");
	lcPythonConsoleSubmit(Dock, Input, Large + QStringLiteral("history_large = 1\n"));
	lcPythonConsoleSubmit(Dock, Input, Latest);
	lcPythonConsoleSubmit(Dock, Input, Large + Large + QStringLiteral("history_oversized = 3\n"));
	QApplication::sendEvent(Input, &Up);
	QApplication::sendEvent(Input, &Up);
	Passed &= lcPythonCloseCheck(Input->toPlainText() == Latest,
	                             "History did not enforce its character budget");

	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("print('x\\n' * 2500, end='blocks-end')"));
	Passed &= lcPythonCloseCheck(Transcript->blockCount() <= 2000 && Transcript->toPlainText().endsWith(QStringLiteral("blocks-end")),
	                             "Transcript did not bound its line count or preserve recent output");
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("print('z' * 200000, end='')"));
	lcPythonConsoleSubmit(Dock, Input, QStringLiteral("print('q' * 40000, end='tail-marker')"));
	Text = Transcript->toPlainText();
	Passed &= lcPythonCloseCheck(Text.size() <= 64 * 1024 && Text.endsWith(QStringLiteral("tail-marker")),
	                             "Transcript did not bound large single-line output or preserve its tail");
	Dock->hide();

	// A modal event loop must not allow a second execution.
	bool NestedRejected = false;
	lcPythonRuntime* Runtime = Application.GetPythonRuntime();
	const lcPythonRuntime::ExecutionResult Outer = Runtime->Execute(
		QStringLiteral("print('modal', end='')"), QStringLiteral("modal.py"), QStringLiteral("__main__"),
		[&](const QString&)
		{
			QDialog Dialog;
			QTimer::singleShot(0, &Dialog, [&]()
			{
				const lcPythonRuntime::ExecutionResult Nested = Runtime->Execute(
					QStringLiteral("pass"), QStringLiteral("nested.py"), QStringLiteral("__main__"), {}, {});
				NestedRejected = Nested.Error.contains(QStringLiteral("Nested"));
				Dialog.accept();
			});
			Dialog.exec();
		}, {});
	Passed &= lcPythonCloseCheck(Outer.Succeeded && NestedRejected, "Modal nested execution was not rejected");
	return Passed;
}

int main(int argc, char** argv)
{
	if (argc < 2 || argc > 3)
	{
		qCritical() << "Usage: leocad_python_close_test <library.bin> [--layout-save|--layout-restore]";
		return 2;
	}

	const QString LayoutMode = argc == 3 ? QString::fromLocal8Bit(argv[2]) : QString();
	if (!LayoutMode.isEmpty() && LayoutMode != QStringLiteral("--layout-save") &&
	    LayoutMode != QStringLiteral("--layout-restore"))
		return 2;

	const QString LibraryPath = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
	argc = 1;
	QCoreApplication::setOrganizationName(QStringLiteral("LeoCAD Python Test"));
	QCoreApplication::setApplicationName(QStringLiteral("LeoCAD Python Close Test"));
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	lcApplication Application(argc, argv);
	// Match qtmain.cpp when restoring the parts splitter across processes.
	qRegisterMetaType<QList<int>>("QList<int>");
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
	qRegisterMetaTypeStreamOperators<QList<int>>("QList<int>");
#endif
	QSettings TestSettings;
	if (LayoutMode != QStringLiteral("--layout-restore"))
		TestSettings.remove(QStringLiteral("MainWindow"));
	Application.setQuitOnLastWindowClosed(false);

	const lcStartupMode Mode = Application.Initialize({qMakePair(LibraryPath, true)});
	if (Mode != lcStartupMode::ShowWindow)
	{
		Application.Shutdown();
		return 1;
	}

	if (!LayoutMode.isEmpty())
	{
		lcPythonDockWidget* Dock = gMainWindow->findChild<lcPythonDockWidget*>(QStringLiteral("PythonConsoleDock"));
		bool Passed = Dock != nullptr;
		if (Dock && LayoutMode == QStringLiteral("--layout-save"))
		{
			gMainWindow->addDockWidget(Qt::LeftDockWidgetArea, Dock);
			Dock->show();
			Passed &= gMainWindow->close();
		}
		else if (Dock)
			Passed &= !Dock->isHidden() && gMainWindow->dockWidgetArea(Dock) == Qt::LeftDockWidgetArea;

		Application.Shutdown();
		return Passed ? 0 : 1;
	}

	bool Passed = true;
	QTemporaryDir Directory;
	Passed &= lcPythonCloseCheck(Directory.isValid(), "Could not create temporary directory");
	if (!Passed)
	{
		Application.Shutdown();
		return 1;
	}

	Passed &= lcPythonConsoleTest(Application, Directory);

	Passed &= lcPythonCloseRun(Application, QMessageBox::NoButton);
	Passed &= lcPythonCloseCheck(!gMainWindow->isVisible(), "Clean window did not close");
	gMainWindow->show();

	Application.GetProject()->MarkAsModified();
	Passed &= lcPythonCloseRun(Application, QMessageBox::Cancel);
	Passed &= lcPythonCloseCheck(gMainWindow->isVisible() && Application.GetProject()->IsModified(),
	                             "Cancel did not preserve the window and project");
	lcPythonRuntime::ExecutionResult Recovery = Application.GetPythonRuntime()->Execute(
		QStringLiteral("assert 2 + 2 == 4"), QStringLiteral("after_cancel.py"),
		QStringLiteral("close_test"), {}, {});
	Passed &= lcPythonCloseCheck(Recovery.Succeeded, "Python did not recover after cancellation");

	// Give the project a filename so saving does not require a file dialog.
	const QString FileName = Directory.filePath(QStringLiteral("close_test.ldr"));
	Passed &= lcPythonCloseCheck(gMainWindow->SaveProject(FileName), "Initial save failed");
	Application.GetProject()->MarkAsModified();
	Passed &= lcPythonCloseRun(Application, QMessageBox::Yes);
	Passed &= lcPythonCloseCheck(!gMainWindow->isVisible() && !Application.GetProject()->IsModified() &&
	                             QFileInfo::exists(FileName), "Save did not close the window");
	gMainWindow->show();

	Application.GetProject()->MarkAsModified();
	Passed &= lcPythonCloseRun(Application, QMessageBox::No);
	Passed &= lcPythonCloseCheck(!gMainWindow->isVisible() && Application.GetProject()->IsModified(),
	                             "Discard did not close the window");

	Application.Shutdown();
	return Passed ? 0 : 1;
}
