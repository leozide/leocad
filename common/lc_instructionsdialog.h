#pragma once

#include "lc_instructions.h"
#include "lc_instructionsrenderer.h"

class lcMcpProjectUse;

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

	// Returns the size of a page of these proportions in device pixels.
	QSize GetImageSize(const QSizeF& PageSize) const;

	QSize sizeHint() const override
	{
		return QSize(560, 740);
	}

signals:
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
	void StopDragging();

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

// The building instructions of a project. Changes are saved in the models, and can be undone here and in the main window.
class lcInstructionsDialog : public QMainWindow
{
	Q_OBJECT

public:
	lcInstructionsDialog(QWidget* Parent, Project* Project);
	~lcInstructionsDialog();

	void SetCurrentPage(int Page);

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

protected:
	void closeEvent(QCloseEvent* Event) override;

	void CreateToolBar();
	void CreatePageControls(QVBoxLayout* Layout);
	void CreateStepControls(QVBoxLayout* Layout);
	size_t FindStepPage(const lcModel* Model, lcStep Step) const;
	void UpdateInstructions(const lcModel* Model, lcStep Step);
	void FinishZoomFor(const QObject* Control);
	void UpdateControls();
	void UpdateCalloutControls(const lcInstructionsStep* Step);
	void UpdateItems();
	const lcInstructionsElement* GetCurrentItem() const;
	void UpdateActions();
	void RemoveLostChanges();
	const lcInstructionsChange* GetUndoChange() const;
	const lcInstructionsChange* GetRedoChange() const;
	const lcInstructionsStep* GetCurrentStep() const;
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

	size_t mCurrentPage = 0;
	size_t mCurrentStep = 0; // On the page.
	bool mUpdating = false;
	const QObject* mKeptControl = nullptr; // Has a new value that isn't used yet.
	std::optional<lcInstructionsStepData::lcStepView> mStartView; // While the view is turned or zoomed.

	std::map<QByteArray, QImage> mThumbnails;
	QTimer mThumbnailTimer;
	QTimer mPageTimer;
	QTimer mZoomTimer;
	bool mSlow = false; // Thumbnails take too long.

	QListWidget* mPageList = nullptr;
	lcInstructionsPageView* mPageView = nullptr;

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
