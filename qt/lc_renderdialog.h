#pragma once

enum class lcPOVRayRenderQuality
{
	Low,
	Medium,
	High
};

enum class lcRenderDialogMode
{
	RenderPOVRay,
	RenderBlender,
	RenderEyesight
};

#if !LC_DISABLE_RENDER_DIALOG

#include "lc_eyesightsettingsdialog.h"

namespace Ui {
class lcRenderDialog;
}

class lcRenderProcess : public QProcess
{
	Q_OBJECT

public:
	explicit lcRenderProcess(QObject* Parent)
		: QProcess(Parent)
	{
	}
	~lcRenderProcess();
};

// Removes the folder with the model that was opened in Blender when it isn't needed anymore. Belongs to the application, because Blender runs longer than the dialog.
class lcOpenedInBlender : public QObject
{
	Q_OBJECT

public:
	// Something that ends before LauncherTime can be a program that only started Blender. The times are in milliseconds.
	lcOpenedInBlender(const QString& Path, qint64 ProcessId, int LauncherTime, int Interval);
	~lcOpenedInBlender();

protected:
	void Update();
	bool IsRunning() const;

	QString mPath;
	qint64 mProcessId;
	qint64 mStartTime; // Another process can get the same number later.
	int mLauncherTime;
	QElapsedTimer mTime;
	QTimer mTimer;
};

class lcRenderPreviewWidget : public QWidget
{
	Q_OBJECT

public:
	explicit lcRenderPreviewWidget(QWidget* Parent)
		: QWidget(Parent)
	{
	}

	void SetImage(QImage Image)
	{
		mImage = Image;
		mScaledImage = QImage();
		update();
	}

protected:
	void resizeEvent(QResizeEvent* Event) override;
	void paintEvent(QPaintEvent* PaintEvent) override;

	QImage mImage;
	QImage mScaledImage;
};

class lcRenderDialog : public QDialog
{
	Q_OBJECT

public:
	explicit lcRenderDialog(QWidget* Parent, lcRenderDialogMode Mode);
	virtual ~lcRenderDialog();

public slots:
	void reject() override;

private slots:
	void OutputBrowseButtonClicked();
	void Update();

protected slots:
	void RenderButtonClicked();
	void SettingsButtonClicked();
	void LogButtonClicked();
	void ReadStdOut();

protected:
	QString GetPOVFileName() const;
	QString GetEyesightModelFileName() const;
	QString GetEyesightImageFileName() const;
	QString GetEyesightPreviewFileName() const;
	QString ReadStdErr() const;
	QStringList GetCameraNames() const;
	void PopulateCameras();
	static std::vector<std::pair<const lcModel*, quint64>> GetProjectState();
	void StartRenderCamera();
	void StartRenderer(const QString& Program, const QStringList& Arguments, const QString& Directory, const QProcessEnvironment& Environment);
	void FinishRender();
	void RenderPOVRay(const lcCamera* Camera);
	void RenderBlender(const lcCamera* Camera);
	void RenderEyesight(const lcCamera& Camera);
	void UpdatePOVRayPreview(bool ProcessFinished);
	void UpdateEyesightPreview();
	void UpdateBlenderButtons();
	void UpdateEyesightRenderButton();
	void ResetEyesightRun();
	void CloseProcess();
	bool PromptCancel();
	bool ShowResult();
	QString GetBlenderProblem() const;
	bool CheckRenderer();
	bool ConfirmOutputFiles(const QStringList& FileNames);
	bool SaveOutputFile(const QString& FileName, const QImage& Image);
	void ShowBlenderMessages(const QString& LogFileName);

	QTimer mUpdateTimer;
	QFile mOutputFile;
	void* mOutputBuffer = nullptr;
	QImage mImage;
	QString mStdOut;
	QPushButton* mRenderButton = nullptr;
	QPushButton* mOpenInBlenderButton = nullptr;
	QPushButton* mSettingsButton = nullptr;
	QPushButton* mLogButton = nullptr;
	lcRenderProcess* mProcess = nullptr;

	int mWidth = 1280;
	int mHeight = 720;
	lcPOVRayRenderQuality mQuality = lcPOVRayRenderQuality::High;
	int mPreviewWidth;
	int mPreviewHeight;
	lcRenderDialogMode mDialogMode;
	lcEyesightSettings mEyesightSettings;
	double mScale;
	std::vector<std::unique_ptr<lcCamera>> mRenderCameras;
	QStringList mRenderOutputFiles;
	QStringList mReplaceFileNames; // Existing files that the user has agreed to replace.
	int mRenderCameraIndex = 0;
	std::vector<std::pair<const lcModel*, quint64>> mRenderProjectState; // The models at the start of the render, and their revisions.
	QTemporaryDir mRenderDirectory;
	bool mBlenderOverwriteImages = true;

	Ui::lcRenderDialog* ui;

private:
	bool PrepareBlenderRenderPreferences(const QString& ConfigFile, const QString& PreferencesFile, const QString& ImportModule);
	bool WriteNewBlenderImage(const QString& FileName, const QImage& Image);
	void WarnBlenderOutputExists(const QString& FileName);
};

#else

class lcRenderPreviewWidget : public QWidget
{
public:
	explicit lcRenderPreviewWidget(QWidget* Parent)
	    : QWidget(Parent)
	{
	}
};

#endif // !LC_DISABLE_RENDER_DIALOG
