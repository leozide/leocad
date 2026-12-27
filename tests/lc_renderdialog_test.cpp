#include "lc_global.h"
#include "lc_renderdialog_test.h"
#include "lc_blenderpreferences.h"
#include "lc_mcptestproject.h"
#include "lc_profile.h"
#include "lc_renderdialog.h"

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
	bool Start()
	{
		if (!Load())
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

	// The end of the line of the script became a part of the last argument.
	const QString Expression = QString("import bpy; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT', resolution_width=%1, resolution_height=%2, render_percentage=100, "
		"model_file=r'%3', image_file=r'%4'%5, search_additional_paths=True, cli_render=True)\r").arg(QString::number(lcGetProfileInt(LC_PROFILE_RENDER_WIDTH)),
		QString::number(lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT)), ModelFile, Test.GetOutput()->text(), Module == "MM" ? ", use_ldraw_import_mm=True" : "");

	QCOMPARE(Test.Fake.GetArguments(), (QStringList{ "--background", "--python-expr", Expression }));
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

	// The dialog waits forever for new output if there is a file of an earlier render.
	QFile::remove(QDir(QDir::tempPath()).absoluteFilePath("leocad-blender-render.out"));

	QVERIFY(Test.Start(lcRenderDialogMode::OpenInBlender));
	Test.GetButton("Open in Blender")->click();
	QVERIFY(!Test.Dialog->isVisible());
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));

	const QStringList Arguments = Test.Fake.GetArguments();
	QCOMPARE(Arguments.size(), 7);
	QCOMPARE(Arguments.mid(0, 6), (QStringList{ "--window-geometry", "200", "100", "1440", "900", "--python-expr" }));
	QVERIFY(Arguments[6].startsWith("import bpy; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT', "));
	QVERIFY(Arguments[6].contains("model_file=r'" + Test.Data.filePath("car_Blender.ldr") + "'"));
	QVERIFY(Arguments[6].endsWith(", search_additional_paths=True, import_only=True, cli_render=True)"));
	QCOMPARE(Test.Messages.Messages, QStringList());
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}
