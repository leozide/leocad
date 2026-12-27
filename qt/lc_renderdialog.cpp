#include "lc_global.h"
#include "lc_renderdialog.h"
#include "ui_lc_renderdialog.h"
#include "project.h"
#include "lc_application.h"
#include "lc_profile.h"
#include "lc_blenderpreferences.h"
#include "lc_model.h"
#include "lc_qutils.h"

#if !LC_DISABLE_RENDER_DIALOG

#define LC_POVRAY_PREVIEW_WIDTH 768
#define LC_POVRAY_PREVIEW_HEIGHT 432
#if !LC_ENABLE_SYSTEM_POVRAY
#define LC_POVRAY_MEMORY_MAPPED_FILE 1
#endif // !LC_ENABLE_SYSTEM_POVRAY

// Blender runs this text as code, so it must never contain a value. The values are in the last argument as JSON.
static const char gBlenderRenderCode[] = "import bpy, json, sys; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT', **json.loads(sys.argv[-1]))";

void lcRenderPreviewWidget::resizeEvent(QResizeEvent* Event)
{
	mScaledImage = QImage();

	QWidget::resizeEvent(Event);
}

void lcRenderPreviewWidget::paintEvent(QPaintEvent* PaintEvent)
{
	Q_UNUSED(PaintEvent);

	QPainter Painter(this);

	if (!mImage.isNull())
	{
		QSize Size = size();

		if (mScaledImage.isNull())
			mScaledImage = mImage.scaled(Size, Qt::KeepAspectRatio, Qt::SmoothTransformation);

		Painter.drawImage((Size.width() - mScaledImage.width()) / 2, (Size.height() - mScaledImage.height()) / 2, mScaledImage);
	}
	else
		Painter.fillRect(rect(), Qt::transparent);
}

lcRenderDialog::lcRenderDialog(QWidget* Parent, lcRenderDialogMode RenderDialogMode)
	: QDialog(Parent), mDialogMode(RenderDialogMode), ui(new Ui::lcRenderDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	mWidth = lcGetProfileInt(LC_PROFILE_RENDER_WIDTH);
	mHeight = lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT);
	mQuality = lcGetProfileRenderQuality();
	mScale = 1.0f;

	ui->OutputEdit->setText(lcGetActiveProject()->GetImageFileName(false));

	mRenderButton = new QPushButton(tr("Render"), ui->buttonBox);
	ui->buttonBox->addButton(mRenderButton, QDialogButtonBox::ActionRole);

	mSettingsButton = new QPushButton(tr("Settings..."), ui->buttonBox);
	ui->buttonBox->addButton(mSettingsButton, QDialogButtonBox::ResetRole);

	mLogButton = new QPushButton(tr("View Log..."), ui->buttonBox);
	ui->buttonBox->addButton(mLogButton, QDialogButtonBox::ResetRole);
	mLogButton->setEnabled(false);
	mLogButton->setToolTip(tr("Show the renderer output and diagnostic messages."));
	mLogButton->setWhatsThis(tr("<p><b>View Log</b></p><p>Open the renderer output to investigate a failed render or warnings. This button becomes available when a log has been captured.</p>"));
	mRenderButton->setWhatsThis(tr("<p><b>Render</b></p><p>Start the render using the current settings. While rendering, this button becomes Cancel so you can stop the operation.</p>"));

	connect(mRenderButton, &QPushButton::clicked, this, &lcRenderDialog::RenderButtonClicked);
	connect(mSettingsButton, &QPushButton::clicked, this, &lcRenderDialog::SettingsButtonClicked);
	connect(mLogButton, &QPushButton::clicked, this, &lcRenderDialog::LogButtonClicked);
	connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &lcRenderDialog::reject);
	connect(ui->OutputBrowseButton, &QPushButton::clicked, this, &lcRenderDialog::OutputBrowseButtonClicked);

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
		setWindowTitle(tr("POV-Ray Image Render"));

		setWhatsThis(tr("<p><b>POV-Ray Image Render</b></p><p>Render the main model using POV-Ray at its last building step. Choose an output image, then use Settings to set its dimensions and quality. Select Render to start.</p><p>The preview is scaled to fit the dialog. View Log shows diagnostic output when available.</p>"));
		mRenderButton->setToolTip(tr("Render the main model with POV-Ray."));
		mSettingsButton->setToolTip(tr("Set the POV-Ray image dimensions and render quality."));
		mSettingsButton->setWhatsThis(tr("<p><b>POV-Ray Settings</b></p><p>Choose the image width and height in pixels and the rendering quality. Higher resolution and quality can increase rendering time.</p>"));
	}
	else
	{
		setWindowTitle(mDialogMode == lcRenderDialogMode::OpenInBlender ? tr("Blender LDraw Import") : tr("Blender Image Render"));
		setWhatsThis(tr("<p><b>Blender Image Render</b></p><p>Render the main model with the Blender LDraw add-on at its last building step. Configure Blender and its add-on through Settings, choose an output image, then select Render.</p><p>The preview is scaled to fit the dialog. View Log shows diagnostic output when available.</p>"));
		mSettingsButton->setWhatsThis(tr("<p><b>Blender Settings</b></p><p>Configure the Blender executable, LDraw import modules, library paths, and render settings. Blender and an import module must be configured before rendering or opening the model.</p>"));

		if (!QDir(QString("%1/addons/%2").arg(lcBlenderPreferences::GetBlenderFolder(), LC_BLENDER_ADDON_RENDER_FOLDER)).isReadable())
			lcSetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE, QString());

		// The button works without Blender too, to say what is missing.
		const bool BlenderConfigured = GetBlenderProblem().isEmpty();

		mRenderButton->setToolTip(BlenderConfigured ? tr("Render the main model with Blender.") : tr("Blender not configured. Use Settings to configure."));

		mSettingsButton->setToolTip(tr("Configure Blender, its add-on, and render settings."));

		if (mDialogMode == lcRenderDialogMode::OpenInBlender)
		{
			mSettingsButton->setToolTip(tr("Configure Blender and its LDraw import settings."));

			mRenderButton->setText(tr("Open in Blender"));
			setWhatsThis(tr("<p><b>Open in Blender</b></p><p>Export the main model at its last building step and open it in Blender for editing. Use Settings to configure Blender and its LDraw import add-on, then select Open in Blender.</p><p>This mode does not save a rendered image.</p>"));
			mRenderButton->setWhatsThis(tr("<p><b>Open in Blender</b></p><p>Import the main model at its last building step into Blender for editing. Configure Blender and its LDraw import add-on through Settings if this action is unavailable.</p>"));

			if (BlenderConfigured)
				mRenderButton->setToolTip(tr("Import the main model and open it in Blender."));

			ui->outputLabel->hide();
			ui->OutputEdit->hide();
			ui->RenderProgress->hide();
			ui->OutputBrowseButton->hide();
			mLogButton->hide();

			adjustSize();
			setMinimumWidth(ui->preview->geometry().width());
			ui->preview->hide();
		}
		else
		{
			QImage Image(QPixmap(":/resources/file_render_blender_logo_1280x720.png").toImage());
			Image = Image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
			ui->preview->SetImage(Image);
		}
	}

	connect(&mUpdateTimer, &QTimer::timeout, this, &lcRenderDialog::Update);

	mUpdateTimer.start(500);
}

lcRenderDialog::~lcRenderDialog()
{
	delete ui;
}

QString lcRenderDialog::GetTemporaryFileName(const QString& Name) const
{
	return mTemporaryDirectory.filePath(Name);
}

QString lcRenderDialog::GetStdOutFileName() const
{
	return GetTemporaryFileName(mDialogMode == lcRenderDialogMode::RenderPOVRay ? QLatin1String("leocad-povray-render.out") : QLatin1String("leocad-blender-render.out"));
}

QString lcRenderDialog::GetStdErrFileName() const
{
	return GetTemporaryFileName(mDialogMode == lcRenderDialogMode::RenderPOVRay ? QLatin1String("leocad-povray-render.err") : QLatin1String("leocad-blender-render.err"));
}

QString lcRenderDialog::GetPOVFileName() const
{
	return GetTemporaryFileName(QLatin1String("leocad-render.pov"));
}

QString lcRenderDialog::GetPOVRayPath() const
{
#if LC_ENABLE_SYSTEM_POVRAY
	return lcGetProfileString(LC_PROFILE_POVRAY_PATH);
#elif defined(Q_OS_WIN)
	return QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1String("/povconsole32-sse2.exe"));
#else
	return QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1String("/povray"));
#endif
}

static bool lcIsProgram(const QString& FileName)
{
	const QFileInfo FileInfo(FileName);

	return (FileInfo.isFile() && FileInfo.isExecutable()) || (!FileName.isEmpty() && !QStandardPaths::findExecutable(FileName).isEmpty());
}

// Returns what is missing to start Blender, with what to do about it.
QString lcRenderDialog::GetBlenderProblem() const
{
	const QString BlenderPath = lcGetProfileString(LC_PROFILE_BLENDER_PATH);
	const QString AddonFolder = QString::fromLatin1("%1/addons/%2").arg(lcBlenderPreferences::GetBlenderFolder(), QLatin1String(LC_BLENDER_ADDON_RENDER_FOLDER));
	QStringList Problems;

	if (BlenderPath.isEmpty())
		Problems.append(tr("No Blender program is chosen."));
	else if (!lcIsProgram(BlenderPath))
		Problems.append(tr("There is no Blender program at '%1'.").arg(QDir::toNativeSeparators(BlenderPath)));

	if (!QDir(AddonFolder).isReadable())
		Problems.append(tr("The LDraw add-on for Blender is not in '%1'.").arg(QDir::toNativeSeparators(AddonFolder)));
	else if (lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE).isEmpty())
		Problems.append(tr("No import module of the LDraw add-on for Blender is chosen."));

	if (Problems.isEmpty())
		return QString();

	return tr("Blender isn't set up.") + QLatin1String("\n\n") + Problems.join(QLatin1Char('\n')) + QLatin1String("\n\n") +
		tr("Install Blender 2.82 or later from www.blender.org, then choose Settings... in this dialog and select the Blender program. LeoCAD downloads the LDraw add-on and installs it in Blender after that.");
}

// Returns false if the user wants to keep the file that would be replaced.
bool lcRenderDialog::ConfirmOutputFile()
{
	if (mOutputFileName.isEmpty() || mOutputFileName == mReplaceFileName || !QFileInfo::exists(mOutputFileName))
		return true;

	if (QMessageBox::question(this, windowTitle(), tr("The file '%1' already exists.\nDo you want to replace it?").arg(mOutputFileName), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		return false;

	mReplaceFileName = mOutputFileName;

	return true;
}

// The file is only replaced by a complete picture.
bool lcRenderDialog::SaveOutputFile(const QByteArray& Data)
{
	// Another program may have written the file during the render.
	if (!ConfirmOutputFile())
		return false;

	QSaveFile File(mOutputFileName);

	// For folders where only the file itself can be changed.
	File.setDirectWriteFallback(true);

	if (File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size() && File.commit())
	{
		// Ask again for the next picture.
		mReplaceFileName.clear();

		return true;
	}

	QMessageBox::warning(this, windowTitle(), tr("Error writing to file '%1':\n%2").arg(mOutputFileName, File.errorString()));

	return false;
}

void lcRenderDialog::CloseProcess()
{
	delete mProcess;
	mProcess = nullptr;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
#if LC_POVRAY_MEMORY_MAPPED_FILE
		mOutputFile.unmap((uchar*)mOutputBuffer);
		mOutputBuffer = nullptr;
		mOutputFile.close();

		QFile::remove(GetStdOutFileName());
#endif

		QFile::remove(GetPOVFileName());
	}

	if (mDialogMode != lcRenderDialogMode::OpenInBlender)
		mRenderButton->setText(tr("Render"));
}

bool lcRenderDialog::PromptCancel()
{
	if (!mProcess)
		return true;

	if (QMessageBox::question(this, tr("Cancel Render"), tr("Are you sure you want to cancel the current render?"), QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
		return false;

	if (mProcess)
	{
#ifdef Q_OS_WIN
		lcTerminateChildProcess(this, mProcess->processId(), QCoreApplication::applicationPid());
#endif
		mProcess->kill();
	}

	CloseProcess();

	if (mStdOutList.size())
	{
		WriteStdOut();
		mLogButton->setEnabled(true);
	}

	return true;
}

void lcRenderDialog::RenderButtonClicked()
{
	if (mProcess)
	{
		PromptCancel();
		return;
	}

	if (!mTemporaryDirectory.isValid())
	{
		QMessageBox::warning(this, windowTitle(), tr("Error creating a temporary folder:\n%1").arg(mTemporaryDirectory.errorString()));
		return;
	}

	QString Problem;

	if (mDialogMode != lcRenderDialogMode::RenderPOVRay)
		Problem = GetBlenderProblem();
	else if (!lcIsProgram(GetPOVRayPath()))
	{
		Problem = tr("POV-Ray wasn't found. LeoCAD looked for the program '%1'.").arg(QDir::toNativeSeparators(GetPOVRayPath())) + QLatin1String("\n\n");
#if LC_ENABLE_SYSTEM_POVRAY
		Problem += tr("Install POV-Ray 3.7, for example with the package manager of your system. If the program is in another place, choose it as POV-Ray Executable on the General page of the preferences (View > Preferences...).");
#else
		Problem += tr("It is a part of LeoCAD, so install LeoCAD again to restore it.");
#endif
	}

	if (!Problem.isEmpty())
	{
		QMessageBox::warning(this, windowTitle(), Problem);
		return;
	}

	if (mDialogMode != lcRenderDialogMode::OpenInBlender)
	{
		mOutputFileName = ui->OutputEdit->text();

		if (!ConfirmOutputFile())
			return;
	}

	mLogButton->setEnabled(false);

	mPreviewWidth  = ui->preview->width();
	mPreviewHeight = ui->preview->height();

	mRenderTime.start();

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		RenderPOVRay();
	else
		RenderBlender();
}

void lcRenderDialog::reject()
{
	if (PromptCancel())
		QDialog::reject();
}

void lcRenderDialog::RenderPOVRay()
{
	QString FileName = GetPOVFileName();

	ui->preview->SetImage(QImage());
	ui->RenderProgress->setValue(ui->RenderProgress->minimum());
	ui->RenderProgress->setFormat(tr("Exporting Model"));

	QApplication::setOverrideCursor(Qt::WaitCursor);

	lcResult<void> ExportResult = lcGetActiveProject()->ExportPOVRay(FileName);

	QGuiApplication::restoreOverrideCursor();

	ui->RenderProgress->setFormat("%p%");

	if (!ExportResult)
	{
		if (!ExportResult.error().isEmpty())
			QMessageBox::warning(this, windowTitle(), ExportResult.error());

		return;
	}

	QStringList Arguments;

	Arguments.append(QString::fromLatin1("+I\"%1\"").arg(FileName));
	Arguments.append(QString::fromLatin1("+W%1").arg(QString::number(mWidth)));
	Arguments.append(QString::fromLatin1("+H%1").arg(QString::number(mHeight)));
	Arguments.append("-O-");

#if LC_POVRAY_MEMORY_MAPPED_FILE
	Arguments.append(QString::fromLatin1("+SM\"%1\"").arg(GetStdOutFileName()));
#endif

	switch (mQuality)
	{
	case lcPOVRayRenderQuality::High:
		Arguments.append("+Q11");
		Arguments.append("+R3");
		Arguments.append("+A0.1");
		Arguments.append("+J0.5");
		break;

	case lcPOVRayRenderQuality::Medium:
		Arguments.append("+Q5");
		Arguments.append("+A0.1");
		break;

	case lcPOVRayRenderQuality::Low:
		break;
	}

	const QString POVRayPath = GetPOVRayPath();

#if LC_ENABLE_SYSTEM_POVRAY
	Arguments.append("+FN");
	Arguments.append("-D");
#endif // LC_ENABLE_SYSTEM_POVRAY

	// The scene has the names of its pictures without the folder.
	Arguments.append(QString::fromLatin1("+L\"%1\"").arg(mTemporaryDirectory.path()));

	const QString POVRayDir = QFileInfo(POVRayPath).absolutePath();
	const QString IncludePath = QDir::cleanPath(POVRayDir + "/include");

	if (QFileInfo::exists(IncludePath))
		Arguments.append(QString("+L\"%1\"").arg(IncludePath));

	const QString IniPath = QDir::cleanPath(POVRayDir + "/ini");

	if (QFileInfo::exists(IniPath))
		Arguments.append(QString("+L\"%1\"").arg(IniPath));

	if (lcGetActiveProject()->GetModels()[0]->GetPOVRayOptions().UseLGEO)
	{
		const QString LGEOPath = lcGetProfileString(LC_PROFILE_POVRAY_LGEO_PATH);

		if (QFileInfo::exists(LGEOPath))
		{
			const QString LgPath = QDir::cleanPath(LGEOPath + "/lg");
			if (QFileInfo::exists(LgPath))
				Arguments.append(QString("+L\"%1\"").arg(LgPath));
			const QString ArPath = QDir::cleanPath(LGEOPath + "/ar");
			if (QFileInfo::exists(ArPath))
				Arguments.append(QString("+L\"%1\"").arg(ArPath));
			const QString StlPath = QDir::cleanPath(LGEOPath + "/stl");
			if (QFileInfo::exists(StlPath))
				Arguments.append(QString("+L\"%1\"").arg(StlPath));
		}
	}

	lcRenderProcess* Process = new lcRenderProcess(this);
#if LC_ENABLE_SYSTEM_POVRAY
	connect(Process, &QProcess::readyReadStandardError, this, [this]() { bool Error; ReadStdErr(Error); });
#endif // LC_ENABLE_SYSTEM_POVRAY
	QStringList POVEnv = QProcess::systemEnvironment();
	POVEnv.prepend("POV_IGNORE_SYSCONF_MSG=1");
	Process->setEnvironment(POVEnv);
	Process->setStandardErrorFile(GetStdErrFileName());
	Process->start(POVRayPath, Arguments);

	mImage = QImage(mWidth, mHeight, QImage::Format_ARGB32);
	mImage.fill(Qt::transparent);
	ui->preview->SetImage(mImage);

	if (Process->waitForStarted())
	{
		mProcess = Process;
		mRenderButton->setText(tr("Cancel"));
		ui->RenderProgress->setValue(ui->RenderProgress->minimum());
		mStdErrList.clear();
	}
	else
	{
		delete Process;
		QMessageBox::warning(this, windowTitle(), tr("Error starting POV-Ray."));
		CloseProcess();
	}
}

void lcRenderDialog::RenderBlender()
{
	const QString BlenderLDrawConfigFile = lcGetProfileString(LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH);
	const QString BlenderImportModule = lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE);

	if (!QFileInfo(BlenderLDrawConfigFile).isReadable() && !BlenderImportModule.isEmpty())
		lcBlenderPreferences::SaveSettings();

	ui->RenderProgress->setFormat(tr("Saving Blender Model"));
	QApplication::processEvents();

	mBlendProgValue = 0;
	mBlendProgMax = 0;

	const QString BlenderFolder = lcBlenderPreferences::GetBlenderFolder();
	const QString DefaultBlendFile = QString("%1/config/%2").arg(BlenderFolder, LC_BLENDER_ADDON_BLEND_FILE);

	lcModel* Model = lcGetActiveProject()->GetMainModel();
	if (!Model)
		return;

	const QString ModelFileName = QFileInfo(QDir(lcGetProfileString(LC_PROFILE_PROJECTS_PATH)), QString("%1_Blender.ldr").arg(QFileInfo(Model->GetProperties().mFileName).completeBaseName())).absoluteFilePath();

	lcResult<void> ExportResult = lcGetActiveProject()->ExportMainModel(ModelFileName);

	if (!ExportResult)
	{
		QMessageBox::warning(this, windowTitle(), ExportResult.error());
		return;
	}

	ui->RenderProgress->setFormat("%p%");
	QApplication::processEvents();

	if (!QFileInfo(ModelFileName).isReadable())
		return;

	const QString BlenderPath = lcGetProfileString(LC_PROFILE_BLENDER_PATH);

#ifdef Q_OS_WIN
	if (lcIsBatchFile(BlenderPath))
	{
		QMessageBox::warning(this, windowTitle(), tr("'%1' is a batch file. Choose the Blender program itself in the settings.").arg(BlenderPath));
		return;
	}
#endif

	// Blender uses the extension of the file, but the folder and the name are ours.
	QString Extension = QFileInfo(mOutputFileName).suffix().toLower();

	if (!QImageWriter::supportedImageFormats().contains(Extension.toLatin1()))
		Extension = QLatin1String("png");

	mBlenderImageFileName = GetTemporaryFileName(QLatin1String("leocad-blender-render.") + Extension);
	QFile::remove(mBlenderImageFileName);

	QJsonObject Values;

	Values[QLatin1String("resolution_width")] = mWidth;
	Values[QLatin1String("resolution_height")] = mHeight;
	// Rounded, so that Python gets a whole number for a scale like 0.55.
	Values[QLatin1String("render_percentage")] = QString::number(mScale * 100).toDouble();
	Values[QLatin1String("model_file")] = QDir::toNativeSeparators(ModelFileName);
	Values[QLatin1String("image_file")] = QDir::toNativeSeparators(mDialogMode == lcRenderDialogMode::OpenInBlender ? ui->OutputEdit->text() : mBlenderImageFileName);
	Values[QLatin1String("search_additional_paths")] = true;
	Values[QLatin1String("cli_render")] = true;

	if (BlenderImportModule == QLatin1String("MM"))
		Values[QLatin1String("use_ldraw_import_mm")] = true;

	QStringList Arguments;

	if (mDialogMode == lcRenderDialogMode::OpenInBlender)
	{
		Values[QLatin1String("import_only")] = true;

		Arguments << QLatin1String("--window-geometry") << QLatin1String("200") << QLatin1String("100") << QLatin1String("1440") << QLatin1String("900");
	}
	else
		Arguments << QLatin1String("--background");

	if (QFileInfo::exists(DefaultBlendFile))
		Arguments << QDir::toNativeSeparators(DefaultBlendFile);

	Arguments << QLatin1String("--python-expr") << QLatin1String(gBlenderRenderCode);
	Arguments << QLatin1String("--") << lcGetAsciiJson(Values);

	mProcess = new lcRenderProcess(this);

	connect(mProcess, &QProcess::readyReadStandardOutput, this, &lcRenderDialog::ReadStdOut);

	const QString LDrawLibPath = QFileInfo(lcGetProfileString(LC_PROFILE_PARTS_LIBRARY)).absolutePath();
	QStringList SystemEnvironment = QProcess::systemEnvironment();
	SystemEnvironment.prepend("LDRAW_DIRECTORY=" + LDrawLibPath);

	mProcess->setEnvironment(SystemEnvironment);

	mProcess->setWorkingDirectory(QDir::toNativeSeparators(BlenderFolder));

	mProcess->setStandardErrorFile(GetStdErrFileName());

	if (mDialogMode == lcRenderDialogMode::OpenInBlender)
	{
		const QString LogFileName = GetStdOutFileName();

		QFile::remove(LogFileName);

#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
		mProcess->setStandardOutputFile(LogFileName);
		mProcess->setProgram(BlenderPath);
		mProcess->setArguments(Arguments);

		const bool Started = mProcess->startDetached();
#else
		const bool Started = QProcess::startDetached(BlenderPath, Arguments, mProcess->workingDirectory());
#endif

		CloseProcess();

		if (!Started)
		{
			QMessageBox::warning(this, windowTitle(), tr("Error starting Blender render process."));
			return;
		}

		if (mStdOutList.size())
			WriteStdOut();

		QFile Log(LogFileName);
		QElapsedTimer Timer;

		Timer.start();

		// Blender may write nothing at all.
		while (Timer.elapsed() < 3000 || (!Log.size() && Timer.elapsed() < 10000))
			QCoreApplication::processEvents(QEventLoop::AllEvents, 100);

		if (Log.size())
		{
			if (Log.open(QFile::ReadOnly | QFile::Text))
			{
				QByteArray Ba = Log.readAll();
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
				const bool Error = QString(Ba).contains(QRegularExpression("(?:\\w)*ERROR: ", QRegularExpression::CaseInsensitiveOption));
				const bool Warning = QString(Ba).contains(QRegularExpression("(?:\\w)*WARNING: ", QRegularExpression::CaseInsensitiveOption));
#else
				const bool Error = QString(Ba).contains(QRegExp("(?:\\w)*ERROR: ", Qt::CaseInsensitive));
				const bool Warning = QString(Ba).contains(QRegExp("(?:\\w)*WARNING: ", Qt::CaseInsensitive));
#endif
				if (Error || Warning)
				{
					QMessageBox::Icon Icon = QMessageBox::Warning;
					const QString Items = Error ? tr("errors%1").arg(Warning ? tr(" and warnings") : "") : Warning ? tr("warnings") : "";
					const QString Title = tr("Open in Blender Output");
					const QString Body = tr("Open in Blender encountered %1. See Show Details...").arg(Items);
					lcBlenderPreferences::ShowMessage(this, Body, Title, QString(), QString(Ba), 0, Icon);
				}
			}
		}

		close();
		return;
	}

	ui->RenderProgress->setRange(mBlendProgValue, mBlendProgMax);
	ui->RenderProgress->setValue(1);

	mProcess->start(BlenderPath, Arguments);

	if (mProcess->waitForStarted())
	{
		mRenderButton->setText(tr("Cancel"));
		ui->RenderProgress->setValue(ui->RenderProgress->minimum());
		QApplication::processEvents();
	}
	else
	{
		QMessageBox::warning(this, windowTitle(), tr("Error starting Blender render process."));
		CloseProcess();
	}
}

void lcRenderDialog::ReadStdOut()
{
	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		return;

	QString StdOut = QString(mProcess->readAllStandardOutput());
	mStdOutList.append(StdOut);

#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
	QRegularExpression RxRenderProgress;
	RxRenderProgress.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
#else
	QRegExp RxRenderProgress;
	RxRenderProgress.setCaseSensitivity(Qt::CaseInsensitive);
#endif
	int BlenderVersionNum = QString(lcGetProfileString(LC_PROFILE_BLENDER_VERSION).mid(1, 1)).toInt();
	bool BlenderVersion3OrGreater = BlenderVersionNum > 2;

	if (BlenderVersion3OrGreater)
		RxRenderProgress.setPattern("Sample (\\d+)\\/(\\d+)");
	else
		RxRenderProgress.setPattern("(\\d+)\\/(\\d+) Tiles");

#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
	QRegularExpressionMatch Match = RxRenderProgress.match(StdOut);
	if (Match.hasMatch())
	{
		mBlendProgValue = Match.captured(1).toInt();
		mBlendProgMax   = Match.captured(2).toInt();
		ui->RenderProgress->setMaximum(mBlendProgMax);
		ui->RenderProgress->setValue(mBlendProgValue);
	}
#else
	if (StdOut.contains(RxRenderProgress))
	{
		mBlendProgValue = RxRenderProgress.cap(1).toInt();
		mBlendProgMax   = RxRenderProgress.cap(2).toInt();
		ui->RenderProgress->setMaximum(mBlendProgMax);
		ui->RenderProgress->setValue(mBlendProgValue);
	}
#endif
}

QString lcRenderDialog::ReadStdErr(bool& HasError) const
{
	HasError = mDialogMode == lcRenderDialogMode::RenderBlender ? false : true;

	QFile File;
	QStringList ReturnLines;

	File.setFileName(GetStdErrFileName());

	if (!File.open(QFile::ReadOnly | QFile::Text))
	{
		const QString Message = tr("Failed to open log file: '%1':\n%2").arg(File.fileName(), File.errorString());
		return Message;
	}

	QTextStream In(&File);
	while (!In.atEnd())
	{
		QString Line = In.readLine(0);
		ReturnLines << Line.trimmed() + "<br>";

		if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		{
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
			if (Line.contains(QRegularExpression("^POV-Ray finished$", QRegularExpression::CaseInsensitiveOption)))
				HasError = false;
#else
			if (Line.contains(QRegExp("^POV-Ray finished$", Qt::CaseSensitive)))
				HasError = false;
#endif
		}
		else if (mDialogMode == lcRenderDialogMode::RenderBlender)
		{
			if (!HasError && !Line.isEmpty())
				HasError = true;
		}
	}

	return ReturnLines.join(" ");
}

void lcRenderDialog::WriteStdOut()
{
	QFile File(GetStdOutFileName());

	if (File.open(QFile::WriteOnly | QIODevice::Truncate | QFile::Text))
	{
		QTextStream Out(&File);

		for (const QString& Line : std::as_const(mStdOutList))
			Out << Line;

		File.close();

		mLogButton->setEnabled(true);
	}
}

void lcRenderDialog::Update()
{
	if (!mProcess)
		return;

	const bool ProcessFinished = mProcess->state() == QProcess::NotRunning;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
#if LC_POVRAY_MEMORY_MAPPED_FILE
		if (!mOutputBuffer)
		{
			mOutputFile.setFileName(GetStdOutFileName());

			if (!mOutputFile.open(QFile::ReadWrite))
			{
				if (ProcessFinished)
				{
					ShowResult();
					CloseProcess();
				}

				return;
			}

			mOutputBuffer = mOutputFile.map(0, mOutputFile.size());

			if (!mOutputBuffer)
			{
				mOutputFile.close();

				if (ProcessFinished)
				{
					ShowResult();
					CloseProcess();
				}

				return;
			}
		}

		struct lcSharedMemoryHeader
		{
			quint32 Version;
			quint32 Width;
			quint32 Height;
			quint32 PixelsWritten;
			quint32 PixelsRead;
		};

		lcSharedMemoryHeader* Header = (lcSharedMemoryHeader*)mOutputBuffer;

		if (Header->PixelsWritten == Header->PixelsRead && !ProcessFinished)
			return;

		int Width = Header->Width;
		int Height = Header->Height;
		int PixelsWritten = Header->PixelsWritten;

		if (!Header->PixelsRead)
			mImage = QImage(Width, Height, QImage::Format_ARGB32);

		quint8* Pixels = (quint8*)(Header + 1);

		for (int y = 0; y < Height; y++)
		{
			for (int x = 0; x < Width; x++)
			{
				mImage.setPixel(x, y, qRgba(Pixels[0], Pixels[1], Pixels[2], Pixels[3]));
				Pixels += 4;
			}
		}

		Header->PixelsRead = PixelsWritten;

		ui->RenderProgress->setMaximum(mImage.width() * mImage.height());
		ui->RenderProgress->setValue(int(Header->PixelsRead));

		if (PixelsWritten == Width * Height)
			ui->RenderProgress->setValue(ui->RenderProgress->maximum());

		ui->preview->SetImage(mImage.scaled(mPreviewWidth, mPreviewHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation));
#endif
	}

	if (ProcessFinished)
	{
#if LC_ENABLE_SYSTEM_POVRAY
		QByteArray Output = mProcess->readAllStandardOutput();
		mImage = QImage::fromData(Output);
#endif // LC_ENABLE_SYSTEM_POVRAY

		ShowResult();
		CloseProcess();
	}
}

void lcRenderDialog::ShowResult()
{
	bool Error;
	const QString StdErrLog = ReadStdErr(Error);

	if (mProcess->exitStatus() != QProcess::NormalExit || mProcess->exitCode() != 0 || Error)
	{
		ui->RenderProgress->setRange(0, 1);
		ui->RenderProgress->setValue(0);

		const QString Body  = tr("An error occurred while rendering.");
		lcBlenderPreferences::ShowMessage(this, Body, windowTitle(), QString(), StdErrLog, 0, QMessageBox::Warning);
		return;
	}
	else
	{
		ui->RenderProgress->setValue(ui->RenderProgress->maximum());
	}

	bool Success = false;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
		ui->preview->SetImage(mImage.scaled(mPreviewWidth, mPreviewHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation));

		if (!mOutputFileName.isEmpty())
		{
			QBuffer Buffer;
			Buffer.open(QIODevice::WriteOnly);

			QImageWriter Writer(&Buffer, QFileInfo(mOutputFileName).suffix().toLower().toLatin1());

			Success = Writer.write(mImage);

			if (!Success)
				QMessageBox::warning(this, windowTitle(), tr("Error writing to file '%1':\n%2").arg(mOutputFileName, Writer.errorString()));
			else if (!SaveOutputFile(Buffer.data()))
			{
				WriteStdOut();
				return;
			}
		}

	}
	else if (mDialogMode == lcRenderDialogMode::RenderBlender)
	{
		QFile File(mBlenderImageFileName);
		QByteArray Data;

		if (File.open(QIODevice::ReadOnly))
			Data = File.readAll();

		File.close();
		mImage = QImageReader(mBlenderImageFileName).read();
		Success = !mImage.isNull() && !mOutputFileName.isEmpty();

		if (!mImage.isNull())
		{
			setMinimumSize(100, 100);
			mImage = mImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);

			mPreviewWidth  = mImage.width();
			mPreviewHeight = mImage.height();

			ui->preview->SetImage(mImage.scaled(mPreviewWidth, mPreviewHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation));
		}

		if (Success && !SaveOutputFile(Data))
		{
			WriteStdOut();
			return;
		}
	}

	if (!Success)
		QMessageBox::warning(this, windowTitle(), tr("Render failed."));

	WriteStdOut();
}

void lcRenderDialog::OutputBrowseButtonClicked()
{
	const QString Result = lcGetSaveFileName(this, tr("Select Output File"), ui->OutputEdit->text(), tr("Supported Image Files (*.bmp *.png *.jpg);;BMP Files (*.bmp);;PNG Files (*.png);;JPEG Files (*.jpg);;All Files (*.*)"), QLatin1String("png"));

	if (!Result.isEmpty())
	{
		ui->OutputEdit->setText(QDir::toNativeSeparators(Result));

		// The dialog has asked already.
		if (QFileInfo::exists(Result))
			mReplaceFileName = ui->OutputEdit->text();
	}
}

void lcRenderDialog::SettingsButtonClicked()
{
	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
		QDialog Dialog(this);

		Dialog.setWindowTitle(tr("POV-Ray Settings"));
		Dialog.setWhatsThis(tr("<p><b>POV-Ray Settings</b></p><p>Set the output image dimensions and rendering quality. Width and height are in pixels, from 1 to 32768. Larger images and higher quality can take longer to render.</p><p>Choose OK to save these settings for subsequent renders, or Cancel to keep the previous settings. This dialog does not start rendering.</p>"));

		QFormLayout* Layout = new QFormLayout(&Dialog);

		QLineEdit* WidthEdit = new QLineEdit(&Dialog);
		Layout->addRow(tr("Width:"), WidthEdit);

		WidthEdit->setValidator(new QIntValidator(1, LC_MAX_IMAGE_DIMENSION, WidthEdit));
		WidthEdit->setText(lcFormatIntegerLocalized(mWidth, WidthEdit->validator()->locale()));
		WidthEdit->setToolTip(tr("Set the rendered image width in pixels (1 to 32768)."));

		QLineEdit* HeightEdit = new QLineEdit(&Dialog);
		Layout->addRow(tr("Height:"), HeightEdit);

		HeightEdit->setValidator(new QIntValidator(1, LC_MAX_IMAGE_DIMENSION, HeightEdit));
		HeightEdit->setText(lcFormatIntegerLocalized(mHeight, HeightEdit->validator()->locale()));
		HeightEdit->setToolTip(tr("Set the rendered image height in pixels (1 to 32768)."));

		QComboBox* QualityComboBox = new QComboBox(&Dialog);
		Layout->addRow(tr("Quality:"), QualityComboBox);

		QualityComboBox->addItems({ tr("Low"), tr("Medium"), tr("High") });
		QualityComboBox->setCurrentIndex(static_cast<int>(mQuality));
		QualityComboBox->setToolTip(tr("Choose the rendering quality; higher quality can take longer."));
		QualityComboBox->setWhatsThis(tr("<p><b>Rendering Quality</b></p><p>Low uses POV-Ray's default quality without additional antialiasing options. Medium uses quality level 5 with antialiasing. High uses quality level 11 with additional antialiasing settings.</p>"));

		for (QWidget* Control : { static_cast<QWidget*>(WidthEdit), static_cast<QWidget*>(HeightEdit), static_cast<QWidget*>(QualityComboBox) })
		{
			QLabel* Label = qobject_cast<QLabel*>(Layout->labelForField(Control));
			Label->setBuddy(Control);
			Label->setToolTip(Control->toolTip());
			if (Control->whatsThis().isEmpty())
				Control->setWhatsThis(Control->toolTip());
			Label->setWhatsThis(Control->whatsThis());
		}

		QDialogButtonBox* ButtonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Help, Qt::Horizontal, &Dialog);
		Layout->addRow(ButtonBox);
		lcSetupDialogHelp(&Dialog, ButtonBox);

		QObject::connect(ButtonBox, &QDialogButtonBox::rejected, &Dialog, &QDialog::reject);
		int Width = mWidth;
		int Height = mHeight;

		QObject::connect(ButtonBox, &QDialogButtonBox::accepted, &Dialog, [&Dialog, WidthEdit, HeightEdit, &Width, &Height]()
		{
			bool WidthOk, HeightOk;
			const int NewWidth = WidthEdit->validator()->locale().toInt(WidthEdit->text(), &WidthOk);
			const int NewHeight = HeightEdit->validator()->locale().toInt(HeightEdit->text(), &HeightOk);

			if (!WidthOk || !WidthEdit->hasAcceptableInput())
			{
				QMessageBox::information(&Dialog, Dialog.windowTitle(), tr("Please enter a width between 1 and %1 pixels.").arg(QString::number(LC_MAX_IMAGE_DIMENSION)));
				WidthEdit->setFocus();
				return;
			}

			if (!HeightOk || !HeightEdit->hasAcceptableInput())
			{
				QMessageBox::information(&Dialog, Dialog.windowTitle(), tr("Please enter a height between 1 and %1 pixels.").arg(QString::number(LC_MAX_IMAGE_DIMENSION)));
				HeightEdit->setFocus();
				return;
			}

			Width = NewWidth;
			Height = NewHeight;
			Dialog.accept();
		});

		if (Dialog.exec() != QDialog::Accepted)
			return;

		mWidth = Width;
		mHeight = Height;
		mQuality = static_cast<lcPOVRayRenderQuality>(QualityComboBox->currentIndex());

		lcSetProfileInt(LC_PROFILE_RENDER_WIDTH, mWidth);
		lcSetProfileInt(LC_PROFILE_RENDER_HEIGHT, mHeight);
		lcSetProfileRenderQuality(mQuality);
	}
	else
	{
		lcBlenderPreferencesDialog::GetBlenderPreferences(mWidth, mHeight, mScale, this);

		if (lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE).isEmpty())
			mRenderButton->setToolTip(tr("Blender not configured. Use Settings to configure."));
		else
			mRenderButton->setToolTip(mDialogMode == lcRenderDialogMode::OpenInBlender ? tr("Import the main model and open it in Blender.") : tr("Render the main model with Blender."));
	}
}

void lcRenderDialog::LogButtonClicked()
{
	QFileInfo FileInfo;
	QString Message ;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
		FileInfo.setFile(GetStdErrFileName());
		Message = tr("POV-Ray standard error file not found: '%1'.").arg(FileInfo.absoluteFilePath());
	}
	else
	{
		FileInfo.setFile(GetStdOutFileName());
		Message = tr("Blender standard output file not found: '%1'.").arg(FileInfo.absoluteFilePath());
	}

	if (!FileInfo.exists())
	{
		QMessageBox::warning(this, tr("Render Log"), Message);
		return;
	}

	QFile File(FileInfo.absoluteFilePath());

	if (!File.open(QFile::ReadOnly | QFile::Text))
	{
		QMessageBox::warning(this, tr("Render Log"), tr("Error opening log file '%1':\n%2.").arg(FileInfo.absoluteFilePath(), File.errorString()));
		return;
	}

	QString Text = File.readAll();
	File.close();

	QDialog Dialog(this);

	Dialog.setWindowTitle(tr("Render Log"));
	Dialog.setWhatsThis(tr("<p><b>Render Log</b></p><p>Read the renderer output to investigate warnings or a failed render. Select text and copy it with the standard keyboard shortcut when reporting a problem. Close returns to the Render dialog.</p>"));
	Dialog.resize(800, 600);

	QVBoxLayout* Layout = new QVBoxLayout(&Dialog);

	QTextBrowser* TextBrowser = new QTextBrowser(&Dialog);
	Layout->addWidget(TextBrowser);
	TextBrowser->setAccessibleName(tr("Renderer Output"));
	TextBrowser->setToolTip(tr("Read and copy renderer output and diagnostic messages."));

	TextBrowser->setText(Text);

	QDialogButtonBox* ButtonBox = new QDialogButtonBox(QDialogButtonBox::Close | QDialogButtonBox::Help, Qt::Horizontal, &Dialog);
	Layout->addWidget(ButtonBox);
	lcSetupDialogHelp(&Dialog, ButtonBox);

	QObject::connect(ButtonBox, &QDialogButtonBox::rejected, &Dialog, &QDialog::reject);
	QObject::connect(ButtonBox, &QDialogButtonBox::accepted, &Dialog, &QDialog::accept);

	Dialog.exec();
}

lcRenderProcess::~lcRenderProcess()
{
	if (state() == QProcess::Running || state() == QProcess::Starting)
	{
		terminate();
		waitForFinished();
	}
}

#endif // !LC_DISABLE_RENDER_DIALOG
