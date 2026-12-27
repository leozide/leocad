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
	OpenInBlender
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
	void WriteStdOut();

protected:
	QString GetStdOutFileName() const;
	QString GetStdErrFileName() const;
	QString GetPOVFileName() const;
	QString ReadStdErr(bool& Error) const;
	void RenderPOVRay();
	void RenderBlender();
	void CloseProcess();
	bool PromptCancel();
	void ShowResult();
	QString GetTemporaryFileName(const QString& Name) const;
	QString GetBlenderProblem() const;
	bool ConfirmOutputFile();
	bool SaveOutputFile(const QByteArray& Data);

	QTimer mUpdateTimer;
	QElapsedTimer mRenderTime;
	QFile mOutputFile;
	void* mOutputBuffer = nullptr;
	QImage mImage;
	QTemporaryDir mTemporaryDirectory;
	QString mBlenderImageFileName; // Blender writes the picture here, so that an older one can't be mistaken for it.
	QString mOutputFileName;       // The text field can change during the render.
	QString mReplaceFileName;      // An existing file that the user has agreed to replace.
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
	int mBlendProgValue;
	int mBlendProgMax;
	double mScale;

	Ui::lcRenderDialog* ui;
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
