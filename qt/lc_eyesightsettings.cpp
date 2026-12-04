#include "lc_global.h"
#include "lc_eyesightsettings.h"
#include "lc_profile.h"
#include "lc_library.h"
#include "lc_application.h"
#include "lc_qutils.h"

#if !LC_DISABLE_RENDER_DIALOG

namespace
{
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
	int lcEyesightStudLogoFromStudStyle(lcStudStyle StudStyle)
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

	// eyesight-ng renamed its "studio" environment, briefly called "indoor", to "lightbox";
	// earlier settings and templates keep working.
	QString lcEyesightEnvironmentName(const QString& Environment)
	{
		return Environment == QLatin1String("studio") || Environment == QLatin1String("indoor") ? QStringLiteral("lightbox") : Environment;
	}

	QJsonObject lcEyesightLoadTemplates()
	{
		return QJsonDocument::fromJson(lcGetProfileString(LC_PROFILE_EYESIGHT_SCENE_TEMPLATES).toUtf8()).object();
	}

	void lcEyesightSaveTemplates(const QJsonObject& Templates)
	{
		lcSetProfileString(LC_PROFILE_EYESIGHT_SCENE_TEMPLATES, QString::fromUtf8(QJsonDocument(Templates).toJson(QJsonDocument::Compact)));
	}
}

lcEyesightSettings lcEyesightSettings::Load()
{
	lcEyesightSettings Settings;

	Settings.ExecutablePath = lcGetProfileString(LC_PROFILE_EYESIGHT_PATH);

	if (Settings.ExecutablePath.isEmpty())
		Settings.ExecutablePath = FindEyesightExecutable();
	Settings.LDrawPath = lcGetProfileString(LC_PROFILE_EYESIGHT_LDRAW_PATH);
	Settings.Device = lcGetProfileString(LC_PROFILE_EYESIGHT_DEVICE);
	Settings.Width = lcGetProfileInt(LC_PROFILE_RENDER_WIDTH);
	Settings.Height = lcGetProfileInt(LC_PROFILE_RENDER_HEIGHT);
	Settings.Quality = lcGetProfileString(LC_PROFILE_EYESIGHT_QUALITY);
	Settings.CustomSamples = lcGetProfileInt(LC_PROFILE_EYESIGHT_SAMPLES);
	Settings.Environment = lcEyesightEnvironmentName(lcGetProfileString(LC_PROFILE_EYESIGHT_ENVIRONMENT));
	Settings.EnvironmentMap = lcGetProfileString(LC_PROFILE_EYESIGHT_ENVIRONMENT_MAP);
	Settings.Brightness = lcGetProfileInt(LC_PROFILE_EYESIGHT_ENVIRONMENT_INTENSITY);
	Settings.LightStrength = lcGetProfileInt(LC_PROFILE_EYESIGHT_LIGHT_INTENSITY);
	Settings.Haze = lcGetProfileInt(LC_PROFILE_EYESIGHT_HAZE);
	Settings.SunDirection = lcGetProfileInt(LC_PROFILE_EYESIGHT_SUN_DIRECTION);
	Settings.SunTilt = lcGetProfileInt(LC_PROFILE_EYESIGHT_SUN_TILT);
	Settings.Background = lcGetProfileString(LC_PROFILE_EYESIGHT_BACKGROUND);
	Settings.BackgroundColor = QColor(lcGetProfileString(LC_PROFILE_EYESIGHT_BACKGROUND_COLOR));
	Settings.GroundShadow = lcGetProfileInt(LC_PROFILE_EYESIGHT_GROUND_SHADOW) != 0;
	Settings.StudLogo = lcGetProfileString(LC_PROFILE_EYESIGHT_STUD_LOGO);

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

void lcEyesightSettings::Save() const
{
	lcSetProfileString(LC_PROFILE_EYESIGHT_PATH, ExecutablePath);
	lcSetProfileString(LC_PROFILE_EYESIGHT_LDRAW_PATH, LDrawPath);
	lcSetProfileString(LC_PROFILE_EYESIGHT_DEVICE, Device);
	lcSetProfileInt(LC_PROFILE_RENDER_WIDTH, Width);
	lcSetProfileInt(LC_PROFILE_RENDER_HEIGHT, Height);
	lcSetProfileString(LC_PROFILE_EYESIGHT_QUALITY, Quality);
	lcSetProfileInt(LC_PROFILE_EYESIGHT_SAMPLES, CustomSamples);
	lcSetProfileString(LC_PROFILE_EYESIGHT_ENVIRONMENT, Environment);
	lcSetProfileString(LC_PROFILE_EYESIGHT_ENVIRONMENT_MAP, EnvironmentMap);
	lcSetProfileInt(LC_PROFILE_EYESIGHT_ENVIRONMENT_INTENSITY, Brightness);
	lcSetProfileInt(LC_PROFILE_EYESIGHT_LIGHT_INTENSITY, LightStrength);
	lcSetProfileInt(LC_PROFILE_EYESIGHT_HAZE, Haze);
	lcSetProfileInt(LC_PROFILE_EYESIGHT_SUN_DIRECTION, SunDirection);
	lcSetProfileInt(LC_PROFILE_EYESIGHT_SUN_TILT, SunTilt);
	lcSetProfileString(LC_PROFILE_EYESIGHT_BACKGROUND, Background);
	lcSetProfileString(LC_PROFILE_EYESIGHT_BACKGROUND_COLOR, BackgroundColor.name());
	lcSetProfileInt(LC_PROFILE_EYESIGHT_GROUND_SHADOW, GroundShadow ? 1 : 0);
	lcSetProfileString(LC_PROFILE_EYESIGHT_STUD_LOGO, StudLogo);
}

QJsonObject lcEyesightSettings::GetSceneTemplate() const
{
	QJsonObject Template;

	Template[QLatin1String("Width")] = Width;
	Template[QLatin1String("Height")] = Height;
	Template[QLatin1String("Quality")] = Quality;
	Template[QLatin1String("Samples")] = CustomSamples;
	Template[QLatin1String("Environment")] = Environment;
	Template[QLatin1String("EnvironmentMap")] = EnvironmentMap;
	Template[QLatin1String("Brightness")] = Brightness;
	Template[QLatin1String("LightStrength")] = LightStrength;
	Template[QLatin1String("Haze")] = Haze;
	Template[QLatin1String("SunDirection")] = SunDirection;
	Template[QLatin1String("SunTilt")] = SunTilt;
	Template[QLatin1String("Background")] = Background;
	Template[QLatin1String("BackgroundColor")] = BackgroundColor.name();
	Template[QLatin1String("GroundShadow")] = GroundShadow;
	Template[QLatin1String("StudLogo")] = StudLogo;

	return Template;
}

void lcEyesightSettings::SetSceneTemplate(const QJsonObject& Template)
{
	Width = Template.value(QLatin1String("Width")).toInt(Width);
	Height = Template.value(QLatin1String("Height")).toInt(Height);
	Quality = Template.value(QLatin1String("Quality")).toString(Quality);
	CustomSamples = Template.value(QLatin1String("Samples")).toInt(CustomSamples);
	Environment = lcEyesightEnvironmentName(Template.value(QLatin1String("Environment")).toString(Environment));
	EnvironmentMap = Template.value(QLatin1String("EnvironmentMap")).toString(EnvironmentMap);
	Brightness = Template.value(QLatin1String("Brightness")).toInt(Brightness);
	LightStrength = Template.value(QLatin1String("LightStrength")).toInt(LightStrength);
	Haze = Template.value(QLatin1String("Haze")).toInt(Haze);
	SunDirection = Template.value(QLatin1String("SunDirection")).toInt(SunDirection);
	SunTilt = Template.value(QLatin1String("SunTilt")).toInt(SunTilt);
	Background = Template.value(QLatin1String("Background")).toString(Background);
	BackgroundColor = QColor(Template.value(QLatin1String("BackgroundColor")).toString(BackgroundColor.name()));
	GroundShadow = Template.value(QLatin1String("GroundShadow")).toBool(GroundShadow);
	StudLogo = Template.value(QLatin1String("StudLogo")).toString(StudLogo);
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
		StudLogoValue = lcEyesightStudLogoFromStudStyle(lcGetPiecesLibrary()->GetStudStyle());
	else
		StudLogoValue = qBound(0, StudLogo.toInt(), 5);

	Arguments << QLatin1String("--ldraw-stud-logo") << QString::number(StudLogoValue);

	return Arguments;
}

lcEyesightSettingsDialog::lcEyesightSettingsDialog(QWidget* Parent, const lcEyesightSettings& Settings, const QString& DefaultLDrawPath)
	: QDialog(Parent)
{
	setWindowTitle(tr("eyesight-ng Settings"));
	setWhatsThis(tr("<p><b>eyesight-ng Settings</b></p><p>Set the image, the scene around the model and the renderer. Scene templates save the image and scene settings under a name, so you can switch between looks such as a sunny outdoor scene and a night scene.</p><p>Choose OK to save these settings for subsequent renders, or Cancel to keep the previous settings. This dialog does not start rendering.</p>"));

	QVBoxLayout* MainLayout = new QVBoxLayout(this);

	// Scene templates.
	QGroupBox* TemplateGroup = new QGroupBox(tr("Scene Templates"), this);
	TemplateGroup->setWhatsThis(tr("<p><b>Scene Templates</b></p><p>Load a saved set of image and scene settings, or save the current one under a name. The executable, the LDraw library and the device are not part of a template.</p><p>Saved and deleted templates are kept even if you cancel this dialog.</p>"));
	MainLayout->addWidget(TemplateGroup);

	QHBoxLayout* TemplateLayout = new QHBoxLayout(TemplateGroup);

	mTemplateComboBox = new QComboBox(TemplateGroup);
	mTemplateComboBox->setToolTip(tr("Choose a scene template to load its settings."));
	mTemplateComboBox->setAccessibleName(tr("Scene Template"));
	mTemplateComboBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	TemplateLayout->addWidget(mTemplateComboBox);

	mTemplateSaveButton = new QPushButton(tr("Save..."), TemplateGroup);
	mTemplateSaveButton->setToolTip(tr("Save the current image and scene settings as a named template."));
	TemplateLayout->addWidget(mTemplateSaveButton);

	mTemplateDeleteButton = new QPushButton(tr("Delete"), TemplateGroup);
	mTemplateDeleteButton->setToolTip(tr("Delete the selected scene template."));
	TemplateLayout->addWidget(mTemplateDeleteButton);

	// Image.
	QGroupBox* ImageGroup = new QGroupBox(tr("Image"), this);
	MainLayout->addWidget(ImageGroup);
	mImageLayout = new QFormLayout(ImageGroup);

	mWidthEdit = new QLineEdit(ImageGroup);
	mWidthEdit->setValidator(new QIntValidator(1, LC_MAX_IMAGE_DIMENSION, mWidthEdit));
	mWidthEdit->setToolTip(tr("Set the rendered image width in pixels (1 to 32768)."));
	mImageLayout->addRow(tr("Width:"), mWidthEdit);

	mHeightEdit = new QLineEdit(ImageGroup);
	mHeightEdit->setValidator(new QIntValidator(1, LC_MAX_IMAGE_DIMENSION, mHeightEdit));
	mHeightEdit->setToolTip(tr("Set the rendered image height in pixels (1 to 32768)."));
	mImageLayout->addRow(tr("Height:"), mHeightEdit);

	mQualityComboBox = new QComboBox(ImageGroup);
	mQualityComboBox->addItem(tr("Preview (64 samples)"), QLatin1String("preview"));
	mQualityComboBox->addItem(tr("Standard (256 samples)"), QLatin1String("standard"));
	mQualityComboBox->addItem(tr("Fine (1024 samples)"), QLatin1String("fine"));
	mQualityComboBox->addItem(tr("Custom"), QLatin1String("custom"));
	mQualityComboBox->setToolTip(tr("Choose how many samples per pixel are rendered; more samples reduce noise but take longer."));
	mQualityComboBox->setWhatsThis(tr("<p><b>Quality</b></p><p>Preview renders quickly with some noise, Standard suits most images and Fine takes longest for the cleanest result. Custom uses the number of samples you enter.</p>"));
	mImageLayout->addRow(tr("Quality:"), mQualityComboBox);

	mSamplesSpinBox = new QSpinBox(ImageGroup);
	mSamplesSpinBox->setRange(1, 65536);
	mSamplesSpinBox->setToolTip(tr("Set the number of samples per pixel for the Custom quality."));
	mImageLayout->addRow(tr("Samples:"), mSamplesSpinBox);

	mBackgroundComboBox = new QComboBox(ImageGroup);
	mBackgroundComboBox->addItem(tr("Environment"), QLatin1String("environment"));
	mBackgroundComboBox->addItem(tr("Color"), QLatin1String("color"));
	mBackgroundComboBox->addItem(tr("Transparent"), QLatin1String("transparent"));
	mBackgroundComboBox->setToolTip(tr("Choose what fills the image behind the model."));
	mBackgroundComboBox->setWhatsThis(tr("<p><b>Background</b></p><p>Environment shows the sky, the lightbox or the HDR image behind the model. Color shows a plain color instead, and Transparent leaves the background empty; save the image as PNG to keep the transparency. The shadows on the floor stay, and the environment still lights the model in every case.</p>"));

	QWidget* BackgroundRow = new QWidget(ImageGroup);
	QHBoxLayout* BackgroundLayout = new QHBoxLayout(BackgroundRow);
	BackgroundLayout->setContentsMargins(0, 0, 0, 0);
	BackgroundLayout->addWidget(mBackgroundComboBox, 1);

	mBackgroundColorButton = new QToolButton(BackgroundRow);
	mBackgroundColorButton->setToolTip(tr("Choose the background color."));
	mBackgroundColorButton->setAccessibleName(tr("Background Color"));
	BackgroundLayout->addWidget(mBackgroundColorButton);

	mImageLayout->addRow(tr("Background:"), BackgroundRow);

	// Scene.
	QGroupBox* SceneGroup = new QGroupBox(tr("Scene"), this);
	MainLayout->addWidget(SceneGroup);
	mSceneLayout = new QFormLayout(SceneGroup);

	mEnvironmentComboBox = new QComboBox(SceneGroup);
	mEnvironmentComboBox->addItem(tr("Outdoor"), QLatin1String("outdoor"));
	mEnvironmentComboBox->addItem(tr("Lightbox"), QLatin1String("lightbox"));
	mEnvironmentComboBox->addItem(tr("Night"), QLatin1String("night"));
	mEnvironmentComboBox->addItem(tr("Night Courtyard"), QLatin1String("night-courtyard"));
	mEnvironmentComboBox->addItem(tr("Night Street"), QLatin1String("night-street"));
	mEnvironmentComboBox->addItem(tr("Space"), QLatin1String("space"));
	mEnvironmentComboBox->addItem(tr("Plain"), QLatin1String("plain"));
	mEnvironmentComboBox->addItem(tr("Custom HDR Image"), QLatin1String("custom"));
	mEnvironmentComboBox->setToolTip(tr("Choose the light and background eyesight-ng adds around the model."));
	mEnvironmentComboBox->setWhatsThis(tr("<p><b>Environment</b></p><p>Outdoor lights the model with a sunny sky, Lightbox with the soft light of a room with large soft boxes, the night scenes with distant lights, lamps or streetlights under a dark sky; they add a floor that catches shadows. Space shows a starry sky with a small bright sun and lets the model float without a floor. Plain adds no sky, floor or light rig, only two default lights. Custom HDR Image lights the model with an HDR image of your choice, such as a night sky, and adds the floor.</p><p>Lights placed in the model are added to the environment and replace its default light rig.</p>"));
	mSceneLayout->addRow(tr("Environment:"), mEnvironmentComboBox);

	mEnvironmentMapEdit = AddPathRow(mSceneLayout, tr("HDR Image:"), tr("Set the HDR image that lights the model and fills the background when the environment is Custom HDR Image."), [this](const QString& Path)
	{
		return QFileDialog::getOpenFileName(this, tr("Select HDR Image"), Path, tr("HDR Images (*.hdr *.exr);;All Files (*.*)"));
	});

	mBrightnessSpinBox = new QSpinBox(SceneGroup);
	mBrightnessSpinBox->setRange(0, 1000);
	mBrightnessSpinBox->setSingleStep(10);
	mBrightnessSpinBox->setSuffix(QLatin1String(" %"));
	mBrightnessSpinBox->setToolTip(tr("Scale the light of the environment; lower it for a night scene lit by the lights in the model."));
	mBrightnessSpinBox->setWhatsThis(tr("<p><b>Brightness</b></p><p>Scales the light and background of the environment, 100 % keeps it as it is. Lower it, for example to 5 %, for a dark scene that the lights placed in the model light up. It does not change the lights in the model.</p>"));
	mSceneLayout->addRow(tr("Brightness:"), mBrightnessSpinBox);

	mLightStrengthSpinBox = new QSpinBox(SceneGroup);
	mLightStrengthSpinBox->setRange(0, 1000);
	mLightStrengthSpinBox->setSingleStep(10);
	mLightStrengthSpinBox->setSuffix(QLatin1String(" %"));
	mLightStrengthSpinBox->setToolTip(tr("Scale the lights placed in the model."));
	mLightStrengthSpinBox->setWhatsThis(tr("<p><b>Model Lights</b></p><p>Scales the strength of all lights placed in the model, 100 % keeps them as they are. It does not change the light of the environment, which Brightness sets.</p>"));
	mSceneLayout->addRow(tr("Model Lights:"), mLightStrengthSpinBox);

	mHazeSpinBox = new QSpinBox(SceneGroup);
	mHazeSpinBox->setRange(0, 50);
	mHazeSpinBox->setSuffix(QLatin1String(" %"));
	mHazeSpinBox->setSpecialValueText(tr("Off"));
	mHazeSpinBox->setToolTip(tr("Show the beams of the lights placed in the model in a light haze."));
	mHazeSpinBox->setWhatsThis(tr("<p><b>Light Beams</b></p><p>Fills the scene with a haze that only the lights placed in the model light up, so their beams become visible; the haze itself is not shown. 3 % is a light haze, higher values give stronger beams. Off by default.</p><p>It also switches eyesight-ng to its physical light model, in which the lights shine through transparent parts and light the ground. Rendering takes longer.</p>"));
	mSceneLayout->addRow(tr("Light Beams:"), mHazeSpinBox);

	mSunDirectionSpinBox = new QSpinBox(SceneGroup);
	mSunDirectionSpinBox->setRange(-180, 180);
	mSunDirectionSpinBox->setSingleStep(15);
	mSunDirectionSpinBox->setWrapping(true);
	mSunDirectionSpinBox->setSuffix(QString::fromUtf8("°"));
	mSunDirectionSpinBox->setToolTip(tr("Turn the environment and its sun around the model."));
	mSunDirectionSpinBox->setWhatsThis(tr("<p><b>Sun Direction</b></p><p>Turns the environment around the vertical axis, which moves the sun and the shadows around the model. 0° keeps the default, where the outdoor sun comes from the front left.</p>"));
	mSceneLayout->addRow(tr("Sun Direction:"), mSunDirectionSpinBox);

	mSunTiltSpinBox = new QSpinBox(SceneGroup);
	mSunTiltSpinBox->setRange(-90, 90);
	mSunTiltSpinBox->setSingleStep(5);
	mSunTiltSpinBox->setSuffix(QString::fromUtf8("°"));
	mSunTiltSpinBox->setToolTip(tr("Tilt the environment to raise or lower the sun."));
	mSunTiltSpinBox->setWhatsThis(tr("<p><b>Sun Tilt</b></p><p>Tilts the environment around the horizontal axis, which raises or lowers the sun. The horizon of the background tilts with it, so keep small values when the background is visible.</p>"));
	mSceneLayout->addRow(tr("Sun Tilt:"), mSunTiltSpinBox);

	mGroundShadowCheckBox = new QCheckBox(tr("Ground Shadow"), SceneGroup);
	mGroundShadowCheckBox->setToolTip(tr("Show the shadow of the model on an invisible floor."));
	mGroundShadowCheckBox->setWhatsThis(tr("<p><b>Ground Shadow</b></p><p>Places an invisible floor under the model that only shows the shadows falling on it. Turn it off for a model that floats in front of the background. Plain has no floor.</p>"));
	mSceneLayout->addRow(QString(), mGroundShadowCheckBox);

	// Surface.
	QGroupBox* SurfaceGroup = new QGroupBox(tr("Surface"), this);
	MainLayout->addWidget(SurfaceGroup);
	QFormLayout* SurfaceLayout = new QFormLayout(SurfaceGroup);

	mStudLogoComboBox = new QComboBox(SurfaceGroup);
	mStudLogoComboBox->addItem(tr("Same as Stud Style"), QLatin1String("leocad"));
	mStudLogoComboBox->addItem(tr("No Logo"), QLatin1String("0"));
	mStudLogoComboBox->addItem(tr("Thin Lines Logo"), QLatin1String("1"));
	mStudLogoComboBox->addItem(tr("Outline Logo"), QLatin1String("2"));
	mStudLogoComboBox->addItem(tr("Sharp Top Logo"), QLatin1String("3"));
	mStudLogoComboBox->addItem(tr("Rounded Top Logo"), QLatin1String("4"));
	mStudLogoComboBox->addItem(tr("Flattened Logo"), QLatin1String("5"));
	mStudLogoComboBox->setToolTip(tr("Choose the logo on the studs."));
	mStudLogoComboBox->setWhatsThis(tr("<p><b>Stud Logo</b></p><p>Choose the logo eyesight-ng puts on the studs. Same as Stud Style follows the stud style of the LeoCAD preferences. The logo shapes come from the LDraw library.</p>"));
	SurfaceLayout->addRow(tr("Stud Logo:"), mStudLogoComboBox);

	// Renderer.
	QGroupBox* RendererGroup = new QGroupBox(tr("Renderer"), this);
	MainLayout->addWidget(RendererGroup);
	QFormLayout* RendererLayout = new QFormLayout(RendererGroup);

	mExecutableEdit = AddPathRow(RendererLayout, tr("Executable:"), tr("Set the path of the eyesight-ng executable."), [this](const QString& Path)
	{
#ifdef Q_OS_WIN
		return QFileDialog::getOpenFileName(this, tr("Select eyesight-ng Executable"), Path, tr("Executable Files (*.exe);;All Files (*.*)"));
#else
		return QFileDialog::getOpenFileName(this, tr("Select eyesight-ng Executable"), Path);
#endif
	});

	QLabel* DownloadLabel = new QLabel(tr("eyesight-ng is a free renderer that runs as a separate program. <a href=\"%1\">Download eyesight-ng</a>").arg(lcEyesightSettings::GetDownloadUrl()), RendererGroup);
	DownloadLabel->setOpenExternalLinks(true);
	DownloadLabel->setWordWrap(true);
	RendererLayout->addRow(QString(), DownloadLabel);

	mLDrawEdit = AddPathRow(RendererLayout, tr("LDraw Library:"), tr("Set the LDraw library eyesight-ng reads parts from, a folder or a zip file such as complete.zip. Leave empty to use the parts library of LeoCAD."), [this](const QString& Path)
	{
		return QFileDialog::getExistingDirectory(this, tr("Select LDraw Library Folder"), Path);
	});

	mLDrawEdit->setPlaceholderText(QDir::toNativeSeparators(DefaultLDrawPath));

	mDeviceComboBox = new QComboBox(RendererGroup);
#ifdef Q_OS_MACOS
	mDeviceComboBox->addItems({ QLatin1String("CPU"), QLatin1String("METAL") });
#else
	mDeviceComboBox->addItems({ QLatin1String("CPU"), QLatin1String("CUDA"), QLatin1String("HIP"), QLatin1String("ONEAPI") });
#endif
	mDeviceComboBox->setToolTip(tr("Choose the device eyesight-ng renders on."));
	RendererLayout->addRow(tr("Device:"), mDeviceComboBox);

	for (QFormLayout* Layout : { mImageLayout, mSceneLayout, SurfaceLayout, RendererLayout })
	{
		for (int Row = 0; Row < Layout->rowCount(); Row++)
		{
			QLayoutItem* FieldItem = Layout->itemAt(Row, QFormLayout::FieldRole);
			QWidget* Field = FieldItem ? FieldItem->widget() : nullptr;
			QLabel* Label = Field ? qobject_cast<QLabel*>(Layout->labelForField(Field)) : nullptr;

			if (!Label)
				continue;

			// A path or background row is a plain widget that holds the control and its button.
			QWidget* Control = Field;

			if (Field->metaObject() == &QWidget::staticMetaObject)
			{
				if (QLineEdit* PathEdit = Field->findChild<QLineEdit*>())
					Control = PathEdit;
				else if (QComboBox* ComboBox = Field->findChild<QComboBox*>())
					Control = ComboBox;
			}

			if (Control->whatsThis().isEmpty())
				Control->setWhatsThis(Control->toolTip());

			Label->setBuddy(Control);
			Label->setToolTip(Control->toolTip());
			Label->setWhatsThis(Control->whatsThis());
		}
	}

	QDialogButtonBox* ButtonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Help, Qt::Horizontal, this);
	MainLayout->addWidget(ButtonBox);
	lcSetupDialogHelp(this, ButtonBox);

	connect(ButtonBox, &QDialogButtonBox::accepted, this, &lcEyesightSettingsDialog::accept);
	connect(ButtonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(mQualityComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdateControls);
	connect(mSamplesSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int Value)
	{
		if (mQualityComboBox->currentData().toString() == QLatin1String("custom"))
			mCustomSamples = Value;
	});
	connect(mEnvironmentComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdateControls);
	connect(mBackgroundComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &lcEyesightSettingsDialog::UpdateControls);
	connect(mBackgroundColorButton, &QToolButton::clicked, this, &lcEyesightSettingsDialog::ChooseBackgroundColor);
	connect(mTemplateComboBox, QOverload<int>::of(&QComboBox::activated), this, &lcEyesightSettingsDialog::ApplyTemplate);
	connect(mTemplateSaveButton, &QPushButton::clicked, this, &lcEyesightSettingsDialog::SaveTemplate);
	connect(mTemplateDeleteButton, &QPushButton::clicked, this, &lcEyesightSettingsDialog::DeleteTemplate);

	SetControls(Settings);
	UpdateTemplateList(QString());
}

QLineEdit* lcEyesightSettingsDialog::AddPathRow(QFormLayout* Layout, const QString& Label, const QString& ToolTip, std::function<QString(const QString&)> Browse)
{
	QWidget* Row = new QWidget(this);
	QHBoxLayout* RowLayout = new QHBoxLayout(Row);
	RowLayout->setContentsMargins(0, 0, 0, 0);

	QLineEdit* Edit = new QLineEdit(Row);
	Edit->setToolTip(ToolTip);
	Edit->setMinimumWidth(320);
	RowLayout->addWidget(Edit);

	QToolButton* BrowseButton = new QToolButton(Row);
	BrowseButton->setText(QLatin1String("..."));
	BrowseButton->setToolTip(ToolTip);
	BrowseButton->setAccessibleName(tr("Browse"));
	RowLayout->addWidget(BrowseButton);

	connect(BrowseButton, &QToolButton::clicked, Edit, [Edit, Browse]()
	{
		const QString Result = Browse(Edit->text());

		if (!Result.isEmpty())
			Edit->setText(QDir::toNativeSeparators(Result));
	});

	Layout->addRow(Label, Row);

	return Edit;
}

void lcEyesightSettingsDialog::SetControls(const lcEyesightSettings& Settings)
{
	mWidthEdit->setText(lcFormatIntegerLocalized(Settings.Width, mWidthEdit->validator()->locale()));
	mHeightEdit->setText(lcFormatIntegerLocalized(Settings.Height, mHeightEdit->validator()->locale()));
	mQualityComboBox->setCurrentIndex(qMax(0, mQualityComboBox->findData(Settings.Quality)));
	mCustomSamples = Settings.CustomSamples;
	mBackgroundComboBox->setCurrentIndex(qMax(0, mBackgroundComboBox->findData(Settings.Background)));
	mBackgroundColor = Settings.BackgroundColor.isValid() ? Settings.BackgroundColor : QColor(Qt::white);
	UpdateBackgroundColorButton();
	mGroundShadowCheckBox->setChecked(Settings.GroundShadow);

	mEnvironmentComboBox->setCurrentIndex(qMax(0, mEnvironmentComboBox->findData(Settings.Environment)));
	mEnvironmentMapEdit->setText(QDir::toNativeSeparators(Settings.EnvironmentMap));
	mBrightnessSpinBox->setValue(Settings.Brightness);
	mLightStrengthSpinBox->setValue(Settings.LightStrength);
	mHazeSpinBox->setValue(Settings.Haze);
	mSunDirectionSpinBox->setValue(Settings.SunDirection);
	mSunTiltSpinBox->setValue(Settings.SunTilt);

	mStudLogoComboBox->setCurrentIndex(qMax(0, mStudLogoComboBox->findData(Settings.StudLogo)));

	mExecutableEdit->setText(QDir::toNativeSeparators(Settings.ExecutablePath));
	mLDrawEdit->setText(QDir::toNativeSeparators(Settings.LDrawPath));
	mDeviceComboBox->setCurrentText(Settings.Device);

	UpdateControls();
}

lcEyesightSettings lcEyesightSettingsDialog::GetSettings() const
{
	lcEyesightSettings Settings;

	Settings.ExecutablePath = QDir::fromNativeSeparators(mExecutableEdit->text().trimmed());
	Settings.LDrawPath = QDir::fromNativeSeparators(mLDrawEdit->text().trimmed());
	Settings.Device = mDeviceComboBox->currentText();

	Settings.Width = mWidthEdit->validator()->locale().toInt(mWidthEdit->text());
	Settings.Height = mHeightEdit->validator()->locale().toInt(mHeightEdit->text());
	Settings.Quality = mQualityComboBox->currentData().toString();
	Settings.CustomSamples = mCustomSamples;
	Settings.Background = mBackgroundComboBox->currentData().toString();
	Settings.BackgroundColor = mBackgroundColor;
	Settings.GroundShadow = mGroundShadowCheckBox->isChecked();

	Settings.Environment = mEnvironmentComboBox->currentData().toString();
	Settings.EnvironmentMap = QDir::fromNativeSeparators(mEnvironmentMapEdit->text().trimmed());
	Settings.Brightness = mBrightnessSpinBox->value();
	Settings.LightStrength = mLightStrengthSpinBox->value();
	Settings.Haze = mHazeSpinBox->value();
	Settings.SunDirection = mSunDirectionSpinBox->value();
	Settings.SunTilt = mSunTiltSpinBox->value();

	Settings.StudLogo = mStudLogoComboBox->currentData().toString();

	return Settings;
}

void lcEyesightSettingsDialog::UpdateControls()
{
	const QString Environment = mEnvironmentComboBox->currentData().toString();
	const bool Custom = Environment == QLatin1String("custom");
	const bool Plain = Environment == QLatin1String("plain");
	const bool CustomQuality = mQualityComboBox->currentData().toString() == QLatin1String("custom");

	auto SetRowEnabled = [](QFormLayout* Layout, QWidget* Field, bool Enabled)
	{
		Field->setEnabled(Enabled);

		if (QWidget* Label = Layout->labelForField(Field))
			Label->setEnabled(Enabled);
	};

	SetRowEnabled(mImageLayout, mSamplesSpinBox, CustomQuality);

	// The samples field shows the samples of the quality level and keeps the custom value for Custom.
	lcEyesightSettings Settings;
	Settings.Quality = mQualityComboBox->currentData().toString();
	Settings.CustomSamples = mCustomSamples;

	const QSignalBlocker Blocker(mSamplesSpinBox);
	mSamplesSpinBox->setValue(Settings.GetSamples());

	SetRowEnabled(mSceneLayout, mEnvironmentMapEdit->parentWidget(), Custom);
	SetRowEnabled(mSceneLayout, mBrightnessSpinBox, !Plain);
	SetRowEnabled(mSceneLayout, mSunDirectionSpinBox, !Plain);
	SetRowEnabled(mSceneLayout, mSunTiltSpinBox, !Plain);
	mGroundShadowCheckBox->setEnabled(!Plain);
	mBackgroundColorButton->setVisible(mBackgroundComboBox->currentData().toString() == QLatin1String("color"));
}

void lcEyesightSettingsDialog::UpdateBackgroundColorButton()
{
	QPixmap Pixmap(16, 16);
	Pixmap.fill(mBackgroundColor);
	mBackgroundColorButton->setIcon(Pixmap);
}

void lcEyesightSettingsDialog::ChooseBackgroundColor()
{
	const QColor Color = QColorDialog::getColor(mBackgroundColor, this, tr("Select Background Color"));

	if (!Color.isValid())
		return;

	mBackgroundColor = Color;
	UpdateBackgroundColorButton();
}

void lcEyesightSettingsDialog::UpdateTemplateList(const QString& CurrentName)
{
	const QSignalBlocker Blocker(mTemplateComboBox);
	const QStringList Names = lcEyesightLoadTemplates().keys();

	mTemplateComboBox->clear();
	mTemplateComboBox->addItem(tr("Choose a Template"), QString());
	qobject_cast<QStandardItemModel*>(mTemplateComboBox->model())->item(0)->setEnabled(false);

	for (const QString& Name : Names)
		mTemplateComboBox->addItem(Name, Name);

	mTemplateComboBox->setCurrentIndex(qMax(0, mTemplateComboBox->findData(CurrentName)));
	mTemplateComboBox->setEnabled(!Names.isEmpty());
	mTemplateDeleteButton->setEnabled(!CurrentName.isEmpty() && Names.contains(CurrentName));
}

void lcEyesightSettingsDialog::ApplyTemplate()
{
	const QString Name = mTemplateComboBox->currentData().toString();
	const QJsonObject Templates = lcEyesightLoadTemplates();

	if (Name.isEmpty() || !Templates.contains(Name))
		return;

	lcEyesightSettings Settings = GetSettings();
	Settings.SetSceneTemplate(Templates.value(Name).toObject());
	SetControls(Settings);

	mTemplateDeleteButton->setEnabled(true);
}

void lcEyesightSettingsDialog::SaveTemplate()
{
	bool Ok;
	const QString Name = QInputDialog::getText(this, tr("Save Scene Template"), tr("Template Name:"), QLineEdit::Normal, mTemplateComboBox->currentData().toString(), &Ok).trimmed();

	if (!Ok)
		return;

	if (Name.isEmpty())
	{
		QMessageBox::information(this, tr("Save Scene Template"), tr("Template name cannot be empty."));
		return;
	}

	QJsonObject Templates = lcEyesightLoadTemplates();

	if (Templates.contains(Name))
	{
		const QString Question = tr("Are you sure you want to overwrite the template '%1'?").arg(Name);

		if (QMessageBox::question(this, tr("Overwrite Scene Template"), Question, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
			return;
	}

	Templates[Name] = GetSettings().GetSceneTemplate();
	lcEyesightSaveTemplates(Templates);

	UpdateTemplateList(Name);
}

void lcEyesightSettingsDialog::DeleteTemplate()
{
	const QString Name = mTemplateComboBox->currentData().toString();

	if (Name.isEmpty())
		return;

	const QString Question = tr("Are you sure you want to delete the template '%1'?").arg(Name);

	if (QMessageBox::question(this, tr("Delete Scene Template"), Question, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
		return;

	QJsonObject Templates = lcEyesightLoadTemplates();
	Templates.remove(Name);
	lcEyesightSaveTemplates(Templates);

	UpdateTemplateList(QString());
}

void lcEyesightSettingsDialog::accept()
{
	bool WidthOk, HeightOk;
	mWidthEdit->validator()->locale().toInt(mWidthEdit->text(), &WidthOk);
	mHeightEdit->validator()->locale().toInt(mHeightEdit->text(), &HeightOk);

	if (!WidthOk || !mWidthEdit->hasAcceptableInput())
	{
		QMessageBox::information(this, windowTitle(), tr("Please enter a width between 1 and %1 pixels.").arg(QString::number(LC_MAX_IMAGE_DIMENSION)));
		mWidthEdit->setFocus();
		return;
	}

	if (!HeightOk || !mHeightEdit->hasAcceptableInput())
	{
		QMessageBox::information(this, windowTitle(), tr("Please enter a height between 1 and %1 pixels.").arg(QString::number(LC_MAX_IMAGE_DIMENSION)));
		mHeightEdit->setFocus();
		return;
	}

	if (mEnvironmentComboBox->currentData().toString() == QLatin1String("custom") && !QFileInfo(QDir::fromNativeSeparators(mEnvironmentMapEdit->text().trimmed())).isReadable())
	{
		QMessageBox::information(this, windowTitle(), tr("Please choose an HDR image for the Custom HDR Image environment."));
		mEnvironmentMapEdit->setFocus();
		return;
	}

	QDialog::accept();
}

#endif // !LC_DISABLE_RENDER_DIALOG
