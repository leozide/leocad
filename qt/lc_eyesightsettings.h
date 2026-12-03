#pragma once

#if !LC_DISABLE_RENDER_DIALOG

// Settings of the eyesight-ng render mode. The scene part (image size, quality and the
// look of the scene) can be saved as named scene templates; the executable, the LDraw
// library and the device belong to the computer and are not part of a template.
struct lcEyesightSettings
{
	QString ExecutablePath;
	QString LDrawPath;
	QString Device;

	int Width = 1280;
	int Height = 720;
	QString Quality;
	int CustomSamples = 128;
	QString Environment;
	QString EnvironmentMap;
	int Brightness = 100;
	int LightStrength = 100;
	int Haze = 0;
	int SunDirection = 0;
	int SunTilt = 0;
	QString Background;
	QColor BackgroundColor = Qt::white;
	bool GroundShadow = true;
	QString StudLogo;

	static lcEyesightSettings Load();
	static QString FindEyesightExecutable();
	static QString GetDownloadUrl();
	void Save() const;

	QJsonObject GetSceneTemplate() const;
	void SetSceneTemplate(const QJsonObject& Template);

	int GetSamples() const;
	QStringList GetSceneArguments() const;
};

class lcEyesightSettingsDialog : public QDialog
{
	Q_OBJECT

public:
	lcEyesightSettingsDialog(QWidget* Parent, const lcEyesightSettings& Settings, const QString& DefaultLDrawPath);

	lcEyesightSettings GetSettings() const;

protected slots:
	void accept() override;

protected:
	void SetControls(const lcEyesightSettings& Settings);
	void UpdateControls();
	void UpdateBackgroundColorButton();
	void ChooseBackgroundColor();
	void UpdateTemplateList(const QString& CurrentName);
	void ApplyTemplate();
	void SaveTemplate();
	void DeleteTemplate();
	QLineEdit* AddPathRow(QFormLayout* Layout, const QString& Label, const QString& ToolTip, std::function<QString(const QString&)> Browse);

	QComboBox* mTemplateComboBox;
	QPushButton* mTemplateSaveButton;
	QPushButton* mTemplateDeleteButton;

	QLineEdit* mWidthEdit;
	QLineEdit* mHeightEdit;
	QComboBox* mQualityComboBox;
	QSpinBox* mSamplesSpinBox;
	int mCustomSamples = 128;

	QComboBox* mEnvironmentComboBox;
	QLineEdit* mEnvironmentMapEdit;
	QSpinBox* mBrightnessSpinBox;
	QSpinBox* mLightStrengthSpinBox;
	QSpinBox* mHazeSpinBox;
	QSpinBox* mSunDirectionSpinBox;
	QSpinBox* mSunTiltSpinBox;
	QComboBox* mBackgroundComboBox;
	QToolButton* mBackgroundColorButton;
	QColor mBackgroundColor;
	QCheckBox* mGroundShadowCheckBox;

	QComboBox* mStudLogoComboBox;

	QLineEdit* mExecutableEdit;
	QLineEdit* mLDrawEdit;
	QComboBox* mDeviceComboBox;

	QFormLayout* mSceneLayout;
	QFormLayout* mImageLayout;
};

#endif // !LC_DISABLE_RENDER_DIALOG
