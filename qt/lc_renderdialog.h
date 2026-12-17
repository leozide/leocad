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
	OpenInBlender,
	RenderEyesight
};

#if !LC_DISABLE_RENDER_DIALOG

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
	void WriteStdOut();

protected:
	QString GetStdOutFileName() const;
	QString GetStdErrFileName() const;
	QString GetPOVFileName() const;
	QString GetEyesightModelFileName() const;
	QString GetEyesightImageFileName() const;
	QString GetEyesightPreviewFileName() const;
	QString GetEyesightLDrawPath() const;
	QString GetEyesightDefaultLDrawPath() const;
	QString ReadStdErr(bool& Error) const;
	void PopulateCameras();
	void StartRenderCamera();
	void FinishRender();
	void RenderPOVRay(const lcCamera* Camera);
	void RenderBlender(const lcCamera* Camera);
	void RenderEyesight(const lcCamera& Camera);
	void UpdatePOVRayPreview(bool ProcessFinished);
	void UpdateEyesightPreview();
	void UpdateEyesightRenderButton();
	void ResetEyesightRun();
	void CloseProcess();
	bool PromptCancel();
	bool ShowResult();

	QTimer mUpdateTimer;
	QElapsedTimer mRenderTime;
	QFile mOutputFile;
	void* mOutputBuffer = nullptr;
	QImage mImage;
	QStringList mStdErrList;
	QStringList mStdOutList;
	QPushButton* mRenderButton = nullptr;
	QPushButton* mSettingsButton = nullptr;
	QPushButton* mLogButton = nullptr;
	lcRenderProcess* mProcess = nullptr;

	int mWidth = 1280;
	int mHeight = 720;
	lcPOVRayRenderQuality mQuality = lcPOVRayRenderQuality::High;
	int mPreviewWidth;
	int mPreviewHeight;
	lcRenderDialogMode mDialogMode;
	double mScale;
	QString mDataPath;
	std::vector<std::unique_ptr<lcCamera>> mRenderCameras;
	QStringList mRenderOutputFiles;
	int mRenderCameraIndex = 0;
	QTemporaryDir mRenderDirectory;
	QString mBlenderRenderModel;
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
