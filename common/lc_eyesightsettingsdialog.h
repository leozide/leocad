#pragma once

#if !LC_DISABLE_RENDER_DIALOG

#include "lc_model.h"

// Settings of the eyesight-ng render mode. The scene part (image size, quality and the
// look of the scene) can be saved as named scene presets; the executable, the LDraw
// library and the device belong to the computer and are not part of a preset.
struct lcEyesightSettings
{
	lcRenderScope RenderScope = lcRenderScope::Model;
	int SelectedCamera = 0;
	QString ExecutablePath;
	QString LDrawPath;
	QString Device;

	QString PresetName;
	int Width = 1280;
	int Height = 720;
	QString Quality = QStringLiteral("standard");
	int CustomSamples = 128;
	QString Environment = QStringLiteral("outdoor");
	QString EnvironmentMap;
	int Brightness = 100;
	int LightStrength = 100;
	int Haze = 0;
	int SunDirection = 0;
	int SunTilt = 0;
	QString Background = QStringLiteral("color");
	QColor BackgroundColor = Qt::white;
	bool GroundShadow = true;
	QString StudLogo = QStringLiteral("leocad");

	static lcEyesightSettings LoadRendererSettings();
	static QString FindEyesightExecutable();
	static QString GetDownloadUrl();
	void SaveRendererSettings() const;

	QJsonObject GetScenePreset() const;
	void SetScenePreset(const QJsonObject& Preset);

	int GetSamples() const;
	QStringList GetSceneArguments() const;
};

namespace Ui {
class lcEyesightSettingsDialog;
}

class lcEyesightSettingsDialog : public QDialog
{
	Q_OBJECT

public:
	lcEyesightSettingsDialog(QWidget* Parent, const lcEyesightSettings& Settings, const QString& DefaultLDrawPath);
	~lcEyesightSettingsDialog() override;

	lcEyesightSettings GetSettings() const;

protected slots:
	void accept() override;

protected:
	void SetControls(const lcEyesightSettings& Settings);
	void UpdateControls();
	void UpdateBackgroundColorButton();
	void ChooseBackgroundColor();
	void UpdatePresetList(const QString& CurrentName);
	void UpdatePresetState();
	void ApplyPreset();
	void SavePreset();
	void DeletePreset();

private:
	bool ValidateScene();

	Ui::lcEyesightSettingsDialog* ui;
	QJsonObject mPresets;
	int mCustomSamples = 128;
	QColor mBackgroundColor;
};

#endif // !LC_DISABLE_RENDER_DIALOG
