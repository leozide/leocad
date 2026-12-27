#include "lc_global.h"
#include "lc_renderdialog_test.h"
#include "lc_blenderpreferences.h"
#include "lc_mcptestproject.h"
#include "lc_profile.h"
#include "lc_qutils.h"
#include "lc_renderdialog.h"
#include "lc_rendertestproject.h"

// The renderers are replaced by a shell script that the tests write, so nothing here says how a real renderer reads its arguments.
#if defined(Q_OS_LINUX) && LC_ENABLE_SYSTEM_POVRAY && !LC_DISABLE_RENDER_DIALOG
#define LC_TEST_RENDER_DIALOG 1
#endif

#if LC_TEST_RENDER_DIALOG

// Sets a value of the profile until it's destroyed.
struct lcProfileStringScope
{
	lcProfileStringScope(LC_PROFILE_KEY ProfileKey, const QString& Value)
		: Key(ProfileKey), Previous(lcGetProfileString(ProfileKey))
	{
		lcSetProfileString(Key, Value);
	}

	~lcProfileStringScope()
	{
		lcSetProfileString(Key, Previous);
	}

	LC_PROFILE_KEY Key;
	QString Previous;
};

struct lcEnvironmentScope
{
	lcEnvironmentScope(const char* VariableName, const QByteArray& Value)
		: Name(VariableName), WasSet(qEnvironmentVariableIsSet(VariableName)), Previous(qgetenv(VariableName))
	{
		qputenv(Name, Value);
	}

	~lcEnvironmentScope()
	{
		if (WasSet)
			qputenv(Name, Previous);
		else
			qunsetenv(Name);
	}

	const char* Name;
	bool WasSet;
	QByteArray Previous;
};

// Answers message boxes and remembers their text.
struct lcMessageRecorder
{
	lcMessageRecorder()
	{
		QObject::connect(&Timer, &QTimer::timeout, &Timer, [this]()
		{
			QMessageBox* Box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());

			if (!Box)
				return;

			Messages.append(Box->text());

			QAbstractButton* Button = Box->button(Answer);

			if (!Button)
				Button = Box->buttons().first();

			Button->click();
		});

		Timer.start(10);
	}

	QTimer Timer;
	QStringList Messages;
	QMessageBox::StandardButton Answer = QMessageBox::Yes;
};

struct lcFakeRenderer
{
	bool Create(const QString& Name)
	{
		const QByteArray Script =
			"#!/bin/sh\n"
			"d=$(dirname \"$0\")\n"
			"printf '%s\\0' \"$@\" > \"$d/arguments\"\n"
			"env > \"$d/environment\"\n"
			"pwd > \"$d/folder\"\n"
			"for a; do case \"$a\" in +I*) f=${a#+I}; f=${f#\\\"}; cp \"${f%\\\"}\" \"$d/scene.pov\";; esac; done\n"
			"[ -f \"$d/output\" ] && cat \"$d/output\"\n"
			"[ -f \"$d/errors\" ] && cat \"$d/errors\" >&2\n"
			"[ -f \"$d/picture\" ] && cp \"$d/picture\" \"$(cat \"$d/target\")\"\n"
			"touch \"$d/started\"\n"
			"[ -f \"$d/wait\" ] && exec sleep 60\n"
			"[ -f \"$d/fail\" ] && exit 3\n"
			"exit 0\n";

		Program = Directory.filePath(Name);

		return Directory.isValid() && Write(Name, Script) && QFile::setPermissions(Program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
	}

	bool Write(const QString& Name, const QByteArray& Data) const
	{
		QFile File(Directory.filePath(Name));

		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	}

	QByteArray Read(const QString& Name) const
	{
		QFile File(Directory.filePath(Name));

		return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
	}

	bool WasStarted() const
	{
		return QFileInfo::exists(Directory.filePath("started"));
	}

	QStringList GetArguments() const
	{
		QList<QByteArray> Lines = Read("arguments").split(0);
		QStringList Arguments;

		Lines.removeLast();

		for (const QByteArray& Line : Lines)
			Arguments.append(QString::fromUtf8(Line));

		return Arguments;
	}

	QTemporaryDir Directory;
	QString Program;
};

// Blender runs this text as code, so it must be the same for all projects. The values are in the last argument.
static const char gBlenderCode[] = "import bpy, json, sys; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT', **json.loads(sys.argv[-1]))";

static QJsonObject lcGetBlenderValues(const QStringList& Arguments)
{
	return QJsonDocument::fromJson(Arguments.isEmpty() ? QByteArray() : Arguments.last().toUtf8()).object();
}

// Names that a shell, a batch file or Python would change or run.
static QStringList lcGetHostileNames()
{
	return QStringList
	{
		"a$(touch INJECTED)b",
		"a`touch INJECTED`b",
		"a\"; touch INJECTED; \"b",
		"a'; touch INJECTED; 'b",
		"a & touch INJECTED & b",
		"a | touch INJECTED | b",
		"a', x=__import__('os').system('touch INJECTED'), y='b",
		"a\\', x=__import__('os').system('touch INJECTED'), y='b",
		"%PATH% $HOME ${HOME} !PATH! ^",
		"  two  spaces",
		"H\u00e4user \u6a21\u578b \U0001F697",
		"%1 %2 %3 {0} \\n"
	};
}

static QStringList lcFindFiles(const QString& Folder, const QString& Name)
{
	QStringList Files;
	QDirIterator Iterator(Folder, QStringList(Name), QDir::Files, QDirIterator::Subdirectories);

	while (Iterator.hasNext())
		Files.append(Iterator.next());

	return Files;
}

static QImage lcGetTestPicture(const QColor& Color = Qt::red)
{
	QImage Image(40, 30, QImage::Format_RGB32);

	Image.fill(Color);
	Image.setPixelColor(3, 2, Qt::blue);

	return Image;
}

static QByteArray lcGetPng(const QImage& Image)
{
	QByteArray Data;
	QBuffer Buffer(&Data);

	Buffer.open(QIODevice::WriteOnly);
	Image.save(&Buffer, "PNG");

	return Data;
}

static bool lcIsPicture(const QString& FileName, const QImage& Expected)
{
	return QImage(FileName).convertToFormat(QImage::Format_RGB32) == Expected;
}

// A project in a main window, a dialog and a fake renderer, with folders of their own for the settings.
struct lcRenderDialogTest
{
	bool Load(const QByteArray& LDraw = "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n")
	{
		return Data.isValid() && Fake.Create("renderer") && Window.Load(LDraw);
	}

	QString GetDataFolder() const
	{
		return QStandardPaths::standardLocations(QStandardPaths::AppLocalDataLocation).first();
	}

	bool InstallAddon()
	{
		const QDir Folder(GetDataFolder());

		// The program was started in another folder than the one with the add-on.
		return Folder.mkpath(QLatin1String("Blender/addons/" LC_BLENDER_ADDON_RENDER_FOLDER)) && Folder.mkpath(QLatin1String("blender")) && Fake.Write("config.ini", QByteArray());
	}

	void Open(lcRenderDialogMode Mode)
	{
		Dialog = std::make_unique<lcRenderDialog>(Window.Window.get(), Mode);
		Dialog->show();
	}

	QLineEdit* GetOutput() const
	{
		return Dialog->findChild<QLineEdit*>("OutputEdit");
	}

	QPushButton* GetButton(const QString& Text) const
	{
		for (QPushButton* Button : Dialog->findChildren<QPushButton*>())
			if (Button->text() == Text)
				return Button;

		return nullptr;
	}

	// Presses Render and waits until the program ends.
	bool Render()
	{
		QPushButton* Button = GetButton("Render");

		if (!Button || !Button->isEnabled())
			return false;

		Button->click();

		return QTest::qWaitFor([Button]() { return Button->text() == QLatin1String("Render"); }, 10000);
	}

	lcMcpTestWindow Window;
	lcFakeRenderer Fake;
	QTemporaryDir Data;
	lcEnvironmentScope DataHome{ "XDG_DATA_HOME", QFile::encodeName(Data.path()) };
	lcMessageRecorder Messages;
	std::unique_ptr<lcRenderDialog> Dialog;
	lcProfileStringScope PovPath{ LC_PROFILE_POVRAY_PATH, QString() };
	lcProfileStringScope LgeoPath{ LC_PROFILE_POVRAY_LGEO_PATH, QString() };
	lcProfileStringScope BlenderPath{ LC_PROFILE_BLENDER_PATH, QString() };
	lcProfileStringScope BlenderConfig{ LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH, QString() };
	lcProfileStringScope BlenderModule{ LC_PROFILE_BLENDER_IMPORT_MODULE, QString() };
	lcProfileStringScope PartsLibrary{ LC_PROFILE_PARTS_LIBRARY, QString() };
	lcProfileStringScope ProjectsPath{ LC_PROFILE_PROJECTS_PATH, Data.path() };
};

struct lcPovTest : public lcRenderDialogTest
{
	bool Start(const QByteArray& LDraw = "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n")
	{
		if (!Load(LDraw))
			return false;

		lcSetProfileString(LC_PROFILE_POVRAY_PATH, Fake.Program);
		Open(lcRenderDialogMode::RenderPOVRay);
		GetOutput()->setText(Data.filePath("picture.png"));

		return Fake.Write("output", lcGetPng(lcGetTestPicture())) && Fake.Write("errors", "POV-Ray finished\n");
	}
};

struct lcBlenderTest : public lcRenderDialogTest
{
	bool Start(lcRenderDialogMode Mode, const QByteArray& LDraw = "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n", const QString& Module = QLatin1String("TN"))
	{
		if (!Load(LDraw) || !InstallAddon())
			return false;

		lcSetProfileString(LC_PROFILE_BLENDER_PATH, Fake.Program);
		lcSetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE, Module);
		lcSetProfileString(LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH, Fake.Directory.filePath("config.ini"));
		lcSetProfileString(LC_PROFILE_PARTS_LIBRARY, Fake.Directory.filePath("library.bin"));
		Open(Mode);
		SetOutput(Data.filePath("picture.png"));

		return Fake.Write("picture", lcGetPng(lcGetTestPicture()));
	}

	void SetOutput(const QString& FileName)
	{
		GetOutput()->setText(FileName);
		Fake.Write("target", QFile::encodeName(FileName));
	}
};

#endif // LC_TEST_RENDER_DIALOG

void lcRenderDialogTests::RenderPovArguments_data()
{
	QTest::addColumn<int>("Quality");
	QTest::addColumn<QStringList>("QualityArguments");

	QTest::newRow("low") << 0 << QStringList();
	QTest::newRow("medium") << 1 << QStringList{ "+Q5", "+A0.1" };
	QTest::newRow("high") << 2 << QStringList{ "+Q11", "+R3", "+A0.1", "+J0.5" };
}

void lcRenderDialogTests::RenderPovArguments()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(int, Quality);
	QFETCH(QStringList, QualityArguments);

	const lcPOVRayRenderQuality PreviousQuality = lcGetProfileRenderQuality();
	lcSetProfileRenderQuality(static_cast<lcPOVRayRenderQuality>(Quality));

	lcPovTest Test;
	const bool Started = Test.Start();

	lcSetProfileRenderQuality(PreviousQuality);
	QVERIFY(Started);
	QVERIFY(Test.Render());

	const QString Scene = QDir(QDir::tempPath()).absoluteFilePath("leocad-render.pov");
	QStringList Expected{ "+I\"" + Scene + "\"", "+W" + QString::number(lcGetProfileInt(LC_PROFILE_RENDER_WIDTH)), "+H" + QString::number(lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT)), "-O-" };

	Expected += QualityArguments;
	Expected += QStringList{ "+FN", "-D" };

	QCOMPARE(Test.Fake.GetArguments(), Expected);
	QVERIFY(Test.Fake.Read("scene.pov").startsWith("// Generated By: LeoCAD"));
	QVERIFY(Test.Fake.Read("environment").contains("POV_IGNORE_SYSCONF_MSG=1\n"));
	QCOMPARE(QString::fromUtf8(Test.Fake.Read("folder")).trimmed(), QDir::currentPath());

	QCOMPARE(Test.Messages.Messages, QStringList());
	QVERIFY(lcIsPicture(Test.GetOutput()->text(), lcGetTestPicture()));
	QVERIFY(!QFileInfo::exists(Scene));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderPovLibraries()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;

	QVERIFY(Test.Start());

	// LGEO isn't used if the model doesn't ask for it.
	const QDir Lgeo(Test.Data.path());
	QVERIFY(Lgeo.mkpath("lgeo/lg") && Lgeo.mkpath("lgeo/ar"));
	lcSetProfileString(LC_PROFILE_POVRAY_LGEO_PATH, Lgeo.filePath("lgeo"));

	const QDir Program(Test.Fake.Directory.path());
	QVERIFY(Program.mkdir("include") && Program.mkdir("ini"));

	QVERIFY(Test.Render());
	QCOMPARE(Test.Fake.GetArguments().mid(Test.Fake.GetArguments().indexOf("-D") + 1), (QStringList{ "+L\"" + Program.filePath("include") + "\"", "+L\"" + Program.filePath("ini") + "\"" }));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

// The scene is code too, and has the name in a comment.
void lcRenderDialogTests::RenderPovModelName()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;

	QVERIFY(Test.Start("0 FILE a\r#error \"code\"\vb.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));
	QVERIFY(Test.Render());

	const QByteArray Scene = Test.Fake.Read("scene.pov");
	QVERIFY(Scene.contains("\n// LDraw File: a #error \"code\" b.ldr\n// Date: "));
	QVERIFY(!Scene.contains('\r'));
	QVERIFY(!Scene.contains('\v'));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderPovFailure_data()
{
	QTest::addColumn<QByteArray>("Output");
	QTest::addColumn<QByteArray>("Errors");
	QTest::addColumn<bool>("Fail");
	QTest::addColumn<int>("MessageCount");

	QTest::newRow("exit code") << QByteArray("picture") << QByteArray("POV-Ray finished\n") << true << 1;
	QTest::newRow("not finished") << QByteArray("picture") << QByteArray("Parse Error\n") << false << 1;
	QTest::newRow("no picture") << QByteArray() << QByteArray("POV-Ray finished\n") << false << 2;
}

void lcRenderDialogTests::RenderPovFailure()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(QByteArray, Output);
	QFETCH(QByteArray, Errors);
	QFETCH(bool, Fail);
	QFETCH(int, MessageCount);

	lcPovTest Test;

	QVERIFY(Test.Start());
	QVERIFY(Test.Fake.Write("errors", Errors));

	if (Output.isEmpty())
		QVERIFY(Test.Fake.Write("output", QByteArray()));

	if (Fail)
		QVERIFY(Test.Fake.Write("fail", QByteArray()));

	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), MessageCount);
	QVERIFY(!QFileInfo::exists(Test.GetOutput()->text()));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderPovMissing()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;

	QVERIFY(Test.Start());
	lcSetProfileString(LC_PROFILE_POVRAY_PATH, Test.Data.filePath("nothing/povray"));

	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages, QStringList("Error starting POV-Ray."));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderCancel()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;

	QVERIFY(Test.Start());
	QVERIFY(Test.Fake.Write("wait", QByteArray()));

	Test.GetButton("Render")->click();
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));

	QProcess* Process = Test.Dialog->findChild<QProcess*>();
	QVERIFY(Process);
	const qint64 ProcessId = Process->processId();
	QVERIFY(QFileInfo::exists(QString("/proc/%1").arg(ProcessId)));

	// It asks first.
	Test.Messages.Answer = QMessageBox::No;
	Test.GetButton("Cancel")->click();
	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(QFileInfo::exists(QString("/proc/%1").arg(ProcessId)));

	Test.Messages.Answer = QMessageBox::Yes;
	Test.GetButton("Cancel")->click();
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(QTest::qWaitFor([ProcessId]() { return !QFileInfo::exists(QString("/proc/%1").arg(ProcessId)); }, 10000));
	QVERIFY(Test.GetButton("Render"));
	QVERIFY(!QFileInfo::exists(Test.GetOutput()->text()));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderArguments_data()
{
	QTest::addColumn<QString>("Module");

	QTest::newRow("TN") << "TN";
	QTest::newRow("MM") << "MM";
}

void lcRenderDialogTests::RenderBlenderArguments()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(QString, Module);
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender, "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n", Module));
	QVERIFY(Test.Fake.Write("output", "Sample 3/9\n"));
	QVERIFY(Test.Render());

	const QString ModelFile = Test.Data.filePath("car_Blender.ldr");
	const QStringList Arguments = Test.Fake.GetArguments();
	QJsonObject Values{ { "resolution_width", lcGetProfileInt(LC_PROFILE_RENDER_WIDTH) }, { "resolution_height", lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT) }, { "render_percentage", 100 },
		{ "model_file", ModelFile }, { "image_file", Test.GetOutput()->text() }, { "search_additional_paths", true }, { "cli_render", true } };

	if (Module == "MM")
		Values["use_ldraw_import_mm"] = true;

	QCOMPARE(Arguments.mid(0, 4), (QStringList{ "--background", "--python-expr", gBlenderCode, "--" }));
	QCOMPARE(Arguments.size(), 5);
	QCOMPARE(lcGetBlenderValues(Arguments), Values);

	// Python needs a whole number.
	QVERIFY(Arguments.last().contains("\"render_percentage\":100,"));
	QVERIFY(Test.Fake.Read("environment").contains("LDRAW_DIRECTORY=" + QFile::encodeName(Test.Fake.Directory.path()) + "\n"));
	QCOMPARE(QString::fromUtf8(Test.Fake.Read("folder")).trimmed(), QDir(Test.GetDataFolder()).filePath("blender"));

	QFile Model(ModelFile);
	QVERIFY(Model.open(QIODevice::ReadOnly));
	QVERIFY(Model.readAll().contains("3005.dat"));

	QCOMPARE(Test.Messages.Messages, QStringList());
	QVERIFY(lcIsPicture(Test.GetOutput()->text(), lcGetTestPicture()));
	QVERIFY(Test.GetButton("View Log...")->isEnabled());
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderFailure()
{
#if LC_TEST_RENDER_DIALOG
	{
		// Anything in the error output is an error, even if there is a picture.
		lcBlenderTest Test;

		QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));
		QVERIFY(Test.Fake.Write("errors", "Traceback\n"));
		QVERIFY(Test.Render());
		QCOMPARE(Test.Messages.Messages, QStringList("An error occurred while rendering."));
	}

	{
		lcBlenderTest Test;

		QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));
		QVERIFY(QFile::remove(Test.Fake.Directory.filePath("picture")));
		QVERIFY(Test.Render());
		QCOMPARE(Test.Messages.Messages, QStringList("Render failed."));
	}
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderOpenInBlender()
{
#if LC_TEST_RENDER_DIALOG
	lcBlenderTest Test;

	// A program that writes nothing, with the output of an earlier render.
	QFile Log(QDir(QDir::tempPath()).absoluteFilePath("leocad-blender-render.out"));
	QVERIFY(Log.open(QIODevice::WriteOnly) && Log.write("Error: old\n") > 0);
	Log.close();

	QVERIFY(Test.Start(lcRenderDialogMode::OpenInBlender));
	Test.GetButton("Open in Blender")->click();
	QVERIFY(!Test.Dialog->isVisible());
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));

	const QStringList Arguments = Test.Fake.GetArguments();
	QCOMPARE(Arguments.size(), 9);
	QCOMPARE(Arguments.mid(0, 8), (QStringList{ "--window-geometry", "200", "100", "1440", "900", "--python-expr", gBlenderCode, "--" }));
	const QJsonObject Values = lcGetBlenderValues(Arguments);
	QCOMPARE(Values["model_file"].toString(), Test.Data.filePath("car_Blender.ldr"));
	QCOMPARE(Values["import_only"].toBool(), true);
	QCOMPARE(Values["cli_render"].toBool(), true);
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
	QVERIFY(Test.Fake.Read("environment").contains("LDRAW_DIRECTORY=" + QFile::encodeName(Test.Fake.Directory.path()) + "\n"));
#endif
	QCOMPARE(Test.Messages.Messages, QStringList());
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderOpenInBlenderMessages()
{
#if LC_TEST_RENDER_DIALOG
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::OpenInBlender));
	QVERIFY(Test.Fake.Write("output", "Warning: no lights\n"));
	Test.GetButton("Open in Blender")->click();
	QCOMPARE(Test.Messages.Messages, QStringList("Open in Blender encountered warnings. See Show Details..."));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderModelNames_data()
{
	QTest::addColumn<int>("Mode");
	QTest::addColumn<QString>("Name");

#if LC_TEST_RENDER_DIALOG
	const QStringList Names = lcGetHostileNames();

	for (int NameIndex = 0; NameIndex < Names.size(); NameIndex++)
		QTest::newRow(qPrintable(QString("render %1").arg(NameIndex))) << static_cast<int>(lcRenderDialogMode::RenderBlender) << Names[NameIndex].trimmed();

	// These wait some seconds for the output of Blender.
	for (int NameIndex : { 0, 2, 6 })
		QTest::newRow(qPrintable(QString("open %1").arg(NameIndex))) << static_cast<int>(lcRenderDialogMode::OpenInBlender) << Names[NameIndex].trimmed();
#endif
}

void lcRenderDialogTests::RenderBlenderModelNames()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(int, Mode);
	QFETCH(QString, Name);
	lcBlenderTest Test;
	const lcRenderDialogMode DialogMode = static_cast<lcRenderDialogMode>(Mode);

	QVERIFY(Test.Start(DialogMode, "0 FILE " + Name.toUtf8() + ".ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	QVERIFY(Test.Fake.Write("output", "Blender 4.2\n"));

	if (DialogMode == lcRenderDialogMode::OpenInBlender)
	{
		Test.GetButton("Open in Blender")->click();
		QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));
	}
	else
		QVERIFY(Test.Render());

	const QStringList Arguments = Test.Fake.GetArguments();
	const QString ModelFile = Test.Data.filePath(Name + "_Blender.ldr");

	QCOMPARE(lcFindFiles(Test.Data.path(), "INJECTED"), QStringList());
	QVERIFY(!QFileInfo::exists("INJECTED"));
	QVERIFY(Arguments.contains(gBlenderCode));
	QCOMPARE(lcGetBlenderValues(Arguments)["model_file"].toString(), ModelFile);
	QVERIFY(QFileInfo::exists(ModelFile));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderFolders_data()
{
	QTest::addColumn<QString>("Name");

#if LC_TEST_RENDER_DIALOG
	const QStringList Names = lcGetHostileNames() + QStringList{ "a\ntouch INJECTED\nb", "a\r\ntouch INJECTED\r\nb" };

	for (int NameIndex = 0; NameIndex < Names.size(); NameIndex++)
		QTest::newRow(qPrintable(QString("folder %1").arg(NameIndex))) << Names[NameIndex];
#endif
}

// The folder of the projects, the picture, the program and the parts library.
void lcRenderDialogTests::RenderBlenderFolders()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(QString, Name);
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));

	const QDir Folder(Test.Data.path());
	const QString Projects = Folder.filePath(Name);
	const QString Program = Test.Fake.Directory.filePath(Name);

	QVERIFY(Folder.mkdir(Name));
	QVERIFY(QFile::copy(Test.Fake.Program, Program));
	lcSetProfileString(LC_PROFILE_PROJECTS_PATH, Projects);
	lcSetProfileString(LC_PROFILE_BLENDER_PATH, Program);
	lcSetProfileString(LC_PROFILE_PARTS_LIBRARY, Projects + "/library.bin");

	// The text field has no line breaks.
	QString Picture = Projects + '/' + Name + ".png";
	Test.SetOutput(Picture);

	if (Name.contains('\n'))
	{
		Picture = Folder.filePath("picture.png");
		Test.SetOutput(Picture);
	}

	QVERIFY(Test.Render());

	const QStringList Arguments = Test.Fake.GetArguments();
	const QJsonObject Values = lcGetBlenderValues(Arguments);

	QCOMPARE(lcFindFiles(Test.Data.path(), "INJECTED"), QStringList());
	QCOMPARE(lcFindFiles(Test.Fake.Directory.path(), "INJECTED"), QStringList());
	QVERIFY(!QFileInfo::exists("INJECTED"));
	QVERIFY(Arguments.contains(gBlenderCode));
	QCOMPARE(Values["model_file"].toString(), Projects + "/car_Blender.ldr");
	QCOMPARE(Values["image_file"].toString(), Picture);
	QVERIFY(Test.Fake.Read("environment").contains("LDRAW_DIRECTORY=" + QFile::encodeName(Projects) + "\n"));
	QCOMPARE(Test.Messages.Messages, QStringList());
	QVERIFY(lcIsPicture(Picture, lcGetTestPicture()));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderCheck()
{
#if LC_TEST_RENDER_DIALOG
	// The settings show the size of a picture of the model.
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test the Blender settings.");

	const lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderDialogTest Test;

	QVERIFY(Test.Load());
	QVERIFY(QDir(Test.GetDataFolder()).mkpath("Blender"));

	const QString Program = Test.Fake.Directory.filePath("a$(touch INJECTED)b");
	QVERIFY(QFile::copy(Test.Fake.Program, Program));

	// The program isn't Blender, so nothing is downloaded.
	lcBlenderPreferences Preferences(640, 480, 1.0);
	QLineEdit* PathEdit = nullptr;

	for (QLineEdit* Edit : Preferences.findChildren<QLineEdit*>())
		if (Edit->accessibleName().contains("Blender Executable") || Edit->toolTip().contains("Blender application"))
			PathEdit = Edit;

	QVERIFY(PathEdit);
	PathEdit->setText(Program);
	QVERIFY(QMetaObject::invokeMethod(&Preferences, "ConfigureBlenderAddon", Q_ARG(bool, true)));

	QCOMPARE(Test.Fake.GetArguments(), (QStringList{ "--factory-startup", "-b", "--python-expr", "import sys;print('###TEST_BLENDER###');sys.stdout.flush();sys.exit()" }));
	QCOMPARE(lcFindFiles(Test.Data.path(), "INJECTED"), QStringList());
	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(lcGetProfileString(LC_PROFILE_BLENDER_PATH).isEmpty());

	// A file that can't be started isn't Blender either.
	QVERIFY(QFile::setPermissions(Program, QFile::ReadOwner));
	QVERIFY(QMetaObject::invokeMethod(&Preferences, "ConfigureBlenderAddon", Q_ARG(bool, true)));
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(lcGetProfileString(LC_PROFILE_BLENDER_PATH).isEmpty());
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

// Splits a command line in the way that is documented for the arguments of programs on Windows.
static QStringList lcSplitWindowsCommandLine(const QString& CommandLine)
{
	QStringList Arguments;
	QString Argument;
	bool Quoted = false, Started = false;

	for (int Index = 0; Index < CommandLine.size(); Index++)
	{
		int Backslashes = 0;

		while (Index < CommandLine.size() && CommandLine[Index] == QLatin1Char('\\'))
		{
			Backslashes++;
			Index++;
		}

		const QChar Character = Index < CommandLine.size() ? CommandLine[Index] : QChar();

		if (Character == QLatin1Char('"'))
		{
			Argument += QString(Backslashes / 2, QLatin1Char('\\'));
			Started = true;

			if (Backslashes % 2)
				Argument += Character;
			else
				Quoted = !Quoted;

			continue;
		}

		Argument += QString(Backslashes, QLatin1Char('\\'));
		Started |= Backslashes > 0;

		if (Index == CommandLine.size())
			break;

		if (!Quoted && (Character == QLatin1Char(' ') || Character == QLatin1Char('\t')))
		{
			if (Started)
				Arguments.append(Argument);

			Argument.clear();
			Started = false;
		}
		else
		{
			Argument += Character;
			Started = true;
		}
	}

	if (Started)
		Arguments.append(Argument);

	return Arguments;
}

void lcRenderDialogTests::RenderWindowsCommandLine()
{
	const QStringList Arguments
	{
		"--background", "", "two words", "C:\\Program Files\\", "C:\\a\\b.py", "a\"b", "a\\\"b", "a\\\\\"", "\"", "\\", "\\\\", "tab\there", "line\nbreak", "%PATH% & calc | ^", "{\"a\":\"b\\\\c\"}"
	};

	QCOMPARE(lcGetWindowsCommandLine({ "a", "b c" }), QString("\"a\" \"b c\""));
	QCOMPARE(lcGetWindowsCommandLine({ "C:\\x\\", "say \"hi\"" }), QString("\"C:\\x\\\\\" \"say \\\"hi\\\"\""));
	QCOMPARE(lcSplitWindowsCommandLine(lcGetWindowsCommandLine(Arguments)), Arguments);
	QCOMPARE(lcGetWindowsCommandLine({}), QString());
}

void lcRenderDialogTests::RenderBatchFiles()
{
	for (const char* Name : { "C:/a.bat", "a.CMD", "a.cmd.", "a.bat ", "a.bat. ." })
		QVERIFY2(lcIsBatchFile(Name), Name);

	for (const char* Name : { "C:/blender.exe", "/usr/bin/blender", "bat", "a.bat/blender", "a.bat.exe", "" })
		QVERIFY2(!lcIsBatchFile(Name), Name);
}

void lcRenderDialogTests::RenderJson()
{
	const QJsonObject Object{ { "a", QString::fromUtf8("H\303\244user \360\237\232\227 \"\\ '\n") }, { "b", 100 }, { "c", 55.5 } };
	const QString Json = lcGetAsciiJson(Object);

	QVERIFY(std::all_of(Json.begin(), Json.end(), [](QChar Character) { return Character.unicode() >= 32 && Character.unicode() < 127; }));
	QVERIFY(Json.contains("\"b\":100"));
	QCOMPARE(QJsonDocument::fromJson(Json.toLatin1()).object(), Object);
}
