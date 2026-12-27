#include "lc_global.h"
#include "lc_renderdialog.h"
#include "ui_lc_renderdialog.h"
#include "project.h"
#include "lc_application.h"
#include "lc_profile.h"
#include "lc_blenderpreferences.h"
#include "lc_model.h"
#include "lc_qutils.h"
#include "camera.h"
#include "lc_view.h"
#include "lc_mainwindow.h"
#include "lc_library.h"
#include "lc_eyesightsettings.h"

#if !LC_DISABLE_RENDER_DIALOG

#if !LC_ENABLE_SYSTEM_POVRAY
#define LC_POVRAY_MEMORY_MAPPED_FILE 1
#endif // !LC_ENABLE_SYSTEM_POVRAY

struct lcSharedMemoryHeader
{
	quint32 Version;
	quint32 Width;
	quint32 Height;
	quint32 PixelsWritten;
	quint32 PixelsRead;
};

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
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		setWindowTitle(tr("eyesight-ng Image Render"));

		setWhatsThis(tr("<p><b>eyesight-ng Image Render</b></p><p>Render the main model at its last building step with eyesight-ng, a path tracer based on Cycles. The image is rendered from the current view or a camera of the model, with the lights of the model. eyesight-ng is a separate program: configure its executable through Settings, choose an output image, then select Render.</p><p>The preview shows the image while it is being rendered. View Log shows diagnostic output when available.</p>"));
		mSettingsButton->setToolTip(tr("Set the image, the scene around the model and the eyesight-ng renderer."));
		mSettingsButton->setWhatsThis(tr("<p><b>eyesight-ng Settings</b></p><p>Set the image size, quality and background, the environment and sun around the model, the stud logo, and the eyesight-ng executable, LDraw library and device. Scene templates save the image and scene settings under a name.</p>"));

		UpdateEyesightRenderButton();
	}
	else
	{
		setWindowTitle(mDialogMode == lcRenderDialogMode::OpenInBlender ? tr("Blender LDraw Import") : tr("Blender Image Render"));
		setWhatsThis(tr("<p><b>Blender Image Render</b></p><p>Render the main model with the Blender LDraw add-on at its last building step. Configure Blender and its add-on through Settings, choose an output image, then select Render.</p><p>The preview is scaled to fit the dialog. View Log shows diagnostic output when available.</p>"));
		mSettingsButton->setWhatsThis(tr("<p><b>Blender Settings</b></p><p>Configure the Blender executable, LDraw import modules, library paths, and render settings. Blender and an import module must be configured before rendering or opening the model.</p>"));

		bool BlenderConfigured = !lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE).isEmpty();

		QStringList const& DataPathList = QStandardPaths::standardLocations(QStandardPaths::AppLocalDataLocation);
		if (!QDir(QString("%1/Blender/addons/%2").arg(DataPathList.first(), LC_BLENDER_ADDON_RENDER_FOLDER)).isReadable())
		{
			BlenderConfigured = false;
			lcSetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE, QString());
		}

		mRenderButton->setToolTip(BlenderConfigured ? tr("Render the main model with Blender.") : tr("Blender not configured. Use Settings to configure."));
		mRenderButton->setEnabled(BlenderConfigured);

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
			ui->CameraLabel->hide();
			ui->CameraComboBox->hide();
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

	if (mDialogMode != lcRenderDialogMode::OpenInBlender)
		PopulateCameras();

	connect(&mUpdateTimer, &QTimer::timeout, this, &lcRenderDialog::Update);

	mUpdateTimer.start(500);
}

lcRenderDialog::~lcRenderDialog()
{
	if (mProcess)
		CloseProcess();

	delete ui;
}

QString lcRenderDialog::GetStdOutFileName() const
{
	QString LogFile = mDialogMode == lcRenderDialogMode::RenderPOVRay ? QLatin1String("leocad-povray-render.out") : mDialogMode == lcRenderDialogMode::RenderEyesight ? QLatin1String("leocad-eyesight-render.out") : QLatin1String("leocad-blender-render.out");

	const QString Directory = mDialogMode == lcRenderDialogMode::OpenInBlender ? QDir::tempPath() : mRenderDirectory.path();
	return QDir(Directory).absoluteFilePath(LogFile);
}

QString lcRenderDialog::GetStdErrFileName() const
{
	QString LogFile = mDialogMode == lcRenderDialogMode::RenderPOVRay ? QLatin1String("leocad-povray-render.err") : mDialogMode == lcRenderDialogMode::RenderEyesight ? QLatin1String("leocad-eyesight-render.err") : QLatin1String("leocad-blender-render.err");

	const QString Directory = mDialogMode == lcRenderDialogMode::OpenInBlender ? QDir::tempPath() : mRenderDirectory.path();
	return QDir(Directory).absoluteFilePath(LogFile);
}

QString lcRenderDialog::GetPOVFileName() const
{
	return mRenderDirectory.filePath(QLatin1String("leocad-render.pov"));
}

QString lcRenderDialog::GetEyesightModelFileName() const
{
	return mRenderDirectory.filePath(QLatin1String("leocad-eyesight-render.ldr"));
}

QString lcRenderDialog::GetEyesightImageFileName() const
{
	return mRenderDirectory.filePath(QLatin1String("leocad-eyesight-render.png"));
}

QString lcRenderDialog::GetEyesightPreviewFileName() const
{
	return mRenderDirectory.filePath(QLatin1String("leocad-eyesight-render.preview"));
}

QString lcRenderDialog::GetEyesightLDrawPath() const
{
	const QString LDrawPath = lcGetProfileString(LC_PROFILE_EYESIGHT_LDRAW_PATH);

	return LDrawPath.isEmpty() ? GetEyesightDefaultLDrawPath() : LDrawPath;
}

QString lcRenderDialog::GetEyesightDefaultLDrawPath() const
{
	// Use the parts library LeoCAD loaded: a folder or an archive such as complete.zip, eyesight-ng reads both
	// (with complete.zip it also finds an ldrawunf.zip next to it). Empty for the built-in library.
	return lcGetPiecesLibrary()->GetLibraryPath();
}

void lcRenderDialog::UpdateEyesightRenderButton()
{
	const bool EyesightConfigured = QFileInfo(lcEyesightSettings::Load().ExecutablePath).isExecutable();

	mRenderButton->setEnabled(EyesightConfigured);
	mRenderButton->setToolTip(EyesightConfigured ? tr("Render the main model with eyesight-ng.") : tr("eyesight-ng not configured. Use Settings to configure."));
}

void lcRenderDialog::CloseProcess()
{
	delete mProcess;
	mProcess = nullptr;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
	{
#if LC_POVRAY_MEMORY_MAPPED_FILE
		if (mOutputBuffer)
		{
			mOutputFile.unmap((uchar*)mOutputBuffer);
			mOutputBuffer = nullptr;
		}
		mOutputFile.close();

		QFile::remove(GetStdOutFileName());
#endif

		QFile::remove(GetPOVFileName());
	}
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		ResetEyesightRun();

		QFile::remove(GetEyesightModelFileName());
	}

	if (!mBlenderRenderModel.isEmpty())
	{
		QFile::remove(mBlenderRenderModel);
		mBlenderRenderModel.clear();
	}
}

void lcRenderDialog::FinishRender()
{
	CloseProcess();
	mRenderCameras.clear();
	mRenderOutputFiles.clear();

	if (mDialogMode != lcRenderDialogMode::OpenInBlender)
	{
		mRenderButton->setText(tr("Render"));
		mSettingsButton->setEnabled(true);
		ui->CameraComboBox->setEnabled(ui->CameraComboBox->count() > 1);
		ui->OutputEdit->setEnabled(true);
		ui->OutputBrowseButton->setEnabled(true);
		ui->RenderProgress->setFormat("%p%");
	}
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

	FinishRender();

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

	mLogButton->setEnabled(false);
	mStdOutList.clear();
	mStdErrList.clear();

	mPreviewWidth  = ui->preview->width();
	mPreviewHeight = ui->preview->height();

	mRenderTime.start();

	if (mDialogMode == lcRenderDialogMode::OpenInBlender)
	{
		RenderBlender(nullptr);
		return;
	}

	if (!mRenderDirectory.isValid())
	{
		QMessageBox::warning(this, windowTitle(), tr("Could not create temporary files for rendering."));
		return;
	}

	const lcModel* Model = lcGetActiveProject()->GetMainModel();
	const lcView* ActiveView = gMainWindow->GetActiveView();

	if (!Model || !ActiveView)
		return;

	const int Selected = ui->CameraComboBox->currentIndex();
	const std::vector<std::unique_ptr<lcCamera>>& Cameras = Model->GetCameras();
	const int CameraCount = static_cast<int>(Cameras.size());

	if (Selected > 0 && CameraCount > 0)
	{
		const bool AllCameras = Selected == CameraCount + 1;
		const lcStep Step = Model->GetLastStep();

		for (int CameraIndex = 0; CameraIndex < CameraCount; CameraIndex++)
		{
			if (!AllCameras && CameraIndex != Selected - 1)
				continue;

			const lcCamera* Camera = Cameras[CameraIndex].get();
			std::unique_ptr<lcCamera> Snapshot = std::make_unique<lcCamera>(true);
			Snapshot->CopyPosition(Camera);
			Snapshot->SetName(Camera->GetName());
			Snapshot->RemoveKeyFrames();
			Snapshot->SetViewpoint(Camera->mPosition.GetValue(Step), Camera->mTargetPosition.GetValue(Step), Camera->mUpVector.GetValue(Step));
			mRenderCameras.push_back(std::move(Snapshot));
		}
	}
	else
	{
		std::unique_ptr<lcCamera> Snapshot = std::make_unique<lcCamera>(true);
		ActiveView->CopyCameraPosition(Snapshot.get());
		Snapshot->SetName(ActiveView->GetCamera()->GetName());
		mRenderCameras.push_back(std::move(Snapshot));
	}

	if (mRenderCameras.empty())
	{
		PopulateCameras();
		return;
	}

	const QString Output = ui->OutputEdit->text();
	const QFileInfo OutputInfo(Output);
	const QString BaseName = OutputInfo.completeBaseName();
	const QString Extension = OutputInfo.suffix().isEmpty() ? QString() : QLatin1Char('.') + OutputInfo.suffix();
	const int RenderCount = static_cast<int>(mRenderCameras.size());
	const int NumberWidth = qMax(2, static_cast<int>(QString::number(RenderCount).size()));

	for (int RenderIndex = 0; RenderIndex < RenderCount; RenderIndex++)
	{
		if (RenderCount > 1 && !Output.isEmpty())
		{
			const QString Number = QString::number(RenderIndex + 1).rightJustified(NumberWidth, QLatin1Char('0'));
			mRenderOutputFiles.append(OutputInfo.dir().filePath(BaseName + QLatin1Char('-') + Number + Extension));
		}
		else
			mRenderOutputFiles.append(Output);
	}

	if (RenderCount > 1 && mDialogMode != lcRenderDialogMode::RenderBlender)
	{
		QStringList ExistingFiles;

		for (const QString& FileName : std::as_const(mRenderOutputFiles))
		{
			const QFileInfo File(FileName);

			if (File.exists() || File.isSymLink())
				ExistingFiles.append(QDir::toNativeSeparators(FileName));
		}

		if (!ExistingFiles.isEmpty())
		{
			QMessageBox Question(QMessageBox::Warning, windowTitle(), tr("Some camera images already exist. Replace them?"), QMessageBox::Yes | QMessageBox::No, this);
			Question.setDetailedText(ExistingFiles.join(QLatin1Char('\n')));
			Question.setDefaultButton(QMessageBox::No);

			if (Question.exec() != QMessageBox::Yes)
			{
				FinishRender();
				return;
			}
		}
	}

	mRenderCameraIndex = 0;
	mSettingsButton->setEnabled(false);
	ui->CameraComboBox->setEnabled(false);
	ui->OutputEdit->setEnabled(false);
	ui->OutputBrowseButton->setEnabled(false);
	StartRenderCamera();
}

void lcRenderDialog::StartRenderCamera()
{
	const lcCamera& Camera = *mRenderCameras[mRenderCameraIndex];

	ui->RenderProgress->setRange(0, 1);
	ui->RenderProgress->setValue(0);
	ui->preview->SetImage(QImage());
	mImage = QImage();

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		RenderPOVRay(&Camera);
	else
	{
		// Give the exported camera an unambiguous name for the LDraw importers.
		lcCamera RenderCamera(true);
		RenderCamera.CopyPosition(&Camera);
		RenderCamera.SetName(QLatin1String("LeoCAD-") + QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex()));

		if (mDialogMode == lcRenderDialogMode::RenderEyesight)
			RenderEyesight(RenderCamera);
		else
			RenderBlender(&RenderCamera);
	}

	if (!mProcess)
		FinishRender();
	else if (mRenderCameras.size() > 1)
		ui->RenderProgress->setFormat(tr("Camera %1/%2 (%3): %p%").arg(QString::number(mRenderCameraIndex + 1), QString::number(mRenderCameras.size()), Camera.GetName()));
}

void lcRenderDialog::reject()
{
	if (PromptCancel())
		QDialog::reject();
}

void lcRenderDialog::RenderPOVRay(const lcCamera* Camera)
{
	QString FileName = GetPOVFileName();

	ui->preview->SetImage(QImage());
	ui->RenderProgress->setValue(ui->RenderProgress->minimum());
	ui->RenderProgress->setFormat(tr("Exporting Model"));

	QApplication::setOverrideCursor(Qt::WaitCursor);

	lcResult<void> ExportResult = lcGetActiveProject()->ExportPOVRay(FileName, Camera);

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

	QString POVRayPath;

#if LC_ENABLE_SYSTEM_POVRAY
	POVRayPath = lcGetProfileString(LC_PROFILE_POVRAY_PATH);
	Arguments.append("+FN");
	Arguments.append("-D");
#elif defined(Q_OS_WIN)
	POVRayPath = QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1String("/povconsole32-sse2.exe"));
#elif defined(Q_OS_MACOS)
	POVRayPath = QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1String("/povray"));
#endif // LC_ENABLE_SYSTEM_POVRAY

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

bool lcRenderDialog::PrepareBlenderRenderPreferences(const QString& ConfigFile, const QString& PreferencesFile, const QString& ImportModule)
{
	QFile::remove(PreferencesFile);

	if (!QFile::copy(ConfigFile, PreferencesFile))
	{
		QMessageBox::warning(this, windowTitle(), tr("Could not copy the Blender render preferences."));
		return false;
	}

	QSettings Preferences(PreferencesFile, QSettings::IniFormat);
	Preferences.beginGroup(ImportModule == QLatin1String("MM") ? QLatin1String("ImportLDrawMM") : QLatin1String("ImportLDraw"));
	mBlenderOverwriteImages = Preferences.value(QLatin1String("overwriteimage"), true).toBool();

	// Both importers render from the first imported camera when these options are enabled.
	Preferences.setValue(QLatin1String("importcameras"), QStringLiteral("True"));
	Preferences.setValue(QLatin1String("positioncamera"), QStringLiteral("True"));
	Preferences.endGroup();
	Preferences.sync();

	if (Preferences.status() != QSettings::NoError)
	{
		QMessageBox::warning(this, windowTitle(), tr("Could not set the camera in the Blender render preferences."));
		return false;
	}

	if (!mBlenderOverwriteImages)
	{
		for (const QString& FileName : std::as_const(mRenderOutputFiles))
		{
			const QFileInfo Output(FileName);

			if (Output.exists() || Output.isSymLink())
			{
				WarnBlenderOutputExists(FileName);
				return false;
			}
		}
	}

	return true;
}

void lcRenderDialog::RenderBlender(const lcCamera* Camera)
{
	const QString BlenderImportModule = lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE);
	QString BlenderLDrawConfigFile = lcGetProfileString(LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH);

	if (!QFileInfo(BlenderLDrawConfigFile).isReadable() && !BlenderImportModule.isEmpty())
	{
		lcBlenderPreferences::SaveSettings();
		BlenderLDrawConfigFile = lcGetProfileString(LC_PROFILE_BLENDER_LDRAW_CONFIG_PATH);
	}

	QString PreferencesFile;

	if (Camera)
	{
		PreferencesFile = mRenderDirectory.filePath(QLatin1String("blender-render.ini"));

		if (mRenderCameraIndex == 0 && !PrepareBlenderRenderPreferences(BlenderLDrawConfigFile, PreferencesFile, BlenderImportModule))
			return;
	}

	ui->RenderProgress->setFormat(tr("Saving Blender Model"));

	const QStringList DataPathList = QStandardPaths::standardLocations(QStandardPaths::AppLocalDataLocation);
	mDataPath = DataPathList.first();
	const QString DefaultBlendFile = QString("%1/blender/config/%2").arg(mDataPath, LC_BLENDER_ADDON_BLEND_FILE);

	lcModel* Model = lcGetActiveProject()->GetMainModel();
	if (!Model)
		return;

	const QDir ProjectDirectory(lcGetProfileString(LC_PROFILE_PROJECTS_PATH));
	const QString ModelBaseName = QFileInfo(Model->GetProperties().mFileName).completeBaseName();
	QString ModelFileName = ProjectDirectory.absoluteFilePath(ModelBaseName + QLatin1String("_Blender.ldr"));

	if (Camera)
	{
		QTemporaryFile ModelFile(ProjectDirectory.absoluteFilePath(QLatin1String("leocad-blender-XXXXXX.ldr")));

		if (!ModelFile.open())
		{
			QMessageBox::warning(this, windowTitle(), tr("Could not create a temporary Blender model in '%1'.").arg(ProjectDirectory.absolutePath()));
			return;
		}

		ModelFileName = ModelFile.fileName();
		mBlenderRenderModel = ModelFileName;
		ModelFile.setAutoRemove(false);
	}

	lcResult<void> ExportResult = lcGetActiveProject()->ExportMainModel(ModelFileName, Camera);

	if (!ExportResult)
	{
		QMessageBox::warning(this, windowTitle(), ExportResult.error());
		return;
	}

	ui->RenderProgress->setFormat("%p%");

	if (!QFileInfo(ModelFileName).isReadable())
		return;

	if (Camera)
	{
		auto PythonString = [](const QString& Value)
		{
			const QByteArray Literal = QJsonDocument(QJsonArray{Value}).toJson(QJsonDocument::Compact);
			return QString::fromUtf8(Literal.mid(1, Literal.size() - 2));
		};

		const QString ImageFile = mRenderDirectory.filePath(QLatin1String("leocad-blender-render.png"));
		QFile::remove(ImageFile);

		const QString Expression = QStringLiteral("import bpy; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT', "
			"resolution_width=%1, resolution_height=%2, render_percentage=%3, model_file=%4, image_file=%5, "
			"preferences_file=%6, use_ldraw_import_mm=%7, search_additional_paths=True, cli_render=True)")
			.arg(QString::number(mWidth), QString::number(mHeight), QString::number(mScale * 100), PythonString(ModelFileName),
			     PythonString(ImageFile), PythonString(PreferencesFile),
			     BlenderImportModule == QLatin1String("MM") ? QStringLiteral("True") : QStringLiteral("False"));

		QStringList Arguments{QStringLiteral("--background")};

		if (QFileInfo::exists(DefaultBlendFile))
			Arguments << DefaultBlendFile;

		Arguments << QStringLiteral("--python-exit-code") << QStringLiteral("1") << QStringLiteral("--python-expr") << Expression;

		mProcess = new lcRenderProcess(this);
		connect(mProcess, &QProcess::readyReadStandardOutput, this, &lcRenderDialog::ReadStdOut);
		QProcessEnvironment Environment = QProcessEnvironment::systemEnvironment();
		Environment.insert(QStringLiteral("LDRAW_DIRECTORY"), QFileInfo(lcGetProfileString(LC_PROFILE_PARTS_LIBRARY)).absolutePath());
		mProcess->setProcessEnvironment(Environment);
		mProcess->setWorkingDirectory(QDir(mDataPath).filePath(QLatin1String("blender")));
		mProcess->setStandardErrorFile(GetStdErrFileName(), mRenderCameraIndex > 0 ? QIODevice::Append : QIODevice::Truncate);
		mProcess->start(lcGetProfileString(LC_PROFILE_BLENDER_PATH), Arguments);

		if (mProcess->waitForStarted())
			mRenderButton->setText(tr("Cancel"));
		else
		{
			QMessageBox::warning(this, windowTitle(), tr("Error starting Blender render process."));
			CloseProcess();
		}

		return;
	}

	QStringList Arguments;
	QString PythonExpression = QString("\"import bpy; bpy.ops.render_scene.lpub3d_render_ldraw("
	                                     "'EXEC_DEFAULT', resolution_width=%1, resolution_height=%2, "
	                                     "render_percentage=%3, model_file=r'%4', image_file=r'%5'")
	                            .arg(mWidth).arg(mHeight).arg(mScale * 100)
	                            .arg(QDir::toNativeSeparators(ModelFileName).replace("\\", "\\\\"),
	                                 QDir::toNativeSeparators(ui->OutputEdit->text()).replace("\\", "\\\\"));

	if (BlenderImportModule == QLatin1String("MM"))
		PythonExpression.append(", use_ldraw_import_mm=True");

	PythonExpression.append(", search_additional_paths=True, import_only=True, cli_render=True)\"");

	Arguments << QLatin1String("--window-geometry");
	Arguments << QLatin1String("200 100 1440 900");
	if (QFileInfo::exists(DefaultBlendFile))
		Arguments << QDir::toNativeSeparators(DefaultBlendFile);
	Arguments << QString("--python-expr");
	Arguments << PythonExpression;

	QString ScriptName, ScriptCommand, ShellProgram;

#ifdef Q_OS_WIN
	ScriptName =  QLatin1String("render_ldraw_model.bat");
#else
	ScriptName =  QLatin1String("render_ldraw_model.sh");
#endif
	ScriptCommand = QString("\"%1\" %2").arg(lcGetProfileString(LC_PROFILE_BLENDER_PATH), Arguments.join(" "));

	ScriptCommand.append(QString(" > %1").arg(QDir::toNativeSeparators(GetStdOutFileName())));

	const QLatin1String LineEnding("\r\n");

	QFile ScriptFile(QString("%1/%2").arg(QDir::tempPath(), ScriptName));
	if (ScriptFile.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		QTextStream Stream(&ScriptFile);
#ifdef Q_OS_WIN
		Stream << QLatin1String("@ECHO OFF &SETLOCAL") << LineEnding;
#else
		Stream << QLatin1String("#!/bin/bash") << LineEnding;
#endif
		Stream << ScriptCommand << LineEnding;
		ScriptFile.close();
	}
	else
	{
		QMessageBox::warning(this, windowTitle(), tr("Cannot write Blender render script file '%1':\n%2.").arg(ScriptFile.fileName(), ScriptFile.errorString()));

		return;
	}

	QThread::sleep(2);

#ifdef Q_OS_WIN
	ShellProgram = QLatin1String(LC_WINDOWS_SHELL);
#else
	ShellProgram = QLatin1String(LC_UNIX_SHELL);
#endif

	mProcess = new lcRenderProcess(this);

	connect(mProcess, &QProcess::readyReadStandardOutput, this, &lcRenderDialog::ReadStdOut);

	const QString LDrawLibPath = QFileInfo(lcGetProfileString(LC_PROFILE_PARTS_LIBRARY)).absolutePath();
	QStringList SystemEnvironment = QProcess::systemEnvironment();
	SystemEnvironment.prepend("LDRAW_DIRECTORY=" + LDrawLibPath);

	mProcess->setEnvironment(SystemEnvironment);

	mProcess->setWorkingDirectory(QDir::toNativeSeparators(QString("%1/blender").arg(mDataPath)));

	mProcess->setStandardErrorFile(GetStdErrFileName());

	QFileInfo Info(GetStdOutFileName());
	if (Info.exists())
		QFile::remove(Info.absoluteFilePath());
#ifdef Q_OS_WIN
	mProcess->startDetached(ShellProgram, QStringList() << "/C" << ScriptFile.fileName());
#else
	mProcess->startDetached(ShellProgram, QStringList() << ScriptFile.fileName());
#endif
	if (mProcess)
	{
		mProcess->kill();
		CloseProcess();
		if (mStdOutList.size())
			WriteStdOut();
		if (Info.exists())
		{
			QFile Log(Info.absoluteFilePath());
			QTime Wait = QTime::currentTime().addSecs(3);
			while (!Log.size() || QTime::currentTime() < Wait)
				QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
			if (Log.size()) {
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
		}
		close();
		return;
	}
}

void lcRenderDialog::RenderEyesight(const lcCamera& Camera)
{
	const QString EyesightPath = lcEyesightSettings::Load().ExecutablePath;

	if (!QFileInfo(EyesightPath).isExecutable())
	{
		QMessageBox MessageBox(QMessageBox::Warning, windowTitle(), tr("<p>eyesight-ng executable not found: '%1'.</p><p>eyesight-ng is a separate program; <a href=\"%2\">download it</a> and choose its executable in Settings.</p>").arg(QDir::toNativeSeparators(EyesightPath).toHtmlEscaped(), lcEyesightSettings::GetDownloadUrl()), QMessageBox::Ok, this);
		MessageBox.setTextFormat(Qt::RichText);
		MessageBox.setTextInteractionFlags(Qt::TextBrowserInteraction);
		MessageBox.exec();
		return;
	}

	if (GetEyesightLDrawPath().isEmpty() && qEnvironmentVariableIsEmpty("LDRAWDIR"))
	{
		QMessageBox::warning(this, windowTitle(), tr("eyesight-ng needs an LDraw library, but LeoCAD uses its built-in parts library.\nUse Settings to choose an LDraw library folder or zip file."));
		return;
	}

	if (lcGetProfileString(LC_PROFILE_EYESIGHT_ENVIRONMENT) == QLatin1String("custom"))
	{
		const QString EnvironmentMap = lcGetProfileString(LC_PROFILE_EYESIGHT_ENVIRONMENT_MAP);

		if (!QFileInfo(EnvironmentMap).isReadable())
		{
			QMessageBox::warning(this, windowTitle(), tr("Environment image not found: '%1'.\nUse Settings to choose an HDR image.").arg(QDir::toNativeSeparators(EnvironmentMap)));
			return;
		}
	}

	const QString ModelFileName = GetEyesightModelFileName();

	ui->preview->SetImage(QImage());
	ui->RenderProgress->setRange(0, 1);
	ui->RenderProgress->setValue(0);
	ui->RenderProgress->setFormat(tr("Exporting Model"));

	QApplication::setOverrideCursor(Qt::WaitCursor);

	const QString ProjectsPath = lcGetProfileString(LC_PROFILE_PROJECTS_PATH);
	lcResult<void> ExportResult = lcGetActiveProject()->ExportMainModel(ModelFileName, &Camera);
	lcSetProfileString(LC_PROFILE_PROJECTS_PATH, ProjectsPath);

	QGuiApplication::restoreOverrideCursor();

	ui->RenderProgress->setFormat("%p%");

	if (!ExportResult)
	{
		if (!ExportResult.error().isEmpty())
			QMessageBox::warning(this, windowTitle(), ExportResult.error());

		return;
	}

	const lcEyesightSettings Settings = lcEyesightSettings::Load();
	mWidth = Settings.Width;
	mHeight = Settings.Height;

	QStringList Arguments;
	Arguments << QLatin1String("--background");
	Arguments << QLatin1String("--sample-progress");
	Arguments << QLatin1String("--preview-file") << QDir::toNativeSeparators(GetEyesightPreviewFileName());
	Arguments << Settings.GetSceneArguments();

	const QString LDrawPath = GetEyesightLDrawPath();

	if (!LDrawPath.isEmpty())
		Arguments << QLatin1String("--ldraw-dir") << QDir::toNativeSeparators(LDrawPath);

	Arguments << QLatin1String("--ldrawfile") << QDir::toNativeSeparators(ModelFileName);
	Arguments << QLatin1String("--output") << QDir::toNativeSeparators(GetEyesightImageFileName());
	Arguments << QLatin1String("--camera") << Camera.GetName();

	lcRenderProcess* Process = new lcRenderProcess(this);

	connect(Process, &QProcess::readyReadStandardOutput, this, &lcRenderDialog::ReadStdOut);

	Process->setWorkingDirectory(QFileInfo(EyesightPath).absolutePath());
	Process->setStandardErrorFile(GetStdErrFileName(), mRenderCameraIndex > 0 ? QIODevice::Append : QIODevice::Truncate);
	Process->start(EyesightPath, Arguments);

	mImage = QImage(mWidth, mHeight, QImage::Format_ARGB32);
	mImage.fill(Qt::transparent);
	ui->preview->SetImage(mImage);

	if (Process->waitForStarted())
	{
		mProcess = Process;
		mRenderButton->setText(tr("Cancel"));
		mLogButton->setEnabled(true);
		ui->RenderProgress->setRange(0, Settings.GetSamples());
		ui->RenderProgress->setValue(0);
	}
	else
	{
		delete Process;
		QMessageBox::warning(this, windowTitle(), tr("Error starting eyesight-ng."));
		CloseProcess();
	}
}

void lcRenderDialog::ResetEyesightRun()
{
	if (mOutputBuffer)
	{
		mOutputFile.unmap((uchar*)mOutputBuffer);
		mOutputBuffer = nullptr;
	}

	mOutputFile.close();

	QFile::remove(GetEyesightPreviewFileName());
	QFile::remove(GetEyesightImageFileName());
}

void lcRenderDialog::PopulateCameras()
{
	while (ui->CameraComboBox->count() > 1)
		ui->CameraComboBox->removeItem(ui->CameraComboBox->count() - 1);

	ui->CameraComboBox->setCurrentIndex(0);

	const lcModel* Model = lcGetActiveProject()->GetMainModel();

	if (Model)
	{
		const std::vector<std::unique_ptr<lcCamera>>& Cameras = Model->GetCameras();

		for (const std::unique_ptr<lcCamera>& Camera : Cameras)
			ui->CameraComboBox->addItem(Camera->GetName());

		if (Cameras.size() > 1)
			ui->CameraComboBox->addItem(tr("All Cameras (%1)").arg(Cameras.size()));
	}

	ui->CameraComboBox->setEnabled(ui->CameraComboBox->count() > 1);
}

void lcRenderDialog::UpdateEyesightPreview()
{
	if (!mOutputBuffer)
	{
		mOutputFile.setFileName(GetEyesightPreviewFileName());

		if (!mOutputFile.open(QFile::ReadWrite))
			return;

		if (mOutputFile.size() < qint64(sizeof(lcSharedMemoryHeader)))
		{
			mOutputFile.close();
			return;
		}

		mOutputBuffer = mOutputFile.map(0, mOutputFile.size());

		if (!mOutputBuffer)
		{
			mOutputFile.close();
			return;
		}
	}

	lcSharedMemoryHeader* Header = (lcSharedMemoryHeader*)mOutputBuffer;
	const int Width = Header->Width;
	const int Height = Header->Height;

	if (Width <= 0 || Height <= 0 || mOutputFile.size() < qint64(sizeof(lcSharedMemoryHeader)) + qint64(Width) * Height * 4)
	{
		// The file is still being set up, map it again on the next update.
		mOutputFile.unmap((uchar*)mOutputBuffer);
		mOutputBuffer = nullptr;
		mOutputFile.close();
		return;
	}

	// eyesight-ng replaces the whole frame as samples come in, so the pixel counters do not tell
	// whether the image changed since the last update. Copy it whenever pixels were written.
	if (!Header->PixelsWritten)
		return;

	const uchar* Pixels = (const uchar*)(Header + 1);
	mImage = QImage(Pixels, Width, Height, Width * 4, QImage::Format_RGBA8888).convertToFormat(QImage::Format_ARGB32_Premultiplied);

	ui->preview->SetImage(mImage.scaled(mPreviewWidth, mPreviewHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void lcRenderDialog::ReadStdOut()
{
	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		return;

	QString StdOut = QString(mProcess->readAllStandardOutput());
	mStdOutList.append(StdOut);

	if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		QRegularExpressionMatchIterator MatchIterator = QRegularExpression("Sample (\\d+)\\/(\\d+)").globalMatch(StdOut);
		QRegularExpressionMatch Match;

		while (MatchIterator.hasNext())
			Match = MatchIterator.next();

		if (Match.hasMatch())
		{
			ui->RenderProgress->setMaximum(Match.captured(2).toInt());
			ui->RenderProgress->setValue(Match.captured(1).toInt());
		}

		return;
	}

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
		ui->RenderProgress->setMaximum(Match.captured(2).toInt());
		ui->RenderProgress->setValue(Match.captured(1).toInt());
	}
#else
	if (StdOut.contains(RxRenderProgress))
	{
		ui->RenderProgress->setMaximum(RxRenderProgress.cap(2).toInt());
		ui->RenderProgress->setValue(RxRenderProgress.cap(1).toInt());
	}
#endif
}

QString lcRenderDialog::ReadStdErr(bool& HasError) const
{
	HasError = mDialogMode == lcRenderDialogMode::RenderPOVRay;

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

void lcRenderDialog::UpdatePOVRayPreview(bool ProcessFinished)
{
#if LC_POVRAY_MEMORY_MAPPED_FILE
	if (!mOutputBuffer)
	{
		mOutputFile.setFileName(GetStdOutFileName());

		if (!mOutputFile.open(QFile::ReadWrite))
			return;

		mOutputBuffer = mOutputFile.map(0, mOutputFile.size());

		if (!mOutputBuffer)
		{
			mOutputFile.close();

			return;
		}
	}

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

void lcRenderDialog::Update()
{
	if (!mProcess)
		return;

	const bool ProcessFinished = mProcess->state() == QProcess::NotRunning;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		UpdatePOVRayPreview(ProcessFinished);
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
		UpdateEyesightPreview();

	if (ProcessFinished)
	{
#if LC_ENABLE_SYSTEM_POVRAY
		if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
			mImage = QImage::fromData(mProcess->readAllStandardOutput());
#endif // LC_ENABLE_SYSTEM_POVRAY

		mUpdateTimer.stop();
		const bool Success = ShowResult();

		if (Success && static_cast<size_t>(mRenderCameraIndex + 1) < mRenderCameras.size())
		{
			CloseProcess();
			mRenderCameraIndex++;
			StartRenderCamera();
		}
		else
			FinishRender();

		mUpdateTimer.start();
	}
}

bool lcRenderDialog::ShowResult()
{
	bool Error;
	const QString StdErrLog = ReadStdErr(Error);

	if (mProcess->exitStatus() != QProcess::NormalExit || mProcess->exitCode() != 0 || Error)
	{
		ui->RenderProgress->setRange(0, 1);
		ui->RenderProgress->setValue(0);

		if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
			mLogButton->setEnabled(QFileInfo::exists(GetStdErrFileName()));
		else
			WriteStdOut();

		const QString Body  = tr("An error occurred while rendering.");
		lcBlenderPreferences::ShowMessage(this, Body, windowTitle(), QString(), StdErrLog, 0, QMessageBox::Warning);
		return false;
	}
	else
	{
		ui->RenderProgress->setValue(ui->RenderProgress->maximum());
	}

	const QString& FileName = mRenderOutputFiles[mRenderCameraIndex];
	QImage Image;

	if (mDialogMode == lcRenderDialogMode::RenderPOVRay)
		Image = mImage;
	else
	{
		const QString ImageFile = mDialogMode == lcRenderDialogMode::RenderEyesight ? GetEyesightImageFileName() : mRenderDirectory.filePath(QLatin1String("leocad-blender-render.png"));
		QImageReader Reader(ImageFile);
		Image = Reader.read();
	}

	if (mDialogMode != lcRenderDialogMode::RenderPOVRay)
		WriteStdOut();
	else
		mLogButton->setEnabled(QFileInfo::exists(GetStdErrFileName()));

	if (Image.isNull())
	{
		QMessageBox::warning(this, windowTitle(), tr("Render failed."));
		return false;
	}

	ui->preview->SetImage(Image.scaled(mPreviewWidth, mPreviewHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation));

	if (FileName.isEmpty())
		return true;

	if (mDialogMode == lcRenderDialogMode::RenderBlender && !mBlenderOverwriteImages)
		return WriteNewBlenderImage(FileName, Image);

	QImageWriter Writer(FileName);

	if (Writer.write(Image))
		return true;

	QMessageBox::warning(this, windowTitle(), tr("Error writing to file '%1':\n%2").arg(FileName, Writer.errorString()));
	return false;
}

void lcRenderDialog::WarnBlenderOutputExists(const QString& FileName)
{
	QMessageBox::warning(this, windowTitle(), tr("The output file '%1' already exists. Enable Overwrite Image in the Blender settings to replace it.").arg(QDir::toNativeSeparators(FileName)));
}

bool lcRenderDialog::WriteNewBlenderImage(const QString& FileName, const QImage& Image)
{
	QFile File(FileName);
	QString Error;
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
	const bool Opened = File.open(QIODevice::WriteOnly | QIODevice::NewOnly);
	if (!Opened)
		Error = File.errorString();
#else
	// Qt 5.9 and 5.10 lack NewOnly. Use the C library's exclusive create mode.
#ifdef Q_OS_WIN
	const std::wstring NativeName = QDir::toNativeSeparators(QFileInfo(FileName).absoluteFilePath()).toStdWString();
	FILE* Stream = _wfopen(NativeName.c_str(), L"wbx");
#else
	FILE* Stream = fopen(QFile::encodeName(FileName).constData(), "wbx");
#endif
	const bool Opened = Stream && File.open(Stream, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle);
	if (!Opened)
	{
		if (Stream)
		{
			Error = File.errorString();
			fclose(Stream);
			QFile::remove(FileName);
		}
		else
			Error = QString::fromLocal8Bit(strerror(errno));
	}
#endif

	if (Opened)
	{
		QImageWriter Writer(&File, QFileInfo(FileName).suffix().toLatin1());

		if (!Writer.write(Image))
			Error = Writer.errorString();
		else if (!File.flush())
			Error = File.errorString();

		File.close();

		if (Error.isEmpty() && File.error() == QFileDevice::NoError)
			return true;

		if (Error.isEmpty())
			Error = File.errorString();

		QFile::remove(FileName);
	}
	else
	{
		const QFileInfo Output(FileName);

		if (Output.exists() || Output.isSymLink())
		{
			WarnBlenderOutputExists(FileName);
			return false;
		}
	}

	QMessageBox::warning(this, windowTitle(), tr("Error writing to file '%1':\n%2").arg(FileName, Error));
	return false;
}

void lcRenderDialog::OutputBrowseButtonClicked()
{
	const QString Result = lcGetSaveFileName(this, tr("Select Output File"), ui->OutputEdit->text(), tr("Supported Image Files (*.bmp *.png *.jpg);;BMP Files (*.bmp);;PNG Files (*.png);;JPEG Files (*.jpg);;All Files (*.*)"), QLatin1String("png"));

	if (!Result.isEmpty())
		ui->OutputEdit->setText(QDir::toNativeSeparators(Result));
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
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		lcEyesightSettingsDialog Dialog(this, lcEyesightSettings::Load(), GetEyesightDefaultLDrawPath());

		if (Dialog.exec() != QDialog::Accepted)
			return;

		const lcEyesightSettings Settings = Dialog.GetSettings();
		Settings.Save();

		mWidth = Settings.Width;
		mHeight = Settings.Height;
		UpdateEyesightRenderButton();
	}
	else
	{
		lcBlenderPreferencesDialog::GetBlenderPreferences(mWidth, mHeight, mScale, this);

		if (lcGetProfileString(LC_PROFILE_BLENDER_IMPORT_MODULE).isEmpty())
			mRenderButton->setToolTip(tr("Blender not configured. Use Settings to configure."));
		else
			mRenderButton->setEnabled(true);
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
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		// The log can be opened while rendering, write what eyesight-ng printed so far.
		if (mProcess)
			WriteStdOut();

		FileInfo.setFile(GetStdOutFileName());
		Message = tr("eyesight-ng standard output file not found: '%1'.").arg(FileInfo.absoluteFilePath());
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

	if (mDialogMode == lcRenderDialogMode::RenderEyesight || mDialogMode == lcRenderDialogMode::RenderBlender)
	{
		QFile StdErrFile(GetStdErrFileName());

		if (StdErrFile.open(QFile::ReadOnly | QFile::Text))
			Text += QLatin1Char('\n') + QString::fromUtf8(StdErrFile.readAll());
	}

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
