#include "lc_global.h"
#include "lc_application.h"
#include "lc_mainwindow.h"
#include "python/lc_pythonruntime.h"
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

	lcPythonRuntime::ExecutionResult Result = Application.GetPythonRuntime()->Execute(
		QStringLiteral("import leocad; leocad.exit()"), QStringLiteral("close_test.py"),
		QStringLiteral("close_test"), {}, {});
	if (Answer == QMessageBox::Cancel)
		Application.GetPythonRuntime()->Execute(QStringLiteral("import leocad; leocad.exit()"),
		                                        QStringLiteral("duplicate.py"), QStringLiteral("close_test"), {}, {});

	// Deliver the queued close and let the modal dialog process the timer.
	QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
	DialogTimer.stop();

	return lcPythonCloseCheck(Result.IsSystemExit && Result.RequestsApplicationExit,
	                          "Python did not request a close") &&
	       lcPythonCloseCheck(AnswerCount == (Answer == QMessageBox::NoButton ? 0 : 1),
	                          "Unexpected save prompt state");
}

int main(int argc, char** argv)
{
	if (argc != 2)
	{
		qCritical() << "Usage: leocad_python_close_test <library.bin>";
		return 2;
	}

	const QString LibraryPath = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
	argc = 1;
	QCoreApplication::setOrganizationName(QStringLiteral("LeoCAD Python Test"));
	QCoreApplication::setApplicationName(QStringLiteral("LeoCAD Python Close Test"));
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	lcApplication Application(argc, argv);
	Application.setQuitOnLastWindowClosed(false);

	const lcStartupMode Mode = Application.Initialize({qMakePair(LibraryPath, true)});
	if (Mode != lcStartupMode::ShowWindow)
	{
		Application.Shutdown();
		return 1;
	}

	bool Passed = true;
	QTemporaryDir Directory;
	Passed &= lcPythonCloseCheck(Directory.isValid(), "Could not create temporary directory");
	if (!Passed)
	{
		Application.Shutdown();
		return 1;
	}

	Passed &= lcPythonCloseRun(Application, QMessageBox::NoButton);
	Passed &= lcPythonCloseCheck(!gMainWindow->isVisible(), "Clean window did not close");
	gMainWindow->show();

	Application.mProject->MarkAsModified();
	Passed &= lcPythonCloseRun(Application, QMessageBox::Cancel);
	Passed &= lcPythonCloseCheck(gMainWindow->isVisible() && Application.mProject->IsModified(),
	                             "Cancel did not preserve the window and project");
	lcPythonRuntime::ExecutionResult Recovery = Application.GetPythonRuntime()->Execute(
		QStringLiteral("assert 2 + 2 == 4"), QStringLiteral("after_cancel.py"),
		QStringLiteral("close_test"), {}, {});
	Passed &= lcPythonCloseCheck(Recovery.Succeeded, "Python did not recover after cancellation");

	// Give the project a filename so saving does not require a file dialog.
	const QString FileName = Directory.filePath(QStringLiteral("close_test.ldr"));
	Passed &= lcPythonCloseCheck(gMainWindow->SaveProject(FileName), "Initial save failed");
	Application.mProject->MarkAsModified();
	Passed &= lcPythonCloseRun(Application, QMessageBox::Yes);
	Passed &= lcPythonCloseCheck(!gMainWindow->isVisible() && !Application.mProject->IsModified() &&
	                             QFileInfo::exists(FileName), "Save did not close the window");
	gMainWindow->show();

	Application.mProject->MarkAsModified();
	Passed &= lcPythonCloseRun(Application, QMessageBox::No);
	Passed &= lcPythonCloseCheck(!gMainWindow->isVisible() && Application.mProject->IsModified(),
	                             "Discard did not close the window");

	Application.Shutdown();
	return Passed ? 0 : 1;
}
