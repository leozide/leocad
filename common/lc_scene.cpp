#include "lc_global.h"
#include "lc_scene.h"
#include "lc_context.h"
#include "lc_glextensions.h"
#include "lc_piecedata.h"
#include "lc_texture.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_modelproxy.h"
#include "lc_problemchecker.h"
#include "piece.h"
#include "lc_application.h"
#include "object.h"
#include "lc_colors.h"

// Edge lines would hide the colors of the pieces if studs are closer than about 8 pixels.
constexpr float LC_SCENE_LINES_PIXELS_PER_UNIT = 0.4f;
constexpr float LC_SCENE_PROBLEM_WEIGHT = 0.25f; // Of the color of a piece with a problem.

// A small file can have submodels with millions of pieces, also all of them in the same place, where none of them hides the others from the renderer. The costs are
// measured with software OpenGL, where a small piece needs about 30 us, the same as one that covers 5,000 pixels.
constexpr double LC_SCENE_MAX_COST = 200000.0;
constexpr double LC_SCENE_MAX_COST_PIXELS = 16.0;        // Larger images can have one more for each of these pixels.
constexpr double LC_SCENE_MAX_SNAPSHOT_COST = 1500000.0; // For snapshots with all details, about a minute.
constexpr double LC_SCENE_MAX_EXACT_COST = 20000000.0;   // For other images with all details. The lists need more than 2 GB then.
constexpr double LC_SCENE_COST_PIXELS = 5000.0;
constexpr double LC_SCENE_COST_VERTICES = 700.0;
constexpr int LC_SCENE_FREE_VERTICES = 1000;           // Most parts have less.
constexpr double LC_SCENE_PROXY_COST = 0.1;
constexpr double LC_SCENE_COPY_COST = 0.1;               // To find out that something is a copy.
constexpr int LC_SCENE_FINISH_MESHES = 2048;           // Software OpenGL keeps up to 2 GB of what it didn't draw yet.
constexpr int LC_SCENE_MAX_TRANSLUCENT_COPIES = 16;      // More of them behind each other look the same.

struct lcSceneLimitLevel
{
	float InstancePixels; // The same submodels and meshes aren't drawn again if they are closer to each other than this.
	float ProxyPixels;    // Largest cells of the simplified geometry, 0 for the normal size.
};

static constexpr lcSceneLimitLevel gLimitLevels[] = { { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 1.0f, 6.0f }, { 4.0f, 24.0f }, { 16.0f, 1000000.0f } };

lcScene::lcScene()
{
	mHighlightRenderMode = lcHighlightRenderMode::Tint;
	mShadingMode = lcShadingMode::DefaultLights;
	mMeshLODDistance = 250.0f;
}

void lcScene::Begin(const lcCameraParameters& CameraParameters)
{
	mMissingAssets = false;
	mHighlightRenderMode = lcHighlightRenderMode::Tint;
	mCameraParameters = CameraParameters;
	mActiveSubmodelInstance = nullptr;
	mModelEditingPath.clear();
	mModelInstancePath.clear();
	mRenderMeshes.clear();
	mRenderProxies.clear();
	mOpaqueMeshes.clear();
	mTranslucentMeshes.clear();
	mInterfaceObjects.clear();

	const lcPreferences& Preferences = lcGetPreferences();
	mHighlightColor = lcVector4FromColor(Preferences.mHighlightNewPartsColor);
	mOverlapColor = lcVector4FromColor(Preferences.mProblemOverlapColor);
	mLooseColor = lcVector4FromColor(Preferences.mProblemLooseColor);
	mFadeColor = lcVector4FromColor(Preferences.mFadeStepsColor);
	mHasFadedParts = false;
	mTranslucentFade = mFadeColor.w != 1.0f;

	mHasProjection = false;
	mLargeModel = false;
	mSimplify = false;
	mSimplified = false;

	mLimitLevel = 0;
	mSubmodelDepth = 0;
	mCost = 0.0;
	mMaxCost = 0.0;
	mCostExceeded = false;
	mLeftOut = false;
	mInstances.clear();
}

void lcScene::SetProjection(const lcMatrix44& ProjectionMatrix, const QSize& Size, bool Simplify)
{
	lcGetFrustumPlanes(GetViewMatrix(), ProjectionMatrix, mFrustumPlanes);

	mHasProjection = true;
	mSimplify = Simplify;
	mOrthographic = ProjectionMatrix[2][3] == 0.0f;
	mPixelScale = ProjectionMatrix[1][1] * Size.height() / 2.0f;
	mImagePixels = static_cast<double>(Size.width()) * Size.height();
	mNearDistance = mOrthographic ? 0.0f : ProjectionMatrix[3][2] / (ProjectionMatrix[2][2] - 1.0f);
}

void lcScene::PushSubmodelInstance(const lcPiece* Piece)
{
	mModelInstancePath.push_back(Piece);

	if (mProblemNodes.empty())
		return;

	const lcProblemNode* Node = mProblemNodes.back();

	if (Node)
	{
		const auto Submodel = Node->Submodels.find(Piece->GetId());

		Node = Submodel != Node->Submodels.end() ? Submodel->second.get() : nullptr;
	}

	mProblemNodes.push_back(Node);
}

void lcScene::PopSubmodelInstance()
{
	mModelInstancePath.pop_back();

	if (!mProblemNodes.empty())
		mProblemNodes.pop_back();
}

void lcScene::BeginLimited()
{
	mLimitState.RenderMeshes = mRenderMeshes.size();
	mLimitState.RenderProxies = mRenderProxies.size();
	mLimitState.OpaqueMeshes = mOpaqueMeshes.size();
	mLimitState.TranslucentMeshes = mTranslucentMeshes.size();
	mLimitState.InterfaceObjects = mInterfaceObjects.size();
	mLimitState.HasFadedParts = mHasFadedParts;
	mLimitState.Simplified = mSimplified;
	mLimitLevel = 0;
	mCost = 0.0;
	mMaxCost = LC_SCENE_MAX_COST + mImagePixels / LC_SCENE_MAX_COST_PIXELS;
	mCostExceeded = false;
}

bool lcScene::EndLimited()
{
	const int LastLevel = mLimit == lcSceneLimit::Exact ? 1 : static_cast<int>(std::size(gLimitLevels)) - 1;

	mInstances.clear();

	if (!mCostExceeded || mLimitLevel == LastLevel)
	{
		mLeftOut = mCostExceeded;
		mSimplified |= mLeftOut || mLimitLevel > 1;

		return true;
	}

	mRenderMeshes.erase(mRenderMeshes.begin() + mLimitState.RenderMeshes, mRenderMeshes.end());
	mRenderProxies.erase(mRenderProxies.begin() + mLimitState.RenderProxies, mRenderProxies.end());
	mOpaqueMeshes.erase(mOpaqueMeshes.begin() + mLimitState.OpaqueMeshes, mOpaqueMeshes.end());
	mTranslucentMeshes.erase(mTranslucentMeshes.begin() + mLimitState.TranslucentMeshes, mTranslucentMeshes.end());
	mInterfaceObjects.erase(mInterfaceObjects.begin() + mLimitState.InterfaceObjects, mInterfaceObjects.end());
	mHasFadedParts = mLimitState.HasFadedParts;
	mSimplified = mLimitState.Simplified;
	mLimitLevel++;
	mCost = 0.0;
	mCostExceeded = false;

	if (mLimit == lcSceneLimit::Exact)
		mMaxCost = mRenderOptions.LimitCost ? LC_SCENE_MAX_SNAPSHOT_COST : LC_SCENE_MAX_EXACT_COST;

	return false;
}

// Returns false if there is too much to draw. What was added before is still there, and is kept if there is no other level.
bool lcScene::AddCost(double Cost)
{
	mCost += Cost;

	if (mCost > mMaxCost)
		mCostExceeded = true;

	return !mCostExceeded;
}

double lcScene::GetPixelCost(const lcBoundingBox& BoundingBox, float PixelsPerUnit) const
{
	const lcVector3 Size = BoundingBox.Max - BoundingBox.Min;
	const double Pixels = (static_cast<double>(Size.x) * Size.y + static_cast<double>(Size.y) * Size.z + static_cast<double>(Size.z) * Size.x) / 2.0 * PixelsPerUnit * PixelsPerUnit;

	return qMin(Pixels, mImagePixels) / LC_SCENE_COST_PIXELS;
}

size_t lcScene::lcInstanceKeyHash::operator()(const lcInstanceKey& Key) const
{
	quint64 Hash = Q_UINT64_C(14695981039346656037);

	for (const quint32 Value : Key.Values)
	{
		Hash = (Hash ^ Value) * Q_UINT64_C(1099511628211);
		Hash ^= Hash >> 32;
	}

	return static_cast<size_t>(Hash);
}

// Returns false if there is something in the same place already that looks the same.
bool lcScene::AddInstance(const void* Object, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit, int MaxCount)
{
	const quint64 Problems = mProblemNodes.empty() ? 0 : reinterpret_cast<quintptr>(mProblemNodes.back());
	const quint64 ObjectAddress = reinterpret_cast<quintptr>(Object);
	const float InstancePixels = gLimitLevels[mLimitLevel].InstancePixels;
	lcInstanceKey Key;
	int StepLevel = 0;
	size_t Index = 0;

	// Distances in the model are rounded to powers of two, so that everything that is about as far away from the camera has the same ones.
	if (InstancePixels > 0.0f)
		StepLevel = qBound(-20, static_cast<int>(ceilf(log2f(InstancePixels / PixelsPerUnit))), 40);

	const float Step = ldexpf(1.0f, StepLevel);

	for (int Row = 0; Row < 4; Row++)
	{
		for (int Column = 0; Column < 3; Column++)
		{
			float Value = WorldMatrix[Row][Column];

			if (InstancePixels > 0.0f)
				Value = roundf(Row == 3 ? Value / Step : Value * 16.0f);

			Value += 0.0f; // There is a negative zero.
			memcpy(&Key.Values[Index++], &Value, sizeof(Value));
		}
	}

	Key.Values[Index++] = static_cast<quint32>(ObjectAddress);
	Key.Values[Index++] = static_cast<quint32>(ObjectAddress >> 32);
	Key.Values[Index++] = static_cast<quint32>(Problems);
	Key.Values[Index++] = static_cast<quint32>(Problems >> 32);
	Key.Values[Index++] = static_cast<quint32>(ColorIndex);
	Key.Values[Index++] = static_cast<quint32>(StepLevel) << 8 | static_cast<quint32>(State);

	return ++mInstances[Key] <= MaxCount;
}

bool lcScene::BeginSubmodel(const lcModel* Model, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, bool ParentActive)
{
	// Nothing is left out of what is edited in the view.
	if (!mHasProjection || (!mSubmodelDepth && (ParentActive || (State != lcRenderMeshState::Preview && IsModelInstanceOnEditingPath()))))
		return true;

	if (mCostExceeded)
		return false;

	if (mLimitLevel)
	{
		lcModelProxy& Proxy = Model->GetProxy();

		Proxy.Update();

		const lcBoundingBox& BoundingBox = Proxy.GetBoundingBox();

		if (BoundingBox.Min.x > BoundingBox.Max.x || !AddCost(LC_SCENE_COPY_COST))
			return false;

		if (!AddInstance(Model, WorldMatrix, ColorIndex, State, GetPixelsPerUnit(BoundingBox, WorldMatrix), gLimitLevels[mLimitLevel].InstancePixels > 0.0f ? 1 : LC_SCENE_MAX_TRANSLUCENT_COPIES))
			return false;
	}

	mSubmodelDepth++;

	return true;
}

void lcScene::EndSubmodel()
{
	if (mSubmodelDepth)
		mSubmodelDepth--;
}

void lcScene::SetProblems(const lcProblemSet* Problems)
{
	mProblemNodes.clear();

	if (Problems)
		mProblemNodes.push_back(&Problems->Root);
}

lcRenderMeshState lcScene::GetProblemState(const lcPiece* Piece, lcRenderMeshState State) const
{
	if (mProblemNodes.empty() || !mProblemNodes.back())
		return State;

	if (State != lcRenderMeshState::Default && State != lcRenderMeshState::Faded && State != lcRenderMeshState::Highlighted)
		return State;

	const auto Problems = mProblemNodes.back()->Parts.find(Piece->GetId());

	if (Problems == mProblemNodes.back()->Parts.end())
		return State;

	return Problems->second.testFlag(lcPartProblem::Overlap) ? lcRenderMeshState::Overlap : lcRenderMeshState::Loose;
}

bool lcScene::CanSkipHiddenPieces(lcRenderMeshState State) const
{
	return mSimplify && mShadingMode != lcShadingMode::Wireframe && (State != lcRenderMeshState::Faded || !mTranslucentFade);
}

bool lcScene::IsVisible(const lcBoundingBox& BoundingBox, const lcMatrix44& WorldMatrix) const
{
	if (BoundingBox.Min.x > BoundingBox.Max.x)
		return false;

	const lcVector3 Center = lcMul31((BoundingBox.Min + BoundingBox.Max) * 0.5f, WorldMatrix);
	const lcVector3 HalfSize = (BoundingBox.Max - BoundingBox.Min) * 0.5f;

	for (const lcVector4& Plane : mFrustumPlanes)
	{
		const float Extent = HalfSize.x * fabsf(lcDot3(WorldMatrix[0], Plane)) + HalfSize.y * fabsf(lcDot3(WorldMatrix[1], Plane)) + HalfSize.z * fabsf(lcDot3(WorldMatrix[2], Plane));

		if (lcDot3(Center, Plane) + Plane.w > Extent)
			return false;
	}

	return true;
}

// Returns the size of the pixels at the point of a box that is closest to the camera, in units of the model.
float lcScene::GetPixelsPerUnit(const lcBoundingBox& BoundingBox, const lcMatrix44& WorldMatrix) const
{
	const float Scale = mPixelScale * qMax(qMax(lcVector3(WorldMatrix[0]).Length(), lcVector3(WorldMatrix[1]).Length()), lcVector3(WorldMatrix[2]).Length());

	if (mOrthographic)
		return Scale;

	const lcVector3 HalfSize = (BoundingBox.Max - BoundingBox.Min) * 0.5f;
	const lcVector3 Center = lcMul31(lcMul31((BoundingBox.Min + BoundingBox.Max) * 0.5f, WorldMatrix), GetViewMatrix());
	float Distance = -Center.z;

	for (int Axis = 0; Axis < 3; Axis++)
		Distance -= fabsf(lcMul30(WorldMatrix[Axis], GetViewMatrix()).z) * HalfSize[Axis];

	return Scale / qMax(Distance, mNearDistance);
}

bool lcScene::AddProxy(lcModelProxy& Proxy, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State)
{
	if (!mSimplify || mShadingMode == lcShadingMode::Wireframe || !gSupportsElementIndexUint || !lcContext::SupportsMaterial(lcMaterialType::FakeLitVertexColor))
		return false;

	if (!Proxy.HasGeometry(ColorIndex) || (Proxy.IsIncomplete() && (mRequireCompleteAssets || mRequireGeneratedMeshes)))
		return false;

	const float PixelsPerUnit = GetPixelsPerUnit(Proxy.GetPiecesBoundingBox(), WorldMatrix);
	const int Level = Proxy.GetLevel(PixelsPerUnit, gLimitLevels[mLimitLevel].ProxyPixels);

	if (Level < 0)
		return false;

	if (IsVisible(Proxy.GetPiecesBoundingBox(), WorldMatrix))
	{
		if (!AddCost(LC_SCENE_PROXY_COST + GetPixelCost(Proxy.GetPiecesBoundingBox(), PixelsPerUnit)))
			return true;

		mRenderProxies.push_back(lcRenderProxy{ WorldMatrix, &Proxy, Level, ColorIndex, State, nullptr });
		mHasFadedParts |= State == lcRenderMeshState::Faded;
		mSimplified = true;
	}

	return true;
}

void lcScene::End()
{
	// Images are the same each time, even where faces are in the same place, so they can't depend on the addresses of the meshes.
	std::unordered_map<const lcMesh*, int> MeshOrder;

	if (!mDrawInterface)
		for (const int Index : mOpaqueMeshes)
			MeshOrder.emplace(mRenderMeshes[Index].Mesh, static_cast<int>(MeshOrder.size()));

	const auto OpaqueMeshCompare = [this, &MeshOrder](int Index1, int Index2)
	{
		const lcMesh* Mesh1 = mRenderMeshes[Index1].Mesh;
		const lcMesh* Mesh2 = mRenderMeshes[Index2].Mesh;

		const int Texture1 = Mesh1->mFlags & lcMeshFlag::HasTexture;
		const int Texture2 = Mesh2->mFlags & lcMeshFlag::HasTexture;

		if (Texture1 != Texture2)
			return !Texture1;

		if (Mesh1 == Mesh2)
			return Index1 < Index2;

		return mDrawInterface ? Mesh1 < Mesh2 : MeshOrder.at(Mesh1) < MeshOrder.at(Mesh2);
	};

	std::sort(mOpaqueMeshes.begin(), mOpaqueMeshes.end(), OpaqueMeshCompare);

	if (!mRenderProxies.empty())
	{
		std::vector<lcModelProxy::Request> Requests;

		for (const lcRenderProxy& RenderProxy : mRenderProxies)
			Requests.push_back(lcModelProxy::Request{ RenderProxy.Proxy, RenderProxy.Level, RenderProxy.ColorIndex });

		lcModelProxy::Build(Requests);

		for (size_t ProxyIndex = 0; ProxyIndex < mRenderProxies.size(); ProxyIndex++)
		{
			lcRenderProxy& RenderProxy = mRenderProxies[ProxyIndex];

			RenderProxy.Geometry = RenderProxy.Proxy->GetGeometry(RenderProxy.Level, RenderProxy.ColorIndex);

			if (!mTranslucentFade || RenderProxy.State != lcRenderMeshState::Faded)
				continue;

			const lcBoundingBox& BoundingBox = RenderProxy.Proxy->GetPiecesBoundingBox();
			const lcVector3 Center = (BoundingBox.Min + BoundingBox.Max) * 0.5f;

			lcTranslucentMeshInstance& Instance = mTranslucentMeshes.emplace_back();
			Instance.Section = nullptr;
			Instance.Distance = fabsf(lcMul31(lcMul31(Center, RenderProxy.WorldMatrix), GetViewMatrix()).z);
			Instance.RenderMeshIndex = static_cast<int>(ProxyIndex);
		}
	}

	auto TranslucentMeshCompare = [](const lcTranslucentMeshInstance& Mesh1, const lcTranslucentMeshInstance& Mesh2)
	{
		return Mesh1.Distance > Mesh2.Distance;
	};

	std::sort(mTranslucentMeshes.begin(), mTranslucentMeshes.end(), TranslucentMeshCompare);
}

void lcScene::AddMesh(lcMesh* Mesh, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State)
{
	float PixelsPerUnit = FLT_MAX;

	if (mCostExceeded && mSubmodelDepth)
		return;

	if (mLargeModel)
	{
		if (!IsVisible(Mesh->mBoundingBox, WorldMatrix))
			return;

		if (mSimplify)
			PixelsPerUnit = GetPixelsPerUnit(Mesh->mBoundingBox, WorldMatrix);
	}

	if (mSubmodelDepth)
	{
		const float CostPixelsPerUnit = PixelsPerUnit != FLT_MAX ? PixelsPerUnit : GetPixelsPerUnit(Mesh->mBoundingBox, WorldMatrix);

		if (mLimitLevel)
		{
			const bool Translucent = lcIsColorTranslucent(ColorIndex) || (Mesh->mFlags & lcMeshFlag::HasTranslucent) || (mTranslucentFade && State == lcRenderMeshState::Faded);
			const int MaxCount = Translucent && gLimitLevels[mLimitLevel].InstancePixels == 0.0f ? LC_SCENE_MAX_TRANSLUCENT_COPIES : 1;

			if (!AddCost(LC_SCENE_COPY_COST) || !AddInstance(Mesh, WorldMatrix, ColorIndex, State, CostPixelsPerUnit, MaxCount))
				return;
		}

		if (!AddCost(1.0 + qMax(0, Mesh->mNumVertices + Mesh->mNumTexturedVertices - LC_SCENE_FREE_VERTICES) / LC_SCENE_COST_VERTICES + GetPixelCost(Mesh->mBoundingBox, CostPixelsPerUnit)))
			return;
	}

	lcRenderMesh& RenderMesh = mRenderMeshes.emplace_back();

	RenderMesh.WorldMatrix = WorldMatrix;
	RenderMesh.Mesh = Mesh;
	RenderMesh.ColorIndex = ColorIndex;
	RenderMesh.State = State;
	RenderMesh.DrawLines = PixelsPerUnit >= LC_SCENE_LINES_PIXELS_PER_UNIT || State == lcRenderMeshState::Highlighted;
	mSimplified |= !RenderMesh.DrawLines && mRenderOptions.DrawEdgeLines.value_or(lcGetPreferences().mDrawEdgeLines);
	const float Distance = RenderMesh.DrawLines ? fabsf(lcMul31(WorldMatrix[3], GetViewMatrix()).z) - mMeshLODDistance : FLT_MAX;
	RenderMesh.LodIndex = mAllowLOD ? RenderMesh.Mesh->GetLodIndex(Distance) : LC_MESH_LOD_HIGH;

	const bool ForceTranslucent = (mTranslucentFade && State == lcRenderMeshState::Faded);
	const bool Translucent = lcIsColorTranslucent(ColorIndex) || ForceTranslucent;
	const lcMeshFlags Flags = Mesh->mFlags;
	mHasFadedParts |= State == lcRenderMeshState::Faded;

	if ((Flags & (lcMeshFlag::HasSolid | lcMeshFlag::HasLines)) || ((Flags & lcMeshFlag::HasDefault) && !Translucent))
		mOpaqueMeshes.emplace_back(static_cast<int>(mRenderMeshes.size()) - 1);

	if (ForceTranslucent || (Flags & lcMeshFlag::HasTranslucent) || ((Flags & lcMeshFlag::HasDefault) && Translucent))
	{
		const lcMeshLod& Lod = Mesh->mLods[RenderMesh.LodIndex];

		for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
		{
			const lcMeshSection* Section = &Lod.Sections[SectionIdx];

			if ((Section->PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES)) == 0)
				continue;

			int SectionColorIndex = Section->ColorIndex;

			if (SectionColorIndex == gDefaultColor)
				SectionColorIndex = RenderMesh.ColorIndex;

			if (!lcIsColorTranslucent(SectionColorIndex) && !ForceTranslucent)
				continue;

			const lcVector3 Center = (Section->BoundingBox.Min + Section->BoundingBox.Max) / 2;
			const float InstanceDistance = fabsf(lcMul31(lcMul31(Center, WorldMatrix), GetViewMatrix()).z);

			lcTranslucentMeshInstance& Instance = mTranslucentMeshes.emplace_back();
			Instance.Section = Section;
			Instance.Distance = InstanceDistance;
			Instance.RenderMeshIndex = static_cast<int>(mRenderMeshes.size()) - 1;
		}
	}
}

void lcScene::DrawDebugNormals(lcContext* Context, const lcMesh* Mesh) const
{
	const lcVertex* const VertexBuffer = Mesh->GetVertexData();
	const lcVertexTextured* const TexturedVertexBuffer = Mesh->GetTexturedVertexData();
	lcVector3* const Vertices = (lcVector3*)malloc((Mesh->mNumVertices + Mesh->mNumTexturedVertices) * 2 * sizeof(lcVector3));

	for (int VertexIdx = 0; VertexIdx < Mesh->mNumVertices; VertexIdx++)
	{
		Vertices[VertexIdx * 2] = VertexBuffer[VertexIdx].Position;
		Vertices[VertexIdx * 2 + 1] = VertexBuffer[VertexIdx].Position + lcUnpackNormal(VertexBuffer[VertexIdx].Normal);
	}

	for (int VertexIdx = 0; VertexIdx < Mesh->mNumTexturedVertices; VertexIdx++)
	{
		Vertices[(Mesh->mNumVertices + VertexIdx) * 2] = TexturedVertexBuffer[VertexIdx].Position;
		Vertices[(Mesh->mNumVertices + VertexIdx) * 2 + 1] = TexturedVertexBuffer[VertexIdx].Position + lcUnpackNormal(TexturedVertexBuffer[VertexIdx].Normal);
	}

	Context->SetVertexBufferPointer(Vertices);
	Context->SetVertexFormatPosition(3);
	Context->DrawPrimitives(GL_LINES, 0, (Mesh->mNumVertices + Mesh->mNumTexturedVertices) * 2);
	free(Vertices);
}

void lcScene::DrawOpaqueMeshes(lcContext* Context, bool DrawLit, int PrimitiveTypes, bool DrawFaded, bool DrawNonFaded) const
{
	if (mOpaqueMeshes.empty() && mRenderProxies.empty())
		return;

	lcMaterialType FlatMaterial, TexturedMaterial;

	if (DrawLit)
	{
		FlatMaterial = lcMaterialType::FakeLitColor;
		TexturedMaterial = lcMaterialType::FakeLitTextureDecal;
	}
	else
	{
		FlatMaterial = lcMaterialType::UnlitColor;
		TexturedMaterial = lcMaterialType::UnlitTextureDecal;
	}

	Context->SetPolygonOffset(lcPolygonOffset::Opaque);

	const lcPreferences& Preferences = lcGetPreferences();
	const lcVector4 FocusedColor = lcVector4FromColor(Preferences.mObjectFocusedColor);
	const lcVector4 SelectedColor = lcVector4FromColor(Preferences.mObjectSelectedColor);

	int MeshCount = 0;

	for (const int MeshIndex : mOpaqueMeshes)
	{
		if (mLimitLevel && ++MeshCount % LC_SCENE_FINISH_MESHES == 0)
			Context->glFinish();

		const lcRenderMesh& RenderMesh = mRenderMeshes[MeshIndex];
		const lcMesh* Mesh = RenderMesh.Mesh;
		const int LodIndex = RenderMesh.LodIndex;
		lcRenderMeshState State = RenderMesh.State;

		if (mHighlightRenderMode == lcHighlightRenderMode::Outline &&
			(State == lcRenderMeshState::Selected || State == lcRenderMeshState::Focused || State == lcRenderMeshState::Highlighted))
		{
			const lcMeshLod& Lod = Mesh->mLods[LodIndex];

			for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
			{
				const lcMeshSection& Section = Lod.Sections[SectionIndex];

				if (Section.DrawCount > 0 && (Section.PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES)))
				{
					State = lcRenderMeshState::Default;
					break;
				}
			}
		}

		if (!DrawFaded && RenderMesh.State == lcRenderMeshState::Faded)
			continue;

		if (!DrawNonFaded && RenderMesh.State != lcRenderMeshState::Faded)
			continue;

		Context->BindMesh(Mesh);
		Context->SetWorldMatrix(RenderMesh.WorldMatrix);

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LodIndex].NumSections; SectionIdx++)
		{
			const lcMeshSection* const Section = &Mesh->mLods[LodIndex].Sections[SectionIdx];

			if ((Section->PrimitiveType & PrimitiveTypes) == 0)
				continue;

			if (!RenderMesh.DrawLines && (Section->PrimitiveType & (LC_MESH_LINES | LC_MESH_CONDITIONAL_LINES)))
				continue;

			int ColorIndex = Section->ColorIndex;

			if (Section->PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES))
			{
				if (ColorIndex == gDefaultColor)
					ColorIndex = RenderMesh.ColorIndex;

				if (lcIsColorTranslucent(ColorIndex))
					continue;

				switch (State)
				{
				case lcRenderMeshState::Default:
				case lcRenderMeshState::Highlighted:
					Context->SetColorIndex(ColorIndex);
					break;

				case lcRenderMeshState::Selected:
					Context->SetColorIndexTinted(ColorIndex, SelectedColor, 0.5f);
					break;

				case lcRenderMeshState::Focused:
				case lcRenderMeshState::Preview:
					Context->SetColorIndexTinted(ColorIndex, FocusedColor, 0.5f);
					break;

				case lcRenderMeshState::Overlap:
					Context->SetColorIndexTinted(ColorIndex, mOverlapColor, LC_SCENE_PROBLEM_WEIGHT);
					break;

				case lcRenderMeshState::Loose:
					Context->SetColorIndexTinted(ColorIndex, mLooseColor, LC_SCENE_PROBLEM_WEIGHT);
					break;

				case lcRenderMeshState::Faded:
					if (mTranslucentFade)
						continue;
					Context->SetColorIndexTinted(ColorIndex, mFadeColor);
					break;
				}
			}
			else if (Section->PrimitiveType & (LC_MESH_LINES | LC_MESH_CONDITIONAL_LINES))
			{
				switch (State)
				{
				case lcRenderMeshState::Overlap:
				case lcRenderMeshState::Loose:
				case lcRenderMeshState::Default:
					if (mShadingMode == lcShadingMode::Wireframe && State != lcRenderMeshState::Default)
						Context->SetColor(State == lcRenderMeshState::Overlap ? mOverlapColor : mLooseColor);
					else if (mShadingMode != lcShadingMode::Wireframe)
					{
						if (ColorIndex != gEdgeColor)
							Context->SetColorIndex(ColorIndex);
						else
							Context->SetEdgeColorIndex(RenderMesh.ColorIndex);
					}
					else
					{
						if (ColorIndex == gEdgeColor)
							ColorIndex = RenderMesh.ColorIndex;

						Context->SetColorIndex(ColorIndex);
					}
					break;

				case lcRenderMeshState::Selected:
					Context->SetColor(SelectedColor);
					break;

				case lcRenderMeshState::Focused:
				case lcRenderMeshState::Preview:
					Context->SetColor(FocusedColor);
					break;

				case lcRenderMeshState::Highlighted:
					Context->SetColor(mHighlightColor);
					break;

				case lcRenderMeshState::Faded:
					Context->SetEdgeColorIndexTinted(ColorIndex, mFadeColor);
					break;
				}

				if (Section->PrimitiveType == LC_MESH_CONDITIONAL_LINES)
				{
					int VertexBufferOffset = Mesh->mVertexCacheOffset != -1 ? Mesh->mVertexCacheOffset : 0;
					VertexBufferOffset += Mesh->mNumVertices * sizeof(lcVertex) + Mesh->mNumTexturedVertices * sizeof(lcVertexTextured);
					Context->SetMaterial(lcMaterialType::UnlitColorConditional);
					Context->SetVertexFormatConditional(VertexBufferOffset);

					Context->DrawPrimitives(GL_LINES, Section->DrawOffset, Section->DrawCount);

					continue;
				}
			}

			int VertexBufferOffset = Mesh->mVertexCacheOffset != -1 ? Mesh->mVertexCacheOffset : 0;
			const int IndexBufferOffset = Mesh->mIndexCacheOffset != -1 ? Mesh->mIndexCacheOffset : 0;

			if (Section->PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
			{
				Context->SetMaterial(FlatMaterial);
				Context->SetVertexFormat(VertexBufferOffset, 3, 1, 0, 0, DrawLit);
			}
			else
			{
				lcTexture* const Texture = Section->Texture.Get();

				if (Texture)
				{
					if (Texture->NeedsUpload())
						Texture->Upload(Context);

					Context->SetMaterial(TexturedMaterial);
					Context->BindTexture2D(Texture);
				}
				else
				{
					Context->SetMaterial(FlatMaterial);
				}

				VertexBufferOffset += Mesh->mNumVertices * sizeof(lcVertex);
				Context->SetVertexFormat(VertexBufferOffset, 3, 1, 2, 0, DrawLit);
			}

			const GLenum DrawPrimitiveType = Section->PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES) ? GL_TRIANGLES : GL_LINES;
			Context->DrawIndexedPrimitives(DrawPrimitiveType, Section->DrawCount, Mesh->mIndexType, IndexBufferOffset + Section->DrawOffset);
		}

#ifdef LC_DEBUG_NORMALS
		DrawDebugNormals(Context, Mesh);
#endif
	}

	if (PrimitiveTypes & LC_MESH_TRIANGLES)
	{
		for (const lcRenderProxy& RenderProxy : mRenderProxies)
		{
			const bool Faded = RenderProxy.State == lcRenderMeshState::Faded;

			if ((Faded ? DrawFaded : DrawNonFaded) && !(Faded && mTranslucentFade))
				DrawProxy(Context, RenderProxy, DrawLit);
		}
	}

	Context->ClearTexture2D();
	Context->SetPolygonOffset(lcPolygonOffset::None);
}

void lcScene::DrawProxy(lcContext* Context, const lcRenderProxy& RenderProxy, bool DrawLit) const
{
	const lcModelProxyLevel* const Geometry = RenderProxy.Geometry;

	if (!Geometry->IndexCount)
		return;

	const lcPreferences& Preferences = lcGetPreferences();
	const bool Outline = mHighlightRenderMode == lcHighlightRenderMode::Outline;
	const lcVector4 HalfColor(0.5f, 0.5f, 0.5f, 1.0f);

	lcModelProxy::Bind(Context, Geometry);
	Context->SetWorldMatrix(RenderProxy.WorldMatrix);
	Context->SetMaterial(lcMaterialType::FakeLitVertexColor);
	Context->SetVertexFormat(0, 3, 1, 0, 4, true);

	if (RenderProxy.State == lcRenderMeshState::Selected && !Outline)
		Context->SetTint(HalfColor, lcVector3(lcVector4FromColor(Preferences.mObjectSelectedColor)) * 0.5f, DrawLit);
	else if ((RenderProxy.State == lcRenderMeshState::Focused && !Outline) || RenderProxy.State == lcRenderMeshState::Preview)
		Context->SetTint(HalfColor, lcVector3(lcVector4FromColor(Preferences.mObjectFocusedColor)) * 0.5f, DrawLit);
	else if (RenderProxy.State == lcRenderMeshState::Highlighted && !Outline)
		Context->SetTint(HalfColor, lcVector3(mHighlightColor) * 0.5f, DrawLit);
	else if (RenderProxy.State == lcRenderMeshState::Faded)
		Context->SetTint(mFadeColor, lcVector3(0.0f, 0.0f, 0.0f), DrawLit);
	else
		Context->SetTint(lcVector4(1.0f, 1.0f, 1.0f, 1.0f), lcVector3(0.0f, 0.0f, 0.0f), DrawLit);

	Context->DrawIndexedPrimitives(GL_TRIANGLES, Geometry->IndexCount, GL_UNSIGNED_INT, 0);
}

void lcScene::DrawTranslucentMeshes(lcContext* Context, bool DrawLit, bool DrawFadePrepass, bool DrawFaded, bool DrawNonFaded) const
{
	if (mTranslucentMeshes.empty())
		return;

	lcMaterialType FlatMaterial, TexturedMaterial;

	if (DrawLit)
	{
		FlatMaterial = lcMaterialType::FakeLitColor;
		TexturedMaterial = lcMaterialType::FakeLitTextureDecal;
	}
	else
	{
		FlatMaterial = lcMaterialType::UnlitColor;
		TexturedMaterial = lcMaterialType::UnlitTextureDecal;
	}

	if (!DrawFadePrepass)
	{
		Context->EnableColorBlend(true);
		Context->SetDepthWrite(false);
	}
	else
		Context->EnableColorWrite(false);

	Context->SetPolygonOffset(lcPolygonOffset::Translucent);

	const lcPreferences& Preferences = lcGetPreferences();
	const lcVector4 FocusedColor = lcVector4FromColor(Preferences.mObjectFocusedColor);
	const lcVector4 SelectedColor = lcVector4FromColor(Preferences.mObjectSelectedColor);

	for (const lcTranslucentMeshInstance& MeshInstance : mTranslucentMeshes)
	{
		if (!MeshInstance.Section)
		{
			const lcRenderProxy& RenderProxy = mRenderProxies[MeshInstance.RenderMeshIndex];

			if (DrawFaded)
				DrawProxy(Context, RenderProxy, DrawLit);

			continue;
		}

		const lcRenderMesh& RenderMesh = mRenderMeshes[MeshInstance.RenderMeshIndex];
		const lcMesh* Mesh = RenderMesh.Mesh;
		lcRenderMeshState State = RenderMesh.State;

		if (mHighlightRenderMode == lcHighlightRenderMode::Outline && (State == lcRenderMeshState::Selected || State == lcRenderMeshState::Focused))
			State = lcRenderMeshState::Default;

		if (!DrawFaded && RenderMesh.State == lcRenderMeshState::Faded)
			continue;

		if (!DrawNonFaded && RenderMesh.State != lcRenderMeshState::Faded)
			continue;

		Context->BindMesh(Mesh);
		Context->SetWorldMatrix(RenderMesh.WorldMatrix);

		const lcMeshSection* Section = MeshInstance.Section;

		int ColorIndex = Section->ColorIndex;

		if (ColorIndex == gDefaultColor)
			ColorIndex = RenderMesh.ColorIndex;

		if (DrawFadePrepass && lcIsColorTranslucent(ColorIndex))
			continue;

		switch (State)
		{
		case lcRenderMeshState::Default:
		case lcRenderMeshState::Highlighted:
			Context->SetColorIndex(ColorIndex);
			break;

		case lcRenderMeshState::Selected:
			Context->SetColorIndexTinted(ColorIndex, SelectedColor, 0.5f);
			break;

		case lcRenderMeshState::Focused:
		case lcRenderMeshState::Preview:
			Context->SetColorIndexTinted(ColorIndex, FocusedColor, 0.5f);
			break;

		case lcRenderMeshState::Overlap:
			Context->SetColorIndexTinted(ColorIndex, mOverlapColor, LC_SCENE_PROBLEM_WEIGHT);
			break;

		case lcRenderMeshState::Loose:
			Context->SetColorIndexTinted(ColorIndex, mLooseColor, LC_SCENE_PROBLEM_WEIGHT);
			break;

		case lcRenderMeshState::Faded:
			Context->SetColorIndexTinted(ColorIndex, mFadeColor);
			break;
		}

		lcTexture* const Texture = Section->Texture.Get();
		int VertexBufferOffset = Mesh->mVertexCacheOffset != -1 ? Mesh->mVertexCacheOffset : 0;
		const int IndexBufferOffset = Mesh->mIndexCacheOffset != -1 ? Mesh->mIndexCacheOffset : 0;

		if (!Texture)
		{
			Context->SetMaterial(FlatMaterial);
			Context->SetVertexFormat(VertexBufferOffset, 3, 1, 0, 0, DrawLit);
		}
		else
		{
			if (Texture->NeedsUpload())
				Texture->Upload(Context);
			Context->SetMaterial(TexturedMaterial);
			VertexBufferOffset += Mesh->mNumVertices * sizeof(lcVertex);
			Context->SetVertexFormat(VertexBufferOffset, 3, 1, 2, 0, DrawLit);
			Context->BindTexture2D(Texture);
		}

		const GLenum DrawPrimitiveType = Section->PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES) ? GL_TRIANGLES : GL_LINES;
		Context->DrawIndexedPrimitives(DrawPrimitiveType, Section->DrawCount, Mesh->mIndexType, IndexBufferOffset + Section->DrawOffset);

#ifdef LC_DEBUG_NORMALS
		DrawDebugNormals(Context, Mesh);
#endif
	}

	Context->ClearTexture2D();
	Context->SetPolygonOffset(lcPolygonOffset::None);

	if (!DrawFadePrepass)
	{
		Context->SetDepthWrite(true);
		Context->EnableColorBlend(false);
	}
	else
		Context->EnableColorWrite(true);
}

void lcScene::Draw(lcContext* Context, const std::function<void()>& PreTranslucentCallback) const
{
	// TODO: find a better place for these updates
	lcGetPiecesLibrary()->UpdateBuffers(Context);
	lcModelProxy::ReleaseUnusedBuffers(Context);

	Context->SetViewMatrix(GetViewMatrix());

	const lcPreferences& Preferences = lcGetPreferences();
	const bool HasLineWidth = mRenderOptions.LineWidth.value_or(Preferences.mLineWidth) > 0.0f;
	const bool DrawLines = mRenderOptions.DrawEdgeLines.value_or(Preferences.mDrawEdgeLines) && HasLineWidth;
	const bool DrawConditional = mRenderOptions.DrawEdgeLines.value_or(true) && mRenderOptions.DrawConditionalLines.value_or(Preferences.mDrawConditionalLines) && HasLineWidth && lcContext::SupportsMaterial(lcMaterialType::UnlitColorConditional);

	lcShadingMode ShadingMode = mShadingMode;

	if (ShadingMode != lcShadingMode::Wireframe && ShadingMode != lcShadingMode::Flat && !lcContext::SupportsDefaultLights())
		ShadingMode = lcShadingMode::Flat;

	if (ShadingMode == lcShadingMode::Wireframe)
	{
		DrawOpaqueMeshes(Context, false, LC_MESH_LINES, true, true);

		if (DrawConditional)
			DrawOpaqueMeshes(Context, false, LC_MESH_CONDITIONAL_LINES, true, true);

		if (PreTranslucentCallback)
			PreTranslucentCallback();
	}
	else if (ShadingMode == lcShadingMode::Flat)
	{
		const int SolidPrimitiveTypes = LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES | (DrawLines ? LC_MESH_LINES : 0);

		if (mTranslucentFade && mHasFadedParts)
		{
			DrawOpaqueMeshes(Context, false, SolidPrimitiveTypes, false, true);

			if (PreTranslucentCallback)
				PreTranslucentCallback();

			DrawTranslucentMeshes(Context, false, true, true, false);

			if (DrawLines)
				DrawOpaqueMeshes(Context, false, LC_MESH_LINES, true, false);

			if (DrawConditional)
				DrawOpaqueMeshes(Context, false, LC_MESH_CONDITIONAL_LINES, true, false);

			DrawTranslucentMeshes(Context, false, false, true, true);
		}
		else
		{
			DrawOpaqueMeshes(Context, false, SolidPrimitiveTypes, true, true);

			if (DrawConditional)
				DrawOpaqueMeshes(Context, false, LC_MESH_CONDITIONAL_LINES, true, true);

			if (PreTranslucentCallback)
				PreTranslucentCallback();

			DrawTranslucentMeshes(Context, false, false, true, true);
		}
	}
	else
	{
		if (mTranslucentFade && mHasFadedParts)
		{
			DrawOpaqueMeshes(Context, true, LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES, false, true);

			if (DrawLines)
				DrawOpaqueMeshes(Context, false, LC_MESH_LINES, false, true);

			if (DrawConditional)
				DrawOpaqueMeshes(Context, false, LC_MESH_CONDITIONAL_LINES, false, true);

			if (PreTranslucentCallback)
				PreTranslucentCallback();

			DrawTranslucentMeshes(Context, false, true, true, false);

			if (DrawLines)
				DrawOpaqueMeshes(Context, false, LC_MESH_LINES, true, false);

			if (DrawConditional)
				DrawOpaqueMeshes(Context, false, LC_MESH_CONDITIONAL_LINES, true, false);

			DrawTranslucentMeshes(Context, true, false, true, true);
		}
		else
		{
			if (DrawLines)
				DrawOpaqueMeshes(Context, false, LC_MESH_LINES, true, true);

			if (DrawConditional)
				DrawOpaqueMeshes(Context, false, LC_MESH_CONDITIONAL_LINES, true, true);

			DrawOpaqueMeshes(Context, true, LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES, true, true);

			if (PreTranslucentCallback)
				PreTranslucentCallback();

			DrawTranslucentMeshes(Context, true, false, true, true);
		}
	}
}

bool lcScene::HasState(const std::function<bool(lcRenderMeshState)>& Function) const
{
	return std::any_of(mRenderMeshes.begin(), mRenderMeshes.end(), [&Function](const lcRenderMesh& Mesh) { return Function(Mesh.State); }) ||
		std::any_of(mRenderProxies.begin(), mRenderProxies.end(), [&Function](const lcRenderProxy& Proxy) { return Function(Proxy.State); });
}

bool lcScene::HasSelectedMeshes() const
{
	return HasState([](lcRenderMeshState State)
	{
		return State == lcRenderMeshState::Selected || State == lcRenderMeshState::Focused;
	});
}

bool lcScene::CanReuseSceneDepth() const
{
	// Faded depth prepasses and insertion previews should not obscure selection.
	if (mTranslucentFade && mHasFadedParts)
		return false;

	return !HasState([](lcRenderMeshState State)
	{
		return State == lcRenderMeshState::Preview;
	});
}

bool lcScene::HasHighlightedMeshes() const
{
	return HasState([](lcRenderMeshState State)
	{
		return State == lcRenderMeshState::Highlighted;
	});
}

void lcScene::DrawSelectionMask(lcContext* Context) const
{
	DrawOutlineGeometry(Context, lcOutlineGeometry::Selection);
}

void lcScene::DrawHighlightMask(lcContext* Context) const
{
	DrawOutlineGeometry(Context, lcOutlineGeometry::Highlight);
}

// Other than for the outlines in the window, translucent new pieces are in this mask, and other translucent pieces don't cover it.
void lcScene::DrawVisibleHighlightMask(lcContext* Context) const
{
	DrawOutlineGeometry(Context, lcOutlineGeometry::VisibleHighlight);
}

void lcScene::DrawOutlineOccluders(lcContext* Context) const
{
	DrawOutlineGeometry(Context, lcOutlineGeometry::Occluders);
}

void lcScene::DrawOutlineGeometry(lcContext* Context, lcOutlineGeometry Geometry) const
{
	Context->SetViewMatrix(GetViewMatrix());
	Context->SetMaterial(lcMaterialType::UnlitColor);
	Context->ClearTexture2D();

	const auto IsDrawn = [this, Geometry](lcRenderMeshState State)
	{
		const bool Selected = State == lcRenderMeshState::Selected || State == lcRenderMeshState::Focused;

		if (State == lcRenderMeshState::Preview || (Geometry == lcOutlineGeometry::Selection && !Selected) ||
			(Geometry == lcOutlineGeometry::Highlight && State != lcRenderMeshState::Highlighted))
			return false;

		return Geometry != lcOutlineGeometry::Occluders || !mTranslucentFade || State != lcRenderMeshState::Faded;
	};

	const auto SetMaskColor = [Context](lcRenderMeshState State)
	{
		const bool Selected = State == lcRenderMeshState::Selected || State == lcRenderMeshState::Focused;

		Context->SetColor(lcVector4(Selected ? 1.0f : 0.0f, State == lcRenderMeshState::Focused ? 1.0f : 0.0f, State == lcRenderMeshState::Highlighted ? 1.0f : 0.0f, 1.0f));
	};

	for (const lcRenderProxy& RenderProxy : mRenderProxies)
	{
		if (!IsDrawn(RenderProxy.State))
			continue;

		if (!RenderProxy.Geometry->IndexCount)
			continue;

		lcModelProxy::Bind(Context, RenderProxy.Geometry);
		Context->SetWorldMatrix(RenderProxy.WorldMatrix);
		SetMaskColor(RenderProxy.State);
		Context->SetVertexFormat(0, 3, 1, 0, 4, false);
		Context->DrawIndexedPrimitives(GL_TRIANGLES, RenderProxy.Geometry->IndexCount, GL_UNSIGNED_INT, 0);
	}

	for (const lcRenderMesh& RenderMesh : mRenderMeshes)
	{
		if (!IsDrawn(RenderMesh.State))
			continue;

		const bool Selected = RenderMesh.State == lcRenderMeshState::Selected || RenderMesh.State == lcRenderMeshState::Focused;
		const lcMesh* Mesh = RenderMesh.Mesh;
		Context->BindMesh(Mesh);
		Context->SetWorldMatrix(RenderMesh.WorldMatrix);
		SetMaskColor(RenderMesh.State);

		const lcMeshLod& Lod = Mesh->mLods[RenderMesh.LodIndex];
		for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
		{
			const lcMeshSection& Section = Lod.Sections[SectionIndex];
			if (!(Section.PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES)))
				continue;

			const int ColorIndex = Section.ColorIndex == gDefaultColor ? RenderMesh.ColorIndex : Section.ColorIndex;
			if (Geometry == lcOutlineGeometry::Occluders && !Selected && lcIsColorTranslucent(ColorIndex))
				continue;

			if (Geometry == lcOutlineGeometry::VisibleHighlight && RenderMesh.State != lcRenderMeshState::Highlighted && lcIsColorTranslucent(ColorIndex))
				continue;

			int VertexOffset = Mesh->mVertexCacheOffset != -1 ? Mesh->mVertexCacheOffset : 0;
			if (Section.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES)
			{
				VertexOffset += Mesh->mNumVertices * sizeof(lcVertex);
				Context->SetVertexFormat(VertexOffset, 3, 1, 2, 0, false);
			}
			else
				Context->SetVertexFormat(VertexOffset, 3, 1, 0, 0, false);

			const int IndexOffset = Mesh->mIndexCacheOffset != -1 ? Mesh->mIndexCacheOffset : 0;
			Context->DrawIndexedPrimitives(GL_TRIANGLES, Section.DrawCount, Mesh->mIndexType, IndexOffset + Section.DrawOffset);
		}
	}
}

void lcScene::DrawInterfaceObjects(lcContext* Context) const
{
	for (const lcObject* Object : mInterfaceObjects)
		Object->DrawInterface(Context, *this);
}
