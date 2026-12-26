#pragma once

#include "lc_connection.h"

// Finds out where the connections of a piece meet the ones of other pieces, for the mouse and for other ways to place pieces.
class lcConnectionSeating
{
public:
	// Connections that are closer than this distance are in the same place.
	static constexpr float Tolerance = 0.1f;
	static constexpr float TurnTolerance = 0.001f;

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

		bool operator==(const ConnectionEndpointId& Other) const
		{
			return Piece == Other.Piece && PieceData == Other.PieceData && Index == Other.Index;
		}
	};

	struct ConnectionEndpoint
	{
		const lcPiece* Piece;
		ConnectionPoint Connection;
		std::optional<ConnectionOccupancy> Occupied;
		const lcPieceData* PieceData = nullptr;
		size_t Index = 0;

		ConnectionEndpointId GetId() const
		{
			return ConnectionEndpointId{ Piece, PieceData, Index };
		}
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

	static bool AreMated(const lcConnection& First, const lcMatrix44& FirstTransform, const lcConnection& Second, const lcMatrix44& SecondTransform);
	static bool AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection);
	static lcMatrix33 GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection);

	// Returns how a connection has to move to meet another one that isn't further away than the maximum distance, which isn't used if they already have to be seated.
	static std::optional<SnapCorrection> GetSnapCorrection(const ConnectionPoint& Moving, const ConnectionPoint& Target, bool AlreadySeated, float MaxDistance,
		std::optional<float> PickedBarPosition, const std::optional<BoreEndPreference>& PreferredBoreEnd);

	static void AddConnectionEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	static std::vector<ConnectionEndpoint>::const_iterator FindEndpointByX(const std::vector<ConnectionEndpoint>& Endpoints, float X);
	static std::pair<float, float> GetSeatedSpan(const ConnectionPoint& Host, const ConnectionPoint& Mate);
	static const ConnectionOccupancy& GetOccupancy(ConnectionEndpoint& Point, const std::vector<ConnectionEndpoint>& Endpoints, bool Sorted, float Reach);

	// Returns false if a connection is already used by another piece. The stationary endpoints must be sorted by their X position.
	static bool CanSeat(std::vector<ConnectionEndpoint>& MovingEndpoints, std::vector<ConnectionEndpoint>& StationaryEndpoints, float StationaryReach,
		const lcMatrix44& MovingToSnapped, size_t* ContactCount);
};
