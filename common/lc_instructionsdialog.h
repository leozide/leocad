#pragma once

#include "lc_instructions.h"
#include "lc_instructionsrenderer.h"

class lcMcpProjectUse;
enum class lcModelChange;

// Shows a page, and turns the model of a step while it's dragged. Or moves the items of the page instead.
class lcInstructionsPageView : public QWidget
{
	Q_OBJECT

public:
	explicit lcInstructionsPageView(QWidget* Parent);

	void SetPage(const QImage& Image, const std::vector<QRectF>& Steps, int CurrentStep, const QSizeF& PageSize);
	void SetMessage(const QString& Message);

	// What can be moved, the lines that it's moved to if they are close, and the number of the current one or -1.
	void SetItems(const std::vector<QRectF>& Items, const std::vector<QRectF>& Frames, const QRectF& MoveArea, int CurrentItem);
	void SetMoveItems(bool MoveItems);
	void StopDragging();

	const QImage& GetImage() const
	{
		return mImage;
	}

	bool IsDragging() const
	{
		return mDragging;
	}

	// Returns the size of a page of these proportions in device pixels.
	QSize GetImageSize(const QSizeF& PageSize) const;

	QSize sizeHint() const override
	{
		return QSize(560, 740);
	}

signals:
	void Used(); // Before each use of the mouse, so that it's for the page as it is now.
	void StepClicked(int StepIndex);
	void Turned(const QPoint& Distance, bool Finished);
	void ItemClicked(int ItemIndex);
	void ItemMoved(int ItemIndex, const QRectF& Rect);
	void Zoomed(int Delta);
	void Resized();

protected:
	void paintEvent(QPaintEvent* Event) override;
	void mousePressEvent(QMouseEvent* Event) override;
	void mouseMoveEvent(QMouseEvent* Event) override;
	void mouseReleaseEvent(QMouseEvent* Event) override;
	void wheelEvent(QWheelEvent* Event) override;
	void keyPressEvent(QKeyEvent* Event) override;
	void resizeEvent(QResizeEvent* Event) override;

	QRectF GetPageRect() const;
	int FindStep(const QPointF& Position) const;
	double GetScale() const; // Pixels for each point.
	QPointF GetPagePoint(const QPointF& Position) const;
	int FindItem(const QPointF& Point) const;
	Qt::Edges GetItemEdges(const QRectF& Item, const QPointF& Point) const;
	void DragItem(const QPointF& Point, bool Snap);
	void UpdateItemCursor(const QPointF& Position);

	QImage mImage;
	QString mMessage;
	std::vector<QRectF> mSteps; // In points.
	int mCurrentStep = -1;
	QSizeF mPageSize;
	QPoint mDragStart;
	bool mDragging = false;
	bool mMoved = false;
	bool mMoveItems = false;
	std::vector<QRectF> mItems; // In points.
	std::vector<QRectF> mFrames;
	QRectF mMoveArea;
	int mCurrentItem = -1;
	Qt::Edges mDragEdges; // None if all of the item is moved.
	QRectF mDragRect;
};

// Shows how much of an export or print is done, with a button to stop it.
class lcInstructionsProgress
{
public:
	lcInstructionsProgress(QWidget* Parent, const QString& Title);

	bool operator()(int Page, int Count);

	void Cancel()
	{
		mDialog->cancel();
	}

protected:
	std::shared_ptr<QProgressDialog> mDialog;
	std::shared_ptr<lcMcpProjectUse> mProjectUse;
};

// A change that was made in the window.
struct lcInstructionsChange
{
	lcModel* Model;
	quint64 Revision; // Of the model after the change.
	QString Description;
};

// A step, to find it again after the models were changed.
struct lcInstructionsPlace
{
	const lcModel* Model = nullptr; // It's nullptr if there is no step or if the model is deleted, then there can be another one with the same name.
	QString ModelName;
	lcStep Step = 1;
	std::vector<uint32_t> Pieces; // That are new in the step. They go with it when steps are inserted or removed.
};

// What the pages show of the steps of a model, to find the ones that were changed.
struct lcInstructionsModelState
{
	explicit lcInstructionsModelState(const lcModel* Model);

	// Returns nothing if all of them are the same.
	std::optional<lcStep> GetFirstChange(const lcInstructionsModelState& Other) const;

	std::map<lcStep, quint64> Pieces; // Another number if the pieces are different.
	std::map<lcStep, lcInstructionsStepData> Steps;
};

// The building instructions of a project. Changes are saved in the models, and can be undone here and in the main window.
// The models can also be changed by others while the window is open. Then it's outdated until Refresh(), which is a moment later, or before something is done
// in the window. The pages have pointers to the models, so they are removed at once if there are other models.
class lcInstructionsDialog : public QMainWindow
{
	Q_OBJECT

public:
	lcInstructionsDialog(QWidget* Parent, Project* Project);
	~lcInstructionsDialog();

	void SetCurrentPage(int Page);

	// Makes the change that the window waits with, because the user can still be turning the mouse wheel.
	void FinishChanges();

	bool IsExporting() const
	{
		return mProgress != nullptr;
	}

	// If it was used so recently that it doesn't go to another page by itself.
	bool IsInUse() const;

	bool eventFilter(QObject* Object, QEvent* Event) override;

protected slots:
	void ExportPdf();
	void ExportImages();
	void ShowPrintDialog();
	void Undo();
	void Redo();
	void PageSettingsChanged();
	void PageSizeChanged();
	void StepSettingsChanged();
	void UseMainWindowView();
	void ResetView();
	void ShowHiddenSteps();
	void CalloutClicked();
	void SetMoveItems(bool MoveItems);
	void ItemClicked(int ItemIndex);
	void ItemMoved(int ItemIndex, const QRectF& Rect);
	void ResetItem();
	void ResetAllItems();
	void CurrentPageChanged(int Page);
	void StepClicked(int StepIndex);
	void PageTurned(const QPoint& Distance, bool Finished);
	void PageZoomed(int Delta);
	void UpdatePageImage();
	void UpdateNextThumbnail();
	void FinishZoom();
	bool Refresh(bool Follow = true);
	void ModelChanged(const lcModel* Model, lcModelChange Change);
	void ModelsChanged(const Project* CurrentProject);
	void ProjectClosing();
	void ProjectOpened(Project* NewProject);
	void AppearanceChanged();

protected:
	void closeEvent(QCloseEvent* Event) override;
	void changeEvent(QEvent* Event) override;
	bool event(QEvent* Event) override;

	void CreateToolBar();
	void CreatePageControls(QVBoxLayout* Layout);
	void CreateStepControls(QVBoxLayout* Layout);
	size_t FindStepPage(const lcModel* Model, lcStep Step) const;
	void UpdateInstructions(const lcModel* Model, lcStep Step);
	void SelectStep(const lcModel* Model, lcStep Step);
	void ShowCurrentPage();
	void StartThumbnails();
	void UpdatePlace();
	std::optional<lcStep> FindPlace(const lcModel* Model) const;
	void SetOutdated(bool PicturesOutdated);
	void StartRefresh();
	bool ShowChanges();
	bool PrepareChange(const QObject* Control);
	void PreparePageChange(const QObject* Control);
	void ApplyPageSettings();
	std::vector<std::pair<const lcModel*, lcStep>> UpdateModelStates();
	void FollowChanges(const std::vector<std::pair<const lcModel*, lcStep>>& Changes);
	void ShowMessage(const QString& Message);
	bool RemoveTexts(bool PageControls);
	void UpdateControls();
	void UpdateCalloutControls(const lcInstructionsStep* Step);
	void UpdateItems();
	const lcInstructionsElement* GetCurrentItem() const;
	void UpdateActions();
	void RemoveLostChanges();
	const lcInstructionsChange* GetUndoChange() const;
	const lcInstructionsChange* GetRedoChange() const;
	const lcInstructionsStep* GetCurrentStep() const;
	void UpdateModelSteps(const lcModel* Model);
	void ChangeData(lcModel* Model, const lcInstructionsModelData& Data, const QString& Description);
	void ChangeStep(const std::function<void(lcInstructionsStepData&)>& Change, const QString& Description);
	void ChangeView(const lcInstructionsStepData::lcStepView& View, const QString& Description);
	bool GetExportOptions(const QString& Title, lcInstructionsExportOptions& Options);
	QString GetExportFileName(const QString& Suffix) const;
	bool RunExport(const QString& Title, const std::function<void(const std::function<bool(int, int)>&)>& Export);
	void ShowResult(const lcResult<void>& Result, const QString& Title);

	Project* mProject;
	lcInstructions mInstructions;
	lcInstructionsRenderer mRenderer;

	// In the order in which they were made, since each model has an undo history of its own. This history knows which ones are undone.
	std::vector<lcInstructionsChange> mChanges;

	// Changes that came from somewhere else and aren't shown yet.
	bool mOutdated = false;
	bool mPicturesOutdated = false;
	bool mModelsChanged = false;
	bool mChangingModel = false; // The window does it itself.
	std::set<const lcModel*> mChangedModels;
	std::map<const lcModel*, lcInstructionsModelState> mModelStates;
	std::optional<lcInstructionsStepData::lcStepView> mUnfinishedView; // Of the pages that were removed.
	std::optional<int> mRequestedPage;
	QTimer mRefreshTimer;
	QElapsedTimer mLastRefresh;
	int mRefreshTime = 0; // Milliseconds.
	QElapsedTimer mLastUse;

	lcInstructionsPlace mPlace; // Of the current step.
	size_t mCurrentPage = 0;
	size_t mCurrentStep = 0; // On the page.
	bool mUpdating = false;
	const QObject* mKeptControl = nullptr; // Has a new value that isn't used yet.
	std::optional<lcInstructionsStepData::lcStepView> mStartView; // While the view is turned or zoomed.

	std::map<QByteArray, QImage> mThumbnails;
	QTimer mThumbnailTimer;
	QTimer mPageTimer;
	QTimer mZoomTimer;
	QSize mThumbnailSize;
	bool mSlow = false; // Thumbnails take too long.

	lcInstructionsProgress* mProgress = nullptr; // During an export.
	bool mCloseAfterExport = false;
	QString mHint;

	QSplitter* mSplitter = nullptr;
	QListWidget* mPageList = nullptr;
	lcInstructionsPageView* mPageView = nullptr;

	QAction* mFollowAction = nullptr;
	QAction* mUndoAction = nullptr;
	QAction* mRedoAction = nullptr;
	QAction* mPdfAction = nullptr;
	QAction* mImagesAction = nullptr;
	QAction* mPrintAction = nullptr;

	bool mInches = false;
	QComboBox* mSizeCombo = nullptr;
	QComboBox* mOrientationCombo = nullptr;
	QDoubleSpinBox* mWidthSpin = nullptr;
	QDoubleSpinBox* mHeightSpin = nullptr;
	std::array<QDoubleSpinBox*, 4> mMarginSpins = {}; // Left, top, right, bottom.
	QSpinBox* mRowsSpin = nullptr;
	QSpinBox* mColumnsSpin = nullptr;
	QComboBox* mDirectionCombo = nullptr;
	QCheckBox* mStepNumberCheck = nullptr;
	QCheckBox* mPartsListCheck = nullptr;
	QCheckBox* mBillOfMaterialsCheck = nullptr;
	QCheckBox* mHighlightCheck = nullptr;

	QGroupBox* mStepGroup = nullptr;
	QDoubleSpinBox* mLatitudeSpin = nullptr;
	QDoubleSpinBox* mLongitudeSpin = nullptr;
	QDoubleSpinBox* mRollSpin = nullptr;
	QDoubleSpinBox* mZoomSpin = nullptr;
	QCheckBox* mThisStepOnlyCheck = nullptr;
	QPushButton* mResetViewButton = nullptr;
	QCheckBox* mPageBreakCheck = nullptr;
	QCheckBox* mHiddenCheck = nullptr;
	QPushButton* mShowHiddenButton = nullptr;
	std::optional<lcInstructionsElementId> mCurrentItem; // Of the current step.
	QAction* mMoveItemsAction = nullptr;
	QPushButton* mResetItemButton = nullptr;
	QPushButton* mResetAllItemsButton = nullptr;
	QGroupBox* mCalloutGroup = nullptr;
	QVBoxLayout* mCalloutLayout = nullptr;
	std::vector<QCheckBox*> mCalloutChecks; // One for each submodel of the step.
	QCheckBox* mAllUsesCheck = nullptr;
	QLabel* mIssueLabel = nullptr;
};
