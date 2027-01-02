#include "lc_global.h"
#include "lc_eyesightsettingsdialog.h"
#include "lc_profile.h"
#include "lc_library.h"
#include "lc_application.h"
#include "lc_mainwindow.h"
#include "camera.h"
#include "lc_qutils.h"

#if !LC_DISABLE_RENDER_DIALOG
#include "ui_lc_eyesightsettingsdialog.h"

struct lcEyesightQuality
{
	const char* Name;
	int Samples;
};

// Samples per pixel of the quality levels; "custom" uses the samples of the settings.
const lcEyesightQuality gEyesightQualities[] =
{
	{ "preview", 64 },
	{ "standard", 256 },
	{ "fine", 1024 }
};

// eyesight-ng turns its shipped outdoor sky by 180 degrees when no environment rotation
// is given, so that the sun comes from the front left; Sun Direction is relative to that.
constexpr int lcEyesightOutdoorRotation = 180;

// LeoCAD's stud styles name the LDraw logo primitives stud-logo.dat to stud-logo5.dat,
// which is what eyesight-ng's --ldraw-stud-logo 1 to 5 selects.
static int lcGetEyesightStudLogo(lcStudStyle StudStyle)
{
	switch (StudStyle)
	{
	case lcStudStyle::ThinLinesLogo:
		return 1;
	case lcStudStyle::OutlineLogo:
		return 2;
	case lcStudStyle::SharpTopLogo:
		return 3;
	case lcStudStyle::RoundedTopLogo:
	case lcStudStyle::HighContrastLogo:
		return 4;
	case lcStudStyle::FlattenedLogo:
		return 5;
	case lcStudStyle::Plain:
	case lcStudStyle::HighContrast:
	case lcStudStyle::Count:
		break;
	}

	return 0;
}

static QJsonObject lcLoadEyesightPresets()
{
	return QJsonDocument::fromJson(lcGetProfileString(LC_PROFILE_EYESIGHT_SCENE_PRESETS).toUtf8()).object();
}

static void lcSaveEyesightPresets(const QJsonObject& Presets)
{
	lcSetProfileString(LC_PROFILE_EYESIGHT_SCENE_PRESETS, QString::fromUtf8(QJsonDocument(Presets).toJson(QJsonDocument::Compact)));
}

lcEyesightSettings lcEyesightSettings::LoadRendererSettings()
{
	lcEyesightSettings Settings;

	Settings.ExecutablePath = lcGetProfileString(LC_PROFILE_EYESIGHT_PATH);

	if (Settings.ExecutablePath.isEmpty())
		Settings.ExecutablePath = FindEyesightExecutable();

	Settings.LDrawPath = lcGetProfileString(LC_PROFILE_EYESIGHT_LDRAW_PATH);
	Settings.Device = lcGetProfileString(LC_PROFILE_EYESIGHT_DEVICE);

	return Settings;
}

QString lcEyesightSettings::GetDownloadUrl()
{
	return QLatin1String("https://gitlab.com/eyesight-ng/eyesight-ng/-/releases");
}

// Looks for an installed eyesight-ng: on the search path (the Linux packages link
// eyesight-ng into /usr/bin, Homebrew into its bin folder) and in the usual install folders.
QString lcEyesightSettings::FindEyesightExecutable()
{
	QStringList Folders;

#if defined(Q_OS_WIN)
	const QString ExecutableName = QLatin1String("eyesight.exe");
	Folders << QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles")) + QLatin1String("/eyesight-ng");
#elif defined(Q_OS_MACOS)
	const QString ExecutableName = QLatin1String("eyesight-ng");
	Folders << QLatin1String("/opt/homebrew/bin") << QLatin1String("/usr/local/bin");
#else
	const QString ExecutableName = QLatin1String("eyesight-ng");
	Folders << QLatin1String("/opt/eyesight-ng");
#endif

	QString Path = QStandardPaths::findExecutable(QLatin1String("eyesight-ng"));

	if (Path.isEmpty())
		Path = QStandardPaths::findExecutable(ExecutableName, Folders);

#if !defined(Q_OS_WIN)
	if (Path.isEmpty())
		Path = QStandardPaths::findExecutable(QLatin1String("eyesight"), Folders);
#endif

	return QDir::fromNativeSeparators(Path);
}

void lcEyesightSettings::SaveRendererSettings() const
{
	lcSetProfileString(LC_PROFILE_EYESIGHT_PATH, ExecutablePath);
	lcSetProfileString(LC_PROFILE_EYESIGHT_LDRAW_PATH, LDrawPath);
	lcSetProfileString(LC_PROFILE_EYESIGHT_DEVICE, Device);
}

QJsonObject lcEyesightSettings::GetScenePreset() const
{
	QJsonObject Preset;

	Preset[QLatin1String("Width")] = Width;
	Preset[QLatin1String("Height")] = Height;
	Preset[QLatin1String("Quality")] = Quality;
	Preset[QLatin1String("Samples")] = CustomSamples;
	Preset[QLatin1String("Environment")] = Environment;
	Preset[QLatin1String("EnvironmentMap")] = EnvironmentMap;
	Preset[QLatin1String("Brightness")] = Brightness;
	Preset[QLatin1String("LightStrength")] = LightStrength;
	Preset[QLatin1String("Haze")] = Haze;
	Preset[QLatin1String("SunDirection")] = SunDirection;
	Preset[QLatin1String("SunTilt")] = SunTilt;
	Preset[QLatin1String("Background")] = Background;
	Preset[QLatin1String("BackgroundColor")] = BackgroundColor.name();
	Preset[QLatin1String("GroundShadow")] = GroundShadow;
	Preset[QLatin1String("StudLogo")] = StudLogo;

	return Preset;
}

void lcEyesightSettings::SetScenePreset(const QJsonObject& Preset)
{
	Width = Preset.value(QLatin1String("Width")).toInt(Width);
	Height = Preset.value(QLatin1String("Height")).toInt(Height);
	Quality = Preset.value(QLatin1String("Quality")).toString(Quality);
	CustomSamples = Preset.value(QLatin1String("Samples")).toInt(CustomSamples);
	Environment = Preset.value(QLatin1String("Environment")).toString(Environment);
	EnvironmentMap = Preset.value(QLatin1String("EnvironmentMap")).toString(EnvironmentMap);
	Brightness = Preset.value(QLatin1String("Brightness")).toInt(Brightness);
	LightStrength = Preset.value(QLatin1String("LightStrength")).toInt(LightStrength);
	Haze = Preset.value(QLatin1String("Haze")).toInt(Haze);
	SunDirection = Preset.value(QLatin1String("SunDirection")).toInt(SunDirection);
	SunTilt = Preset.value(QLatin1String("SunTilt")).toInt(SunTilt);
	Background = Preset.value(QLatin1String("Background")).toString(Background);
	BackgroundColor = QColor(Preset.value(QLatin1String("BackgroundColor")).toString(BackgroundColor.name()));
	GroundShadow = Preset.value(QLatin1String("GroundShadow")).toBool(GroundShadow);
	StudLogo = Preset.value(QLatin1String("StudLogo")).toString(StudLogo);
}

int lcEyesightSettings::GetSamples() const
{
	for (const lcEyesightQuality& Level : gEyesightQualities)
		if (Quality == QLatin1String(Level.Name))
			return Level.Samples;

	return qMax(CustomSamples, 1);
}

QStringList lcEyesightSettings::GetSceneArguments() const
{
	QStringList Arguments;

	Arguments << QLatin1String("--width") << QString::number(Width);
	Arguments << QLatin1String("--height") << QString::number(Height);
	Arguments << QLatin1String("--samples") << QString::number(GetSamples());

	if (!Device.isEmpty())
		Arguments << QLatin1String("--device") << Device;

	const bool Plain = Environment == QLatin1String("plain");

	if (Plain)
		Arguments << QLatin1String("--ldraw-scene") << QLatin1String("plain");
	else if (Environment == QLatin1String("custom"))
		Arguments << QLatin1String("--env-map") << QDir::toNativeSeparators(EnvironmentMap);
	else if (!Environment.isEmpty())
		Arguments << QLatin1String("--ldraw-environment") << Environment;

	if (!Plain)
	{
		if (Brightness != 100)
			Arguments << QLatin1String("--env-intensity") << QString::number(Brightness / 100.0, 'g', 4);

		if (SunDirection != 0 || SunTilt != 0)
		{
			// Any rotation option replaces eyesight-ng's own turn of the outdoor sky, so pass both.
			const int BaseRotation = Environment.isEmpty() || Environment == QLatin1String("outdoor") ? lcEyesightOutdoorRotation : 0;
			int Rotation = (BaseRotation + SunDirection) % 360;

			if (Rotation < 0)
				Rotation += 360;

			Arguments << QLatin1String("--env-rotz") << QString::number(Rotation);

			if (SunTilt != 0)
				Arguments << QLatin1String("--env-rotx") << QString::number(SunTilt);
		}
	}

	// Only passed when changed: eyesight-ng releases before the option reject it.
	if (LightStrength != 100)
		Arguments << QLatin1String("--ldraw-light-intensity") << QString::number(LightStrength / 100.0, 'g', 4);

	// Visible light beams need eyesight-ng's physical light model (--legacy false), which
	// also lets the lights shine through transparent parts and light the ground.
	if (Haze > 0)
		Arguments << QLatin1String("--legacy") << QLatin1String("false") << QLatin1String("--ldraw-haze") << QString::number(Haze / 100.0, 'g', 4);

	if (!Plain && !GroundShadow)
		Arguments << QLatin1String("--ldraw-ground") << QLatin1String("none");

	if (Background == QLatin1String("transparent"))
		Arguments << QLatin1String("--transparent");
	else if (Background == QLatin1String("color") && BackgroundColor.isValid())
		Arguments << QLatin1String("--ldraw-background-color") << BackgroundColor.name().mid(1);

	int StudLogoValue = 0;

	if (StudLogo.isEmpty() || StudLogo == QLatin1String("leocad"))
		StudLogoValue = lcGetEyesightStudLogo(lcGetPiecesLibrary()->GetStudStyle());
	else
		StudLogoValue = qBound(0, StudLogo.toInt(), 5);

	Arguments << QLatin1String("--ldraw-stud-logo") << QString::number(StudLogoValue);

	return Arguments;
}

lcEyesightSettingsDialog::lcEyesightSettingsDialog(QWidget* Parent, const lcEyesightSettings& Settings, const QString& DefaultLDrawPath)
	: QDialog(Parent), ui(new Ui::lcEyesightSettingsDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->ButtonBox);
	ui->RenderScopeComboBox->addItem(tr("Model"), static_cast<int>(lcRenderScope::Model));
	ui->RenderScopeComboBox->addItem(tr("Current Step"), static_cast<int>(lcRenderScope::CurrentStep));
	ui->RenderScopeComboBox->setCurrentIndex(ui->RenderScopeComboBox->findData(static_cast<int>(Settings.RenderScope)));
	auto UpdateRenderCameras = [this]()
	{
		const lcRenderScope Scope = static_cast<lcRenderScope>(ui->RenderScopeComboBox->currentData().toInt());
		const lcModel* Model = gMainWindow->GetRenderModel(Scope);
		ui->RenderCameraComboBox->clear();
		ui->RenderCameraComboBox->addItem(tr("Current View"));
		if (Model)
		{
			for (const std::unique_ptr<lcCamera>& Camera : Model->GetCameras())
				ui->RenderCameraComboBox->addItem(Camera->GetName());
			if (Model->GetCameras().size() > 1)
				ui->RenderCameraComboBox->addItem(tr("All Cameras (%1)").arg(Model->GetCameras().size()));
		}
	};
	connect(ui->RenderScopeComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [UpdateRenderCameras]() { UpdateRenderCameras(); });
	UpdateRenderCameras();
	ui->RenderCameraComboBox->setCurrentIndex(qBound(0, Settings.SelectedCamera, ui->RenderCameraComboBox->count() - 1));

	ui->WidthEdit->setValidator(new QIntValidator(1, LC_MAX_IMAGE_DIMENSION, ui->WidthEdit));
	ui->HeightEdit->setValidator(new QIntValidator(1, LC_MAX_IMAGE_DIMENSION, ui->HeightEdit));
	ui->LDrawEdit->setPlaceholderText(QDir::toNativeSeparators(DefaultLDrawPath));

	for (QLabel* Label : findChildren<QLabel*>())
	{
		if (QWidget* Control = Label->buddy())
		{
			if (Control->whatsThis().isEmpty())
				Control->setWhatsThis(Control->toolTip());

			Label->setToolTip(Control->toolTip());
			Label->setWhatsThis(Control->whatsThis());
		}
	}

	ui->QualityComboBox->addItem(tr("Preview (64 samples)"), QLatin1String("preview"));
	ui->QualityComboBox->addItem(tr("Standard (256 samples)"), QLatin1String("standard"));
	ui->QualityComboBox->addItem(tr("Fine (1024 samples)"), QLatin1String("fine"));
	ui->QualityComboBox->addItem(tr("Custom"), QLatin1String("custom"));

	ui->BackgroundComboBox->addItem(tr("Environment"), QLatin1String("environment"));
	ui->BackgroundComboBox->addItem(tr("Color"), QLatin1String("color"));
	ui->BackgroundComboBox->addItem(tr("Transparent"), QLatin1String("transparent"));

	ui->EnvironmentComboBox->addItem(tr("Outdoor"), QLatin1String("outdoor"));
	ui->EnvironmentComboBox->addItem(tr("Lightbox"), QLatin1String("lightbox"));
	ui->EnvironmentComboBox->addItem(tr("Night"), QLatin1String("night"));
	ui->EnvironmentComboBox->addItem(tr("Night Courtyard"), QLatin1String("night-courtyard"));
	ui->EnvironmentComboBox->addItem(tr("Night Street"), QLatin1String("night-street"));
	ui->EnvironmentComboBox->addItem(tr("Space"), QLatin1String("space"));
	ui->EnvironmentComboBox->addItem(tr("Plain"), QLatin1String("plain"));
	ui->EnvironmentComboBox->addItem(tr("Custom HDR Image"), QLatin1String("custom"));

	ui->StudLogoComboBox->addItem(tr("Same as Stud Style"), QLatin1String("leocad"));
	ui->StudLogoComboBox->addItem(tr("No Logo"), QLatin1String("0"));
	ui->StudLogoComboBox->addItem(tr("Thin Lines Logo"), QLatin1String("1"));
	ui->StudLogoComboBox->addItem(tr("Outline Logo"), QLatin1String("2"));
	ui->StudLogoComboBox->addItem(tr("Sharp Top Logo"), QLatin1String("3"));
	ui->StudLogoComboBox->addItem(tr("Rounded Top Logo"), QLatin1String("4"));
	ui->StudLogoComboBox->addItem(tr("Flattened Logo"), QLatin1String("5"));

#ifdef Q_OS_MACOS
	ui->DeviceComboBox->addItems({ QLatin1String("CPU"), QLatin1String("METAL") });
#else
	ui->DeviceComboBox->addItems({ QLatin1String("CPU"), QLatin1String("CUDA"), QLatin1String("HIP"), QLatin1String("ONEAPI") });
#endif

	auto ConnectBrowse = [this](QToolButton* Button, QLineEdit* Edit, std::function<QString(const QString&)> Browse)
	{
		connect(Button, &QToolButton::clicked, this, [Edit, Browse]()
		{
			const QString Result = Browse(Edit->text());

			if (!Result.isEmpty())
				Edit->setText(QDir::toNativeSeparators(Result));
		});
	};

	ConnectBrowse(ui->EnvironmentMapBrowseButton, ui->EnvironmentMapEdit, [this](const QString& Path)
	{
		return QFileDialog::getOpenFileName(this, tr("Select HDR Image"), Path, tr("HDR Images (*.hdr *.exr);;All Files (*.*)"));
	});

	ConnectBrowse(ui->ExecutableBrowseButton, ui->ExecutableEdit, [this](const QString& Path)
	{
#ifdef Q_OS_WIN
		return QFileDialog::getOpenFileName(this, tr("Select eyesight-ng Executable"), Path, tr("Executable Files (*.exe);;All Files (*.*)"));
#else
		return QFileDialog::getOpenFileName(this, tr("Select eyesight-ng Executable"), Path);
#endif
	});

	ConnectBrowse(ui->LDrawBrowseButton, ui->LDrawEdit, [this](const QString& Path)
	{
		return QFileDialog::getExistingDirectory(this, tr("Select LDraw Library Folder"), Path);
	});

	connect(ui->ButtonBox, &QDialogButtonBox::accepted, this, &lcEyesightSettingsDialog::accept);
	connect(ui->ButtonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(ui->QualityComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdateControls);
	connect(ui->SamplesSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int Value)
	{
		if (ui->QualityComboBox->currentData().toString() == QLatin1String("custom"))
			mCustomSamples = Value;
	});
	connect(ui->EnvironmentComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdateControls);
	connect(ui->BackgroundComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdateControls);
	connect(ui->BackgroundColorButton, &QToolButton::clicked, this, &lcEyesightSettingsDialog::ChooseBackgroundColor);
	connect(ui->PresetComboBox, QOverload<int>::of(&QComboBox::activated), this, &lcEyesightSettingsDialog::ApplyPreset);
	connect(ui->PresetSaveButton, &QPushButton::clicked, this, &lcEyesightSettingsDialog::SavePreset);
	connect(ui->PresetDeleteButton, &QPushButton::clicked, this, &lcEyesightSettingsDialog::DeletePreset);

	SetControls(Settings);
	mPresets = lcLoadEyesightPresets();
	UpdatePresetList(mPresets.contains(Settings.PresetName) ? Settings.PresetName : QString());

	for (QLineEdit* Edit : { ui->WidthEdit, ui->HeightEdit, ui->EnvironmentMapEdit })
		connect(Edit, &QLineEdit::textChanged, this, &lcEyesightSettingsDialog::UpdatePresetState);

	for (QComboBox* ComboBox : { ui->QualityComboBox, ui->BackgroundComboBox, ui->EnvironmentComboBox, ui->StudLogoComboBox })
		connect(ComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdatePresetState);

	for (QSpinBox* SpinBox : { ui->SamplesSpinBox, ui->BrightnessSpinBox, ui->LightStrengthSpinBox, ui->HazeSpinBox, ui->SunDirectionSpinBox, ui->SunTiltSpinBox })
		connect(SpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, &lcEyesightSettingsDialog::UpdatePresetState);

	connect(ui->GroundShadowCheckBox, &QCheckBox::toggled, this, &lcEyesightSettingsDialog::UpdatePresetState);
}

lcEyesightSettingsDialog::~lcEyesightSettingsDialog()
{
	delete ui;
}

void lcEyesightSettingsDialog::SetControls(const lcEyesightSettings& Settings)
{
	ui->WidthEdit->setText(lcFormatIntegerLocalized(Settings.Width, ui->WidthEdit->validator()->locale()));
	ui->HeightEdit->setText(lcFormatIntegerLocalized(Settings.Height, ui->HeightEdit->validator()->locale()));
	ui->QualityComboBox->setCurrentIndex(qMax(0, ui->QualityComboBox->findData(Settings.Quality)));
	mCustomSamples = Settings.CustomSamples;
	ui->BackgroundComboBox->setCurrentIndex(qMax(0, ui->BackgroundComboBox->findData(Settings.Background)));
	mBackgroundColor = Settings.BackgroundColor.isValid() ? Settings.BackgroundColor : QColor(Qt::white);
	UpdateBackgroundColorButton();
	ui->GroundShadowCheckBox->setChecked(Settings.GroundShadow);

	ui->EnvironmentComboBox->setCurrentIndex(qMax(0, ui->EnvironmentComboBox->findData(Settings.Environment)));
	ui->EnvironmentMapEdit->setText(QDir::toNativeSeparators(Settings.EnvironmentMap));
	ui->BrightnessSpinBox->setValue(Settings.Brightness);
	ui->LightStrengthSpinBox->setValue(Settings.LightStrength);
	ui->HazeSpinBox->setValue(Settings.Haze);
	ui->SunDirectionSpinBox->setValue(Settings.SunDirection);
	ui->SunTiltSpinBox->setValue(Settings.SunTilt);

	ui->StudLogoComboBox->setCurrentIndex(qMax(0, ui->StudLogoComboBox->findData(Settings.StudLogo)));

	ui->ExecutableEdit->setText(QDir::toNativeSeparators(Settings.ExecutablePath));
	ui->LDrawEdit->setText(QDir::toNativeSeparators(Settings.LDrawPath));
	ui->DeviceComboBox->setCurrentText(Settings.Device);

	UpdateControls();
}

lcEyesightSettings lcEyesightSettingsDialog::GetSettings() const
{
	lcEyesightSettings Settings;

	Settings.ExecutablePath = QDir::fromNativeSeparators(ui->ExecutableEdit->text().trimmed());
	Settings.LDrawPath = QDir::fromNativeSeparators(ui->LDrawEdit->text().trimmed());
	Settings.Device = ui->DeviceComboBox->currentText();
	Settings.RenderScope = static_cast<lcRenderScope>(ui->RenderScopeComboBox->currentData().toInt());
	Settings.SelectedCamera = ui->RenderCameraComboBox->currentIndex();

	Settings.PresetName = ui->PresetComboBox->currentData().toString();
	Settings.Width = ui->WidthEdit->validator()->locale().toInt(ui->WidthEdit->text());
	Settings.Height = ui->HeightEdit->validator()->locale().toInt(ui->HeightEdit->text());
	Settings.Quality = ui->QualityComboBox->currentData().toString();
	Settings.CustomSamples = mCustomSamples;
	Settings.Background = ui->BackgroundComboBox->currentData().toString();
	Settings.BackgroundColor = mBackgroundColor;
	Settings.GroundShadow = ui->GroundShadowCheckBox->isChecked();

	Settings.Environment = ui->EnvironmentComboBox->currentData().toString();
	Settings.EnvironmentMap = QDir::fromNativeSeparators(ui->EnvironmentMapEdit->text().trimmed());
	Settings.Brightness = ui->BrightnessSpinBox->value();
	Settings.LightStrength = ui->LightStrengthSpinBox->value();
	Settings.Haze = ui->HazeSpinBox->value();
	Settings.SunDirection = ui->SunDirectionSpinBox->value();
	Settings.SunTilt = ui->SunTiltSpinBox->value();

	Settings.StudLogo = ui->StudLogoComboBox->currentData().toString();

	return Settings;
}

void lcEyesightSettingsDialog::UpdateControls()
{
	const QString Environment = ui->EnvironmentComboBox->currentData().toString();
	const bool Custom = Environment == QLatin1String("custom");
	const bool Plain = Environment == QLatin1String("plain");
	const bool CustomQuality = ui->QualityComboBox->currentData().toString() == QLatin1String("custom");

	auto SetRowEnabled = [](QFormLayout* Layout, QWidget* Field, bool Enabled)
	{
		Field->setEnabled(Enabled);

		if (QWidget* Label = Layout->labelForField(Field))
			Label->setEnabled(Enabled);
	};

	SetRowEnabled(ui->ImageLayout, ui->SamplesSpinBox, CustomQuality);

	// The samples field shows the samples of the quality level and keeps the custom value for Custom.
	lcEyesightSettings Settings;
	Settings.Quality = ui->QualityComboBox->currentData().toString();
	Settings.CustomSamples = mCustomSamples;

	const QSignalBlocker Blocker(ui->SamplesSpinBox);
	ui->SamplesSpinBox->setValue(Settings.GetSamples());

	SetRowEnabled(ui->SceneLayout, ui->EnvironmentMapRow, Custom);
	SetRowEnabled(ui->SceneLayout, ui->BrightnessSpinBox, !Plain);
	SetRowEnabled(ui->SceneLayout, ui->SunDirectionSpinBox, !Plain);
	SetRowEnabled(ui->SceneLayout, ui->SunTiltSpinBox, !Plain);
	ui->GroundShadowCheckBox->setEnabled(!Plain);
	ui->BackgroundColorButton->setVisible(ui->BackgroundComboBox->currentData().toString() == QLatin1String("color"));
}

void lcEyesightSettingsDialog::UpdateBackgroundColorButton()
{
	QPixmap Pixmap(16, 16);
	Pixmap.fill(mBackgroundColor);
	ui->BackgroundColorButton->setIcon(Pixmap);
}

void lcEyesightSettingsDialog::ChooseBackgroundColor()
{
	const QColor Color = QColorDialog::getColor(mBackgroundColor, this, tr("Select Background Color"));

	if (!Color.isValid())
		return;

	mBackgroundColor = Color;
	UpdateBackgroundColorButton();
	UpdatePresetState();
}

void lcEyesightSettingsDialog::UpdatePresetList(const QString& CurrentName)
{
	const QSignalBlocker Blocker(ui->PresetComboBox);
	ui->PresetComboBox->clear();

	for (const QString& Name : mPresets.keys())
		ui->PresetComboBox->addItem(Name, Name);

	if (!mPresets.isEmpty())
		ui->PresetComboBox->insertSeparator(ui->PresetComboBox->count());

	ui->PresetComboBox->addItem(tr("Default"));
	ui->PresetComboBox->setCurrentIndex(CurrentName.isEmpty() ? ui->PresetComboBox->count() - 1 : ui->PresetComboBox->findData(CurrentName));
	UpdatePresetState();
}

void lcEyesightSettingsDialog::UpdatePresetState()
{
	const QString Name = ui->PresetComboBox->currentData().toString();
	const QJsonObject Preset = Name.isEmpty() ? lcEyesightSettings().GetScenePreset() : mPresets.value(Name).toObject();
	QString Label = Name.isEmpty() ? tr("Default") : Name;

	if (GetSettings().GetScenePreset() != Preset)
		Label += QLatin1String(" *");

	ui->PresetComboBox->setItemText(ui->PresetComboBox->currentIndex(), Label);
	ui->PresetDeleteButton->setEnabled(!Name.isEmpty());
}

void lcEyesightSettingsDialog::ApplyPreset()
{
	const QString Name = ui->PresetComboBox->currentData().toString();
	lcEyesightSettings Settings = GetSettings();
	Settings.SetScenePreset(Name.isEmpty() ? lcEyesightSettings().GetScenePreset() : mPresets.value(Name).toObject());
	SetControls(Settings);
	UpdatePresetList(Name);
}

void lcEyesightSettingsDialog::SavePreset()
{
	if (!ValidateScene())
		return;

	bool Ok;
	const QString Name = QInputDialog::getText(this, tr("Save Preset"), tr("Preset Name:"), QLineEdit::Normal, ui->PresetComboBox->currentData().toString(), &Ok).trimmed();

	if (!Ok)
		return;

	if (Name.isEmpty())
	{
		QMessageBox::information(this, tr("Save Preset"), tr("Preset name cannot be empty."));
		return;
	}

	if (Name == tr("Default"))
	{
		QMessageBox::information(this, tr("Save Preset"), tr("Cannot overwrite the default preset."));
		return;
	}

	if (mPresets.contains(Name))
	{
		const QString Question = tr("Are you sure you want to overwrite the preset '%1'?").arg(Name);

		if (QMessageBox::question(this, tr("Overwrite Preset"), Question, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
			return;
	}

	mPresets[Name] = GetSettings().GetScenePreset();
	lcSaveEyesightPresets(mPresets);

	UpdatePresetList(Name);
}

void lcEyesightSettingsDialog::DeletePreset()
{
	const QString Name = ui->PresetComboBox->currentData().toString();

	if (Name.isEmpty())
		return;

	const QString Question = tr("Are you sure you want to delete the preset '%1'?").arg(Name);

	if (QMessageBox::question(this, tr("Delete Preset"), Question, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
		return;

	mPresets.remove(Name);
	lcSaveEyesightPresets(mPresets);

	UpdatePresetList(QString());
}

bool lcEyesightSettingsDialog::ValidateScene()
{
	bool WidthOk, HeightOk;
	ui->WidthEdit->validator()->locale().toInt(ui->WidthEdit->text(), &WidthOk);
	ui->HeightEdit->validator()->locale().toInt(ui->HeightEdit->text(), &HeightOk);

	if (!WidthOk || !ui->WidthEdit->hasAcceptableInput())
	{
		QMessageBox::information(this, windowTitle(), tr("Please enter a width between 1 and %1 pixels.").arg(QString::number(LC_MAX_IMAGE_DIMENSION)));
		ui->WidthEdit->setFocus();
		return false;
	}

	if (!HeightOk || !ui->HeightEdit->hasAcceptableInput())
	{
		QMessageBox::information(this, windowTitle(), tr("Please enter a height between 1 and %1 pixels.").arg(QString::number(LC_MAX_IMAGE_DIMENSION)));
		ui->HeightEdit->setFocus();
		return false;
	}

	if (ui->EnvironmentComboBox->currentData().toString() == QLatin1String("custom") && !QFileInfo(QDir::fromNativeSeparators(ui->EnvironmentMapEdit->text().trimmed())).isReadable())
	{
		QMessageBox::information(this, windowTitle(), tr("Please choose an HDR image for the Custom HDR Image environment."));
		ui->EnvironmentMapEdit->setFocus();
		return false;
	}

	return true;
}

void lcEyesightSettingsDialog::accept()
{
	if (ValidateScene())
		QDialog::accept();
}

#endif // !LC_DISABLE_RENDER_DIALOG
