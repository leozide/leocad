#pragma once

#include "lc_math.h"
#include "lc_connection.h"

class lcModel;
class lcPiece;
class lcPieceData;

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

struct lcConnectionDragState
{
	static constexpr float DefaultReleaseRadius = 16.0f;

	float GetReleaseDistanceSquared(const lcVector2& Cursor) const;
	bool IsWithinReleaseRadius(const lcVector2& Cursor) const;

	struct Occupancy
	{
		bool Exclusive = false;
		std::vector<std::pair<float, float>> SlidingSpans;

		bool Overlaps(const std::pair<float, float>& Span) const;
	};

	struct EndpointId
	{
		const lcPiece* Piece;
		const lcPieceData* PieceData;
		size_t Index;

		bool operator==(const EndpointId& Other) const
		{
			return Piece == Other.Piece && PieceData == Other.PieceData && Index == Other.Index;
		}
	};

	struct Endpoint
	{
		const lcPiece* Piece;
		lcConnectionPoint Connection;
		std::optional<Occupancy> Occupied;
		const lcPieceData* PieceData = nullptr;
		size_t Index = 0;

		EndpointId GetId() const
		{
			return EndpointId{ Piece, PieceData, Index };
		}
	};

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

struct lcStudMatingFace
{
	lcVector3 Point;
	float PlaneZ;
	bool IsTop;
};

class lcConnectionInfo
{
public:
	static constexpr float WorldLimit = 20.0f;
	static constexpr float OccupiedTolerance = 0.1f;
	static constexpr float StudTurnTolerance = 0.001f;

	struct SnapCorrection
	{
		lcMatrix44 Transform;
		lcVector3 ProposedAnchor;
		lcVector3 SeatedAnchor;
		bool SlidesOnMoving = false;
	};

	static bool CanSnapToRay(const lcConnection& Connection);
	static bool AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection);
	static bool IsSnapSeated(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints, lcConnectionDragState& DragState);
	static std::optional<SnapCorrection> GetSnapCorrection(const lcConnectionPoint& Moving, const lcConnectionPoint& Target, bool AlreadySeated, std::optional<float> PickedBarPosition);
	static std::optional<size_t> GetSnapContactCount(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints, std::vector<lcConnectionDragState::Endpoint>& StationaryEndpoints, const lcMatrix44& MovingToSnapped, float StationaryReach, bool CountContacts);
	static const lcConnectionDragState::Occupancy& GetOccupancy(lcConnectionDragState::Endpoint& Point, const std::vector<lcConnectionDragState::Endpoint>& Endpoints, bool Sorted, float Reach);
	static std::vector<lcConnectionDragState::Endpoint>::const_iterator FindEndpointByX(const std::vector<lcConnectionDragState::Endpoint>& Endpoints, float X);
	static lcMatrix44 GetStudTurnCorrection(const lcVector3& MovingAnchor, const lcConnectionPoint& Target, float Angle);
	static const lcCylinderConnection* GetThroughBore(const lcConnection& Connection);
	static const lcCylinderConnection* GetBoreInsert(const lcConnection& Connection);
	static const lcCylinderConnection* GetClipBar(const lcConnection& Connection);

	static std::optional<lcStudMatingFace> FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition, const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds);
	static lcMatrix44 GetStudMatingTransform(const lcStudMatingFace& Face, const lcMatrix44& SurfaceTransform, const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcConnections& MovingConnections);
	static lcMatrix33 GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection);

private:
	static float GetStudMatingOffset(const lcConnections& Connections, lcStudType Type, const lcMatrix33& Rotation, const lcVector3& SurfaceAxis, float PlacementOffset);
	static std::pair<float, float> GetSeatedSpan(const lcConnectionPoint& Host, const lcConnectionPoint& Mate);
};
