#pragma once

#include "lc_boxgrid.h"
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

	// Returns the model of a submodel or of another project, or null for a part.
	static const lcModel* GetConnectionModel(const lcPieceData* PieceData);
	// Calls a function with a part, or with all visible parts of a submodel and their transforms.
	static void VisitConnectionParts(const lcPieceData* PieceData, const lcMatrix44& Transform, const std::function<void(const lcPieceData*, const lcMatrix44&)>& Visit);
	static void AddConnectionEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	static std::vector<ConnectionEndpoint>::const_iterator FindEndpointByX(const std::vector<ConnectionEndpoint>& Endpoints, float X);
	static std::pair<float, float> GetSeatedSpan(const ConnectionPoint& Host, const ConnectionPoint& Mate);
	static const ConnectionOccupancy& GetOccupancy(ConnectionEndpoint& Point, const std::vector<ConnectionEndpoint>& Endpoints, bool Sorted, float Reach);

	// Returns false if a connection is already used by another piece. The stationary endpoints must be sorted by their X position.
	static bool CanSeat(std::vector<ConnectionEndpoint>& MovingEndpoints, std::vector<ConnectionEndpoint>& StationaryEndpoints, float StationaryReach,
		const lcMatrix44& MovingToSnapped, size_t* ContactCount);
};

enum class lcConnectorType : quint8
{
	Stud,
	Tube, // Holds a stud.
	Pin,
	PinHole,
	Axle,
	AxleHole,
	Bar,
	BarHole,
	Clip,
	Fingers,
	ClickFingers,
	Ball,
	Socket,
	Shaft, // Another round shape than the ones above.
	Hole,
	Other,
	Count
};

// A connection of a piece at its place in the model.
struct lcPieceConnector
{
	uint32_t Index; // In the connections of the part, or of all visible parts of a submodel in their order.
	const lcConnection* Connection;
	lcVector3 Position;
	lcVector3 Axis;
	std::vector<std::pair<const lcPiece*, uint32_t>> Mates; // Connectors of other pieces that this one is connected to.
	bool IsFree; // False if there is no room for another connection, or if it's a stud that is used inside of the submodel.
};

struct lcSeatRequest
{
	const lcPieceData* PieceData = nullptr;
	const lcPiece* MovingPiece = nullptr; // Null for a new piece.
	std::vector<const lcPiece*> MovingGroup; // Other pieces that move with it, and must not overlap anything.
	const lcPiece* TargetPiece = nullptr;
	lcMatrix44 StartTransform = lcMatrix44Identity(); // The seats that turn the piece less than others are better.
	std::optional<uint32_t> MovingConnector;
	std::optional<uint32_t> TargetConnector;
	std::optional<lcConnectorType> Type; // Of one of the two connectors.
	std::optional<lcVector3> MovingNear; // Prefer the connector next to this point, for a piece at the start transform.
	std::optional<lcVector3> TargetNear;
	std::optional<float> Angle; // Turn the piece by this angle around the axis of the target from the start, in radians.
	std::optional<lcMatrix33> Rotation; // The exact rotation of the piece, instead of an angle.
	size_t MaxSeats = 1;
	qint64 MaxTime = 2000; // In milliseconds. The best places are tried first.
};

// A place for a piece where one of its connectors is connected to one of the target.
struct lcConnectionSeat
{
	uint32_t MovingConnector;
	uint32_t TargetConnector;
	lcMatrix44 Transform;
	size_t ContactCount; // Connectors of the piece that are connected to any piece.
	std::vector<const lcPiece*> Overlaps; // All of them for the first few seats, or just one.
};

struct lcSeatResult
{
	std::vector<lcConnectionSeat> Seats; // The best ones first. If there are any without overlaps, these are the only ones.
	size_t PlaceCount = 0; // Places where the connections fit, and that were tested for overlaps.
	bool Compatible = false; // There are connectors that fit to each other.
	bool Taken = false; // There were other seats, but they need connections that are already used.
	bool FixedAngle = false; // There were other seats, but the connection can't be turned by the angle.
	bool Complete = true; // False if there were too many places to look at all of them.
};

// A line, or the center of a ball, where some pieces are connected to other ones.
struct lcConnectionAxis
{
	lcVector3 Position;
	lcVector3 Axis;
	lcConnectorType Type;
	const lcPiece* Piece; // One of the pieces that are connected there.
};

// Finds the places where a piece can be connected to another one.
class lcConnectionPlacement
{
public:
	static lcConnectorType GetType(const lcConnection& Connection);
	static bool KeepsOrientation(const lcConnection& Connection);

	// Returns the start for a new piece, which has the same direction as the target.
	static lcMatrix44 GetStartTransform(const lcPiece* Target);

	// Removes the rounding errors from places that are on the grid.
	static lcMatrix44 CleanTransform(const lcMatrix44& Transform);

	// The assets of the model or of the part must be loaded.
	static std::vector<lcPieceConnector> GetConnectors(const lcModel& Model, const lcPiece* Piece);
	static std::vector<lcPieceConnector> GetConnectors(const lcPieceData* PieceData);

	// Returns the pieces that a piece would be connected to at another place, with the index of one of their connectors. Pieces that would move with it are left out.
	static std::vector<std::pair<const lcPiece*, uint32_t>> GetConnectedPieces(const lcModel& Model, const lcPiece* Piece, const lcMatrix44& Transform, const std::vector<const lcPiece*>& MovingGroup);

	// Returns the pieces that hang on a piece, which are all that are connected to it and not to the target in some other way. They are in the order of the model.
	static std::vector<const lcPiece*> GetHangingPieces(const lcModel& Model, const lcPiece* Piece, const lcPiece* Target);

	static lcSeatResult FindSeats(const lcModel& Model, const lcSeatRequest& Request);

	// Returns where some pieces are connected to the rest of the model. The studs are at the end, because pieces usually turn around something else.
	static std::vector<lcConnectionAxis> GetAxes(const lcModel& Model, const std::vector<const lcPiece*>& Pieces);

private:
	using ConnectionPoint = lcConnectionSeating::ConnectionPoint;
	using ConnectionEndpoint = lcConnectionSeating::ConnectionEndpoint;

	struct Neighbours
	{
		std::vector<ConnectionEndpoint> Endpoints; // Sorted by their X position.
		float Reach = 0.0f;
	};

	// Finds the few connections next to a seat, because there can be a million of them in a large submodel.
	class NeighbourGrid
	{
	public:
		explicit NeighbourGrid(const std::vector<ConnectionEndpoint>& Endpoints);

		// Returns the connections that can meet the moving ones, and all others that can meet these.
		Neighbours GetNeighbours(const std::vector<ConnectionEndpoint>& Moving, const lcMatrix44& Transform) const;

		// Returns the connections of this grid that can meet one of another grid after it moved. This only looks at the ones in the smaller grid.
		std::vector<ConnectionEndpoint> GetMeeting(const NeighbourGrid& Others, const lcMatrix44& Transform) const;

		// Calls a function with the index of each connection that can meet a point.
		template<typename Function>
		void ForEachNeighbour(const ConnectionPoint& Point, Function Callback) const
		{
			mGrid.ForEachBox(GetBox(Point), Callback);
		}

		const std::vector<ConnectionEndpoint>& GetEndpoints() const
		{
			return mEndpoints;
		}

	private:
		static lcBoundingBox GetBox(const ConnectionPoint& Point);

		const std::vector<ConnectionEndpoint>& mEndpoints;
		lcBoxGrid mGrid;
		lcBoundingBox mBox;
	};

	struct Candidate
	{
		const ConnectionEndpoint* Moving;
		const ConnectionEndpoint* Target;
		int Distance;
		int Level;
	};

	// How a stud is connected. A new piece goes on top of the target if possible.
	enum class StudPlace
	{
		OnTop,
		Tilted,
		Below
	};

	struct RankedSeat
	{
		lcConnectionSeat Seat;
		int Distance; // From the points in the request. All of these are integers so that the order doesn't depend on rounding errors.
		StudPlace Place;
		int Level; // Of the connector, how far it is above the bottom of a submodel.
		bool Unusual; // Such as a pin in the bottom of a brick, something in a hollow stud, or a brick below the target.
		bool Folded;
		int Tilt; // Of a new piece, so that its studs point up if possible.
		int Turn;
	};

	static void AddEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	static Neighbours GetNeighbours(const lcModel& Model, const std::set<const lcPiece*>& IgnoredPieces, const lcBoundingBox& Region);
	static std::set<const lcPiece*> GetMovingPieces(const lcPiece* Piece, const std::vector<const lcPiece*>& MovingGroup);
	static std::vector<std::pair<const lcPiece*, uint32_t>> GetMates(const ConnectionPoint& Point, const Neighbours& Others);
	static bool HasRoom(ConnectionEndpoint& Endpoint, const Neighbours& Others);
	static bool IsStudPair(const ConnectionPoint& First, const ConnectionPoint& Second);
	static std::vector<bool> GetUsedStuds(const std::vector<ConnectionEndpoint>& Endpoints, const lcPieceData* PieceData);
	static std::vector<const ConnectionEndpoint*> GetFreeEndpoints(const std::vector<ConnectionEndpoint>& Endpoints, const lcPieceData* PieceData, const std::optional<uint32_t>& Index);
	static std::vector<int> GetLevels(const std::vector<const ConnectionEndpoint*>& Endpoints);
	static bool AreCompatible(const std::vector<ConnectionEndpoint>& Moving, const std::vector<ConnectionEndpoint>& Targets, const lcSeatRequest& Request);
	static std::vector<Candidate> GetCandidates(const std::vector<const ConnectionEndpoint*>& Moving, const std::vector<const ConnectionEndpoint*>& Targets, const lcSeatRequest& Request, lcSeatResult& Result);
	static std::vector<lcMatrix44> GetCorrections(const ConnectionPoint& Moving, const ConnectionPoint& Target, const lcSeatRequest& Request, bool& FixedAngle);
	static bool IsFolded(const lcPieceData* PieceData, const lcMatrix44& Transform, const lcPiece* Target);
	static float GetRotationAngle(const lcMatrix44& Transform);
	static void FindOverlaps(const lcModel& Model, const lcSeatRequest& Request, std::vector<RankedSeat>& Ranked, const lcBoundingBox& Region, const QElapsedTimer& Timer, lcSeatResult& Result);
};
