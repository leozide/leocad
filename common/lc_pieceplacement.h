#pragma once

#include "lc_connectioninfo.h"
#include "lc_assettypes.h"
#include "lc_math.h"

struct lcObjectRayTest;
struct lcStudMatingFace;
struct lcTrainTrackSnapContext;
class lcModel;

struct lcPlacementPieceInfo
{
	lcPieceData* PieceData;
	lcMatrix44 Transform;
	int ColorIndex;
};

enum class lcPlacementApplicationMode
{
	Grid,
	PlacementTransform,
	Connection,
	TrainTrackConnection
};

struct lcPiecePlacementResult
{
	lcPlacementPieceInfo PrimaryPiece { nullptr, lcMatrix44Identity(), 0 };
	std::vector<lcPlacementPieceInfo> AdditionalPieces;
	lcPlacementApplicationMode ApplicationMode = lcPlacementApplicationMode::Grid;

	static lcPiecePlacementResult FromPrimaryPiece(const lcPlacementPieceInfo& PrimaryPiece, lcPlacementApplicationMode ApplicationMode);
	static std::optional<lcPiecePlacementResult> FromOrderedPieces(std::vector<lcPlacementPieceInfo>&& Pieces, lcPlacementApplicationMode ApplicationMode);
	std::vector<lcPlacementPieceInfo> GetPreviewPieces(bool IncludePrimaryPiece) const;
	static void GetLegacyApplicationFlags(lcPlacementApplicationMode ApplicationMode, bool& IsConnection, bool& UsePlacementTransform);
};

struct lcPiecePlacementOptions
{
	lcPieceDataRef PieceData;
	int ColorIndex = 0;
	bool AllowNewPieces = false;
	bool AllowConnectionSnap = false;
	bool RelativeTransform = false;
};

struct lcPlacementDrag
{
	lcPiece* Piece = nullptr;
	lcMatrix44 StartTransform = lcMatrix44Identity();
	lcVector3 GrabOffset = lcVector3(0, 0, 0);
	std::optional<lcVector4> TrackPlane;
	lcPiecePlacementOptions Options;
};

struct lcPlacementRay
{
	lcVector3 Start;
	lcVector3 End;
};

class lcPiecePlacement
{
public:
	explicit lcPiecePlacement(lcView* View);

	const lcPlacementDrag* GetDrag() const
	{
		return mDrag ? &*mDrag : nullptr;
	}

	const lcConnectionDragState& GetConnectionState() const
	{
		return mConnectionState;
	}

	void Reset();

	void SetInsertOptions(const lcPiecePlacementOptions& Options);
	void SetInsertPieceData(const lcPieceDataRef& PieceData);
	std::optional<lcPiecePlacementResult> GetInsertPlacement(const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> GetTrainTrackDragPlacement(lcModel& Model,
		const lcPlacementRay& CurrentRay, const lcPlacementRay& MouseDownRay,
		const lcMatrix44& ActiveSubmodelTransform, const lcTrainTrackSnapContext& Context, float SnapDistance);
	std::optional<lcPiecePlacementResult> GetTrainTrackSnapPlacement(lcModel& Model, lcPiece* MovingPiece,
		const lcMatrix44& MovingTransform, const lcTrainTrackSnapContext& Context, float SnapDistance);

	void BeginDrag(lcPiece* Piece, const lcMatrix44& StartTransform, const lcVector3& GrabOffset,
		const std::optional<lcVector4>& TrackPlane, const lcPiecePlacementOptions& Options);
	std::optional<lcPiecePlacementResult> GetDragPlacement(const lcObjectRayTest& ObjectRayTest);

	bool IsConnectionPlacementCurrent(const lcModel& Model, const lcPieceData* InsertData) const;
	void RefreshConnectionPlacement(const lcModel& Model, const lcPieceData* InsertData);
	std::optional<lcMatrix44> GetConnectionSnapTransform(const lcModel& Model, const lcMatrix44& MovingToProposed,
		const lcMatrix44& ProposedTransform, const lcConnectionSnapContext& Context, const lcPlacementPieceInfo* InsertPiece);

private:
	std::optional<lcMatrix44> FindSnap(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context);

	struct StudSnapAnchor
	{
		std::pair<size_t, size_t> Pair;
		lcVector3 ProposedPosition;
		float DistanceSquared;
	};

	struct StudSnapCandidate
	{
		size_t AnchorIndex;
		lcMatrix44 Correction;
		float Angle;
		lcVector2 SnappedGrabScreen;
		float GrabDistanceSquared;
	};

	struct RaySnapCandidate
	{
		lcMatrix44 Transform;
		std::pair<size_t, size_t> Pair;
		float Depth;
		bool DirectHit;
		float CorrectionDistanceSquared;

		bool IsAfter(bool OtherDirectHit, float OtherDepth) const;
		bool NeedsMoreCorrection(float OtherDistanceSquared, const lcMatrix44& OtherTransform) const;
	};

	bool HasConnectionPlacementContext(const lcModel& Model, const lcPieceData* InsertData) const;
	static std::unordered_map<const lcPieceData*, quint64> GetConnectionSourceRevisions(const lcModel& Model, const lcPieceData* InsertData);
	static std::vector<lcConnectionDragState::Endpoint> GetMovingConnectionEndpoints(const lcModel& Model, const lcPieceData* InsertData, const lcMatrix44& InsertTransform);
	static void AddConnectionEndpoints(std::vector<lcConnectionDragState::Endpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	void StoreSnappedTransform(const lcMatrix44& ProposedTransform, const lcMatrix44& Correction);
	static bool IsClipMateVisible(const lcConnectionDragState::Endpoint& Target, const lcVector3& Seat, const lcConnectionSnapRay& Ray);
	static std::optional<RaySnapCandidate> FindBoreSnap(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, lcConnectionDragState& DragState);
	static std::optional<RaySnapCandidate> FindClipSnap(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, lcConnectionDragState& DragState);
	static bool IsStudTurnTarget(const lcConnectionDragState::Endpoint& Target, const lcConnectionSnapContext& Context);
	static std::vector<float> GetStudTurnAngles(const std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		const std::vector<lcConnectionDragState::Endpoint>& StationaryEndpoints, const StudSnapAnchor& Anchor,
		const lcMatrix44& MovingToProposed);
	static std::optional<StudSnapCandidate> FindStudSnapWithTurn(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		std::vector<lcConnectionDragState::Endpoint>& StationaryEndpoints, const std::vector<StudSnapAnchor>& Anchors,
		const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, const lcVector2& GrabScreen,
		float StationaryReach, const std::optional<lcMatrix44>& UnturnedCorrection);
	static std::optional<float> GetPairScreenDistanceSquared(const lcConnectionPoint& Proposed,
		const lcConnectionDragState::Endpoint& Target, const lcConnectionInfo::SnapCorrection& Correction,
		const lcConnectionSnapContext& Context, bool Retained, lcVector2& ScreenCorrection);
	static std::optional<float> GetStudGrabScreenDistanceSquared(const lcMatrix44& Correction,
		const lcConnectionSnapContext& Context, const lcVector2& GrabScreen, lcVector2& SnappedGrabScreen);
	static std::optional<lcVector2> ProjectEndpoint(const lcConnectionSnapContext& Context, const lcVector3& Position);

	lcVector3 GetViewDirection() const;
	lcVector2 GetCursor() const;
	lcVector3 GetFallbackPosition() const;
	lcConnectionSnapRay GetRayAtPoint(const lcVector3& Point) const;

	bool RetainConnectionPlacement(const lcPieceData* InsertData);
	std::optional<lcPiecePlacementResult> TryConnectionPlacement(const lcMatrix44& ProposedTransform,
		const lcPiece* SurfacePiece, bool HasSurfaceHit,
		const std::optional<lcStudTurnContext>& Turn, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> TryStudPlacementOnFace(const lcStudMatingFace& MatingFace,
		const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> GetSurfacePlacement(const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> GetPlacementWithoutHit(const lcObjectRayTest& ObjectRayTest);

	lcConnectionDragState mConnectionState;
	lcPiecePlacementOptions mInsertOptions;
	std::optional<lcPlacementDrag> mDrag;
	lcView* mView;
};
