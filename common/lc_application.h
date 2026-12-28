#pragma once

#include "lc_math.h"
#include "lc_projectnotifier.h"
#include "lc_result.h"

class Project;
class lcCommandLineOptions;
class lcMcpCommands;
class lcMcpHttpServer;
class lcMcpLocalHandler;
class lcMcpProtocol;
class lcMcpSignalHandler;
class lcMcpStdio;
struct lcMcpHttpSettings;
class lcPiecesLibrary;
enum class lcViewSphereLocation;

enum class lcShadingMode
{
	Wireframe,
	Flat,
	DefaultLights,
	Full
};

enum class lcThumbnailShadingMode
{
	UseViewShading,
	Flat,
	DefaultLights
};

enum class lcColorTheme
{
	Dark,
	System
};

enum class lcHighlightRenderMode
{
	Outline,
	Tint
};

enum class lcAxisIconLocation
{
	TopLeft,
	TopRight,
	BottomLeft,
	BottomRight
};

class lcPreferences
{
public:
	void LoadDefaults();
	void SaveDefaults();
	void SetInterfaceColors(lcColorTheme ColorTheme);

	int mMouseSensitivity;
	lcShadingMode mShadingMode;
	lcThumbnailShadingMode mThumbnailShadingMode;
	lcHighlightRenderMode mHighlightRenderMode;
	bool mBackgroundGradient;
	quint32 mBackgroundSolidColor;
	quint32 mBackgroundGradientColorTop;
	quint32 mBackgroundGradientColorBottom;
	bool mDrawAxes;
	lcAxisIconLocation mAxisIconLocation;
	quint32 mTextColor;
	quint32 mTextHaloColor;
	quint32 mMarqueeBorderColor;
	quint32 mMarqueeFillColor;
	quint32 mOverlayColor;
	quint32 mActiveViewColor;
	quint32 mInactiveViewColor;
	bool mDrawEdgeLines;
	bool mDrawConditionalLines;
	float mLineWidth;
	bool mAllowLOD;
	float mMeshLODDistance;
	bool mFadeSteps;
	quint32 mFadeStepsColor;
	bool mHighlightNewParts;
	quint32 mHighlightNewPartsColor;
	bool mHighlightProblems;
	quint32 mProblemOverlapColor;
	quint32 mProblemLooseColor;
	bool mGridEnabled = true;
	bool mDrawGridStuds;
	quint32 mGridStudColor;
	bool mDrawGridLines;
	int mGridLineSpacing;
	quint32 mGridLineColor;
	bool mDrawGridOrigin;
	bool mFixedAxes;
	bool mViewSphereEnabled;
	lcViewSphereLocation mViewSphereLocation;
	int mViewSphereSize;
	quint32 mViewSphereColor;
	quint32 mViewSphereTextColor;
	quint32 mViewSphereHighlightColor;
	bool mAutoLoadMostRecent;
	bool mRestoreTabLayout;
	lcColorTheme mColorTheme;
	quint32 mObjectSelectedColor;
	quint32 mObjectFocusedColor;
	quint32 mCameraColor;
	quint32 mLightColor;
	quint32 mControlPointColor;
	quint32 mControlPointFocusedColor;


	int mPreviewViewSphereEnabled;
	int mPreviewViewSphereSize;
	lcViewSphereLocation mPreviewViewSphereLocation;
	int mDrawPreviewAxis;

	bool mStudCylinderColorEnabled;
	quint32 mStudCylinderColor;
	bool mPartEdgeColorEnabled;
	quint32 mPartEdgeColor;
	bool mBlackEdgeColorEnabled;
	quint32 mBlackEdgeColor;
	bool mDarkEdgeColorEnabled;
	quint32 mDarkEdgeColor;
	float mPartEdgeContrast;
	float mPartColorValueLDIndex;
	bool  mAutomateEdgeColor;
};

enum class lcStartupMode
{
	ShowWindow,
	Success,
	Error
};

struct lcClipboardData
{
	QByteArray Data;
	QUuid ProjectId;

	QMimeData* ToMimeData() const;
	static lcClipboardData FromMimeData(const QMimeData* MimeData);

private:
	inline static const QString ClipboardFormat = QStringLiteral("application/vnd.leocad-clipboard");
	inline static const QString ClipboardProjectFormat = QStringLiteral("application/vnd.leocad-clipboard-project");
};

class lcApplication : public QApplication
{
	Q_OBJECT

public:
	lcApplication(int& Argc, char** Argv);
	~lcApplication();

	lcApplication(const lcApplication&) = delete;
	lcApplication(lcApplication&&) = delete;
	lcApplication& operator=(const lcApplication&) = delete;
	lcApplication& operator=(lcApplication&&) = delete;

	void SetProject(Project* Project);
	lcStartupMode Initialize(const QList<QPair<QString, bool>>& LibraryPaths);
	void Shutdown();
	void ShowPreferencesDialog();
	void ResetInterfaceColors(lcPreferences& Preferences, lcColorTheme ColorTheme);
	void SaveTabLayout() const;

	bool LoadPartsLibrary(const QList<QPair<QString, bool>>& LibraryPaths, bool OnlyUsePaths, lcStudStyle StudStyle, bool StudCylinderColorEnabled);

	void SetClipboard(const lcClipboardData& Clipboard);
	void ExportClipboard(const lcClipboardData& Clipboard);

	bool IsMcpServerRunning() const;
	QString GetMcpServerUrl() const; // Empty if the server isn't running.

	// Saves the MCP preferences, and starts or stops the server if they changed. The error is meant for the user.
	lcResult<void> SetMcpPreferences(bool Enabled, int Port, const QString& Token);

	// Returns true if LeoCAD was started by an MCP client, which can't answer dialogs.
	bool IsMcpStdioEnabled() const
	{
		return mMcpStdioEnabled;
	}

	// Returns the copies of projects with unsaved changes that were left by MCP sessions that ended, starting with the newest one.
	static QStringList GetMcpRecoveryFiles();

	// Asks the user what to do with them, if there are any.
	void OfferMcpRecovery();

	// Forwards standard input to the instance of LeoCAD that has the MCP port, and returns the exit code when the client is done.
	// Returns nothing if there is no such instance. Only needs a QCoreApplication, so it works without a display.
	static std::optional<int> RunMcpProxy(const lcCommandLineOptions& Options);

	// Shared by all transports, returns nullptr if MCP wasn't used yet. It stays valid when the HTTP server stops.
	lcMcpProtocol* GetMcpProtocol() const
	{
		return mMcpProtocol.get();
	}

	lcProjectNotifier* GetProjectNotifier()
	{
		return &mProjectNotifier;
	}

	Project* mProject = nullptr;
	lcPiecesLibrary* mLibrary = nullptr;
	lcPreferences mPreferences;
	lcClipboardData mClipboard;

signals:
	void RendererInitialized();

protected:
	void RestoreSystemStyle();
	void UpdateStyle();
	QString GetTabLayoutKey() const;
	static lcMcpHttpSettings GetMcpSettings(quint16 Port);
	void CreateMcpProtocol();
	lcResult<void> StartMcpServer(quint16 Port);
	void StopMcpServer();
	lcResult<void> StartMcpStdio();
	void McpStdioClosed();
	void McpQuitRequested();
	void SaveMcpRecoveryFile(bool Exiting);
	void OpenMcpRecoveryFile(const QString& FileName);

	lcProjectNotifier mProjectNotifier;
	QPointer<QMessageBox> mMcpRecoveryQuestion;
	QString mDefaultStyle;
	bool mCustomStyleApplied = false;

	std::unique_ptr<lcMcpCommands> mMcpCommands;
	std::unique_ptr<lcMcpProtocol> mMcpProtocol;
	std::unique_ptr<lcMcpHttpServer> mMcpServer;
	std::unique_ptr<lcMcpLocalHandler> mMcpStdioHandler;
	std::unique_ptr<lcMcpStdio> mMcpStdio;
	std::unique_ptr<lcMcpSignalHandler> mMcpSignalHandler;
	QByteArray mMcpGeneratedToken;
	bool mMcpStdioEnabled = false;
	QString mMcpRecoveryFileName;
};

extern lcApplication* gApplication;

inline lcPiecesLibrary* lcGetPiecesLibrary()
{
	return gApplication->mLibrary;
}

inline Project* lcGetActiveProject()
{
	return gApplication->mProject;
}

inline lcPreferences& lcGetPreferences()
{
	return gApplication->mPreferences;
}
