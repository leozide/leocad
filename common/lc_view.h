#pragma once

#include "camera.h"
#include "lc_assettypes.h"
#include "lc_background.h"
#include "lc_context.h"
#include "lc_math.h"
#include "lc_commands.h"
#include "lc_placement.h"
#include "lc_renderoptions.h"
#include "lc_result.h"

enum class lcModelHistoryEditMerge;
class lcRenderTarget;

enum class lcDragState
{
	None,
	Piece,
	Color
};

enum class lcCursor
{
	First,
	Hidden = First,
	Default,
	Brick,
	PointLight,
	SpotLight,
	DirectionalLight,
	AreaLight,
	Camera,
	Select,
	SelectAdd,
	SelectRemove,
	Move,
	Rotate,
	RotateX,
	RotateY,
	Delete,
	Paint,
	ColorPicker,
	Zoom,
	ZoomRegion,
	Pan,
	Roll,
	RotateView,
	Count
};

enum class lcTrackButton
{
	None,
	Left,
	Middle,
	Right
};

enum class lcTrackTool
{
	None,
	Insert,
	PointLight,
	SpotLight,
	DirectionalLight,
	AreaLight,
	Camera,
	Select,
	MoveX,
	MoveY,
	MoveZ,
	MoveXY,
	MoveXZ,
	MoveYZ,
	MoveXYZ,
	RotateX,
	RotateY,
	RotateZ,
	RotateTrackBall,
	RotateCamera,
	RotateTrainTrackRight,
	RotateTrainTrackLeft,
	InsertTrainTrack,
	SelectTrainTrack,
	ScalePlus,
	ScaleMinus,
	Eraser,
	Paint,
	ColorPicker,
	Zoom,
	Pan,
	OrbitX,
	OrbitY,
	OrbitXY,
	Roll,
	ZoomRegion,
	Count
};

enum class lcViewType
{
	View,
	Preview,
	Minifig,
	PartsList,
	Count
};

struct lcFindReplaceParams
{
	lcPieceData* FindPieceData = nullptr;
	QString FindString;
	int FindColorIndex = 0;
	lcPieceDataRef ReplacePieceData;
	int ReplaceColorIndex = 0;
};

class lcView : public QObject
{
	Q_OBJECT

public:
	lcView(lcViewType ViewType, lcModel* Model);
	~lcView();

	lcView(const lcView&) = delete;
	lcView(lcView&&) = delete;
	lcView& operator=(const lcView&) = delete;
	lcView& operator=(lcView&&) = delete;

	lcFindReplaceParams& GetFindReplaceParams()
	{
		return mFindReplaceParams;
	}

	lcModel* GetModel() const
	{
		return mModel;
	}

	lcViewType GetViewType() const
	{
		return mViewType;
	}

	// Named cameras use model coordinates; simple cameras use world coordinates.
	lcCamera* GetCamera() const
	{
		return mCamera;
	}

	bool IsLastFocused() const
	{
		return mLastFocusedView == this;
	}

	bool IsTracking() const
	{
		return mTrackButton != lcTrackButton::None;
	}

	int GetWidth() const
	{
		return mWidth;
	}

	int GetHeight() const
	{
		return mHeight;
	}

	void SetSize(int Width, int Height)
	{
		mWidth = Width;
		mHeight = Height;
	}

	lcViewWidget* GetWidget() const
	{
		return mWidget;
	}

	void SetWidget(lcViewWidget* Widget)
	{
		mWidget = Widget;
	}

	int GetMouseX() const
	{
		return mMouseX;
	}

	int GetMouseY() const
	{
		return mMouseY;
	}

	int GetMouseDownX() const
	{
		return mMouseDownX;
	}

	int GetMouseDownY() const
	{
		return mMouseDownY;
	}

	float GetCameraRotationStartAngle() const
	{
		return mCameraRotationMouseAngle;
	}

	void SetBackgroundOptions(const lcBackgroundOptions& Background)
	{
		mBackground = Background;
	}

	void SetRenderOptions(const lcRenderOptions& RenderOptions);

	// Returns true if the last frame doesn't have all details.
	bool IsSimplified() const;

	// Returns the number of pieces that are missing in the last picture, because it would take too much time to draw them.
	qint64 GetLeftOutPieceCount() const;

	lcMatrix44 GetActiveSubmodelTransform() const
	{
		return mActiveSubmodelTransform;
	}

	static std::vector<lcView*> GetModelViews(const lcModel* Model);
	static void RemoveEditingPathsFor(const lcPiece* Piece, const lcModel* Model);
	static std::vector<lcView*> GetCameraViews(const lcCamera* Camera);
	static bool IsAnyViewTracking();
	static void UpdateProjectViews(const Project* Project);
	static void UpdateAllViews();

	static void CreateResources(lcContext* Context);
	static void DestroyResources(lcContext* Context);

	void MakeCurrent() const;
	bool PrepareOutlineFramebuffers();
	void Redraw();

	void SetOffscreenContext();

	void SetFocus(bool Focus);
	void SetMousePosition(int MouseX, int MouseY);
	void SetMouseModifiers(Qt::KeyboardModifiers MouseModifiers);

	lcModel* GetActiveModel() const;
	std::vector<lcModel*> GetModelEditingPath() const;
	void UpdateActiveSubmodelTransform();
	void SetSubmodelActive(size_t Depth);
	void SetTopSubmodelActive();
	void ShowPieces(const std::vector<lcPiece*>& Pieces);
	void SetSelectedSubmodelActive();

	void OnDraw();
	void OnLeftButtonDown();
	void OnLeftButtonUp();
	void OnLeftButtonDoubleClick();
	void OnMiddleButtonDown();
	void OnMiddleButtonUp();
	void OnRightButtonDown();
	void OnRightButtonUp();
	void OnBackButtonDown();
	void OnBackButtonUp();
	void OnForwardButtonDown();
	void OnForwardButtonUp();
	void OnMouseMove();
	void OnMouseLeave();
	void OnMouseWheel(float Direction);
	void BeginDrag(lcDragState DragState);
	void EndDrag(bool Accept);

	void UpdateCursor();
	void StartPanGesture();
	void UpdatePanGesture(int dx, int dy);
	void EndPanGesture(bool Accept);
	bool IsRollGestureActive() const
	{
		return mGestureTool == lcTool::Roll;
	}

	void StartRollGesture();
	void UpdateRollGesture(float Angle);
	void EndRollGesture(bool Accept);
	void StartOrbitTracking();
	void StopTracking(bool Accept);
	void CancelTrackingOrClearSelectionAction();

	void SetViewpoint(lcViewpoint Viewpoint);
	void SetViewpoint(const lcVector3& Position);
	void SetViewpoint(const lcVector3& Position, const lcVector3& Target, const lcVector3& Up);
	void SetCameraAngles(float Latitude, float Longitude);
	void SetDefaultCamera();
	void SetCamera(lcCamera* Camera, bool ForceCopy);
	void SetCamera(const QString& CameraName);
	void SetCameraIndex(size_t CameraIndex);
	void CopyCameraPosition(lcCamera* Camera) const;
	lcMatrix44 GetWorldViewMatrix() const;
	lcCameraParameters GetCameraParameters() const;
	// In-place editing samples the nested camera at its model's selected step.
	lcCameraParameters GetCameraParametersAtStep(lcStep Step) const;
	lcVector3 GetWorldCameraDirection() const;

	void SetCameraProjection(lcCameraProjection CameraProjection);
	void LookAt();
	void MoveCamera(const lcVector3& Direction);
	void Zoom(float Amount, lcModelHistoryEditMerge ModelHistoryEditMerge);
	void ZoomExtents(lcGeometryBoundsMode Mode, bool AdjustFarPlane);
	void ZoomSelection();
	void ZoomExtentsAtStep(lcStep Step, lcGeometryBoundsMode Mode, bool AdjustFarPlane);

	void RemoveCamera();
	void ShowContextMenu() const;
	bool CloseFindReplaceDialog();
	void ShowFindReplaceWidget(bool Replace);

	float GetUIScale() const;
	float GetOverlayScale() const;
	float GetOverlayScale(const lcMatrix44& ViewMatrix, const lcMatrix44& ProjectionMatrix) const;
	lcVector3 GetMoveDirection(const lcVector3& Direction, bool Relative) const;
	void UpdatePiecePreview();
	void RefreshConnectionPlacement();
	bool ShouldDrawInsertPreview() const;
	lcVector3 GetCameraLightInsertPosition() const;
	void GetRayUnderPointer(lcVector3& Start, lcVector3& End) const;
	lcObjectRayTest RayTest(bool PiecesOnly, bool IgnoreSelected) const;
	lcObjectRayTest RayTestAt(const lcVector2& Screen, bool PiecesOnly, bool IgnoreSelected) const;
	lcObjectSection FindObjectUnderPointer(bool PiecesOnly, bool IgnoreSelected) const;
	std::vector<lcObject*> FindObjectsInBox(float x1, float y1, float x2, float y2) const;

	lcVector3 ProjectPoint(const lcVector3& Point) const;
	lcVector3 UnprojectPoint(const lcVector3& Point) const;
	void UnprojectPoints(lcVector3* Points, int NumPoints) const;
	lcMatrix44 GetProjectionMatrix() const;

	QImage RenderToImage(lcRenderTarget& Target, bool* MissingAssets) const;
	QImage RenderToImageAtStep(lcRenderTarget& Target, lcStep Step, lcRenderInfo* Info) const;

	// Returns what to tell the user if there is no image.
	static QString GetImageError(const lcRenderInfo& Info);
	static QImage RenderModelToImageAtStep(lcContext* Context, const lcModel& Model, const lcCamera& Camera, lcRenderTarget& Target, lcStep Step, const lcBackgroundOptions& Background,
		const lcRenderOptions& Options, lcRenderInfo* Info);

	// Returns about how long an image with all details would take with software OpenGL, or nothing if there would be too much to draw.
	static std::optional<double> GetExactImageSeconds(const lcModel& Model, const lcCamera& Camera, const QSize& Size, lcStep Step, const lcRenderOptions& Options);

	QImage GetStepImage(lcStep Step) const;
	lcResult<void> SaveStepImages(const QString& BaseName, bool AddStepSuffix, lcStep Start, lcStep End, std::function<void(const QString&)> ProgressCallback) const;

	lcContext* mContext = nullptr;

signals:
	void FocusReceived();

protected:
	void DestroyOutlineFramebuffers();
	bool GenerateOutlineMasks();

	// Adds the time of a frame to the file in the LEOCAD_FRAME_LOG environment variable, for tools/mcp/bench.py.
	void LogFrame(const QElapsedTimer& Timer, qint64 SceneTime) const;

	static void DrawBackground(lcContext* Context, const lcBackgroundOptions& Background, const QRect& Tile, int ImageHeight);
	void DrawViewport() const;
	void DrawAxes(lcMatrix44 WorldViewMatrix) const;

	void DrawSelectZoomRegionOverlay();
	void DrawRotateViewOverlay();
	void DrawGrid();

	lcCursor GetCursor() const;
	void SetCursor(lcCursor Cursor);
	lcTool GetCurrentTool() const;
	void UpdateTrackTool();
	lcTrackTool GetOverrideTrackTool(Qt::MouseButton Button) const;
	void StartTracking(lcTrackButton TrackButton);
	void OnButtonDown(lcTrackButton TrackButton);
	lcMatrix44 GetCameraToWorldMatrix() const;
	lcMatrix44 GetModelToCameraMatrix() const;
	void StartPan(int x, int y);
	void UpdatePan(int x, int y);
	lcVector3 GetTrackballPoint(int x, int y) const;

	void ShowTrainTrackPopup();

	lcViewWidget* mWidget = nullptr;
	lcRenderOptions mRenderOptions;
	int mWidth = 1;
	int mHeight = 1;
	lcViewType mViewType;

	int mMouseX = 0;
	int mMouseY = 0;
	int mMouseDownX = 0;
	int mMouseDownY = 0;
	float mCameraRotationMouseAngle = 0.0f;
	float mCameraRotationLastMouseAngle = 0.0f;
	float mCameraRotationAngle = 0.0f;
	lcVector3 mTrackballCenter;
	lcVector3 mTrackballVector;
	float mTrackballRadius = 1.0f;
	lcMatrix33 mTrackballPendingRotation = lcMatrix33Identity();
	bool mTrackballSnapping = false;
	bool mTrackballHasPendingRotation = false;
	Qt::KeyboardModifiers mMouseModifiers = Qt::NoModifier;

	bool mTrackUpdated = false;
	bool mToolClicked = false;
	lcTrackTool mTrackTool = lcTrackTool::None;
	lcTrackButton mTrackButton = lcTrackButton::None;
	lcCursor mCursor = lcCursor::Default;

	lcDragState mDragState;
	lcPlacementSolver mPlacementSolver;
	quint64 mPreviewConnectionsRevision = 0;
	bool mTrackToolFromOverlay;
	quint32 mTrackToolSection = ~0U;
	lcMatrix44 mMouseDownTransform;
	lcPiece* mMouseDownPiece = nullptr;
	lcTool mGestureTool = lcTool::Count;
	int mPanX = 0;
	int mPanY = 0;

	std::unique_ptr<QOpenGLFramebufferObject> mOutlineFullFramebuffer;
	std::unique_ptr<QOpenGLFramebufferObject> mOutlineVisibleFramebuffer;
	QSize mOutlineAttemptSize;
	QPointer<QOpenGLContext> mOutlineGLContext;
	lcBackgroundOptions mBackground;

	std::unique_ptr<lcScene> mScene;
	std::unique_ptr<lcViewManipulator> mViewManipulator;
	std::unique_ptr<lcViewSphere> mViewSphere;

	lcModel* mModel = nullptr;
	lcPiece* mActiveSubmodelInstance = nullptr;
	lcMatrix44 mActiveSubmodelTransform = lcMatrix44Identity();
	std::vector<lcPiece*> mSubmodelEditingPath;

	lcCamera* mCamera = nullptr;

	lcVertexBuffer mGridBuffer;
	int mGridSettings[7];

	QPointer<lcFindReplaceWidget> mFindWidget;
	lcFindReplaceParams mFindReplaceParams;

	static lcView* mLastFocusedView;
	static std::vector<lcView*> mViews;

private:
	lcMatrix44 CalculateWorldViewMatrix(const lcMatrix44& CameraWorldView) const;
	lcShadingMode BuildScene(lcScene& Scene, const lcCameraParameters& CameraParameters, const QSize& Size, lcStep Step, bool RenderImage) const;
	static lcShadingMode BeginScene(lcScene& Scene, const lcCameraParameters& CameraParameters, const QSize& Size, const lcRenderOptions& Options, lcViewType ViewType, bool HasWidget, bool RenderImage);
	static QImage DrawSceneToImage(lcContext* Context, const lcScene& Scene, lcRenderTarget& Target, const lcBackgroundOptions& Background);
	QImage RenderToImage(lcRenderTarget& Target, const lcCameraParameters& CameraParameters, lcStep Step, bool* MissingAssets, lcRenderInfo* Info) const;
	bool PrepareStepImageTarget(lcRenderTarget& Target) const;

	lcObjectRayTest GetReadyPieceHit(const lcPieceDataRef& PieceData, lcPiece* MovingPiece, bool IgnoreSelected) const;
};
