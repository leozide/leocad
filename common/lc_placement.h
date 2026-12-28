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
	explicit lcPlacementSolver(lcView* View);

	const lcPlacementDrag* GetDrag() const
	{
		return mDrag ? &*mDrag : nullptr;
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

	static bool AreConnectionsMated(const lcConnection& First, const lcMatrix44& FirstTransform, const lcConnection& Second, const lcMatrix44& SecondTransform);

	bool IsConnectionPlacementCurrent(const lcModel& Model, const lcPieceData* InsertData) const;
	void RefreshConnectionPlacement(const lcModel& Model, const lcPieceData* InsertData);
	std::optional<lcMatrix44> GetConnectionSnapTransform(const lcModel& Model, const lcMatrix44& MovingToProposed,
		const lcMatrix44& ProposedTransform, const lcPlacementConnectionSnapContext& Context, const lcPlacementPieceInfo* InsertPiece);

private:
	struct StudMatingFace
	{
		lcVector3 Point;
		float PlaneZ;
		bool IsTop;
	};

	struct ConnectionPoint
	{
		lcStudType Type;
		lcVector3 Position;
		lcVector3 Direction;
		lcVector3 Transverse;
		// Borrowed from the piece data until the next connection publication revision.
		const lcConnection* Connection;
		float Reach;

		ConnectionPoint(const lcConnection& SourceConnection, const lcMatrix44& Transform);
		void Transform(const lcMatrix44& Transform);
	};

	struct ConnectionOccupancy
	{
		bool Exclusive = false;
		std::vector<std::pair<float, float>> SlidingSpans;

		bool Overlaps(const std::pair<float, float>& Span) const;
	};

	struct ConnectionEndpointId
	{
		const lcPiece* Piece;
		const lcPieceData* PieceData;
		size_t Index;
		size_t Instance;

		bool operator==(const ConnectionEndpointId& Other) const
		{
			return Piece == Other.Piece && PieceData == Other.PieceData && Index == Other.Index && Instance == Other.Instance;
		}
	};

	struct ConnectionEndpoint
	{
		const lcPiece* Piece;
		ConnectionPoint Connection;
		std::optional<ConnectionOccupancy> Occupied;
		const lcPieceData* PieceData = nullptr;
		size_t Index = 0;
		size_t Instance = 0;

		ConnectionEndpointId GetId() const
		{
			return ConnectionEndpointId{ Piece, PieceData, Index, Instance };
		}
	};

	struct EndpointCache
	{
		const lcModel* Model = nullptr;
		lcStep Step = 0;
		quint64 HistoryRevision = 0;
		quint64 ConnectionsRevision = 0;
		bool HasSubmodels = false;
		float StationaryReach = 0.0f;
		const lcPieceData* InsertData = nullptr;
		std::unordered_map<const lcPieceData*, quint64> SourceRevisions;
		std::vector<ConnectionEndpoint> Stationary;
	};

	struct RetainedSnap
	{
		static constexpr float DefaultReleaseRadius = 16.0f;

		float GetReleaseDistanceSquared(const lcVector2& Cursor) const;
		bool IsWithinReleaseRadius(const lcVector2& Cursor) const;

		std::pair<size_t, size_t> Pair;
		std::optional<ConnectionEndpointId> MovingConnection;
		lcVector2 ScreenCorrection = lcVector2(0, 0);
		lcVector2 ReleaseCenter = lcVector2(0, 0);
		float ReleaseRadius = DefaultReleaseRadius;
		lcMatrix44 SnappedTransform = lcMatrix44Identity();
		lcMatrix33 ProposalRotation = lcMatrix33Identity();
		float TurnAngle = 0.0f;
		bool IsClipSnap = false;
	};

	struct SnapCandidate
	{
		std::pair<size_t, size_t> Pair;
		lcMatrix44 Transform;
		float DistanceSquared;
		lcVector2 ScreenCorrection;
		float TurnAngle = 0.0f;
	};

	struct VolumeHit
	{
		SnapCandidate Candidate;
		lcVector2 Screen;
		float Depth;
		bool Retained;
	};

	struct SnapCorrection
	{
		lcMatrix44 Transform;
		lcVector3 ProposedAnchor;
		lcVector3 SeatedAnchor;
		bool SlidesOnMoving = false;
	};

	struct BoreEndPreference
	{
		float MatingDirection;
		float EntryDirection;
		float ShaftSplit;
		float BoreCenter;
	};

	static bool AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection);
	static std::optional<SnapCorrection> GetSnapCorrection(const ConnectionPoint& Moving, const ConnectionPoint& Target,
		bool AlreadySeated, std::optional<float> PickedBarPosition, const std::optional<BoreEndPreference>& PreferredBoreEnd);
	static lcMatrix33 GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection);
	static lcVector3 GetPickCenter(const ConnectionPoint& Point);
	static const lcGenericConnection* GetRayPickableGeneric(const lcConnection& Connection);
	static bool HasMatchingBounds(const lcConnection& First, const lcConnection& Second);
	static std::optional<lcPlacementConnectionSnapRay> GetVolumeRay(const ConnectionPoint& Proposed, const lcPlacementConnectionSnapContext& Context);
	static std::optional<VolumeHit> PickVolume(const ConnectionPoint& Proposed, const ConnectionEndpoint& Target, std::pair<size_t, size_t> Pair,
		const lcPlacementConnectionSnapRay& VolumeRay, const lcPlacementConnectionSnapContext& Context, std::optional<lcMatrix44>& ClipToModel);
	void FindVolumeHits(std::vector<ConnectionEndpoint>& MovingEndpoints, size_t MovingIndex, const ConnectionPoint& Proposed,
		const lcPlacementConnectionSnapRay& Ray, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, std::vector<VolumeHit>& Hits);
	std::optional<lcMatrix44> RetainStudTurn(std::vector<ConnectionEndpoint>& MovingEndpoints, const ConnectionPoint& Proposed,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context);
	std::optional<lcMatrix44> FindRaySnap(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context);
	std::optional<lcMatrix44> FindSnap(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context);

	struct StudSnapAnchor
	{
		std::pair<size_t, size_t> Pair;
		lcVector3 ProposedPosition;
		float DistanceSquared;
	};

	std::optional<SnapCandidate> GetNearbyCandidate(std::vector<ConnectionEndpoint>& MovingEndpoints, std::pair<size_t, size_t> Pair,
		const ConnectionPoint& Proposed, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context,
		float RadiusSquared, bool Retained, std::vector<StudSnapAnchor>* TurnAnchors, float SearchRadiusSquared);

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
	static std::unordered_map<const lcPieceData*, quint64> GetConnectionSourceRevisions(const lcModel& Model, const lcPieceData* InsertData, bool& HasSubmodels);
	static std::vector<ConnectionEndpoint> GetMovingConnectionEndpoints(const lcModel& Model, const lcPieceData* InsertData, const lcMatrix44& InsertTransform);
	static void AddConnectionEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	static bool IsClipMateVisible(const ConnectionEndpoint& Target, const lcVector3& Seat, const lcPlacementConnectionSnapRay& Ray);
	std::optional<RaySnapCandidate> FindBoreSnap(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, const lcPiece* GrabbedPiece);
	std::optional<RaySnapCandidate> FindClipSnap(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context);
	static bool IsStudTurnTarget(const ConnectionEndpoint& Target, const lcPlacementConnectionSnapContext& Context);
	static lcMatrix44 GetStudTurnCorrection(const lcVector3& MovingAnchor, const ConnectionPoint& Target, float Angle);
	static std::vector<float> GetStudTurnAngles(const std::vector<ConnectionEndpoint>& MovingEndpoints,
		const std::vector<ConnectionEndpoint>& StationaryEndpoints, const StudSnapAnchor& Anchor,
		const lcMatrix44& MovingToProposed);
	std::optional<StudSnapCandidate> FindStudSnapWithTurn(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const std::vector<StudSnapAnchor>& Anchors,
		const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, const lcVector2& GrabScreen,
		const lcMatrix44* UnturnedCorrection);
	static std::optional<float> GetPairScreenDistanceSquared(const ConnectionPoint& Proposed,
		const ConnectionEndpoint& Target, const lcPlacementSolver::SnapCorrection& Correction,
		const lcPlacementConnectionSnapContext& Context, bool Retained, lcVector2& ScreenCorrection);
	static std::optional<float> GetStudGrabScreenDistanceSquared(const lcMatrix44& Correction,
		const lcPlacementConnectionSnapContext& Context, const lcVector2& GrabScreen, lcVector2& SnappedGrabScreen);
	static std::optional<lcVector2> ProjectEndpoint(const lcPlacementConnectionSnapContext& Context, const lcVector3& Position);
	static std::optional<StudMatingFace> FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition,
		const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds);
	static lcMatrix44 GetStudMatingTransform(const StudMatingFace& Face, const lcMatrix44& SurfaceTransform,
		const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcPieceData* MovingData);
	static float GetStudMatingOffset(const lcPieceData* MovingData, lcStudType Type, const lcMatrix33& Rotation,
		const lcVector3& SurfaceAxis, float PlacementOffset);
	bool CanSeat(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const lcMatrix44& MovingToSnapped, size_t* ContactCount);
	size_t CountStudContacts(std::vector<ConnectionEndpoint>& MovingEndpoints,
		const lcMatrix44& MovingToSnapped);
	static const ConnectionOccupancy& GetOccupancy(ConnectionEndpoint& Point,
		const std::vector<ConnectionEndpoint>& Endpoints, bool Sorted, float Reach);
	static std::vector<ConnectionEndpoint>::const_iterator FindEndpointByX(const std::vector<ConnectionEndpoint>& Endpoints, float X);
	static std::pair<float, float> GetSeatedSpan(const ConnectionPoint& Host, const ConnectionPoint& Mate);

	lcVector3 GetViewDirection() const;
	lcVector2 GetCursor() const;
	lcVector3 GetFallbackPosition() const;
	lcPlacementConnectionSnapRay GetRayAtPoint(const lcVector3& Point) const;

	bool RetainConnectionPlacement(const lcPieceData* InsertData);
	std::optional<lcPlacementResult> TryConnectionPlacement(const lcMatrix44& ProposedTransform,
		const lcPiece* SurfacePiece, bool HasSurfaceHit,
		const std::optional<lcPlacementStudTurnContext>& Turn, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> TryStudPlacementOnFace(const StudMatingFace& MatingFace,
		const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> GetSurfacePlacement(const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPlacementResult> GetPlacementWithoutHit(const lcObjectRayTest& ObjectRayTest);

	EndpointCache mEndpoints;
	std::optional<RetainedSnap> mRetained;
	lcPlacementOptions mInsertOptions;
	std::optional<lcPlacementDrag> mDrag;
	lcView* mView;
};
