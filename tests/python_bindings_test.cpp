#include "lc_global.h"
#include "lc_application.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_modellistdialog.h"
#include "project.h"
#include "python/lc_pythonruntime.h"

static bool lcPythonWriteFixture(const QString& Path, const QByteArray& Data)
{
	QFile File(Path);
	return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
}

static void lcPythonEditModelList()
{
	lcModelListDialog* Dialog = qobject_cast<lcModelListDialog*>(QApplication::activeModalWidget());
	if (!Dialog)
		return;

	QListWidget* List = Dialog->findChild<QListWidget*>(QStringLiteral("ModelList"));
	if (!List || List->count() != 3)
	{
		Dialog->reject();
		return;
	}

	delete List->takeItem(2);
	QListWidgetItem* Main = List->takeItem(0);
	Main->setText(QStringLiteral("Renamed.ldr"));
	List->insertItem(1, Main);
	List->setCurrentRow(0);
	Dialog->accept();
}

static bool lcPythonTestBindings(lcApplication& Application, const QString& LibraryPath, bool Gui)
{
	QTemporaryDir Directory;
	const QString Mpd = Directory.filePath(QStringLiteral("\u6a21\u578b.mpd"));
	const QString Single = Directory.filePath(QStringLiteral("single.ldr"));
	if (!Directory.isValid() || !lcPythonWriteFixture(Single, "0 Single\n") ||
	    !lcPythonWriteFixture(Mpd, "0 FILE Main.ldr\n0 Main\n0 FILE B.ldr\n0 B\n0 FILE C.ldr\n0 C\n0 NOFILE\n"))
		return false;

	lcPythonRuntime& Runtime = *Application.GetPythonRuntime();
	const quint64 Namespace = Runtime.CreateNamespace(QStringLiteral("bindings_test"));
	const auto Run = [&Runtime, Namespace](const QString& Source)
	{
		const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(Source, QStringLiteral("python_bindings.py"), Namespace, {}, {});
		if (!Result.Succeeded)
			qCritical().noquote() << Source.left(80) << Result.Error;

		return Result.Succeeded;
	};

	QFile Script(QStringLiteral(":/python_bindings.py"));
	if (!Script.open(QIODevice::ReadOnly) || !Run(QString::fromUtf8(Script.readAll())))
		return false;

	if (Gui)
	{
		if (Application.Initialize({qMakePair(LibraryPath, true)}) != lcStartupMode::ShowWindow)
			return false;
	}
	else
	{
		Application.mLibrary = new lcPiecesLibrary(lcStudStyle::Plain, false);
		if (!Application.mLibrary->Load(LibraryPath, false, true))
			return false;

		Application.mLibrary->LoadColors();
		Application.SetProject(new Project());
	}

	if (!Run(QStringLiteral("check_untitled()")))
		return false;

	std::unique_ptr<Project> Loaded = std::make_unique<Project>();
	if (!Loaded->Load(Mpd))
		return false;

	Project& File = *Loaded;
	Application.SetProject(Loaded.release());
	if (!Run(QStringLiteral("check_mpd()")))
		return false;

	File.SetActiveModel(1, Gui);
	File.MarkAsModified();
	if (!Run(QStringLiteral("check_selection()")))
		return false;

	QFile Example(QStringLiteral(":/list_models.py"));
	if (!Example.open(QIODevice::ReadOnly))
		return false;

	QString Output;
	const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(QString::fromUtf8(Example.readAll()),
		QStringLiteral("list_models.py"), QStringLiteral("__main__"), [&Output](const QString& Text) { Output += Text; }, {});
	QString Expected = File.GetFileName() + QLatin1Char('\n');
	for (const std::unique_ptr<lcModel>& Model : File.GetModels())
	{
		const QChar Marker = Model.get() == File.GetActiveModel() ? QLatin1Char('*') : QLatin1Char(' ');
		Expected += QStringLiteral("%1 %2 (step %3)\n").arg(Marker).arg(Model->GetFileName()).arg(Model->GetCurrentStep());
	}

	if (!Result.Succeeded || Output != Expected)
	{
		qCritical().noquote() << Result.Error << Output << "Expected" << Expected;
		return false;
	}

	if (Gui)
	{
		File.GetActiveModel()->SetCurrentStep(2);
		if (!Run(QStringLiteral("assert child.current_step == 2")))
			return false;

		File.SetActiveModel(2, true);
		QTimer::singleShot(0, lcPythonEditModelList);
		File.ShowModelListDialog();
		if (!Run(QStringLiteral("check_model_list()")))
			return false;
	}
	else
	{
		// Query immediately, without repairing the selection through SetActiveModel().
		if (!File.Load(Single) || File.GetActiveModel() != File.GetMainModel() || !Run(QStringLiteral("check_reload()")))
			return false;
	}

	Application.SetProject(new Project());
	return Run(QStringLiteral("check_replacement()")) && Runtime.DestroyNamespace(Namespace);
}

int main(int argc, char** argv)
{
	if (argc != 2 && (argc != 3 || QByteArray(argv[2]) != "--gui"))
	{
		qCritical() << "Usage: leocad_python_bindings_test <library.bin> [--gui]";
		return 2;
	}

	const QString LibraryPath = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
	const bool Gui = argc == 3;
	argc = 1;
	QTemporaryDir Settings;
	if (!Settings.isValid())
		return 1;

	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, Settings.path());
	QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, Settings.path());
	QCoreApplication::setOrganizationName(QStringLiteral("LeoCAD Python Test"));
	QCoreApplication::setApplicationName(QStringLiteral("LeoCAD File and Model Test"));
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	lcApplication Application(argc, argv);
	Application.setQuitOnLastWindowClosed(false);
	const bool Passed = lcPythonTestBindings(Application, LibraryPath, Gui);
	Application.Shutdown();
	return Passed ? 0 : 1;
}
