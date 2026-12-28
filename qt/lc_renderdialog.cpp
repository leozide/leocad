#include "lc_global.h"
#include "lc_renderdialog.h"
#include "ui_lc_renderdialog.h"
#include "project.h"
#include "lc_application.h"
#include "lc_profile.h"
#include "lc_blenderpreferences.h"
#include "lc_mcpruntime.h"
#include "lc_model.h"
#include "lc_povrayexport.h"
#include "lc_qutils.h"
#include "camera.h"
#include "lc_view.h"
#include "lc_mainwindow.h"
#include "lc_library.h"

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

lcOpenedInBlender::lcOpenedInBlender(const QString& Path, qint64 ProcessId, int LauncherTime, int Interval)
	: QObject(qApp), mPath(Path), mProcessId(ProcessId), mStartTime(lcMcpGetProcessStartTime(ProcessId)), mLauncherTime(LauncherTime)
{
	connect(&mTimer, &QTimer::timeout, this, &lcOpenedInBlender::Update);

	mTime.start();
	mTimer.start(Interval);
}

lcOpenedInBlender::~lcOpenedInBlender()
{
	// If Blender is still running, or could be, the folder stays.
	if (!IsRunning() && mTime.elapsed() >= mLauncherTime)
		QDir(mPath).removeRecursively();
}

bool lcOpenedInBlender::IsRunning() const
{
	return mStartTime && lcMcpGetProcessStartTime(mProcessId) == mStartTime;
}

void lcOpenedInBlender::Update()
{
	if (IsRunning())
		return;

	mTimer.stop();

	if (mTime.elapsed() >= mLauncherTime)
		deleteLater();
}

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

		mEyesightSettings = lcEyesightSettings::LoadRendererSettings();
		UpdateEyesightRenderButton();
	}
	else
	{
		setWindowTitle(tr("Blender Image Render"));
		setWhatsThis(tr("<p><b>Blender Image Render</b></p><p>Render the main model with the Blender LDraw add-on at its last building step. Configure Blender and its add-on through Settings. Choose an output image and select Render, or select Open in Blender to edit the model without rendering an image.</p><p>The preview is scaled to fit the dialog. View Log shows diagnostic output when available.</p>"));
		mSettingsButton->setWhatsThis(tr("<p><b>Blender Settings</b></p><p>Configure the Blender executable, LDraw import modules, library paths, and render settings. Blender and an import module must be configured before rendering or opening the model.</p>"));

		mSettingsButton->setToolTip(tr("Configure Blender, its add-on, and render settings."));

		mOpenInBlenderButton = ui->buttonBox->addButton(tr("Open in Blender"), QDialogButtonBox::ActionRole);
		mOpenInBlenderButton->setWhatsThis(tr("<p><b>Open in Blender</b></p><p>Import the main model at its last building step into Blender for editing. Configure Blender and its LDraw import add-on through Settings if this action is unavailable.</p>"));
		connect(mOpenInBlenderButton, &QPushButton::clicked, this, [this]() { if (CheckRenderer()) RenderBlender(nullptr); });
		UpdateBlenderButtons();

		QImage Image(":/resources/file_render_blender_logo_1280x720.png");
		ui->preview->SetImage(Image.convertToFormat(QImage::Format_ARGB32_Premultiplied));
	}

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

void lcRenderDialog::UpdateBlenderButtons()
{
	const bool Configured = GetBlenderProblem().isEmpty();
	const QString Configure = tr("Blender not configured. Use Settings to configure.");

	// The buttons work without Blender too, to say what is missing.
	mRenderButton->setToolTip(Configured ? tr("Render the main model with Blender.") : Configure);
	mOpenInBlenderButton->setEnabled(true);
	mOpenInBlenderButton->setToolTip(Configured ? tr("Import the main model and open it in Blender.") : Configure);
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

// Returns false after saying why nothing can be rendered.
bool lcRenderDialog::CheckRenderer()
{
	QString Problem;

	if (!mRenderDirectory.isValid())
		Problem = tr("Could not create temporary files for rendering.");
	else if (mDialogMode == lcRenderDialogMode::RenderBlender)
		Problem = GetBlenderProblem();
	else if (mDialogMode == lcRenderDialogMode::RenderPOVRay && !lcIsProgram(lcPOVRayExporter::GetProgramPath()))
	{
		Problem = tr("POV-Ray wasn't found. LeoCAD looked for the program '%1'.").arg(QDir::toNativeSeparators(lcPOVRayExporter::GetProgramPath())) + QLatin1String("\n\n");
#if LC_ENABLE_SYSTEM_POVRAY
		Problem += tr("Install POV-Ray 3.7, for example with the package manager of your system. If the program is in another place, choose it as POV-Ray Executable on the General page of the preferences (View > Preferences...).");
#else
		Problem += tr("It is a part of LeoCAD, so install LeoCAD again to restore it.");
#endif
	}

	if (Problem.isEmpty())
		return true;

	QMessageBox::warning(this, windowTitle(), Problem);

	return false;
}

// Returns false if the user wants to keep a file that would be replaced.
bool lcRenderDialog::ConfirmOutputFiles(const QStringList& FileNames)
{
	QStringList ExistingFiles, ExistingFileNames;

	for (const QString& FileName : FileNames)
	{
		const QFileInfo File(FileName);

		if (!FileName.isEmpty() && !mReplaceFileNames.contains(FileName) && (File.exists() || File.isSymLink()))
		{
			ExistingFiles.append(FileName);
			ExistingFileNames.append(QDir::toNativeSeparators(FileName));
		}
	}

	if (ExistingFiles.isEmpty())
		return true;

	const QString Text = ExistingFiles.size() == 1 ? tr("The file '%1' already exists.\nDo you want to replace it?").arg(ExistingFileNames[0]) : tr("Some camera images already exist. Replace them?");
	QMessageBox Question(QMessageBox::Warning, windowTitle(), Text, QMessageBox::Yes | QMessageBox::No, this);

	if (ExistingFiles.size() > 1)
		Question.setDetailedText(ExistingFileNames.join(QLatin1Char('\n')));

	Question.setDefaultButton(QMessageBox::No);

	if (Question.exec() != QMessageBox::Yes)
		return false;

	mReplaceFileNames.append(ExistingFiles);

	return true;
}

// The file is only replaced by a complete picture.
bool lcRenderDialog::SaveOutputFile(const QString& FileName, const QImage& Image)
{
	QBuffer Buffer;
	Buffer.open(QIODevice::WriteOnly);

	QImageWriter Writer(&Buffer, QFileInfo(FileName).suffix().toLower().toLatin1());

	if (!Writer.write(Image))
	{
		QMessageBox::warning(this, windowTitle(), tr("Error writing to file '%1':\n%2").arg(FileName, Writer.errorString()));
		return false;
	}

	// Another program may have written the file during the render.
	if (!ConfirmOutputFiles(QStringList(FileName)))
		return false;

	QSaveFile File(FileName);

	// For folders where only the file itself can be changed.
	File.setDirectWriteFallback(true);

	if (File.open(QIODevice::WriteOnly) && File.write(Buffer.data()) == Buffer.data().size() && File.commit())
	{
		// Ask again for the next picture.
		mReplaceFileNames.removeAll(FileName);

		return true;
	}

	QMessageBox::warning(this, windowTitle(), tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

	return false;
}

void lcRenderDialog::UpdateEyesightRenderButton()
{
	const bool EyesightConfigured = QFileInfo(mEyesightSettings.ExecutablePath).isExecutable();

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

		QFile::remove(mRenderDirectory.filePath(QLatin1String("render.out")));
#endif

		QFile::remove(GetPOVFileName());
	}
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		ResetEyesightRun();

		QFile::remove(GetEyesightModelFileName());
	}
}

void lcRenderDialog::FinishRender()
{
	CloseProcess();
	mRenderCameras.clear();
	mRenderOutputFiles.clear();

	mRenderButton->setText(tr("Render"));
	mSettingsButton->setEnabled(true);
	ui->CameraComboBox->setEnabled(ui->CameraComboBox->count() > 1);
	ui->OutputEdit->setEnabled(true);
	ui->OutputBrowseButton->setEnabled(true);
	ui->RenderProgress->setFormat("%p%");

	if (mOpenInBlenderButton)
		UpdateBlenderButtons();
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

	if (!mStdOut.isEmpty())
		mLogButton->setEnabled(true);

	return true;
}

void lcRenderDialog::RenderButtonClicked()
{
	if (mProcess)
	{
		PromptCancel();
		return;
	}

	if (!CheckRenderer())
		return;

	mLogButton->setEnabled(false);
	mStdOut.clear();

	mPreviewWidth  = ui->preview->width();
	mPreviewHeight = ui->preview->height();

	const lcModel* Model = lcGetActiveProject()->GetMainModel();
	const lcView* ActiveView = gMainWindow->GetActiveView();

	if (!Model || !ActiveView)
		return;

	QStringList CameraNames;

	for (int ItemIndex = 1; ItemIndex < ui->CameraComboBox->count(); ItemIndex++)
		CameraNames.append(ui->CameraComboBox->itemText(ItemIndex));

	// The project can change while the window is open.
	if (CameraNames != GetCameraNames())
	{
		const bool CameraSelected = ui->CameraComboBox->currentIndex() > 0;

		PopulateCameras();

		if (CameraSelected)
		{
			QMessageBox::warning(this, windowTitle(), tr("The cameras of the model have changed. Choose the camera again."));
			return;
		}
	}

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
			Snapshot->SetViewpoint(Camera->GetPositionAtStep(Step), Camera->GetTargetPositionAtStep(Step), Camera->GetUpVectorAtStep(Step));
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

	// Blender has a setting for it too.
	if (mDialogMode != lcRenderDialogMode::RenderBlender && !ConfirmOutputFiles(mRenderOutputFiles))
	{
		FinishRender();
		return;
	}

	mRenderCameraIndex = 0;
	mRenderProjectState = GetProjectState();

	if (mOpenInBlenderButton)
		mOpenInBlenderButton->setEnabled(false);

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
	Arguments.append(QString::fromLatin1("+SM\"%1\"").arg(mRenderDirectory.filePath(QLatin1String("render.out"))));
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

#if LC_ENABLE_SYSTEM_POVRAY
	Arguments.append("+FN");
	Arguments.append("-D");
#endif // LC_ENABLE_SYSTEM_POVRAY

	// The scene has the names of its pictures without the folder.
	Arguments.append(QString::fromLatin1("+L\"%1\"").arg(mRenderDirectory.path()));

	for (const QString& Folder : lcPOVRayExporter::GetIncludeFolders(lcGetActiveProject()->GetModels()[0]->GetPOVRayOptions().UseLGEO))
		Arguments.append(QString("+L\"%1\"").arg(Folder));

	QProcessEnvironment Environment = QProcessEnvironment::systemEnvironment();
	Environment.insert(QStringLiteral("POV_IGNORE_SYSCONF_MSG"), QStringLiteral("1"));
	StartRenderer(lcPOVRayExporter::GetProgramPath(), Arguments, QString(), Environment);
}

void lcRenderDialog::StartRenderer(const QString& Program, const QStringList& Arguments, const QString& Directory, const QProcessEnvironment& Environment)
{
	mProcess = new lcRenderProcess(this);
	mProcess->setWorkingDirectory(Directory);
	mProcess->setProcessEnvironment(Environment);

	const bool Append = mRenderCameraIndex > 0 && mDialogMode != lcRenderDialogMode::RenderPOVRay;
	mProcess->setStandardErrorFile(mRenderDirectory.filePath(QLatin1String("render.err")), Append ? QIODevice::Append : QIODevice::Truncate);

	if (mDialogMode != lcRenderDialogMode::RenderPOVRay)
		connect(mProcess, &QProcess::readyReadStandardOutput, this, &lcRenderDialog::ReadStdOut);

	mProcess->start(Program, Arguments);

	if (!mProcess->waitForStarted())
	{
		const QString Error = mProcess->errorString();
		CloseProcess();
		QMessageBox::warning(this, windowTitle(), tr("Could not start '%1':\n%2").arg(Program, Error));
		return;
	}

	mRenderButton->setText(tr("Cancel"));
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

	return !mBlenderOverwriteImages || ConfirmOutputFiles(mRenderOutputFiles);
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

	const QString Program = lcGetProfileString(LC_PROFILE_BLENDER_PATH);

#ifdef Q_OS_WIN
	// Windows runs these with a shell.
	if (lcIsBatchFile(Program))
	{
		QMessageBox::warning(this, windowTitle(), tr("'%1' is a batch file. Choose the Blender program itself in the settings.").arg(Program));
		return;
	}
#endif

	QString PreferencesFile;

	if (Camera)
	{
		PreferencesFile = mRenderDirectory.filePath(QLatin1String("blender-render.ini"));

		if (mRenderCameraIndex == 0 && !PrepareBlenderRenderPreferences(BlenderLDrawConfigFile, PreferencesFile, BlenderImportModule))
			return;
	}

	ui->RenderProgress->setFormat(tr("Saving Blender Model"));

	const QDir BlenderDirectory(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QLatin1String("Blender")));
	const QString DefaultBlendFile = BlenderDirectory.filePath(QStringLiteral("config/") + QLatin1String(LC_BLENDER_ADDON_BLEND_FILE));

	lcModel* Model = lcGetActiveProject()->GetMainModel();
	if (!Model)
		return;

	// Not in a folder of the user, who could have a file with this name.
	const QString ModelBaseName = QFileInfo(Model->GetProperties().mFileName).completeBaseName();
	const QString ModelFileName = mRenderDirectory.filePath(ModelBaseName + QLatin1String("_Blender.ldr"));

	lcResult<void> ExportResult = lcGetActiveProject()->ExportMainModel(ModelFileName, Camera);

	if (!ExportResult)
	{
		QMessageBox::warning(this, windowTitle(), ExportResult.error());
		return;
	}

	ui->RenderProgress->setFormat("%p%");

	if (!QFileInfo(ModelFileName).isReadable())
		return;

	auto PythonString = [](const QString& Value)
	{
		const QByteArray Literal = QJsonDocument(QJsonArray{Value}).toJson(QJsonDocument::Compact);
		return QString::fromUtf8(Literal.mid(1, Literal.size() - 2));
	};

	const QString ImageFile = Camera ? mRenderDirectory.filePath(QLatin1String("leocad-blender-render.png")) : lcGetActiveProject()->GetImageFileName(false);
	QString Expression = QStringLiteral("import bpy; bpy.ops.render_scene.lpub3d_render_ldraw('EXEC_DEFAULT', "
		"resolution_width=%1, resolution_height=%2, render_percentage=%3, model_file=%4, image_file=%5, "
		"use_ldraw_import_mm=%6, search_additional_paths=True, cli_render=True")
		.arg(QString::number(mWidth), QString::number(mHeight), QString::number(mScale * 100), PythonString(ModelFileName),
		     PythonString(ImageFile), BlenderImportModule == QLatin1String("MM") ? QStringLiteral("True") : QStringLiteral("False"));

	QStringList Arguments;

	if (Camera)
	{
		QFile::remove(ImageFile);
		Expression += QStringLiteral(", preferences_file=") + PythonString(PreferencesFile) + QLatin1Char(')');
		Arguments << QStringLiteral("--background");
	}
	else
	{
		Expression += QStringLiteral(", import_only=True)");
		Arguments << QStringLiteral("--window-geometry") << QStringLiteral("200") << QStringLiteral("100") << QStringLiteral("1440") << QStringLiteral("900");
	}

	if (QFileInfo::exists(DefaultBlendFile))
		Arguments << DefaultBlendFile;

	if (Camera)
		Arguments << QStringLiteral("--python-exit-code") << QStringLiteral("1");

	Arguments << QStringLiteral("--python-expr") << Expression;

	QProcessEnvironment Environment = QProcessEnvironment::systemEnvironment();
	const QString LibraryDirectory = lcGetPiecesLibrary()->GetLibraryDirectory();

	if (!LibraryDirectory.isEmpty())
		Environment.insert(QStringLiteral("LDRAW_DIRECTORY"), LibraryDirectory);

	if (Camera)
	{
		StartRenderer(Program, Arguments, BlenderDirectory.absolutePath(), Environment);
		return;
	}

	const QString LogFileName = mRenderDirectory.filePath(QLatin1String("blender.out"));
	qint64 ProcessId = 0;

	// The editor must outlive the render dialog.
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
	QProcess Blender;
	Blender.setProgram(Program);
	Blender.setArguments(Arguments);
	Blender.setWorkingDirectory(BlenderDirectory.absolutePath());
	Blender.setProcessEnvironment(Environment);
	Blender.setStandardOutputFile(LogFileName);
	const bool Started = Blender.startDetached(&ProcessId);
#else
	const bool Started = QProcess::startDetached(Program, Arguments, BlenderDirectory.absolutePath(), &ProcessId);
#endif

	if (!Started)
	{
		QMessageBox::warning(this, windowTitle(), tr("Could not start Blender."));
		return;
	}

	// Blender reads the model from the folder after the dialog is gone.
	mRenderDirectory.setAutoRemove(false);
	new lcOpenedInBlender(mRenderDirectory.path(), ProcessId, 60000, 5000);

	mRenderButton->setEnabled(false);
	mSettingsButton->setEnabled(false);
	mOpenInBlenderButton->setEnabled(false);
	ShowBlenderMessages(LogFileName);
	accept();
}

// Waits a few seconds for errors and warnings of the Blender that was opened.
void lcRenderDialog::ShowBlenderMessages(const QString& LogFileName)
{
	QFile Log(LogFileName);
	QElapsedTimer Timer;

	Timer.start();

	// Blender may write nothing at all.
	while (Timer.elapsed() < 3000 || (!Log.size() && Timer.elapsed() < 10000))
		QCoreApplication::processEvents(QEventLoop::AllEvents, 100);

	if (!Log.size() || !Log.open(QFile::ReadOnly | QFile::Text))
		return;

	const QString Text = QString::fromUtf8(Log.readAll());
	const bool Error = Text.contains(QLatin1String("ERROR: "), Qt::CaseInsensitive);
	const bool Warning = Text.contains(QLatin1String("WARNING: "), Qt::CaseInsensitive);

	if (Error || Warning)
	{
		const QString Items = Error ? tr("errors%1").arg(Warning ? tr(" and warnings") : QString()) : tr("warnings");

		lcBlenderPreferences::ShowMessage(this, tr("Open in Blender encountered %1. See Show Details...").arg(Items), tr("Open in Blender Output"), QString(), Text, 0, QMessageBox::Warning);
	}
}

void lcRenderDialog::RenderEyesight(const lcCamera& Camera)
{
	const lcEyesightSettings& Settings = mEyesightSettings;
	const QString& EyesightPath = Settings.ExecutablePath;
	const QString LDrawPath = Settings.LDrawPath.isEmpty() ? lcGetPiecesLibrary()->GetLibraryPath() : Settings.LDrawPath;

	if (!QFileInfo(EyesightPath).isExecutable())
	{
		QMessageBox MessageBox(QMessageBox::Warning, windowTitle(), tr("<p>eyesight-ng executable not found: '%1'.</p><p>eyesight-ng is a separate program; <a href=\"%2\">download it</a> and choose its executable in Settings.</p>").arg(QDir::toNativeSeparators(EyesightPath).toHtmlEscaped(), lcEyesightSettings::GetDownloadUrl()), QMessageBox::Ok, this);
		MessageBox.setTextFormat(Qt::RichText);
		MessageBox.setTextInteractionFlags(Qt::TextBrowserInteraction);
		MessageBox.exec();
		return;
	}

	if (LDrawPath.isEmpty() && qEnvironmentVariableIsEmpty("LDRAWDIR"))
	{
		QMessageBox::warning(this, windowTitle(), tr("eyesight-ng needs an LDraw library, but LeoCAD uses its built-in parts library.\nUse Settings to choose an LDraw library folder or zip file."));
		return;
	}

	if (Settings.Environment == QLatin1String("custom"))
	{
		const QString EnvironmentMap = Settings.EnvironmentMap;

		if (!QFileInfo(EnvironmentMap).isReadable())
		{
			QMessageBox::warning(this, windowTitle(), tr("Environment image not found: '%1'.\nUse Settings to choose an HDR image.").arg(QDir::toNativeSeparators(EnvironmentMap)));
			return;
		}
	}

	const QString ModelFileName = GetEyesightModelFileName();

	ui->RenderProgress->setFormat(tr("Exporting Model"));

	QApplication::setOverrideCursor(Qt::WaitCursor);

	lcResult<void> ExportResult = lcGetActiveProject()->ExportMainModel(ModelFileName, &Camera);

	QGuiApplication::restoreOverrideCursor();

	ui->RenderProgress->setFormat("%p%");

	if (!ExportResult)
	{
		if (!ExportResult.error().isEmpty())
			QMessageBox::warning(this, windowTitle(), ExportResult.error());

		return;
	}

	QStringList Arguments;
	Arguments << QLatin1String("--background");
	Arguments << QLatin1String("--sample-progress");
	Arguments << QLatin1String("--preview-file") << QDir::toNativeSeparators(GetEyesightPreviewFileName());
	Arguments << Settings.GetSceneArguments();

	if (!LDrawPath.isEmpty())
		Arguments << QLatin1String("--ldraw-dir") << QDir::toNativeSeparators(LDrawPath);

	Arguments << QLatin1String("--ldrawfile") << QDir::toNativeSeparators(ModelFileName);
	Arguments << QLatin1String("--output") << QDir::toNativeSeparators(GetEyesightImageFileName());
	Arguments << QLatin1String("--camera") << Camera.GetName();

	StartRenderer(EyesightPath, Arguments, QFileInfo(EyesightPath).absolutePath(), QProcessEnvironment::systemEnvironment());

	if (mProcess)
	{
		mLogButton->setEnabled(true);
		ui->RenderProgress->setRange(0, Settings.GetSamples());
		ui->RenderProgress->setValue(0);
	}
}

void lcRenderDialog::ResetEyesightRun()
{
	QFile::remove(GetEyesightPreviewFileName());
	QFile::remove(GetEyesightImageFileName());
}

QStringList lcRenderDialog::GetCameraNames() const
{
	const lcModel* Model = lcGetActiveProject()->GetMainModel();
	QStringList Names;

	if (!Model)
		return Names;

	for (const std::unique_ptr<lcCamera>& Camera : Model->GetCameras())
		Names.append(Camera->GetName());

	if (Names.size() > 1)
		Names.append(tr("All Cameras (%1)").arg(Names.size()));

	return Names;
}

std::vector<std::pair<const lcModel*, quint64>> lcRenderDialog::GetProjectState()
{
	std::vector<std::pair<const lcModel*, quint64>> State;

	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		State.emplace_back(Model.get(), Model->GetCurrentHistoryRevision());

	return State;
}

void lcRenderDialog::PopulateCameras()
{
	while (ui->CameraComboBox->count() > 1)
		ui->CameraComboBox->removeItem(ui->CameraComboBox->count() - 1);

	ui->CameraComboBox->setCurrentIndex(0);

	ui->CameraComboBox->addItems(GetCameraNames());
	ui->CameraComboBox->setEnabled(ui->CameraComboBox->count() > 1);
}

void lcRenderDialog::UpdateEyesightPreview()
{
	QFile Preview(GetEyesightPreviewFileName());

	if (!Preview.open(QIODevice::ReadOnly))
		return;

	// The renderer can grow the file during setup. Check against the mapped length.
	const qint64 Size = Preview.size();

	if (Size < qint64(sizeof(lcSharedMemoryHeader)))
		return;

	const lcSharedMemoryHeader* Header = reinterpret_cast<const lcSharedMemoryHeader*>(Preview.map(0, Size));

	if (!Header)
		return;

	const int Width = Header->Width;
	const int Height = Header->Height;

	if (Width <= 0 || Width > LC_MAX_IMAGE_DIMENSION || Height <= 0 || Height > LC_MAX_IMAGE_DIMENSION ||
		Size < qint64(sizeof(lcSharedMemoryHeader)) + qint64(Width) * Height * 4)
		return;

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
	const QString Output = QString::fromUtf8(mProcess->readAllStandardOutput());
	mStdOut += Output;

	const bool Tiles = mDialogMode == lcRenderDialogMode::RenderBlender && lcGetProfileString(LC_PROFILE_BLENDER_VERSION).mid(1, 1).toInt() < 3;
	const QRegularExpression Progress(Tiles ? QStringLiteral("(\\d+)/(\\d+) Tiles") : QStringLiteral("Sample (\\d+)/(\\d+)"), QRegularExpression::CaseInsensitiveOption);
	QRegularExpressionMatchIterator Matches = Progress.globalMatch(Output);

	while (Matches.hasNext())
	{
		const QRegularExpressionMatch Match = Matches.next();
		ui->RenderProgress->setMaximum(Match.captured(2).toInt());
		ui->RenderProgress->setValue(Match.captured(1).toInt());
	}
}

QString lcRenderDialog::ReadStdErr() const
{
	QFile File(mRenderDirectory.filePath(QLatin1String("render.err")));

	if (!File.open(QIODevice::ReadOnly | QIODevice::Text))
		return tr("Failed to open log file: '%1':\n%2").arg(File.fileName(), File.errorString());

	return QString::fromUtf8(File.readAll());
}

void lcRenderDialog::UpdatePOVRayPreview(bool ProcessFinished)
{
#if LC_POVRAY_MEMORY_MAPPED_FILE
	if (!mOutputBuffer)
	{
		mOutputFile.setFileName(mRenderDirectory.filePath(QLatin1String("render.out")));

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

		bool RenderNext = Success && static_cast<size_t>(mRenderCameraIndex + 1) < mRenderCameras.size();

		// The pictures of all cameras must show the same model.
		if (RenderNext && mRenderProjectState != GetProjectState())
		{
			RenderNext = false;
			QMessageBox::warning(this, windowTitle(), tr("The project was changed during the render, so the other cameras weren't rendered."));
		}

		if (RenderNext)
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
	const QString StdErrLog = ReadStdErr();
	mLogButton->setEnabled(!mStdOut.isEmpty() || !StdErrLog.isEmpty());

	const bool Incomplete = mDialogMode == lcRenderDialogMode::RenderPOVRay &&
		!StdErrLog.contains(QRegularExpression(QStringLiteral("^POV-Ray finished$"), QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption));

	if (mProcess->exitStatus() != QProcess::NormalExit || mProcess->exitCode() != 0 || Incomplete)
	{
		ui->RenderProgress->setRange(0, 1);
		ui->RenderProgress->setValue(0);
		lcBlenderPreferences::ShowMessage(this, tr("An error occurred while rendering."), windowTitle(), QString(), StdErrLog.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")), 0, QMessageBox::Warning);
		return false;
	}

	ui->RenderProgress->setValue(ui->RenderProgress->maximum());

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

	return SaveOutputFile(FileName, Image);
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
	{
		ui->OutputEdit->setText(QDir::toNativeSeparators(Result));

		// The dialog has asked already.
		if (QFileInfo::exists(Result))
			mReplaceFileNames.append(ui->OutputEdit->text());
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
	else if (mDialogMode == lcRenderDialogMode::RenderEyesight)
	{
		lcEyesightSettingsDialog Dialog(this, mEyesightSettings, lcGetPiecesLibrary()->GetLibraryPath());

		if (Dialog.exec() != QDialog::Accepted)
			return;

		mEyesightSettings = Dialog.GetSettings();
		mEyesightSettings.SaveRendererSettings();
		UpdateEyesightRenderButton();
	}
	else
	{
		lcBlenderPreferencesDialog::GetBlenderPreferences(mWidth, mHeight, mScale, this);
		UpdateBlenderButtons();
	}
}

void lcRenderDialog::LogButtonClicked()
{
	const QString Text = mStdOut + QLatin1Char('\n') + ReadStdErr();

	QDialog Dialog(this);

	Dialog.setWindowTitle(tr("Render Log"));
	Dialog.setWhatsThis(tr("<p><b>Render Log</b></p><p>Read the renderer output to investigate warnings or a failed render. Select text and copy it with the standard keyboard shortcut when reporting a problem. Close returns to the Render dialog.</p>"));
	Dialog.resize(800, 600);

	QVBoxLayout* Layout = new QVBoxLayout(&Dialog);

	QTextBrowser* TextBrowser = new QTextBrowser(&Dialog);
	Layout->addWidget(TextBrowser);
	TextBrowser->setAccessibleName(tr("Renderer Output"));
	TextBrowser->setToolTip(tr("Read and copy renderer output and diagnostic messages."));

	TextBrowser->setPlainText(Text.trimmed());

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
