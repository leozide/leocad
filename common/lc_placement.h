#pragma once

#include "lc_connection.h"
#include "lc_assettypes.h"
#include "lc_math.h"

struct lcTrainTrackSnapContext;

struct lcPlacementStudTurnContext
{
	lcVector3 GrabPoint;
	lcVector3 FacePoint;
	lcVector3 FaceDirection;
	lcStudType TargetType;
};

struct lcPlacementStudMatingFace
{
	lcVector3 Point;
	float PlaneZ;
	bool IsTop;
};

struct lcPlacementConnectionPoint
{
	lcStudType Type;
	lcVector3 Position;
	lcVector3 Direction;
	lcVector3 Transverse;
	// Borrowed from the piece data until the next connection publication revision.
	const lcConnection* Connection;
	float Reach;

	lcPlacementConnectionPoint(const lcConnection& SourceConnection, const lcMatrix44& Transform);
	void Transform(const lcMatrix44& Transform);
};

struct lcPlacementConnectionSnapRay
{
	lcVector3 Start;
	lcVector3 End;
	lcVector3 ProposedGrab;
	float HitDistance;
	const lcPiece* HitPiece;
	bool RayOnly;
};

struct lcPlacementConnectionSnapContext
{
	lcMatrix44 ModelToClip;
	lcVector2 LogicalViewportSize;
	lcVector3 ViewDirection;
	const lcPiece* SurfacePiece;
	bool HasSurfaceHit;
	std::optional<lcPlacementStudTurnContext> Turn = std::nullopt;
	lcVector2 Cursor = lcVector2(0, 0);
	std::optional<lcPlacementConnectionSnapRay> PlacementRay = std::nullopt;
	std::function<lcPlacementConnectionSnapRay(const lcVector3&)> RayAtPoint = {};
};

struct lcPlacementConnectionOccupancy
{
	bool Exclusive = false;
	std::vector<std::pair<float, float>> SlidingSpans;

	bool Overlaps(const std::pair<float, float>& Span) const;
};

struct lcPlacementConnectionEndpointId
{
	const lcPiece* Piece;
	const lcPieceData* PieceData;
	size_t Index;

	bool operator==(const lcPlacementConnectionEndpointId& Other) const
	{
		return Piece == Other.Piece && PieceData == Other.PieceData && Index == Other.Index;
	}
};

struct lcPlacementConnectionEndpoint
{
	const lcPiece* Piece;
	lcPlacementConnectionPoint Connection;
	std::optional<lcPlacementConnectionOccupancy> Occupied;
	const lcPieceData* PieceData = nullptr;
	size_t Index = 0;

	lcPlacementConnectionEndpointId GetId() const
	{
		return lcPlacementConnectionEndpointId{ Piece, PieceData, Index };
	}
};

struct lcPlacementSnapState
{
	static constexpr float DefaultReleaseRadius = 16.0f;

	float GetReleaseDistanceSquared(const lcVector2& Cursor) const;
	bool IsWithinReleaseRadius(const lcVector2& Cursor) const;

	using Occupancy = lcPlacementConnectionOccupancy;
	using EndpointId = lcPlacementConnectionEndpointId;
	using Endpoint = lcPlacementConnectionEndpoint;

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

enum class lcPlacementResultMode
{
	Grid,
	PlacementTransform,
	Connection,
	TrainTrackConnection
};

struct lcPlacementResult
{
	lcPlacementPieceInfo PrimaryPiece { nullptr, lcMatrix44Identity(), 0 };
	std::vector<lcPlacementPieceInfo> AdditionalPieces;
	lcPlacementResultMode ResultMode = lcPlacementResultMode::Grid;

	static lcPlacementResult FromPrimaryPiece(const lcPlacementPieceInfo& PrimaryPiece, lcPlacementResultMode ResultMode);
	static std::optional<lcPlacementResult> FromOrderedPieces(std::vector<lcPlacementPieceInfo>&& Pieces, lcPlacementResultMode ResultMode);
	std::vector<lcPlacementPieceInfo> GetPreviewPieces(bool IncludePrimaryPiece) const;
};

struct lcPlacementOptions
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
	lcPlacementOptions Options;
};

struct lcPlacementRay
{
	lcVector3 Start;
	lcVector3 End;
};

class lcPlacementSolver
{
public:
	static constexpr float WorldLimit = 20.0f;
	static constexpr float OccupiedTolerance = 0.1f;
	static constexpr float StudTurnTolerance = 0.001f;

	explicit lcPlacementSolver(lcView* View);

	const lcPlacementDrag* GetDrag() const
	{
		return mDrag ? &*mDrag : nullptr;
	}

	const lcPlacementSnapState& GetSnapState() const
	{
		return mSnapState;
	}

	void Reset();

	void SetInsertOptions(const lcPlacementOptions& Options);
	void SetInsertPieceData(const lcPieceDataRef& PieceData);
	std::optional<lcPlacementResult> GetInsertPlacement(const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> GetTrainTrackDragPlacement(lcModel& Model,
		const lcPlacementRay& CurrentRay, const lcPlacementRay& MouseDownRay,
		const lcMatrix44& ActiveSubmodelTransform, const lcTrainTrackSnapContext& Context, float SnapDistance);
	std::optional<lcPlacementResult> GetTrainTrackSnapPlacement(lcModel& Model, lcPiece* MovingPiece,
		const lcMatrix44& MovingTransform, const lcTrainTrackSnapContext& Context, float SnapDistance);

	void BeginDrag(lcPiece* Piece, const lcMatrix44& StartTransform, const lcVector3& GrabOffset,
		const std::optional<lcVector4>& TrackPlane, const lcPlacementOptions& Options);
	std::optional<lcPlacementResult> GetDragPlacement(const lcObjectRayTest& ObjectRayTest);

	bool IsConnectionPlacementCurrent(const lcModel& Model, const lcPieceData* InsertData) const;
	void RefreshConnectionPlacement(const lcModel& Model, const lcPieceData* InsertData);
	std::optional<lcMatrix44> GetConnectionSnapTransform(const lcModel& Model, const lcMatrix44& MovingToProposed,
		const lcMatrix44& ProposedTransform, const lcPlacementConnectionSnapContext& Context, const lcPlacementPieceInfo* InsertPiece);

private:
	struct SnapCorrection
	{
		lcMatrix44 Transform;
		lcVector3 ProposedAnchor;
		lcVector3 SeatedAnchor;
		bool SlidesOnMoving = false;
	};

	static bool AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection);
	static std::optional<SnapCorrection> GetSnapCorrection(const lcPlacementConnectionPoint& Moving, const lcPlacementConnectionPoint& Target,
		bool AlreadySeated, std::optional<float> PickedBarPosition);
	static lcMatrix33 GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection);
	std::optional<lcMatrix44> FindSnap(std::vector<lcPlacementSnapState::Endpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context);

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
	static std::vector<lcPlacementSnapState::Endpoint> GetMovingConnectionEndpoints(const lcModel& Model, const lcPieceData* InsertData, const lcMatrix44& InsertTransform);
	static void AddConnectionEndpoints(std::vector<lcPlacementSnapState::Endpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	void StoreSnappedTransform(const lcMatrix44& ProposedTransform, const lcMatrix44& Correction);
	static bool IsClipMateVisible(const lcPlacementSnapState::Endpoint& Target, const lcVector3& Seat, const lcPlacementConnectionSnapRay& Ray);
	static std::optional<RaySnapCandidate> FindBoreSnap(std::vector<lcPlacementSnapState::Endpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, lcPlacementSnapState& SnapState);
	static std::optional<RaySnapCandidate> FindClipSnap(std::vector<lcPlacementSnapState::Endpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, lcPlacementSnapState& SnapState);
	static bool IsStudTurnTarget(const lcPlacementSnapState::Endpoint& Target, const lcPlacementConnectionSnapContext& Context);
	static lcMatrix44 GetStudTurnCorrection(const lcVector3& MovingAnchor, const lcPlacementConnectionPoint& Target, float Angle);
	static std::vector<float> GetStudTurnAngles(const std::vector<lcPlacementSnapState::Endpoint>& MovingEndpoints,
		const std::vector<lcPlacementSnapState::Endpoint>& StationaryEndpoints, const StudSnapAnchor& Anchor,
		const lcMatrix44& MovingToProposed);
	static std::optional<StudSnapCandidate> FindStudSnapWithTurn(std::vector<lcPlacementSnapState::Endpoint>& MovingEndpoints,
		std::vector<lcPlacementSnapState::Endpoint>& StationaryEndpoints, const std::vector<StudSnapAnchor>& Anchors,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, const lcVector2& GrabScreen,
		float StationaryReach, const std::optional<lcMatrix44>& UnturnedCorrection);
	static std::optional<float> GetPairScreenDistanceSquared(const lcPlacementConnectionPoint& Proposed,
		const lcPlacementSnapState::Endpoint& Target, const lcPlacementSolver::SnapCorrection& Correction,
		const lcPlacementConnectionSnapContext& Context, bool Retained, lcVector2& ScreenCorrection);
	static std::optional<float> GetStudGrabScreenDistanceSquared(const lcMatrix44& Correction,
		const lcPlacementConnectionSnapContext& Context, const lcVector2& GrabScreen, lcVector2& SnappedGrabScreen);
	static std::optional<lcVector2> ProjectEndpoint(const lcPlacementConnectionSnapContext& Context, const lcVector3& Position);
	static std::optional<lcPlacementStudMatingFace> FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition,
		const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds);
	static lcMatrix44 GetStudMatingTransform(const lcPlacementStudMatingFace& Face, const lcMatrix44& SurfaceTransform,
		const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcConnections& MovingConnections);
	static float GetStudMatingOffset(const lcConnections& Connections, lcStudType Type, const lcMatrix33& Rotation,
		const lcVector3& SurfaceAxis, float PlacementOffset);
	static std::optional<size_t> GetSnapContactCount(std::vector<lcPlacementConnectionEndpoint>& MovingEndpoints,
		std::vector<lcPlacementConnectionEndpoint>& StationaryEndpoints, const lcMatrix44& MovingToSnapped, float StationaryReach, bool CountContacts);
	static const lcPlacementConnectionOccupancy& GetOccupancy(lcPlacementConnectionEndpoint& Point,
		const std::vector<lcPlacementConnectionEndpoint>& Endpoints, bool Sorted, float Reach);
	static std::vector<lcPlacementConnectionEndpoint>::const_iterator FindEndpointByX(const std::vector<lcPlacementConnectionEndpoint>& Endpoints, float X);
	static std::pair<float, float> GetSeatedSpan(const lcPlacementConnectionPoint& Host, const lcPlacementConnectionPoint& Mate);

	lcVector3 GetViewDirection() const;
	lcVector2 GetCursor() const;
	lcVector3 GetFallbackPosition() const;
	lcPlacementConnectionSnapRay GetRayAtPoint(const lcVector3& Point) const;

	bool RetainConnectionPlacement(const lcPieceData* InsertData);
	std::optional<lcPlacementResult> TryConnectionPlacement(const lcMatrix44& ProposedTransform,
		const lcPiece* SurfacePiece, bool HasSurfaceHit,
		const std::optional<lcPlacementStudTurnContext>& Turn, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> TryStudPlacementOnFace(const lcPlacementStudMatingFace& MatingFace,
		const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> GetSurfacePlacement(const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> GetPlacementWithoutHit(const lcObjectRayTest& ObjectRayTest);

	lcPlacementSnapState mSnapState;
	lcPlacementOptions mInsertOptions;
	std::optional<lcPlacementDrag> mDrag;
	lcView* mView;
};
