#pragma once

#include "camera.h"
#include "lc_mesh.h"
#include "lc_renderoptions.h"

enum class lcHighlightRenderMode;
struct lcModelProxyLevel;
struct lcProblemNode;
struct lcProblemSet;

enum class lcRenderMeshState : int
{
	Default,
	Selected,
	Focused,
	Preview,
	Faded,
	Highlighted,
	Overlap, // Has a problem, see lcProblemChecker.
	Loose
};

struct lcRenderMesh
{
	lcMatrix44 WorldMatrix;
	lcMesh* Mesh;
	int ColorIndex;
	int LodIndex;
	lcRenderMeshState State;
	bool DrawLines;
};

// The simplified geometry of a model, instead of the meshes of its pieces.
struct lcRenderProxy
{
	lcMatrix44 WorldMatrix;
	lcModelProxy* Proxy;
	int Level;
	int ColorIndex;
	lcRenderMeshState State;
	const lcModelProxyLevel* Geometry;
};

// What to do if the submodels of a model have more pieces than can be drawn in a few seconds.
enum class lcSceneLimit
{
	Simplify, // Leaves out copies, then details, and at last pieces.
	Exact     // Only leaves out copies in exactly the same place, which can't be seen.
};

struct lcTranslucentMeshInstance
{
	const lcMeshSection* Section; // Null for a proxy.
	int RenderMeshIndex;
	float Distance;
};

class lcScene
{
public:
	lcScene();

	void SetModelEditingPath(const std::vector<lcPiece*>& ModelEditingPath, const lcMatrix44& ActiveSubmodelTransform)
	{
		mModelEditingPath = ModelEditingPath;
		mActiveSubmodelInstance = ModelEditingPath.empty() ? nullptr : ModelEditingPath.back();
		mActiveSubmodelTransform = ActiveSubmodelTransform;
	}

	bool IsModelInstanceOnEditingPath() const
	{
		return mDrawInterface && !mModelEditingPath.empty() && mModelInstancePath.size() <= mModelEditingPath.size()
			&& std::equal(mModelInstancePath.begin(), mModelInstancePath.end(), mModelEditingPath.begin());
	}

	bool IsActiveSubmodelInstance(const lcPiece* Piece) const
	{
		return IsModelInstanceOnEditingPath() && mModelInstancePath.size() + 1 == mModelEditingPath.size() && mModelEditingPath.back() == Piece;
	}

	void PushSubmodelInstance(const lcPiece* Piece);
	void PopSubmodelInstance();

	// Must be called for each submodel. Returns false if nothing of it is needed, there is no call of EndSubmodel() then.
	bool BeginSubmodel(const lcModel* Model, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, bool ParentActive);
	void EndSubmodel();

	// Shows these problems of the model that is added next, can be null.
	void SetProblems(const lcProblemSet* Problems);

	// Returns the state to draw a piece with, which is in the submodels that were pushed.
	lcRenderMeshState GetProblemState(const lcPiece* Piece, lcRenderMeshState State) const;

	lcPiece* GetActiveSubmodelInstance() const
	{
		return mActiveSubmodelInstance;
	}

	const lcMatrix44& GetViewMatrix() const
	{
		return mCameraParameters.ViewMatrix;
	}

	const lcCameraParameters& GetCameraParameters() const
	{
		return mCameraParameters;
	}

	void SetDrawInterface(bool DrawInterface)
	{
		mDrawInterface = DrawInterface;
	}

	bool GetDrawInterface() const
	{
		return mDrawInterface;
	}

	void SetRequireCompleteAssets(bool RequireCompleteAssets)
	{
		mRequireCompleteAssets = RequireCompleteAssets;
	}

	bool GetRequireCompleteAssets() const
	{
		return mRequireCompleteAssets;
	}

	void SetRequireGeneratedMeshes(bool RequireGeneratedMeshes)
	{
		mRequireGeneratedMeshes = RequireGeneratedMeshes;
	}

	bool GetRequireGeneratedMeshes() const
	{
		return mRequireGeneratedMeshes;
	}

	void MarkMissingAssets()
	{
		mMissingAssets = true;
	}

	bool HasMissingAssets() const
	{
		return mMissingAssets;
	}

	void SetDrawInsertPreview(bool DrawInsertPreview)
	{
		mDrawInsertPreview = DrawInsertPreview;
	}

	bool GetDrawInsertPreview() const
	{
		return mDrawInsertPreview;
	}

	void SetShadingMode(lcShadingMode ShadingMode)
	{
		mShadingMode = ShadingMode;
	}

	void SetAllowLOD(bool AllowLOD)
	{
		mAllowLOD = AllowLOD;
	}

	// Overrides the preferences for the lines of the pieces. Their width must also be set in the context.
	void SetRenderOptions(const lcRenderOptions& RenderOptions)
	{
		mRenderOptions = RenderOptions;
	}

	const lcRenderOptions& GetRenderOptions() const
	{
		return mRenderOptions;
	}

	void SetLODDistance(float Distance)
	{
		mMeshLODDistance = Distance;
	}

	// Needed to draw large models. Without Simplify pieces outside of the view are skipped, but all other ones have all details.
	void SetProjection(const lcMatrix44& ProjectionMatrix, const QSize& Size, bool Simplify);

	void SetLargeModel(bool LargeModel)
	{
		mLargeModel = LargeModel && mHasProjection;
	}

	bool IsLargeModel() const
	{
		return mLargeModel;
	}

	// Returns true if some pieces don't have all of their details.
	bool IsSimplified() const
	{
		return mSimplified;
	}

	void SetLimit(lcSceneLimit Limit)
	{
		mLimit = Limit;
	}

	// What is added between these is added again, with less of it each time, until EndLimited() returns true.
	void BeginLimited();
	bool EndLimited();

	// Returns 0 if everything was added. This is the case for nearly all models.
	int GetLimitLevel() const
	{
		return mLimitLevel;
	}

	// About the number of small pieces that could be drawn in the same time.
	double GetCost() const
	{
		return mCost;
	}

	bool HasLeftOutPieces() const
	{
		return mLeftOut;
	}

	// Returns true if pieces that are inside of other ones don't need to be added.
	bool CanSkipHiddenPieces(lcRenderMeshState State) const;

	bool IsVisible(const lcBoundingBox& BoundingBox, const lcMatrix44& WorldMatrix) const;

	// Returns false if the pieces of the model must be added instead.
	bool AddProxy(lcModelProxy& Proxy, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State);

	lcMatrix44 ApplyActiveSubmodelTransform(const lcMatrix44& WorldMatrix) const
	{
		return !mActiveSubmodelInstance ? WorldMatrix : lcMul(WorldMatrix, mActiveSubmodelTransform);
	}

	void Begin(const lcCameraParameters& CameraParameters);
	void End();
	void AddMesh(lcMesh* Mesh, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State);

	void AddInterfaceObject(const lcObject* Object)
	{
		mInterfaceObjects.emplace_back(Object);
	}

	void Draw(lcContext* Context, const std::function<void()>& PreTranslucentCallback) const;
	bool HasSelectedMeshes() const;
	bool HasHighlightedMeshes() const;
	bool CanReuseSceneDepth() const;
	void DrawSelectionMask(lcContext* Context) const;
	void DrawHighlightMask(lcContext* Context) const;
	void DrawOutlineOccluders(lcContext* Context) const;
	void DrawVisibleHighlightMask(lcContext* Context) const;
	void SetHighlightRenderMode(lcHighlightRenderMode HighlightRenderMode)
	{
		mHighlightRenderMode = HighlightRenderMode;
	}

	lcHighlightRenderMode GetHighlightRenderMode() const
	{
		return mHighlightRenderMode;
	}

	void DrawInterfaceObjects(lcContext* Context) const;

protected:
	enum class lcOutlineGeometry
	{
		Selection,
		Highlight,
		Occluders,
		VisibleHighlight
	};

	void DrawOutlineGeometry(lcContext* Context, lcOutlineGeometry Geometry) const;
	void DrawOpaqueMeshes(lcContext* Context, bool DrawLit, int PrimitiveTypes, bool DrawFaded, bool DrawNonFaded) const;
	void DrawTranslucentMeshes(lcContext* Context, bool DrawLit, bool DrawFadePrepass, bool DrawFaded, bool DrawNonFaded) const;
	void DrawProxy(lcContext* Context, const lcRenderProxy& RenderProxy, bool DrawLit) const;
	float GetPixelsPerUnit(const lcBoundingBox& BoundingBox, const lcMatrix44& WorldMatrix) const;
	bool HasState(const std::function<bool(lcRenderMeshState)>& Function) const;
	void DrawDebugNormals(lcContext* Context, const lcMesh* Mesh) const;

	// A mesh or a submodel in a place, or everything that is so close to it that it can't be told apart at this level.
	struct lcInstanceKey
	{
		std::array<quint32, 18> Values;

		bool operator==(const lcInstanceKey& Other) const
		{
			return Values == Other.Values;
		}
	};

	struct lcInstanceKeyHash
	{
		size_t operator()(const lcInstanceKey& Key) const;
	};

	// The sizes of the lists before the first piece was added.
	struct lcLimitState
	{
		size_t RenderMeshes = 0;
		size_t RenderProxies = 0;
		size_t OpaqueMeshes = 0;
		size_t TranslucentMeshes = 0;
		size_t InterfaceObjects = 0;
		bool HasFadedParts = false;
		bool Simplified = false;
	};

	bool AddCost(double Cost);
	bool AddInstance(const void* Object, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit, int MaxCount);
	double GetPixelCost(const lcBoundingBox& BoundingBox, float PixelsPerUnit) const;

	lcCameraParameters mCameraParameters;
	lcMatrix44 mActiveSubmodelTransform;
	lcPiece* mActiveSubmodelInstance = nullptr;
	std::vector<lcPiece*> mModelEditingPath;
	std::vector<const lcPiece*> mModelInstancePath;
	std::vector<const lcProblemNode*> mProblemNodes; // For each model on the path, or null if it has no problems. Empty if they are not shown.
	lcShadingMode mShadingMode;
	bool mDrawInterface = false;
	lcHighlightRenderMode mHighlightRenderMode;
	bool mRequireCompleteAssets = false;
	bool mRequireGeneratedMeshes = false;
	bool mMissingAssets = false;
	bool mDrawInsertPreview = false;
	bool mAllowLOD = true;
	lcRenderOptions mRenderOptions;
	float mMeshLODDistance;

	bool mHasProjection = false;
	bool mLargeModel = false;
	bool mSimplify = false;
	bool mSimplified = false;
	bool mOrthographic = false;
	float mPixelScale = 1.0f;
	float mNearDistance = 1.0f;
	double mImagePixels = 0.0;
	lcVector4 mFrustumPlanes[6];

	lcSceneLimit mLimit = lcSceneLimit::Simplify;
	lcLimitState mLimitState;
	int mLimitLevel = 0;
	int mSubmodelDepth = 0; // Without the submodels that are edited in the view.
	double mCost = 0.0;
	double mMaxCost = 0.0;
	bool mCostExceeded = false;
	bool mLeftOut = false;
	std::unordered_map<lcInstanceKey, int, lcInstanceKeyHash> mInstances;

	lcVector4 mFadeColor;
	lcVector4 mHighlightColor;
	lcVector4 mOverlapColor;
	lcVector4 mLooseColor;
	bool mHasFadedParts = false;
	bool mTranslucentFade = false;

	std::vector<lcRenderMesh> mRenderMeshes;
	std::vector<lcRenderProxy> mRenderProxies;
	std::vector<int> mOpaqueMeshes;
	std::vector<lcTranslucentMeshInstance> mTranslucentMeshes;
	std::vector<const lcObject*> mInterfaceObjects;
};
