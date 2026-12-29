#include "lc_global.h"
#include "lc_renderdialog_test.h"
#include "lc_blenderpreferences.h"
#include "lc_eyesightsettingsdialog.h"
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
			"[ -f \"$d/picture\" ] && cp \"$d/picture\" \"$(tr '\\0' '\\n' < \"$d/arguments\" | sed -n -e 's/.*, image_file=\"\\([^\"]*\\)\".*/\\1/p' -e '/^--output$/{n;p}')\"\n"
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

// Blender runs its last argument as code. Returns the values in it, or nothing if it has anything else than a single call with literals.
static QJsonObject lcGetBlenderValues(const QStringList& Arguments)
{
	const QString Start = QLatin1String("import bpy; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT'");
	const QRegularExpression Value(QLatin1String(R"(\G, (\w+)=("(?:[^"\\\x00-\x1f]|\\["\\/bfnrt]|\\u[0-9a-f]{4})*"|True|False|[0-9.]+))"));
	const QString Code = Arguments.isEmpty() ? QString() : Arguments.last();
	int Position = Start.size();
	QJsonObject Values;

	if (Arguments.value(Arguments.size() - 2) != QLatin1String("--python-expr") || !Code.startsWith(Start))
		return QJsonObject();

	for (QRegularExpressionMatch Match = Value.match(Code, Position); Match.hasMatch(); Match = Value.match(Code, Position))
	{
		const QString Literal = Match.captured(2);

		if (Literal == QLatin1String("True") || Literal == QLatin1String("False"))
			Values[Match.captured(1)] = Literal == QLatin1String("True");
		else
			Values[Match.captured(1)] = QJsonDocument::fromJson('[' + Literal.toUtf8() + ']').array().at(0);

		Position = Match.capturedEnd();
	}

	return Code.mid(Position) == QLatin1String(")") ? Values : QJsonObject();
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
	virtual ~lcRenderDialogTest() = default;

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

		return Folder.mkpath(QLatin1String("Blender/addons/" LC_BLENDER_ADDON_RENDER_FOLDER)) && Fake.Write("config.ini", QByteArray());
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

	// Returns an empty string if the file isn't in a folder of its own for temporary files.
	QString GetTemporaryFile(const QString& FileName, const QString& Name) const
	{
		const QFileInfo FileInfo(FileName);
		const QFileInfo Folder(FileInfo.absolutePath());
		const bool Private = !(Folder.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther));

		return FileInfo.fileName() == Name && Folder.absolutePath() == QDir(QDir::tempPath()).absolutePath() && Private ? FileName : QString();
	}

	// Blender still needs the folder with the model after the dialog that opened it is gone.
	void RemoveOpenedModel() const
	{
		const QDir Folder = QFileInfo(lcGetBlenderValues(Fake.GetArguments())["model_file"].toString()).dir();

		if (Folder.dirName().startsWith(QFileInfo(QTemporaryDir().path()).fileName().section('-', 0, -2)) && QFileInfo(Folder.path()).absolutePath() == QDir(QDir::tempPath()).absolutePath())
			QDir(Folder).removeRecursively();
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
		Open(Mode);
		GetOutput()->setText(Data.filePath("picture.png"));

		return Fake.Write("picture", lcGetPng(lcGetTestPicture()));
	}
};

struct lcEyesightTest : public lcRenderDialogTest
{
	bool Start(const QByteArray& LDraw = "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n")
	{
		if (!Load(LDraw))
			return false;

		lcSetProfileString(LC_PROFILE_EYESIGHT_PATH, Fake.Program);
		lcSetProfileString(LC_PROFILE_EYESIGHT_LDRAW_PATH, Data.path());
		Open(lcRenderDialogMode::RenderEyesight);
		GetOutput()->setText(Data.filePath("picture.png"));

		return Fake.Write("picture", lcGetPng(lcGetTestPicture()));
	}

	lcProfileStringScope EyesightPath{ LC_PROFILE_EYESIGHT_PATH, QString() };
	lcProfileStringScope EyesightLibrary{ LC_PROFILE_EYESIGHT_LDRAW_PATH, QString() };
};

static std::unique_ptr<lcRenderDialogTest> lcStartRenderDialog(lcRenderDialogMode Mode, const QByteArray& LDraw = "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n")
{
	std::unique_ptr<lcRenderDialogTest> Test;
	bool Started = false;

	if (Mode == lcRenderDialogMode::RenderPOVRay)
	{
		std::unique_ptr<lcPovTest> PovTest = std::make_unique<lcPovTest>();
		Started = PovTest->Start(LDraw);
		Test = std::move(PovTest);
	}
	else if (Mode == lcRenderDialogMode::RenderBlender)
	{
		std::unique_ptr<lcBlenderTest> BlenderTest = std::make_unique<lcBlenderTest>();
		Started = BlenderTest->Start(Mode, LDraw);
		Test = std::move(BlenderTest);
	}
	else
	{
		std::unique_ptr<lcEyesightTest> EyesightTest = std::make_unique<lcEyesightTest>();
		Started = EyesightTest->Start(LDraw);
		Test = std::move(EyesightTest);
	}

	return Started ? std::move(Test) : nullptr;
}

static QByteArray lcGetCameraLine(const QString& Name)
{
	return "0 !LEOCAD CAMERA FOV 30 ZNEAR 25 ZFAR 50000 POSITION 0 -100 -500 TARGET_POSITION 0 0 0 UP_VECTOR 0 -1 0 NAME " + Name.toUtf8() + "\n";
}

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

	// The folder is only for this dialog, so the names can't be used by somebody else.
	const QString Scene = Test.GetTemporaryFile(Test.Fake.GetArguments()[0].mid(2).remove('"'), "leocad-render.pov");
	QVERIFY(!Scene.isEmpty());
	QStringList Expected{ "+I\"" + Scene + "\"", "+W" + QString::number(lcGetProfileInt(LC_PROFILE_RENDER_WIDTH)), "+H" + QString::number(lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT)), "-O-" };

	Expected += QualityArguments;
	Expected += QStringList{ "+FN", "-D", "+L\"" + QFileInfo(Scene).absolutePath() + "\"" };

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
	QCOMPARE(Test.Fake.GetArguments().mid(Test.Fake.GetArguments().indexOf("-D") + 2), (QStringList{ "+L\"" + Program.filePath("include") + "\"", "+L\"" + Program.filePath("ini") + "\"" }));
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
	QTest::newRow("no picture") << QByteArray() << QByteArray("POV-Ray finished\n") << false << 1;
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
	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(Test.Messages.Messages[0].contains(Test.Data.filePath("nothing/povray")));
	QVERIFY(Test.Messages.Messages[0].contains("Install POV-Ray"));
	QVERIFY(Test.Messages.Messages[0].contains("Preferences"));

	// A file that isn't a program, and one that can't be started.
	QVERIFY(Test.Fake.Write("text", "#!/nothing/sh\n"));
	lcSetProfileString(LC_PROFILE_POVRAY_PATH, Test.Fake.Directory.filePath("text"));
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(Test.Messages.Messages[1].contains(Test.Fake.Directory.filePath("text")));

	QVERIFY(QFile::setPermissions(Test.Fake.Directory.filePath("text"), QFile::ReadOwner | QFile::ExeOwner));
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 3);
	QVERIFY(Test.Messages.Messages[2].startsWith("Could not start '" + Test.Fake.Directory.filePath("text") + "'"));

	// Without a folder it's searched like every program.
	const lcEnvironmentScope Path("PATH", QFile::encodeName(Test.Fake.Directory.path()) + ':' + qgetenv("PATH"));
	lcSetProfileString(LC_PROFILE_POVRAY_PATH, "renderer");
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 3);
	QVERIFY(lcIsPicture(Test.GetOutput()->text(), lcGetTestPicture()));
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

// The program renders the scene that was written when it started, whatever MCP clients do with the project meanwhile.
void lcRenderDialogTests::RenderWhileModelChanges()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;

	QVERIFY(Test.Start());
	QVERIFY(Test.Fake.Write("wait", QByteArray()));

	Test.GetButton("Render")->click();
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));

	const QStringList Arguments = Test.Fake.GetArguments();
	const QString SceneName = Arguments.filter(QRegularExpression("^\\+I")).value(0).mid(2).remove('"');
	const QByteArray Scene = Test.Fake.Read("scene.pov");
	const auto ReadScene = [&SceneName]() { QFile File(SceneName); return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray(); };

	QVERIFY(Scene.contains("3005"));
	QVERIFY(Test.Window.Call("new_project", { { "discard_changes", true } }).Ok);
	QVERIFY(Test.Window.Edit({ QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } } }).Ok);
	QTest::qWait(50);
	QCOMPARE(ReadScene(), Scene);

	Test.GetButton("Cancel")->click();
	QVERIFY(Test.GetButton("Render"));

	// The next one has the new model.
	QVERIFY(QFile::remove(Test.Fake.Directory.filePath("wait")));
	QVERIFY(Test.Render());
	QVERIFY(Test.Fake.Read("scene.pov").contains("3001"));
	QVERIFY(!Test.Fake.Read("scene.pov").contains("3005"));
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

	const QStringList Arguments = Test.Fake.GetArguments();
	const QString ModelFile = Test.GetTemporaryFile(lcGetBlenderValues(Arguments)["model_file"].toString(), "car_Blender.ldr");
	QVERIFY(!ModelFile.isEmpty());
	const QString ImageFile = Test.GetTemporaryFile(lcGetBlenderValues(Arguments)["image_file"].toString(), "leocad-blender-render.png");
	QVERIFY(!ImageFile.isEmpty());

	QJsonObject Values{ { "resolution_width", lcGetProfileInt(LC_PROFILE_RENDER_WIDTH) }, { "resolution_height", lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT) }, { "render_percentage", 100 },
		{ "model_file", ModelFile }, { "image_file", ImageFile }, { "preferences_file", QFileInfo(ModelFile).dir().filePath("blender-render.ini") }, { "search_additional_paths", true }, { "cli_render", true },
		{ "use_ldraw_import_mm", Module == "MM" } };

	QCOMPARE(Arguments.mid(0, 4), (QStringList{ "--background", "--python-exit-code", "1", "--python-expr" }));
	QCOMPARE(Arguments.size(), 5);
	QCOMPARE(lcGetBlenderValues(Arguments), Values);

	// Python needs a whole number.
	QVERIFY(Arguments.last().contains("render_percentage=100,"));
	QCOMPARE(QString::fromUtf8(Test.Fake.Read("folder")).trimmed(), QDir(Test.GetDataFolder()).filePath("Blender"));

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
		lcBlenderTest Test;

		QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));
		QVERIFY(Test.Fake.Write("errors", "Traceback\n") && Test.Fake.Write("fail", QByteArray()));
		QVERIFY(Test.Render());
		QCOMPARE(Test.Messages.Messages, QStringList("An error occurred while rendering."));
		QVERIFY(!QFileInfo::exists(Test.GetOutput()->text()));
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

	// A program that writes nothing.
	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));
	Test.GetButton("Open in Blender")->click();
	QVERIFY(!Test.Dialog->isVisible());
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));

	const QStringList Arguments = Test.Fake.GetArguments();
	QCOMPARE(Arguments.size(), 7);
	QCOMPARE(Arguments.mid(0, 6), (QStringList{ "--window-geometry", "200", "100", "1440", "900", "--python-expr" }));
	const QJsonObject Values = lcGetBlenderValues(Arguments);
	const QString ModelFile = Test.GetTemporaryFile(Values["model_file"].toString(), "car_Blender.ldr");
	QVERIFY(!ModelFile.isEmpty());
	QCOMPARE(Values["import_only"].toBool(), true);
	QCOMPARE(Values["cli_render"].toBool(), true);
	QCOMPARE(Test.Messages.Messages, QStringList());

	// Blender can still be reading the model when the dialog is gone.
	Test.Dialog.reset();
	QVERIFY(QFileInfo::exists(ModelFile));

	// Someone removes the folder later. It stays if LeoCAD exits now, because a program that ends at once can have started another one.
	const QList<lcOpenedInBlender*> Opened = qApp->findChildren<lcOpenedInBlender*>();
	QCOMPARE(Opened.size(), 1);
	delete Opened[0];
	QVERIFY(QFileInfo::exists(ModelFile));
	Test.RemoveOpenedModel();
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

// The folder with the model for Blender is removed when Blender ends, or when LeoCAD exits after that.
void lcRenderDialogTests::RenderOpenInBlenderFolder()
{
#if LC_TEST_RENDER_DIALOG
	QTemporaryDir Folder;
	const QString Path = Folder.filePath("model");
	QProcess Program;

	const auto Start = [&Path, &Program]()
	{
		QFile File(Path + "/textures/car.ldr");

		if (!QDir().mkpath(Path + "/textures") || !File.open(QIODevice::WriteOnly))
			return false;

		Program.start("sleep", { "60" });

		return Program.waitForStarted();
	};
	const auto Stop = [&Program]()
	{
		Program.kill();

		return Program.waitForFinished();
	};

	// Blender ends first.
	QVERIFY(Start());
	QPointer<lcOpenedInBlender> Opened = new lcOpenedInBlender(Path, Program.processId(), 0, 20);
	QTest::qWait(200);
	QVERIFY(Opened && QFileInfo::exists(Path + "/textures/car.ldr"));
	QVERIFY(Stop());
	QTRY_VERIFY(!Opened);
	QVERIFY(!QFileInfo::exists(Path));

	// LeoCAD exits first.
	QVERIFY(Start());
	delete new lcOpenedInBlender(Path, Program.processId(), 0, 20);
	QVERIFY(QFileInfo::exists(Path + "/textures/car.ldr"));

	// The program only started another one, so nobody knows when it ends.
	Opened = new lcOpenedInBlender(Path, Program.processId(), 500, 20);
	QVERIFY(Stop());
	QTest::qWait(1000);
	QVERIFY(Opened && QFileInfo::exists(Path));

	// But it must have read the model until LeoCAD exits.
	delete Opened;
	QVERIFY(!QFileInfo::exists(Path) && QFileInfo::exists(Folder.path()));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderModelFile()
{
#if LC_TEST_RENDER_DIALOG
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender, "0 FILE car.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	// A file of the user, that happens to have the name of the one for Blender.
	QFile File(Test.Data.filePath("car_Blender.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write("mine") == 4);
	File.close();

	QVERIFY(Test.Render());

	const QString ModelFile = lcGetBlenderValues(Test.Fake.GetArguments())["model_file"].toString();
	QVERIFY(QFileInfo::exists(ModelFile));
	QCOMPARE(lcGetProfileString(LC_PROFILE_PROJECTS_PATH), Test.Data.path());
	QVERIFY(File.open(QIODevice::ReadOnly));
	QCOMPARE(File.readAll(), QByteArray("mine"));

	Test.Dialog.reset();
	QVERIFY(!QFileInfo::exists(ModelFile));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderOpenInBlenderMessages()
{
#if LC_TEST_RENDER_DIALOG
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));
	QVERIFY(Test.Fake.Write("output", "Warning: no lights\n"));
	Test.GetButton("Open in Blender")->click();
	Test.RemoveOpenedModel();
	QCOMPARE(Test.Messages.Messages, QStringList("Open in Blender encountered warnings. See Show Details..."));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderBlenderModelNames_data()
{
	QTest::addColumn<bool>("Open");
	QTest::addColumn<QString>("Name");

#if LC_TEST_RENDER_DIALOG
	const QStringList Names = lcGetHostileNames();

	for (int NameIndex = 0; NameIndex < Names.size(); NameIndex++)
		QTest::newRow(qPrintable(QString("render %1").arg(NameIndex))) << false << Names[NameIndex].trimmed();

	// These wait some seconds for the output of Blender.
	for (int NameIndex : { 0, 2, 6 })
		QTest::newRow(qPrintable(QString("open %1").arg(NameIndex))) << true << Names[NameIndex].trimmed();
#endif
}

void lcRenderDialogTests::RenderBlenderModelNames()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(bool, Open);
	QFETCH(QString, Name);
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender, "0 FILE " + Name.toUtf8() + ".ldr\n" + lcGetCameraLine(Name) + "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));
	Test.Dialog->findChild<QComboBox*>("CameraComboBox")->setCurrentIndex(1);

	QVERIFY(Test.Fake.Write("output", "Blender 4.2\n"));

	if (Open)
	{
		Test.GetButton("Open in Blender")->click();
		QVERIFY(QTest::qWaitFor([&Test]() { return Test.Fake.WasStarted(); }, 10000));
	}
	else
		QVERIFY(Test.Render());

	const QStringList Arguments = Test.Fake.GetArguments();
	const QString ModelFile = lcGetBlenderValues(Arguments)["model_file"].toString();

	QCOMPARE(lcFindFiles(Test.Data.path(), "INJECTED"), QStringList());
	QVERIFY(!QFileInfo::exists("INJECTED"));
	QVERIFY(!Test.GetTemporaryFile(ModelFile, Name + "_Blender.ldr").isEmpty());
	QVERIFY(QFileInfo::exists(ModelFile));

	if (Open)
		Test.RemoveOpenedModel();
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

	// The text field has no line breaks.
	const QString Picture = Name.contains('\n') ? Folder.filePath("picture.png") : Projects + '/' + Name + ".png";
	Test.GetOutput()->setText(Picture);

	QVERIFY(Test.Render());

	const QStringList Arguments = Test.Fake.GetArguments();
	const QJsonObject Values = lcGetBlenderValues(Arguments);

	QCOMPARE(lcFindFiles(Test.Data.path(), "INJECTED"), QStringList());
	QCOMPARE(lcFindFiles(Test.Fake.Directory.path(), "INJECTED"), QStringList());
	QVERIFY(!QFileInfo::exists("INJECTED"));
	QVERIFY(!Test.GetTemporaryFile(Values["model_file"].toString(), "car_Blender.ldr").isEmpty());
	QVERIFY(!Test.GetTemporaryFile(Values["image_file"].toString(), "leocad-blender-render.png").isEmpty());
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

void lcRenderDialogTests::RenderDeviceNames()
{
	for (const char* Name : { "nul", "NUL.inc", "con.a.inc", "Aux", "prn ", "com1", "LPT9.txt", "com0", "nul .inc", "nul:", "conin$", "CONOUT$.inc" })
		QVERIFY2(lcIsDeviceName(Name), Name);

	QVERIFY(lcIsDeviceName(QString("com%1.inc").arg(QChar(0xb2))));

	for (const char* Name : { "", "null.inc", "console.inc", "com.inc", "com10.inc", "acon", "a.nul", "lpt", "colors.inc", "_nul" })
		QVERIFY2(!lcIsDeviceName(Name), Name);
}

void lcRenderDialogTests::RenderBatchFiles()
{
	for (const char* Name : { "C:/a.bat", "a.CMD", "a.cmd.", "a.bat ", "a.bat. .", "a.bat::$DATA", "C:/a.bat::$DATA", "C:\\a.exe:b.bat", "a.exe:b", "C:a.exe:", "\\\\?\\C:\\a.exe:b", "1:/a.exe" })
		QVERIFY2(lcIsBatchFile(Name), Name);

	for (const char* Name : { "C:/blender.exe", "/usr/bin/blender", "bat", "a.bat/blender", "a.bat.exe", "", "C:\\blender.exe", "c:blender.exe", "\\\\?\\C:\\blender.exe", "\\\\server\\share\\blender.exe" })
		QVERIFY2(!lcIsBatchFile(Name), Name);

	// Only these are started as administrator.
	QTemporaryDir Folder;
	const QDir Directory(Folder.path());

	for (const char* Name : { "blender.exe", "BLENDER.EXE", "blender.com", "blender", "a.exe:b.exe" })
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
	}

	QVERIFY(Directory.mkdir("folder.exe") && QFile::link(Directory.filePath("blender.exe"), Directory.filePath("link.exe")));

	for (const char* Name : { "blender.exe", "BLENDER.EXE" })
		QVERIFY2(lcIsWindowsProgram(Directory.filePath(Name)), Name);

	for (const char* Name : { "blender.com", "blender", "a.exe:b.exe", "folder.exe", "missing.exe", "link.exe" })
		QVERIFY2(!lcIsWindowsProgram(Directory.filePath(Name)), Name);

	QVERIFY(!lcIsWindowsProgram("blender.exe") && !lcIsWindowsProgram(QString()));
}

void lcRenderDialogTests::RenderJson()
{
	const QJsonObject Object{ { "a", QString::fromUtf8("H\303\244user \360\237\232\227 \"\\ '\n") }, { "b", 100 }, { "c", 55.5 } };
	const QString Json = lcGetAsciiJson(Object);

	QVERIFY(std::all_of(Json.begin(), Json.end(), [](QChar Character) { return Character.unicode() >= 32 && Character.unicode() < 127; }));
	QVERIFY(Json.contains("\"b\":100"));
	QCOMPARE(QJsonDocument::fromJson(Json.toLatin1()).object(), Object);
}

void lcRenderDialogTests::RenderBlenderMissing_data()
{
	QTest::addColumn<QString>("ButtonText");

	QTest::newRow("render") << "Render";
	QTest::newRow("open") << "Open in Blender";
}

void lcRenderDialogTests::RenderBlenderMissing()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(QString, ButtonText);
	lcRenderDialogTest Test;

	QVERIFY(Test.Load());
	Test.Open(lcRenderDialogMode::RenderBlender);

	QPushButton* Button = Test.GetButton(ButtonText);
	QVERIFY(Button->isEnabled());

	Button->click();
	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(Test.Messages.Messages[0].contains("No Blender program is chosen."));
	QVERIFY(Test.Messages.Messages[0].contains(QDir(Test.GetDataFolder()).filePath("Blender/addons/" LC_BLENDER_ADDON_RENDER_FOLDER)));
	QVERIFY(Test.Messages.Messages[0].contains("Settings..."));

	QVERIFY(Test.InstallAddon());
	lcSetProfileString(LC_PROFILE_BLENDER_PATH, Test.Data.filePath("nothing/blender"));
	Button->click();
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(Test.Messages.Messages[1].contains(Test.Data.filePath("nothing/blender")));
	QVERIFY(Test.Messages.Messages[1].contains("import module"));
	QVERIFY(!Test.Messages.Messages[1].contains("The LDraw add-on for Blender is not in"));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

// The add-on needs a file with settings, which the first render writes if the settings dialog hasn't.
void lcRenderDialogTests::RenderBlenderSettings()
{
#if LC_TEST_RENDER_DIALOG
	lcBlenderTest Test;

	QVERIFY(Test.Start(lcRenderDialogMode::RenderBlender));
	lcSetProfileString(LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH, QString());
	const lcProfileStringScope Version(LC_PROFILE_BLENDER_VERSION, "v4.2");

	QVERIFY(QDir(Test.GetDataFolder()).mkpath("Blender/config"));
	QFile BlendFile(QDir(Test.GetDataFolder()).filePath("Blender/config/" LC_BLENDER_ADDON_BLEND_FILE));
	QVERIFY(BlendFile.open(QIODevice::WriteOnly));
	BlendFile.close();

	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages, QStringList());
	QVERIFY(lcIsPicture(Test.GetOutput()->text(), lcGetTestPicture()));
	QCOMPARE(Test.Fake.GetArguments().mid(0, 3), (QStringList{ "--background", BlendFile.fileName(), "--python-exit-code" }));

	const QString FileName = QDir(Test.GetDataFolder()).filePath("Blender/addons/" LC_BLENDER_ADDON_RENDER_FOLDER "/config/LDrawRendererPreferences.ini");
	QCOMPARE(lcGetProfileString(LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH), FileName);
	QCOMPARE(lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE), QString("TN"));
	QCOMPARE(lcGetProfileString(LC_PROFILE_BLENDER_VERSION), QString("v4.2"));

	const QSettings Settings(FileName, QSettings::IniFormat);
	QVERIFY(Settings.childGroups().contains("ImportLDraw"));
	QVERIFY(Settings.childGroups().contains("ImportLDrawMM"));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderExistingFile_data()
{
	QTest::addColumn<int>("Mode");

	QTest::newRow("POV-Ray") << static_cast<int>(lcRenderDialogMode::RenderPOVRay);
	QTest::newRow("Blender") << static_cast<int>(lcRenderDialogMode::RenderBlender);
	QTest::newRow("eyesight-ng") << static_cast<int>(lcRenderDialogMode::RenderEyesight);
}

void lcRenderDialogTests::RenderExistingFile()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(int, Mode);
	const QImage OldPicture = lcGetTestPicture(Qt::green);
	const std::unique_ptr<lcRenderDialogTest> StartedTest = lcStartRenderDialog(static_cast<lcRenderDialogMode>(Mode));

	QVERIFY(StartedTest);

	lcRenderDialogTest& Test = *StartedTest;

	const QString FileName = Test.GetOutput()->text();
	QVERIFY(OldPicture.save(FileName));

	// Nothing starts if the user wants to keep the file.
	Test.Messages.Answer = QMessageBox::No;
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(Test.Messages.Messages[0].contains(FileName));
	QVERIFY(!Test.Fake.WasStarted());
	QVERIFY(lcIsPicture(FileName, OldPicture));

	// A render without a picture is an error and doesn't touch the file.
	const char* PictureName = Mode == static_cast<int>(lcRenderDialogMode::RenderPOVRay) ? "output" : "picture";
	Test.Messages.Answer = QMessageBox::Yes;
	QVERIFY(QFile::remove(Test.Fake.Directory.filePath(PictureName)));
	QVERIFY(Test.Render());
	QVERIFY(Test.Fake.WasStarted());
	QCOMPARE(Test.Messages.Messages.last(), QString("Render failed."));
	QVERIFY(lcIsPicture(FileName, OldPicture));

	// Neither does one that isn't a picture.
	QVERIFY(Test.Fake.Write(PictureName, "no picture"));
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.last(), QString("Render failed."));
	QVERIFY(lcIsPicture(FileName, OldPicture));

	QVERIFY(Test.Fake.Write(PictureName, lcGetPng(lcGetTestPicture())));
	Test.Messages.Messages.clear();
	QVERIFY(Test.Render());
	QVERIFY(lcIsPicture(FileName, lcGetTestPicture()));
	QCOMPARE(Test.Messages.Messages, QStringList());

	// The next one asks again.
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 1);
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

// The file is written by another program and the name is changed while the renderer runs.
void lcRenderDialogTests::RenderFileOfOtherProgram()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;
	const QImage OtherPicture = lcGetTestPicture(Qt::green);

	QVERIFY(Test.Start());

	const QString FileName = Test.GetOutput()->text();
	const QString OtherFileName = Test.Data.filePath("other.png");
	QVERIFY(OtherPicture.save(OtherFileName));

	Test.Messages.Answer = QMessageBox::No;
	Test.GetButton("Render")->click();
	QVERIFY(OtherPicture.save(FileName));
	Test.GetOutput()->setText(OtherFileName);
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.GetButton("Render") != nullptr; }, 10000));

	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(Test.Messages.Messages[0].contains(FileName));
	QVERIFY(lcIsPicture(FileName, OtherPicture));
	QVERIFY(lcIsPicture(OtherFileName, OtherPicture));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderEyesight_data()
{
	QTest::addColumn<QString>("Name");

#if LC_TEST_RENDER_DIALOG
	const QStringList Names = lcGetHostileNames();

	QTest::newRow("name") << "car";

	for (int NameIndex = 0; NameIndex < Names.size(); NameIndex++)
		QTest::newRow(qPrintable(QString("hostile %1").arg(NameIndex))) << Names[NameIndex].trimmed();
#endif
}

// Nothing from the file is in the command line, also not the names of the model and the camera.
void lcRenderDialogTests::RenderEyesight()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(QString, Name);
	lcEyesightTest Test;

	QVERIFY(Test.Start("0 FILE " + Name.toUtf8() + ".ldr\n" + lcGetCameraLine(Name) + "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	QComboBox* Cameras = Test.Dialog->findChild<QComboBox*>("CameraComboBox");
	QCOMPARE(Cameras->count(), 2);
	QCOMPARE(Cameras->itemText(1), Name);
	Cameras->setCurrentIndex(1);
	Test.GetOutput()->setText(Test.Data.filePath(Name + ".png"));
	QVERIFY(Test.Render());

	const QStringList Arguments = Test.Fake.GetArguments();
	const auto GetValue = [&Arguments](const char* Option) { return Arguments.value(Arguments.indexOf(Option) + 1); };

	QVERIFY(!Test.GetTemporaryFile(GetValue("--ldrawfile"), "leocad-eyesight-render.ldr").isEmpty());
	QVERIFY(!Test.GetTemporaryFile(GetValue("--output"), "leocad-eyesight-render.png").isEmpty());
	QVERIFY(!Test.GetTemporaryFile(GetValue("--preview-file"), "leocad-eyesight-render.preview").isEmpty());
	QCOMPARE(GetValue("--ldraw-dir"), Test.Data.path());
	QVERIFY(QRegularExpression("^LeoCAD-[0-9a-f]{32}$").match(GetValue("--camera")).hasMatch());

	if (Name != "car")
		QVERIFY(Arguments.filter(Name).isEmpty());

	QCOMPARE(lcFindFiles(Test.Data.path(), "INJECTED"), QStringList());
	QCOMPARE(lcFindFiles(Test.Fake.Directory.path(), "INJECTED"), QStringList());
	QVERIFY(!QFileInfo::exists("INJECTED"));
	QCOMPARE(Test.Messages.Messages, QStringList());
	QVERIFY(lcIsPicture(Test.GetOutput()->text(), lcGetTestPicture()));
	QVERIFY(!QFileInfo::exists(GetValue("--ldrawfile")));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderEyesightFailure()
{
#if LC_TEST_RENDER_DIALOG
	lcEyesightTest Test;

	QVERIFY(Test.Start());
	QVERIFY(Test.Fake.Write("fail", QByteArray()));
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages, QStringList("An error occurred while rendering."));
	QVERIFY(!QFileInfo::exists(Test.GetOutput()->text()));

	// The program disappears.
	QVERIFY(QFile::remove(Test.Fake.Program));
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(Test.Messages.Messages[1].contains("executable not found"));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

void lcRenderDialogTests::RenderAllCameras_data()
{
	QTest::addColumn<int>("Mode");

	QTest::newRow("POV-Ray") << static_cast<int>(lcRenderDialogMode::RenderPOVRay);
	QTest::newRow("Blender") << static_cast<int>(lcRenderDialogMode::RenderBlender);
	QTest::newRow("eyesight-ng") << static_cast<int>(lcRenderDialogMode::RenderEyesight);
}

void lcRenderDialogTests::RenderAllCameras()
{
#if LC_TEST_RENDER_DIALOG
	QFETCH(int, Mode);
	const std::unique_ptr<lcRenderDialogTest> Test = lcStartRenderDialog(static_cast<lcRenderDialogMode>(Mode), "0 FILE car.ldr\n" + lcGetCameraLine("one") + lcGetCameraLine("two") + "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	const QImage OldPicture = lcGetTestPicture(Qt::green);

	QVERIFY(Test);

	QComboBox* Cameras = Test->Dialog->findChild<QComboBox*>("CameraComboBox");
	QCOMPARE(Cameras->count(), 4);
	Cameras->setCurrentIndex(3);

	const QString First = Test->Data.filePath("picture-01.png");
	const QString Second = Test->Data.filePath("picture-02.png");
	QVERIFY(OldPicture.save(Second));

	// It asks before the first one.
	Test->Messages.Answer = QMessageBox::No;
	QVERIFY(Test->Render());
	QCOMPARE(Test->Messages.Messages.size(), 1);
	QVERIFY(Test->Messages.Messages[0].contains(Second));
	QVERIFY(!Test->Fake.WasStarted());
	QVERIFY(lcIsPicture(Second, OldPicture) && !QFileInfo::exists(First));

	Test->Messages.Answer = QMessageBox::Yes;
	QVERIFY(Test->Render());
	QCOMPARE(Test->Messages.Messages.size(), 2);
	QVERIFY(lcIsPicture(First, lcGetTestPicture()));
	QVERIFY(lcIsPicture(Second, lcGetTestPicture()));
	QVERIFY(!QFileInfo::exists(Test->GetOutput()->text()));

	QVERIFY(Test->Render());
	QCOMPARE(Test->Messages.Messages.size(), 3);
	QVERIFY(Test->Messages.Messages[2].contains("Some camera images already exist"));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}

// MCP clients can change the project while the window is open.
void lcRenderDialogTests::RenderCamerasModelChanges()
{
#if LC_TEST_RENDER_DIALOG
	lcPovTest Test;
	const QJsonArray Ops{ QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } } };

	QVERIFY(Test.Start("0 FILE car.ldr\n" + lcGetCameraLine("one") + lcGetCameraLine("two") + "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	QComboBox* Cameras = Test.Dialog->findChild<QComboBox*>("CameraComboBox");
	QCOMPARE(Cameras->count(), 4);
	Cameras->setCurrentIndex(3);

	// The pictures of all cameras must show the same model.
	Test.GetButton("Render")->click();
	QVERIFY(Test.Window.Edit(Ops).Ok);
	QVERIFY(QTest::qWaitFor([&Test]() { return Test.GetButton("Render") != nullptr; }, 10000));
	QCOMPARE(Test.Messages.Messages.size(), 1);
	QVERIFY(Test.Messages.Messages[0].contains("changed"));
	QVERIFY(lcIsPicture(Test.Data.filePath("picture-01.png"), lcGetTestPicture()));
	QVERIFY(!QFileInfo::exists(Test.Data.filePath("picture-02.png")));

	// The camera that was chosen is gone.
	Cameras->setCurrentIndex(2);
	QVERIFY(QFile::remove(Test.Fake.Directory.filePath("started")));
	QVERIFY(Test.Window.Call("new_project", { { "discard_changes", true } }).Ok);
	QVERIFY(Test.Window.Edit(Ops).Ok);
	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(Test.Messages.Messages[1].contains("cameras"));
	QVERIFY(!Test.Fake.WasStarted());
	QCOMPARE(Cameras->count(), 1);

	QVERIFY(Test.Render());
	QCOMPARE(Test.Messages.Messages.size(), 2);
	QVERIFY(lcIsPicture(Test.GetOutput()->text(), lcGetTestPicture()));
#else
	QSKIP("The renderers are only replaced on Linux.");
#endif
}
