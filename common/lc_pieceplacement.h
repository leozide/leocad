#pragma once

#include "lc_connection.h"
#include "lc_assettypes.h"
#include "lc_math.h"

struct lcTrainTrackSnapContext;

struct lcConnectionPoint
{
	lcStudType Type;
	lcVector3 Position;
	lcVector3 Direction;
	lcVector3 Transverse;
	// Borrowed from the piece data until the next connection publication revision.
	const lcConnection* Connection;
	float Reach;

	lcConnectionPoint(const lcConnection& SourceConnection, const lcMatrix44& Transform);
	void Transform(const lcMatrix44& Transform);
};

struct lcStudTurnContext
{
	lcVector3 GrabPoint;
	lcVector3 FacePoint;
	lcVector3 FaceDirection;
	lcStudType TargetType;
};

struct lcConnectionSnapRay
{
	lcVector3 Start;
	lcVector3 End;
	lcVector3 ProposedGrab;
	float HitDistance;
	const lcPiece* HitPiece;
	bool RayOnly;
};

struct lcConnectionSnapContext
{
	lcMatrix44 ModelToClip;
	lcVector2 LogicalViewportSize;
	lcVector3 ViewDirection;
	const lcPiece* SurfacePiece;
	bool HasSurfaceHit;
	std::optional<lcStudTurnContext> Turn = std::nullopt;
	lcVector2 Cursor = lcVector2(0, 0);
	std::optional<lcConnectionSnapRay> PlacementRay = std::nullopt;
	std::function<lcConnectionSnapRay(const lcVector3&)> RayAtPoint = {};
};

struct lcStudMatingFace
{
	lcVector3 Point;
	float PlaneZ;
	bool IsTop;
};

struct lcConnectionOccupancy
{
	bool Exclusive = false;
	std::vector<std::pair<float, float>> SlidingSpans;

	bool Overlaps(const std::pair<float, float>& Span) const;
};

struct lcConnectionEndpointId
{
	const lcPiece* Piece;
	const lcPieceData* PieceData;
	size_t Index;

	bool operator==(const lcConnectionEndpointId& Other) const
	{
		return Piece == Other.Piece && PieceData == Other.PieceData && Index == Other.Index;
	}
};

struct lcConnectionEndpoint
{
	const lcPiece* Piece;
	lcConnectionPoint Connection;
	std::optional<lcConnectionOccupancy> Occupied;
	const lcPieceData* PieceData = nullptr;
	size_t Index = 0;

	lcConnectionEndpointId GetId() const
	{
		return lcConnectionEndpointId{ Piece, PieceData, Index };
	}
};

struct lcConnectionDragState
{
	static constexpr float DefaultReleaseRadius = 16.0f;

	float GetReleaseDistanceSquared(const lcVector2& Cursor) const;
	bool IsWithinReleaseRadius(const lcVector2& Cursor) const;

	using Occupancy = lcConnectionOccupancy;
	using EndpointId = lcConnectionEndpointId;
	using Endpoint = lcConnectionEndpoint;

	const lcModel* Model = nullptr;
	lcStep Step = 0;
	quint64 HistoryRevision = 0;
	quint64 ConnectionsRevision = 0;
	float StationaryReach = 0.0f;
	const lcPieceData* InsertData = nullptr;
	std::unordered_map<const lcPieceData*, quint64> SourceRevisions;
	std::vector<Endpoint> Stationary;
	std::optional<std::pair<size_t, size_t>> Pair;
	std::optional<EndpointId> MovingConnection;
	lcVector2 ScreenCorrection = lcVector2(0, 0);
	lcVector2 ReleaseCenter = lcVector2(0, 0);
	float ReleaseRadius = DefaultReleaseRadius;
	lcMatrix44 SnappedTransform = lcMatrix44Identity();
	lcMatrix33 ProposalRotation = lcMatrix33Identity();
	float TurnAngle = 0.0f;
	bool IsClipSnap = false;
};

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
	static constexpr float WorldLimit = 20.0f;
	static constexpr float OccupiedTolerance = 0.1f;
	static constexpr float StudTurnTolerance = 0.001f;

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
	struct SnapCorrection
	{
		lcMatrix44 Transform;
		lcVector3 ProposedAnchor;
		lcVector3 SeatedAnchor;
		bool SlidesOnMoving = false;
	};

	static bool AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection);
	static std::optional<SnapCorrection> GetSnapCorrection(const lcConnectionPoint& Moving, const lcConnectionPoint& Target,
		bool AlreadySeated, std::optional<float> PickedBarPosition);
	static lcMatrix33 GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection);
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
	static lcMatrix44 GetStudTurnCorrection(const lcVector3& MovingAnchor, const lcConnectionPoint& Target, float Angle);
	static std::vector<float> GetStudTurnAngles(const std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		const std::vector<lcConnectionDragState::Endpoint>& StationaryEndpoints, const StudSnapAnchor& Anchor,
		const lcMatrix44& MovingToProposed);
	static std::optional<StudSnapCandidate> FindStudSnapWithTurn(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints,
		std::vector<lcConnectionDragState::Endpoint>& StationaryEndpoints, const std::vector<StudSnapAnchor>& Anchors,
		const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, const lcVector2& GrabScreen,
		float StationaryReach, const std::optional<lcMatrix44>& UnturnedCorrection);
	static std::optional<float> GetPairScreenDistanceSquared(const lcConnectionPoint& Proposed,
		const lcConnectionDragState::Endpoint& Target, const lcPiecePlacement::SnapCorrection& Correction,
		const lcConnectionSnapContext& Context, bool Retained, lcVector2& ScreenCorrection);
	static std::optional<float> GetStudGrabScreenDistanceSquared(const lcMatrix44& Correction,
		const lcConnectionSnapContext& Context, const lcVector2& GrabScreen, lcVector2& SnappedGrabScreen);
	static std::optional<lcVector2> ProjectEndpoint(const lcConnectionSnapContext& Context, const lcVector3& Position);
	static std::optional<lcStudMatingFace> FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition,
		const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds);
	static lcMatrix44 GetStudMatingTransform(const lcStudMatingFace& Face, const lcMatrix44& SurfaceTransform,
		const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcConnections& MovingConnections);
	static float GetStudMatingOffset(const lcConnections& Connections, lcStudType Type, const lcMatrix33& Rotation,
		const lcVector3& SurfaceAxis, float PlacementOffset);
	static std::optional<size_t> GetSnapContactCount(std::vector<lcConnectionEndpoint>& MovingEndpoints,
		std::vector<lcConnectionEndpoint>& StationaryEndpoints, const lcMatrix44& MovingToSnapped, float StationaryReach, bool CountContacts);
	static const lcConnectionOccupancy& GetOccupancy(lcConnectionEndpoint& Point,
		const std::vector<lcConnectionEndpoint>& Endpoints, bool Sorted, float Reach);
	static std::vector<lcConnectionEndpoint>::const_iterator FindEndpointByX(const std::vector<lcConnectionEndpoint>& Endpoints, float X);
	static std::pair<float, float> GetSeatedSpan(const lcConnectionPoint& Host, const lcConnectionPoint& Mate);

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
