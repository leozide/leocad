#pragma once

#include "lc_application.h"
#include "lc_assettypes.h"
#include "lc_shortcuts.h"
#include "lc_result.h"
#include "lc_commands.h"
#include "lc_model.h"

#ifdef LC_ENABLE_PYTHON
class lcPythonDockWidget;
#endif
class lcPartSelectionWidget;
class lcPreviewDockWidget;
class lcInstructionsDialog;
class lcProblemChecker;
class lcProblemsWidget;
struct lcProblemSet;
class PiecePreview;
class lcQPartsTree;
class lcColorList;
class lcPropertiesWidget;
class lcTimelineWidget;
class lcElidedLabel;
class lcSpinnerWidget;
enum class lcRenderDialogMode;

// Each tab needs about 15 MB for its view, or more in a large window.
constexpr int LC_MAX_TOOL_TABS = 10;

class lcModelTabWidget : public QWidget
{
	Q_OBJECT

public:
	lcModelTabWidget(lcModel* Model)
	{
		mModel = Model;
		mActiveView = nullptr;
	}

	QWidget* GetAnyViewWidget()
	{
		QWidget* Widget = layout()->itemAt(0)->widget();

		while (Widget->metaObject() == &QSplitter::staticMetaObject)
			Widget = ((QSplitter*)Widget)->widget(0);

		return Widget;
	}

	lcView* GetActiveView() const
	{
		return mActiveView;
	}

	void SetActiveView(lcView* ActiveView)
	{
		mActiveView = ActiveView;
	}

	void RemoveView(const lcView* View)
	{
		if (View == mActiveView)
			mActiveView = nullptr;
	}

	lcModel* GetModel() const
	{
		return mModel;
	}

protected:
	lcModel* mModel;
	lcView* mActiveView;
};

class lcMainWindow : public QMainWindow
{
	Q_OBJECT

public:
	lcMainWindow();
	~lcMainWindow();

	void CreateWidgets();
	void ScheduleAssetUpdate();
	// Waits for a pause between changes to update everything that depends on the size of the project.
	void DeferAssetUpdate();

	lcTool GetTool() const
	{
		return mTool;
	}

	lcTransformType GetTransformType() const
	{
		return mTransformType;
	}

	void UpdateAddKeys(bool AddKeys);

	float GetMoveXYSnap() const
	{
		const float SnapXYTable[] = { 0.0f, 1.0f, 5.0f, 8.0f, 10.0f, 20.0f, 40.0f, 60.0f, 80.0f, 160.0f };
		return mMoveSnapEnabled ? SnapXYTable[mMoveXYSnapIndex] : 0.0f;
	}

	float GetMoveZSnap() const
	{
		const float SnapZTable[] = { 0.0f, 1.0f, 5.0f, 8.0f, 10.0f, 20.0f, 24.0f, 48.0f, 96.0f, 192.0f };
		return mMoveSnapEnabled ? SnapZTable[mMoveZSnapIndex] : 0.0f;
	}

	float GetAngleSnap() const
	{
		const float AngleTable[] = { 0.0f, 1.0f, 5.0f, 15.0f, 22.5f, 30.0f, 45.0f, 60.0f, 90.0f, 180.0f };
		return mAngleSnapEnabled ? AngleTable[mAngleSnapIndex] : 0.0f;
	}

	QString GetMoveXYSnapText() const
	{
		QString SnapXYText[] = { tr("0"), tr("1/20S"), tr("1/4S"), tr("1F"), tr("1/2S"), tr("1S"), tr("2S"), tr("3S"), tr("4S"), tr("8S") };
		return mMoveSnapEnabled ? SnapXYText[mMoveXYSnapIndex] : tr("None");
	}

	QString GetMoveZSnapText() const
	{
		QString SnapZText[] = { tr("0"), tr("1/20S"), tr("1/4S"), tr("1F"), tr("1/2S"), tr("1S"), tr("1B"), tr("2B"), tr("4B"), tr("8B") };
		return mMoveSnapEnabled ? SnapZText[mMoveZSnapIndex] : tr("None");
	}

	QString GetAngleSnapText() const;

	bool GetRelativeTransform() const
	{
		return mRelativeTransform;
	}

	bool GetSeparateTransform() const
	{
		return mLocalTransform;
	}

	lcSelectionMode GetSelectionMode() const
	{
		return mSelectionMode;
	}

	const lcPieceDataRef& GetInsertPieceData() const
	{
		return mInsertPieceData;
	}

	lcView* GetActiveView() const
	{
		const lcModelTabWidget* const CurrentTab = mModelTabWidget ? (lcModelTabWidget*)mModelTabWidget->currentWidget() : nullptr;
		return CurrentTab ? CurrentTab->GetActiveView() : nullptr;
	}

	lcModel* GetActiveModel() const;

	bool HasTabForModel(const lcModel* Model) const
	{
		return GetTabWidgetForModel(Model) != nullptr;
	}
	lcModelTabWidget* GetTabForView(lcView* View) const;

	lcModel* GetCurrentTabModel() const
	{
		const lcModelTabWidget* const CurrentTab = (lcModelTabWidget*)mModelTabWidget->currentWidget();
		return CurrentTab ? CurrentTab->GetModel() : nullptr;
	}

	lcPartSelectionWidget* GetPartSelectionWidget() const
	{
		return mPartSelectionWidget;
	}

	// Returns the window of the building instructions, or nullptr if it isn't open.
	lcInstructionsDialog* GetInstructionsWindow() const;

	// Makes the changes that this window still waits with.
	void FinishInstructionsChanges();

	lcPreviewDockWidget* GetPreviewWidget() const
	{
		return mPreviewWidget;
	}

	QMenu* GetToolsMenu() const
	{
		return mToolsMenu;
	}

	QMenu* GetViewpointMenu() const
	{
		return mViewpointMenu;
	}

	QMenu* GetCameraMenu() const
	{
		return mCameraMenu;
	}

	QMenu* GetProjectionMenu() const
	{
		return mProjectionMenu;
	}

	QMenu* GetShadingMenu() const
	{
		return mShadingMenu;
	}

	QByteArray GetTabLayout();
	void RestoreTabLayout(const QByteArray& TabLayout);
	void RemoveAllModelTabs();
	void RemoveModelTab(const lcModel* Model);
	void CloseCurrentModelTab();
	void SetCurrentModelTab(lcModel* Model, bool AdjustFarPlane);

	// Runs a function of an MCP tool that shows a model, and closes the oldest of the tabs that were opened this way if there are too many.
	void ShowToolModel(const std::function<void()>& ShowModel);
	void AddView(lcView* View);
	void RemoveView(lcView* View);

	void SetTool(lcTool Tool);
	void SetTransformType(lcTransformType TransformType);
	void SetColorIndex(int ColorIndex);
	void SetMoveSnapEnabled(bool Enabled);
	void SetAngleSnapEnabled(bool Enabled);
	void SetMoveXYSnapIndex(int Index);
	void SetMoveZSnapIndex(int Index);
	void SetAngleSnapIndex(int Index);
	void ShowMessage(const QString& Message);
	void SetRelativeTransform(bool RelativeTransform);
	void SetSeparateTransform(bool SelectionTransform);
	void SetShadingMode(lcShadingMode ShadingMode);
	void SetSelectionMode(lcSelectionMode SelectionMode);
	void ToggleViewSphere();
	void ToggleAxisIcon();
	void ToggleGrid();
	void ToggleFadePreviousSteps();
	void ToggleHighlightProblems();

	// Must be called when the model could be different.
	void CheckProblems();

	// Returns the problems to show in the views of a model, or null.
	const lcProblemSet* GetProblems(const lcModel* Model) const;

	// The numbers of problems, and what isn't known about the model.
	QString GetProblemsSummary() const;
	QString GetProblemsDescription() const;


#ifdef LC_ENABLE_PYTHON
	void RunPythonScript(const QString& Path, const QStringList& Arguments);
#endif
	void NewProject();
	bool OpenProject(const QString& FileName);
	void OpenRecentProject(int RecentFileIndex);
	void ShowMergeDialog();
	void ImportLDD();
	void ImportStudio();
	void ShowStudioImportReport();
	void ImportInventory();
	bool SaveProject(const QString& FileName);
	bool SaveProjectIfModified();
	QString GetProjectSaveFileName(const Project& Target);
	QMessageBox::StandardButton AskSaveChanges(const Project& Target);
	void ProjectSaved();
	void AddRecentFile(const QString& FileName);
	const std::array<QString, 4>& GetRecentFiles() const { return mRecentFiles; }
	bool SetModelFromFocus();
	void SetModelFromSelection();
	void HandleCommand(lcCommandId CommandId);

	void SplitHorizontal();
	void SplitVertical();
	void RemoveActiveView();
	void ResetViews();

	void TogglePrintPreview();
	void ToggleFullScreen();

	void UpdateSelectedObjects(bool SelectionChanged);
	void UpdateStatusBarPosition();
	void UpdateTimeline(bool Clear, bool UpdateItems);
	void UpdatePaste(bool Enabled);
	void UpdateCurrentStep();
	void UpdateLockSnap();
	void UpdateSnap();
	void UpdateColor();
	void UpdateUndoRedo(const QString& UndoText, const QString& RedoText);
	void UpdateShadingMode();
	void UpdateSelectionMode();
	void UpdateModels();
	void UpdateInUseCategory();
	void UpdateCategories();
	void UpdateTitle();
	void UpdateMcpStatus();

	// Shows what an MCP client is doing with a button that calls a function to stop it, or nothing if the text is empty.
	void SetMcpTool(const QString& Text, const std::function<void()>& Cancel);
	void UpdateModified(bool Modified);
	void UpdateShortcuts();

	std::optional<lcVector3> GetTransformAmount();

	bool eventFilter(QObject* Object, QEvent* Event) override;

	int mColorIndex;
	QAction* mActions[LC_NUM_COMMANDS] = {};


public slots:
	// Asks the user without blocking.
	void ProjectFileChanged(const std::shared_ptr<Project>& Target);
	bool ResolveFileChange(const std::shared_ptr<Project>& Target, QMessageBox::StandardButton Answer);

	// Must be called when the question about the changed file doesn't make sense anymore.
	void CloseFileChangedQuestion();

	// For questions that LeoCAD asks by itself. They don't block the window or MCP clients, and wait until the user is done with a dialog or a menu.
	// The function is called from the event loop after the box was closed and deleted, so it can open a dialog. What it needs can be gone at that time.
	QMessageBox* ShowQuestion(const QString& Title, const QString& Text, QMessageBox::StandardButtons Buttons, QMessageBox::StandardButton DefaultButton, const std::function<void(QMessageBox::StandardButton)>& Answered);
	void PreviewPiece(lcPieceData* PieceData, int ColorCode, bool ShowPreview);
	void TogglePreviewWidget(bool Visible);
	void SetInsertPieceData(lcPieceData* PieceData);

	// Tells the user if something is missing in the picture.
	void ViewDrawn(const lcView* View);

protected slots:
	void FileMenuAboutToShow();
	void CameraMenuAboutToShow();
	void ProjectionMenuAboutToShow();
	void ViewFocusReceived();
	void UpdateDockWidgetActions();
	void UpdateProblems();
	void UpdateLeftOutPieces();
	void UpdateGamepads();
	void ModelTabContextMenuRequested(const QPoint& Point);
	void ModelTabCloseOtherTabs();
	void ModelTabClosed(int Index);
	void ModelTabChanged(int Index);
	void ClipboardChanged();
	void ActionTriggered();
	void ColorChanged(int ColorIndex);
	void PartListPicked(lcPieceData* PieceData);
	void ColorButtonClicked();
	void Print(QPrinter* Printer);
	void EnableWindowFlags(bool);

protected:
	void PrintInstructions(QPrinter* Printer, int MaxDpi, bool Preview);
	void closeEvent(QCloseEvent *event) override;
	void dragEnterEvent(QDragEnterEvent* Event) override;
	void dropEvent(QDropEvent* Event) override;
	QMenu* createPopupMenu() override;

	void CreateActions();
	void CreateMenus();
	void CreateToolBars();
	void CreateStatusBar();
	void UpdateAssets();
	void UpdateDeferredAssets();
	lcView* CreateView(lcModel* Model);
	void SetActiveView(lcView* ActiveView);
	void ToggleDockWidget(QWidget* DockWidget);
	void SplitView(Qt::Orientation Orientation);
	void ShowUpdatesDialog();
	void ShowAboutDialog();
	void ShowHTMLDialog();
	void ShowExportBrickLinkDialog();
	void ShowExportPOVRayDialog();
	void ShowRenderDialog(lcRenderDialogMode RenderDialogMode);
	void ShowInstructionsDialog();
	void ShowPrintDialog();
	void ShowImageDialog();
	void ShowSelectDialog();
	void CreatePreviewWidget();
	bool OpenProjectFile(const QString& FileName);

	template <typename T>
	bool CheckResult(const lcResult<T>& Result, const QString& Title);

	void RemoveRecentFile(size_t FileIndex);

	lcModelTabWidget* GetTabWidgetForModel(const lcModel* Model) const
	{
		for (int TabIdx = 0; TabIdx < mModelTabWidget->count(); TabIdx++)
		{
			lcModelTabWidget* TabWidget = (lcModelTabWidget*)mModelTabWidget->widget(TabIdx);

			if (TabWidget->GetModel() == Model)
				return TabWidget;
		}

		return nullptr;
	}

	QTimer mGamepadTimer;
	QDateTime mLastGamepadUpdate;

	lcTool mTool;
	lcTransformType mTransformType;
	bool mMoveSnapEnabled = true;
	bool mAngleSnapEnabled = true;
	int mMoveXYSnapIndex;
	int mMoveZSnapIndex;
	int mAngleSnapIndex;
	bool mRelativeTransform = true;
	bool mLocalTransform = false;
	lcPieceDataRef mInsertPieceData;
	lcSelectionMode mSelectionMode;
	int mMousePressTabIndex = -1;

	QAction* mActionFileRecentSeparator = nullptr;

	QTabWidget* mModelTabWidget = nullptr;
	std::vector<QPointer<lcModelTabWidget>> mToolTabs;
	QPointer<lcInstructionsDialog> mInstructionsWindow;
	QToolBar* mStandardToolBar = nullptr;
	QToolBar* mToolsToolBar = nullptr;
	QToolBar* mTimeToolBar = nullptr;
	QDockWidget* mPreviewToolBar = nullptr;
	QDockWidget* mPartsToolBar = nullptr;
	QDockWidget* mColorsToolBar = nullptr;
	QDockWidget* mPropertiesToolBar = nullptr;
	QDockWidget* mTimelineToolBar = nullptr;
	QDockWidget* mProblemsToolBar = nullptr;
#ifdef LC_ENABLE_PYTHON
	lcPythonDockWidget* mPythonToolBar = nullptr;
#endif

	lcPartSelectionWidget* mPartSelectionWidget = nullptr;
	lcColorList* mColorList = nullptr;
	QToolButton* mColorButton = nullptr;
	lcPropertiesWidget* mPropertiesWidget = nullptr;
	lcTimelineWidget* mTimelineWidget = nullptr;
	QLineEdit* mTransformXEdit = nullptr;
	QLineEdit* mTransformYEdit = nullptr;
	QLineEdit* mTransformZEdit = nullptr;
	lcPreviewDockWidget* mPreviewWidget = nullptr;

	lcElidedLabel* mStatusBarLabel = nullptr;
	QLabel* mStatusLeftOutLabel = nullptr;
	qint64 mLeftOutPieceCount = 0;
	QToolButton* mStatusProblemsButton = nullptr;
	QLabel* mStatusPositionLabel = nullptr;
	QLabel* mStatusSnapLabel = nullptr;
	QLabel* mStatusTimeLabel = nullptr;
	QLabel* mStatusMcpLabel = nullptr;
	QLabel* mStatusMcpToolLabel = nullptr;
	QToolButton* mStatusMcpCancelButton = nullptr;
	std::function<void()> mCancelMcpTool;
	lcSpinnerWidget* mStatusLoadSpinner = nullptr;
	QLabel* mStatusLoadFailureLabel = nullptr;
	const Project* mStatusProject = nullptr;
	QPointer<QMessageBox> mFileChangedQuestion;
	lcProblemChecker* mProblemChecker = nullptr;
	std::unordered_set<const lcPieceData*> mStatusRequiredAssets;
	std::unordered_set<const lcPiece*> mStatusRequiredSynths;
	bool mAssetUpdateScheduled = false;
	QTimer mAssetUpdateTimer; // Running while asset updates are deferred.
	QElapsedTimer mAssetUpdateDeferredTime;
	qint64 mAssetUpdateDuration = 0;

	QMenu* mTransformMenu = nullptr;
	QMenu* mToolsMenu = nullptr;
	QMenu* mViewpointMenu = nullptr;
	QMenu* mCameraMenu = nullptr;
	QMenu* mProjectionMenu = nullptr;
	QMenu* mShadingMenu = nullptr;
	QMenu* mSelectionModeMenu = nullptr;

	std::array<QString, 4> mRecentFiles;
};

extern class lcMainWindow* gMainWindow;
