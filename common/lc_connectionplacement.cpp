#include "lc_global.h"
#include "lc_connectionplacement.h"
#include "lc_model.h"
#include "lc_modelcheck.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "project.h"

constexpr size_t lcConnectionPlacementMaxCandidates = 20000;
constexpr size_t lcConnectionPlacementMaxOverlapSeats = 10; // Seats with all pieces that they overlap.
constexpr float lcConnectionPlacementMinRoom = 2.0f; // Shorter than all clips and holes.

lcConnectionSeating::ConnectionPoint::ConnectionPoint(const lcConnection& SourceConnection, const lcMatrix44& PieceTransform)
	: Type(lcStudType::None), Connection(&SourceConnection), Reach(SourceConnection.GetAxialReach())
{
	const lcMatrix44 Frame = lcMul(SourceConnection.Frame, PieceTransform);
	Position = Frame.GetTranslation();
	Direction = lcNormalize(lcVector3(Frame[2]));
	Transverse = lcNormalize(lcVector3(Frame[0]) - lcDot(lcVector3(Frame[0]), Direction) * Direction);

	if (const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&SourceConnection.Shape))
		Type = Cylinder->StudType;
}

void lcConnectionSeating::ConnectionPoint::Transform(const lcMatrix44& Transform)
{
	Position = lcMul31(Position, Transform);
	Direction = lcMul30(Direction, Transform);
	Transverse = lcMul30(Transverse, Transform);
}

bool lcConnectionSeating::AreMated(const lcConnection& First, const lcMatrix44& FirstTransform, const lcConnection& Second, const lcMatrix44& SecondTransform)
{
	return GetSnapCorrection(ConnectionPoint(First, FirstTransform), ConnectionPoint(Second, SecondTransform), true, 0.0f, std::nullopt, std::nullopt).has_value();
}

bool lcConnectionSeating::AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection)
{
	// The male axis points out from its base and the receiver axis points in from its opening.
	constexpr float MinAlignment = 0.9999f;
	const float Alignment = lcDot(FirstDirection, SecondDirection) / (FirstDirection.Length() * SecondDirection.Length());

	return std::isfinite(Alignment) && Alignment >= MinAlignment;
}

std::optional<lcConnectionSeating::SnapCorrection> lcConnectionSeating::GetSnapCorrection(const ConnectionPoint& Moving,
	const ConnectionPoint& Target, bool AlreadySeated, float MaxDistance, std::optional<float> PickedBarPosition, const std::optional<BoreEndPreference>& PreferredBoreEnd)
{
	const bool StudPair = Moving.Type != lcStudType::None && Target.Type != lcStudType::None;
	const float BaseDistance = AlreadySeated ? Tolerance : MaxDistance;
	const float SearchDistance = StudPair ? BaseDistance : BaseDistance + Moving.Reach + Target.Reach;
	if (lcLengthSquared(Target.Position - Moving.Position) > SearchDistance * SearchDistance)
		return std::nullopt;

	if (StudPair && (Moving.Type == Target.Type || !AreStudDirectionsAligned(Moving.Direction, Target.Direction)))
		return std::nullopt;

	const std::vector<lcConnectionMating> Matings = Moving.Connection->GetMatings(*Target.Connection);
	if (Matings.empty())
		return std::nullopt;

	if (StudPair)
		return SnapCorrection{ lcMatrix44Translation(Target.Position - Moving.Position), Moving.Position, Target.Position };

	const lcGenericConnection* Generic = std::get_if<lcGenericConnection>(&Moving.Connection->Shape);
	auto RetainsOrientation = [](const lcGenericConnection& Connection)
	{
		return Connection.PlacementMode == "free" || Connection.PlacementMode == "retain";
	};
	const bool KeepOrientation = Generic && (RetainsOrientation(*Generic) || RetainsOrientation(std::get<lcGenericConnection>(Target.Connection->Shape)));
	auto IsKeyed = [](const lcConnection& Connection)
	{
		const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);
		return Cylinder && std::any_of(Cylinder->Sections.begin(), Cylinder->Sections.end(), [](const lcCylinderConnection::Section& Section)
		{
			return Section.Profile == lcCylinderConnection::SectionProfile::Axle || Section.Profile == lcCylinderConnection::SectionProfile::Square;
		});
	};
	const bool BothCylinders = std::holds_alternative<lcCylinderConnection>(Moving.Connection->Shape) && std::holds_alternative<lcCylinderConnection>(Target.Connection->Shape);
	const bool Keyed = BothCylinders && IsKeyed(*Moving.Connection) && IsKeyed(*Target.Connection);
	const bool UnevenScale = fabsf(Moving.Connection->Scale.x - Moving.Connection->Scale.y) > 0.01f ||
		fabsf(Target.Connection->Scale.x - Target.Connection->Scale.y) > 0.01f;

	std::optional<SnapCorrection> Best;
	float BestScore = std::numeric_limits<float>::infinity();
	for (const lcConnectionMating& Mating : Matings)
	{
		if (PickedBarPosition && fabsf(*PickedBarPosition - Mating.SecondOffset) > Mating.ClipBarHalfSpan + Tolerance)
			continue;

		if (PreferredBoreEnd)
		{
			const BoreEndPreference& Preference = *PreferredBoreEnd;
			const float SeatedSplit = Mating.SecondOffset + Mating.Direction * (Preference.ShaftSplit - Mating.FirstOffset);
			if (Mating.Direction != Preference.MatingDirection ||
				Preference.EntryDirection * (SeatedSplit - Preference.BoreCenter) > Tolerance)
				continue;
		}

		const lcVector3 Axis = Mating.Direction * Target.Direction;
		if (AlreadySeated && !KeepOrientation && !AreStudDirectionsAligned(Moving.Direction, Axis))
			continue;

		lcMatrix33 Rotation = lcMatrix33Identity();
		if (!KeepOrientation && !AreStudDirectionsAligned(Moving.Direction, Axis))
			Rotation = GetStudAxisRotation(lcMatrix33(Moving.Transverse, lcCross(Moving.Direction, Moving.Transverse), Moving.Direction), Axis);

		if ((Generic && !KeepOrientation) || Keyed || (BothCylinders && UnevenScale))
		{
			const lcVector3 Transverse = lcMul(Moving.Transverse, Rotation);
			float Angle = atan2f(lcDot(Axis, lcCross(Transverse, Target.Transverse)), lcDot(Transverse, Target.Transverse));
			if (BothCylinders)
				Angle = remainderf(Angle, UnevenScale ? LC_PI : LC_PI * 0.5f);
			if (AlreadySeated && fabsf(Angle) > TurnTolerance)
				continue;

			if (!AlreadySeated)
				Rotation = lcMul(Rotation, lcMatrix33FromAxisAngle(Axis, Angle));
		}

		lcVector3 MovingAnchor = Moving.Position + Mating.FirstOffset * Moving.Direction;
		lcVector3 Seated = Target.Position + Mating.SecondOffset * Target.Direction;
		const bool SlidesOnMoving = Mating.Travel > Tolerance && Mating.TravelOnFirst;
		const bool SlidesOnTarget = Mating.Travel > Tolerance && !Mating.TravelOnFirst;
		if (SlidesOnMoving)
			MovingAnchor += lcClamp(lcDot(Seated - MovingAnchor, Moving.Direction), -Mating.Travel, Mating.Travel) * Moving.Direction;
		if (SlidesOnTarget)
			Seated += lcClamp(lcDot(MovingAnchor - Seated, Target.Direction), -Mating.Travel, Mating.Travel) * Target.Direction;

		const float Distance = lcLengthSquared(Seated - MovingAnchor);
		if (AlreadySeated && Distance > Tolerance * Tolerance)
			continue;

		// Prefer the pin end of a pin-and-axle part when both ends are equally close.
		const float FitPenalty = Mating.AxleInRoundHole ? 0.01f : 0.0f;
		const float Score = Distance + FitPenalty + (!KeepOrientation ? 1.0f - lcDot(Moving.Direction, Axis) : 0.0f) +
			lcLengthSquared(lcMul(Moving.Transverse, Rotation) - Moving.Transverse);
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = SnapCorrection{ lcMatrix44(Rotation, Seated - lcMul(MovingAnchor, Rotation)), MovingAnchor, Seated, SlidesOnMoving };
		}
	}
	return Best;
}

lcMatrix33 lcConnectionSeating::GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection)
{
	const lcVector3 SurfaceAxis = lcNormalize(TargetDirection);
	const lcVector3 MovingAxis = lcNormalize(StartRotation[2]);
	const lcVector3 Axis = lcCross(MovingAxis, SurfaceAxis);
	const float Sine = Axis.Length();
	const float Cosine = lcDot(MovingAxis, SurfaceAxis);

	if (Sine > LC_EPSILON)
		return lcMatrix33FromAxisAngle(Axis, atan2f(Sine, Cosine));
	if (Cosine < 0.0f)
		return lcMatrix33FromAxisAngle(StartRotation[0], LC_PI);

	return lcMatrix33Identity();
}

const lcModel* lcConnectionSeating::GetConnectionModel(const lcPieceData* PieceData)
{
	return PieceData->IsProject() ? PieceData->GetProject()->GetMainModel() : PieceData->GetModel();
}

void lcConnectionSeating::VisitConnectionParts(const lcPieceData* PieceData, const lcMatrix44& Transform, const std::function<void(const lcPieceData*, const lcMatrix44&)>& Visit)
{
	const lcModel* const Model = GetConnectionModel(PieceData);

	// Models only have connections of their own if they are decorated parts.
	if (!Model || !PieceData->GetConnections().empty())
		Visit(PieceData, Transform);

	if (Model)
		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			if (Piece->IsVisibleInSubModel())
				VisitConnectionParts(Piece->mPieceData.Get(), lcMul(Piece->GetWorldMatrixAtStep(LC_STEP_MAX), Transform), Visit);
}

void lcConnectionSeating::AddConnectionEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece,
	const lcPieceData* PieceData, const lcMatrix44& Transform)
{
	// Keep the top-level piece for picking, but distinguish repeated parts inside it for occupancy and retention.
	size_t Instance = 0;
	VisitConnectionParts(PieceData, Transform, [&](const lcPieceData* Part, const lcMatrix44& World)
	{
		const lcConnections& Connections = Part->GetConnections();
		for (size_t Index = 0; Index < Connections.size(); Index++)
		{
			const ConnectionPoint Point(Connections[Index], World);
			const lcVector3& Position = Point.Position;
			if (std::isfinite(Position.x) && std::isfinite(Position.y) && std::isfinite(Position.z))
				Endpoints.push_back({ Piece, Point, std::nullopt, Part, Index, Instance });
		}
		Instance++;
	});
}

std::vector<lcConnectionSeating::ConnectionEndpoint>::const_iterator lcConnectionSeating::FindEndpointByX(const std::vector<ConnectionEndpoint>& Endpoints, float X)
{
	return std::lower_bound(Endpoints.cbegin(), Endpoints.cend(), X, [](const ConnectionEndpoint& Point, float Value)
	{
		return Point.Connection.Position.x < Value;
	});
}

std::pair<float, float> lcConnectionSeating::GetSeatedSpan(const ConnectionPoint& Host, const ConnectionPoint& Mate)
{
	float Length = Mate.Reach;
	bool Centered;
	if (const lcClipConnection* Clip = std::get_if<lcClipConnection>(&Mate.Connection->Shape))
	{
		Length = Clip->Length * Mate.Connection->Scale.z;
		Centered = Clip->Centered;
	}
	else
	{
		Centered = std::get<lcCylinderConnection>(Mate.Connection->Shape).Centered;
		if (Centered)
			Length *= 2.0f;
	}

	const float AxisLength = Length * lcDot(Mate.Direction, Host.Direction);
	const float Origin = lcDot(Mate.Position - Host.Position, Host.Direction);
	const float Start = Centered ? Origin - AxisLength * 0.5f : Origin;
	const float End = Start + AxisLength;

	return std::pair<float, float>(lcMin(Start, End), lcMax(Start, End));
}

bool lcConnectionSeating::ConnectionOccupancy::Overlaps(const std::pair<float, float>& Span) const
{
	return std::any_of(SlidingSpans.begin(), SlidingSpans.end(), [&Span](const std::pair<float, float>& Other)
	{
		return lcMin(Span.second, Other.second) - lcMax(Span.first, Other.first) > Tolerance;
	});
}

const lcConnectionSeating::ConnectionOccupancy& lcConnectionSeating::GetOccupancy(ConnectionEndpoint& Point,
	const std::vector<ConnectionEndpoint>& Endpoints, bool Sorted, float Reach)
{
	if (!Point.Occupied)
	{
		const float X = Point.Connection.Position.x;
		const float Range = Point.Connection.Reach + Reach + Tolerance;
		ConnectionOccupancy& Occupied = Point.Occupied.emplace();
		const bool HasSpans = Point.Connection.Type == lcStudType::None && std::holds_alternative<lcCylinderConnection>(Point.Connection.Connection->Shape);

		for (auto Other = Sorted ? FindEndpointByX(Endpoints, X - Range) : Endpoints.cbegin(); Other != Endpoints.cend(); ++Other)
		{
			if (Sorted && Other->Connection.Position.x > X + Range)
				break;

			const std::optional<SnapCorrection> Correction = (Point.Piece != Other->Piece || Point.Instance != Other->Instance)
				? GetSnapCorrection(Point.Connection, Other->Connection, true, 0.0f, std::nullopt, std::nullopt) : std::nullopt;
			if (!Correction)
				continue;

			// The other half of a pin is still free if the first one is in a hole.
			const bool UsesSpan = Correction->SlidesOnMoving || (HasSpans && (std::holds_alternative<lcCylinderConnection>(Other->Connection.Connection->Shape) || std::holds_alternative<lcClipConnection>(Other->Connection.Connection->Shape)));

			if (!UsesSpan)
			{
				Occupied.Exclusive = true;
				break;
			}

			Occupied.SlidingSpans.push_back(GetSeatedSpan(Point.Connection, Other->Connection));
		}
	}

	return *Point.Occupied;
}

bool lcConnectionSeating::CanSeat(std::vector<ConnectionEndpoint>& MovingEndpoints, std::vector<ConnectionEndpoint>& StationaryEndpoints,
	float StationaryReach, const lcMatrix44& MovingToSnapped, size_t* ContactCount)
{
	std::unordered_set<size_t> MatchedTargets;

	for (ConnectionEndpoint& Moving : MovingEndpoints)
	{
		ConnectionPoint Proposed = Moving.Connection;
		Proposed.Transform(MovingToSnapped);

		const float X = Proposed.Position.x;
		const float Range = Proposed.Reach + StationaryReach + Tolerance;
		bool Matched = false;

		for (auto Target = FindEndpointByX(StationaryEndpoints, X - Range);
			Target != StationaryEndpoints.cend() && Target->Connection.Position.x <= X + Range; ++Target)
		{
			const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Target->Connection, true, 0.0f, std::nullopt, std::nullopt);
			if (!Correction)
				continue;

			const size_t TargetIndex = static_cast<size_t>(Target - StationaryEndpoints.cbegin());
			ConnectionEndpoint& Stationary = StationaryEndpoints[TargetIndex];

			const ConnectionOccupancy& MovingOccupancy = GetOccupancy(Moving, MovingEndpoints, false, 0.0f);
			const ConnectionOccupancy& StationaryOccupancy = GetOccupancy(Stationary, StationaryEndpoints, true, StationaryReach);
			if (MovingOccupancy.Exclusive || StationaryOccupancy.Exclusive ||
				(!MovingOccupancy.SlidingSpans.empty() && MovingOccupancy.Overlaps(GetSeatedSpan(Proposed, Stationary.Connection))) ||
				(!StationaryOccupancy.SlidingSpans.empty() && StationaryOccupancy.Overlaps(GetSeatedSpan(Stationary.Connection, Proposed))))
				return false;

			if (ContactCount && Proposed.Type != lcStudType::None && Target->Connection.Type != lcStudType::None && !Matched)
				Matched = MatchedTargets.insert(TargetIndex).second;
		}
	}

	if (ContactCount)
		*ContactCount = MatchedTargets.size();

	return true;
}

bool lcConnectionPlacement::KeepsOrientation(const lcConnection& Connection)
{
	const lcGenericConnection* Generic = std::get_if<lcGenericConnection>(&Connection.Shape);

	return Generic && (Generic->PlacementMode == "free" || Generic->PlacementMode == "retain");
}

lcConnectorType lcConnectionPlacement::GetType(const lcConnection& Connection)
{
	if (std::holds_alternative<lcClipConnection>(Connection.Shape))
		return lcConnectorType::Clip;

	// Only the data of the parts with teeth is in this group, the angles of the teeth are unknown.
	if (std::holds_alternative<lcFingersConnection>(Connection.Shape))
		return Connection.Group.find("Hng") != std::string::npos ? lcConnectorType::ClickFingers : lcConnectorType::Fingers;

	if (const lcGenericConnection* Generic = std::get_if<lcGenericConnection>(&Connection.Shape))
	{
		if (Generic->BoundsShape != lcGenericConnection::Bounds::Sphere)
			return lcConnectorType::Other;

		return Generic->Gender == lcConnectionGender::Male ? lcConnectorType::Ball : lcConnectorType::Socket;
	}

	const lcCylinderConnection& Cylinder = std::get<lcCylinderConnection>(Connection.Shape);
	const bool Male = Cylinder.Gender == lcConnectionGender::Male;

	if (Cylinder.StudType != lcStudType::None)
		return Male ? lcConnectorType::Stud : lcConnectorType::Tube;

	// The ends of pins and the edges of holes have another radius.
	const auto Longest = std::max_element(Cylinder.Sections.begin(), Cylinder.Sections.end(), [](const lcCylinderConnection::Section& First, const lcCylinderConnection::Section& Second)
	{
		return First.Length < Second.Length;
	});

	if (Longest == Cylinder.Sections.end())
		return lcConnectorType::Other;

	if (Longest->Profile == lcCylinderConnection::SectionProfile::Axle)
		return Male ? lcConnectorType::Axle : lcConnectorType::AxleHole;

	const float Radius = Longest->Radius * Connection.Scale.x;

	if (Longest->Profile == lcCylinderConnection::SectionProfile::Round && fabsf(Radius - 6.0f) < 0.5f)
		return Male ? lcConnectorType::Pin : lcConnectorType::PinHole;

	if (Longest->Profile == lcCylinderConnection::SectionProfile::Round && fabsf(Radius - 4.0f) < 0.5f)
		return Male ? lcConnectorType::Bar : lcConnectorType::BarHole;

	return Male ? lcConnectorType::Shaft : lcConnectorType::Hole;
}

lcMatrix44 lcConnectionPlacement::GetStartTransform(const lcPiece* Target)
{
	const lcMatrix33 Rotation(Target->mModelWorld);
	bool Scaled = lcDot(lcCross(Rotation[0], Rotation[1]), Rotation[2]) < 0.0f;

	for (int Row = 0; Row < 3; Row++)
		for (int Column = 0; Column < 3; Column++)
			Scaled |= fabsf(lcDot(Rotation[Row], Rotation[Column]) - (Row == Column ? 1.0f : 0.0f)) > 0.01f;

	return lcMatrix44(Scaled ? lcMatrix33Identity() : Rotation, Target->mModelWorld.GetTranslation());
}

void lcConnectionPlacement::AddEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform)
{
	std::vector<std::pair<const lcConnections*, lcMatrix44>> Shapes;
	size_t Index = 0;

	lcModel::AddPartConnections(PieceData, Transform, Shapes);

	for (const auto& [Connections, ShapeTransform] : Shapes)
	{
		for (const lcConnection& Connection : *Connections)
		{
			const ConnectionPoint Point(Connection, ShapeTransform);

			if (std::isfinite(Point.Position.x) && std::isfinite(Point.Position.y) && std::isfinite(Point.Position.z))
				Endpoints.push_back({ Piece, Point, std::nullopt, PieceData, Index });

			Index++;
		}
	}
}

// Returns the connections of the other pieces that are in a region.
lcConnectionPlacement::Neighbours lcConnectionPlacement::GetNeighbours(const lcModel& Model, const std::set<const lcPiece*>& IgnoredPieces, const lcBoundingBox& Region)
{
	static constexpr float Margin = 20.0f; // Connections can be outside of the box of a part.
	Neighbours Others;

	for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
	{
		// Pieces that are removed again are only there to help with building.
		if (IgnoredPieces.count(Piece.get()) || Piece->GetStepHide() != LC_STEP_MAX)
			continue;

		const lcBoundingBox Box = lcTransformBox(Piece->GetBoundingBox(), Piece->mModelWorld);

		if (Box.Min.x > Region.Max.x + Margin || Box.Min.y > Region.Max.y + Margin || Box.Min.z > Region.Max.z + Margin ||
			Box.Max.x < Region.Min.x - Margin || Box.Max.y < Region.Min.y - Margin || Box.Max.z < Region.Min.z - Margin)
			continue;

		AddEndpoints(Others.Endpoints, Piece.get(), Piece->mPieceData.Get(), Piece->mModelWorld);
	}

	// Most connections of a large submodel are somewhere else.
	Others.Endpoints.erase(std::remove_if(Others.Endpoints.begin(), Others.Endpoints.end(), [&Region](const ConnectionEndpoint& Endpoint)
	{
		const lcVector3& Position = Endpoint.Connection.Position;
		const float Distance = Margin + Endpoint.Connection.Reach;

		return Position.x < Region.Min.x - Distance || Position.y < Region.Min.y - Distance || Position.z < Region.Min.z - Distance ||
			Position.x > Region.Max.x + Distance || Position.y > Region.Max.y + Distance || Position.z > Region.Max.z + Distance;
	}), Others.Endpoints.end());

	std::stable_sort(Others.Endpoints.begin(), Others.Endpoints.end(), [](const ConnectionEndpoint& First, const ConnectionEndpoint& Second)
	{
		return First.Connection.Position.x < Second.Connection.Position.x;
	});

	for (const ConnectionEndpoint& Endpoint : Others.Endpoints)
		Others.Reach = std::max(Others.Reach, Endpoint.Connection.Reach);

	return Others;
}

lcBoundingBox lcConnectionPlacement::NeighbourGrid::GetBox(const ConnectionPoint& Point)
{
	const float Size = Point.Reach + lcConnectionSeating::Tolerance;
	const lcVector3 Extent(Size, Size, Size);

	return { Point.Position - Extent, Point.Position + Extent };
}

lcConnectionPlacement::NeighbourGrid::NeighbourGrid(const std::vector<ConnectionEndpoint>& Endpoints)
	: mEndpoints(Endpoints), mGrid([&Endpoints]()
	{
		std::vector<lcBoundingBox> Boxes;

		Boxes.reserve(Endpoints.size());

		for (const ConnectionEndpoint& Endpoint : Endpoints)
			Boxes.push_back(GetBox(Endpoint.Connection));

		return Boxes;
	}()), mBox{ lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) }
{
	for (const ConnectionEndpoint& Endpoint : Endpoints)
	{
		const lcBoundingBox Box = GetBox(Endpoint.Connection);

		mBox.Min = lcMin(mBox.Min, Box.Min);
		mBox.Max = lcMax(mBox.Max, Box.Max);
	}
}

std::vector<lcConnectionSeating::ConnectionEndpoint> lcConnectionPlacement::NeighbourGrid::GetMeeting(const NeighbourGrid& Others, const lcMatrix44& Transform) const
{
	std::vector<ConnectionEndpoint> Meeting;
	std::vector<size_t> Near;

	if (mEndpoints.empty())
		return Meeting;

	Others.mGrid.ForEachBox(lcTransformBox(mBox, Transform), [this, &Near](size_t Index)
	{
		Near.push_back(Index);

		return Near.size() < mEndpoints.size();
	});

	if (Near.size() >= mEndpoints.size())
		return mEndpoints;

	const lcMatrix44 Inverse = lcMatrix44AffineInverse(Transform);
	std::vector<size_t> Indices;

	for (size_t Index : Near)
	{
		ConnectionPoint Point = Others.mEndpoints[Index].Connection;

		Point.Transform(Inverse);
		ForEachNeighbour(Point, [&Indices](size_t Other) { Indices.push_back(Other); });
	}

	std::sort(Indices.begin(), Indices.end());
	Indices.erase(std::unique(Indices.begin(), Indices.end()), Indices.end());

	for (size_t Index : Indices)
		Meeting.push_back(mEndpoints[Index]);

	return Meeting;
}

lcConnectionPlacement::Neighbours lcConnectionPlacement::NeighbourGrid::GetNeighbours(const std::vector<ConnectionEndpoint>& Moving, const lcMatrix44& Transform) const
{
	std::vector<size_t> Near, All;
	Neighbours Others;

	for (const ConnectionEndpoint& Endpoint : Moving)
	{
		ConnectionPoint Point = Endpoint.Connection;

		Point.Transform(Transform);
		mGrid.ForEachBox(GetBox(Point), [&Near](size_t Index) { Near.push_back(Index); });
	}

	std::sort(Near.begin(), Near.end());
	Near.erase(std::unique(Near.begin(), Near.end()), Near.end());

	for (size_t Index : Near)
		mGrid.ForEachBox(mGrid.GetBox(Index), [&All](size_t Other) { All.push_back(Other); });

	std::sort(All.begin(), All.end());
	All.erase(std::unique(All.begin(), All.end()), All.end());

	for (size_t Index : All)
	{
		Others.Endpoints.push_back(mEndpoints[Index]);
		Others.Reach = std::max(Others.Reach, mEndpoints[Index].Connection.Reach);
	}

	return Others;
}

std::vector<std::pair<const lcPiece*, uint32_t>> lcConnectionPlacement::GetMates(const ConnectionPoint& Point, const Neighbours& Others)
{
	std::vector<std::pair<const lcPiece*, uint32_t>> Mates;
	const float X = Point.Position.x;
	const float Range = Point.Reach + Others.Reach + lcConnectionSeating::Tolerance;

	for (auto Other = lcConnectionSeating::FindEndpointByX(Others.Endpoints, X - Range); Other != Others.Endpoints.cend() && Other->Connection.Position.x <= X + Range; ++Other)
		if (lcConnectionSeating::GetSnapCorrection(Point, Other->Connection, true, 0.0f, std::nullopt, std::nullopt))
			Mates.emplace_back(Other->Piece, static_cast<uint32_t>(Other->Index));

	return Mates;
}

// Several pieces can be on the same bar or axle, or in the same hole.
bool lcConnectionPlacement::HasRoom(ConnectionEndpoint& Endpoint, const Neighbours& Others)
{
	const lcConnectionSeating::ConnectionOccupancy& Occupancy = lcConnectionSeating::GetOccupancy(Endpoint, Others.Endpoints, true, Others.Reach);

	if (Occupancy.Exclusive || Occupancy.SlidingSpans.empty())
		return !Occupancy.Exclusive;

	std::vector<std::pair<float, float>> Spans = Occupancy.SlidingSpans;
	const std::pair<float, float> Length = lcConnectionSeating::GetSeatedSpan(Endpoint.Connection, Endpoint.Connection);
	float End = Length.first;

	std::sort(Spans.begin(), Spans.end());

	for (const std::pair<float, float>& Span : Spans)
	{
		if (Span.first - End > lcConnectionPlacementMinRoom)
			return true;

		End = std::max(End, Span.second);
	}

	return Length.second - End > lcConnectionPlacementMinRoom;
}

std::vector<lcPieceConnector> lcConnectionPlacement::GetConnectors(const lcModel& Model, const lcPiece* Piece)
{
	std::vector<ConnectionEndpoint> Endpoints;
	std::vector<lcPieceConnector> Connectors;

	AddEndpoints(Endpoints, Piece, Piece->mPieceData.Get(), Piece->mModelWorld);

	const Neighbours RegionNeighbours = GetNeighbours(Model, { Piece }, lcTransformBox(Piece->GetBoundingBox(), Piece->mModelWorld));
	const NeighbourGrid Grid(RegionNeighbours.Endpoints);
	const std::vector<bool> UsedStuds = GetUsedStuds(Endpoints, Piece->mPieceData.Get());

	Connectors.reserve(Endpoints.size());

	for (ConnectionEndpoint& Endpoint : Endpoints)
	{
		const ConnectionPoint& Point = Endpoint.Connection;
		const Neighbours Others = Grid.GetNeighbours({ Endpoint }, lcMatrix44Identity());
		std::vector<std::pair<const lcPiece*, uint32_t>> Mates = GetMates(Point, Others);
		const bool IsFree = !UsedStuds[Connectors.size()] && (Mates.empty() || HasRoom(Endpoint, Others));

		Connectors.push_back({ static_cast<uint32_t>(Endpoint.Index), Point.Connection, Point.Position, Point.Direction, std::move(Mates), IsFree });
	}

	return Connectors;
}

std::set<const lcPiece*> lcConnectionPlacement::GetMovingPieces(const lcPiece* Piece, const std::vector<const lcPiece*>& MovingGroup)
{
	std::set<const lcPiece*> Pieces(MovingGroup.begin(), MovingGroup.end());

	Pieces.insert(Piece);

	return Pieces;
}

std::vector<std::pair<const lcPiece*, uint32_t>> lcConnectionPlacement::GetConnectedPieces(const lcModel& Model, const lcPiece* Piece, const lcMatrix44& Transform, const std::vector<const lcPiece*>& MovingGroup)
{
	std::vector<ConnectionEndpoint> Endpoints;
	std::vector<std::pair<const lcPiece*, uint32_t>> Pieces;
	std::set<const lcPiece*> Known;

	AddEndpoints(Endpoints, Piece, Piece->mPieceData.Get(), Transform);

	const Neighbours RegionNeighbours = GetNeighbours(Model, GetMovingPieces(Piece, MovingGroup), lcTransformBox(Piece->GetBoundingBox(), Transform));
	const NeighbourGrid Grid(RegionNeighbours.Endpoints);

	for (const ConnectionEndpoint& Endpoint : Endpoints)
		for (const std::pair<const lcPiece*, uint32_t>& Mate : GetMates(Endpoint.Connection, Grid.GetNeighbours({ Endpoint }, lcMatrix44Identity())))
			if (Known.insert(Mate.first).second)
				Pieces.push_back(Mate);

	return Pieces;
}

std::vector<const lcPiece*> lcConnectionPlacement::GetHangingPieces(const lcModel& Model, const lcPiece* Piece, const lcPiece* Target)
{
	std::vector<ConnectionEndpoint> Endpoints;
	std::map<const lcPiece*, std::pair<size_t, size_t>> Ranges;

	for (const std::unique_ptr<lcPiece>& ModelPiece : Model.GetPieces())
	{
		if (ModelPiece->GetStepHide() != LC_STEP_MAX)
			continue;

		const size_t First = Endpoints.size();

		AddEndpoints(Endpoints, ModelPiece.get(), ModelPiece->mPieceData.Get(), ModelPiece->mModelWorld);
		Ranges.emplace(ModelPiece.get(), std::make_pair(First, Endpoints.size()));
	}

	const NeighbourGrid Grid(Endpoints);

	// Returns all pieces that are connected to one of these, without going through the piece in the middle.
	const auto GetGroup = [Piece, &Endpoints, &Ranges, &Grid](const lcPiece* Start)
	{
		std::set<const lcPiece*> Group{ Start };
		std::vector<const lcPiece*> Open{ Start };

		while (!Open.empty())
		{
			const auto Range = Ranges.find(Open.back());

			Open.pop_back();

			if (Range == Ranges.end())
				continue;

			for (size_t Index = Range->second.first; Index < Range->second.second; Index++)
			{
				const ConnectionPoint& Point = Endpoints[Index].Connection;

				Grid.ForEachNeighbour(Point, [Piece, &Endpoints, &Point, &Group, &Open](size_t Other)
				{
					const ConnectionEndpoint& Endpoint = Endpoints[Other];

					if (Endpoint.Piece != Piece && !Group.count(Endpoint.Piece) && lcConnectionSeating::GetSnapCorrection(Point, Endpoint.Connection, true, 0.0f, std::nullopt, std::nullopt))
					{
						Group.insert(Endpoint.Piece);
						Open.push_back(Endpoint.Piece);
					}
				});
			}
		}

		return Group;
	};

	const std::set<const lcPiece*> TargetGroup = GetGroup(Target);
	std::set<const lcPiece*> Hanging;

	for (const std::pair<const lcPiece*, uint32_t>& Connected : GetConnectedPieces(Model, Piece, Piece->mModelWorld, {}))
	{
		if (TargetGroup.count(Connected.first) || Hanging.count(Connected.first))
			continue;

		const std::set<const lcPiece*> Group = GetGroup(Connected.first);

		Hanging.insert(Group.begin(), Group.end());
	}

	std::vector<const lcPiece*> Pieces;

	for (const std::unique_ptr<lcPiece>& ModelPiece : Model.GetPieces())
		if (Hanging.count(ModelPiece.get()))
			Pieces.push_back(ModelPiece.get());

	return Pieces;
}

std::vector<lcPieceConnector> lcConnectionPlacement::GetConnectors(const lcPieceData* PieceData)
{
	std::vector<ConnectionEndpoint> Endpoints;
	std::vector<lcPieceConnector> Connectors;

	AddEndpoints(Endpoints, nullptr, PieceData, lcMatrix44Identity());

	const std::vector<bool> UsedStuds = GetUsedStuds(Endpoints, PieceData);

	for (const ConnectionEndpoint& Endpoint : Endpoints)
		Connectors.push_back({ static_cast<uint32_t>(Endpoint.Index), Endpoint.Connection.Connection, Endpoint.Connection.Position, Endpoint.Connection.Direction, {}, !UsedStuds[Connectors.size()] });

	return Connectors;
}

bool lcConnectionPlacement::IsStudPair(const ConnectionPoint& First, const ConnectionPoint& Second)
{
	return First.Type != lcStudType::None && Second.Type != lcStudType::None;
}

// Returns which studs and tubes of a submodel are connected to other parts of the same submodel.
std::vector<bool> lcConnectionPlacement::GetUsedStuds(const std::vector<ConnectionEndpoint>& Endpoints, const lcPieceData* PieceData)
{
	std::vector<bool> Used(Endpoints.size(), false);

	if (!PieceData->IsModel())
		return Used;

	const NeighbourGrid Grid(Endpoints);

	for (size_t Index = 0; Index < Endpoints.size(); Index++)
	{
		const ConnectionPoint& Point = Endpoints[Index].Connection;

		if (Point.Type != lcStudType::Male)
			continue;

		Grid.ForEachNeighbour(Point, [&Endpoints, &Used, &Point, Index](size_t Other)
		{
			const ConnectionPoint& OtherPoint = Endpoints[Other].Connection;

			if (Other != Index && IsStudPair(Point, OtherPoint) && lcConnectionSeating::GetSnapCorrection(Point, OtherPoint, true, 0.0f, std::nullopt, std::nullopt))
			{
				Used[Index] = true;
				Used[Other] = true;
			}
		});
	}

	return Used;
}

std::vector<const lcConnectionSeating::ConnectionEndpoint*> lcConnectionPlacement::GetFreeEndpoints(const std::vector<ConnectionEndpoint>& Endpoints, const lcPieceData* PieceData,
	const std::optional<uint32_t>& Index)
{
	const std::vector<bool> Used = GetUsedStuds(Endpoints, PieceData);
	std::vector<const ConnectionEndpoint*> Free;

	for (size_t EndpointIndex = 0; EndpointIndex < Endpoints.size(); EndpointIndex++)
		if (!Used[EndpointIndex] && (!Index || Endpoints[EndpointIndex].Index == *Index))
			Free.push_back(&Endpoints[EndpointIndex]);

	return Free;
}

// Returns how far the tubes of a submodel are above the lowest ones with the same direction.
std::vector<int> lcConnectionPlacement::GetLevels(const std::vector<const ConnectionEndpoint*>& Endpoints)
{
	std::vector<std::pair<lcVector3, float>> Bottoms;
	std::vector<int> Levels;

	const auto FindBottom = [&Bottoms](const ConnectionPoint& Point)
	{
		return std::find_if(Bottoms.begin(), Bottoms.end(), [&Point](const std::pair<lcVector3, float>& Bottom) { return lcDot(Bottom.first, Point.Direction) > 0.999f; });
	};

	for (const ConnectionEndpoint* Endpoint : Endpoints)
	{
		const ConnectionPoint& Point = Endpoint->Connection;

		if (Point.Type != lcStudType::Female)
			continue;

		const auto Bottom = FindBottom(Point);

		if (Bottom != Bottoms.end())
			Bottom->second = std::min(Bottom->second, lcDot(Bottom->first, Point.Position));
		else
			Bottoms.emplace_back(Point.Direction, lcDot(Point.Direction, Point.Position));
	}

	Levels.reserve(Endpoints.size());

	for (const ConnectionEndpoint* Endpoint : Endpoints)
	{
		const ConnectionPoint& Point = Endpoint->Connection;
		int Level = 0;

		if (Point.Type == lcStudType::Female)
		{
			const auto Bottom = FindBottom(Point);

			Level = static_cast<int>(std::min(lcDot(Bottom->first, Point.Position) - Bottom->second, 10000000.0f) + 0.5f);
		}

		Levels.push_back(Level);
	}

	return Levels;
}

bool lcConnectionPlacement::AreCompatible(const std::vector<ConnectionEndpoint>& Moving, const std::vector<ConnectionEndpoint>& Targets, const lcSeatRequest& Request)
{
	for (const ConnectionEndpoint& Target : Targets)
	{
		if (Request.TargetConnector && Target.Index != *Request.TargetConnector)
			continue;

		const lcConnection& TargetConnection = *Target.Connection.Connection;
		const bool TargetHasType = !Request.Type || GetType(TargetConnection) == *Request.Type;

		for (const ConnectionEndpoint& Endpoint : Moving)
			if ((!Request.MovingConnector || Endpoint.Index == *Request.MovingConnector) && (TargetHasType || GetType(*Endpoint.Connection.Connection) == *Request.Type) &&
				Endpoint.Connection.Connection->IsCompatibleWith(TargetConnection))
				return true;
	}

	return false;
}

// Returns the pairs of connectors that fit to each other. The ones next to the points in the request are first, then the lowest ones on top of the target,
// and the ones below it are last, because there can be too many of them.
std::vector<lcConnectionPlacement::Candidate> lcConnectionPlacement::GetCandidates(const std::vector<const ConnectionEndpoint*>& Moving, const std::vector<const ConnectionEndpoint*>& Targets,
	const lcSeatRequest& Request, lcSeatResult& Result)
{
	struct SelectedEndpoint
	{
		int Distance;
		int Level;
		const ConnectionEndpoint* Endpoint;
	};

	const auto GetDistance = [](const ConnectionEndpoint& Endpoint, const std::optional<lcVector3>& Near)
	{
		if (!Near)
			return 0;

		// The point can be anywhere next to a long bar.
		const ConnectionPoint& Point = Endpoint.Connection;
		const float Along = Point.Type == lcStudType::None ? lcClamp(lcDot(*Near - Point.Position, Point.Direction), -Point.Reach, Point.Reach) : 0.0f;

		return static_cast<int>(std::min(lcLength(*Near - Point.Position - Along * Point.Direction), 10000000.0f) * 10.0f + 0.5f);
	};

	const auto Select = [&GetDistance](const std::vector<const ConnectionEndpoint*>& Endpoints, const std::vector<int>& Levels, const std::optional<lcVector3>& Near)
	{
		std::vector<SelectedEndpoint> Selected;

		for (size_t Index = 0; Index < Endpoints.size(); Index++)
			Selected.push_back({ GetDistance(*Endpoints[Index], Near), Levels.empty() ? 0 : Levels[Index], Endpoints[Index] });

		std::stable_sort(Selected.begin(), Selected.end(), [](const SelectedEndpoint& First, const SelectedEndpoint& Second)
		{
			return std::make_pair(First.Distance, First.Level) < std::make_pair(Second.Distance, Second.Level);
		});

		return Selected;
	};

	const std::vector<SelectedEndpoint> SelectedMoving = Select(Moving, Request.PieceData->IsModel() ? GetLevels(Moving) : std::vector<int>(), Request.MovingNear);
	const std::vector<SelectedEndpoint> SelectedTargets = Select(Targets, std::vector<int>(), Request.TargetNear);
	std::vector<Candidate> Candidates;

	for (const bool Below : { false, true })
	{
		for (const SelectedEndpoint& Target : SelectedTargets)
		{
			const ConnectionPoint& TargetPoint = Target.Endpoint->Connection;
			const bool TargetHasType = !Request.Type || GetType(*TargetPoint.Connection) == *Request.Type;

			for (const SelectedEndpoint& Endpoint : SelectedMoving)
			{
				const ConnectionPoint& Point = Endpoint.Endpoint->Connection;

				if ((IsStudPair(Point, TargetPoint) && Point.Type == lcStudType::Male) != Below || (!TargetHasType && GetType(*Point.Connection) != *Request.Type) ||
					!Point.Connection->IsCompatibleWith(*TargetPoint.Connection))
					continue;

				if (Candidates.size() >= lcConnectionPlacementMaxCandidates)
				{
					Result.Complete = false;

					return Candidates;
				}

				Candidates.push_back({ Endpoint.Endpoint, Target.Endpoint, Target.Distance + Endpoint.Distance, IsStudPair(Point, TargetPoint) ? Endpoint.Level : 0 });
			}
		}
	}

	return Candidates;
}

// Returns the ways to move a connector to a target, the ones that turn it as little as possible first.
std::vector<lcMatrix44> lcConnectionPlacement::GetCorrections(const ConnectionPoint& Moving, const ConnectionPoint& Target, const lcSeatRequest& Request, bool& FixedAngle)
{
	constexpr float MaxDistance = 20.0f;
	constexpr float MaxTurn = 0.005f;
	const bool StudPair = IsStudPair(Moving, Target);
	const lcMatrix33 MovingFrame(Moving.Transverse, lcCross(Moving.Direction, Moving.Transverse), Moving.Direction);
	std::vector<lcMatrix33> Rotations;

	const auto AddTurns = [&](const lcMatrix33& Rotation, bool AlignTurn)
	{
		if (Request.Angle)
		{
			Rotations.push_back(lcMul(Rotation, lcMatrix33FromAxisAngle(Target.Direction, *Request.Angle)));
			return;
		}

		const lcVector3 Transverse = lcMul(Moving.Transverse, Rotation);
		const float Angle = remainderf(atan2f(lcDot(Target.Direction, lcCross(Transverse, Target.Transverse)), lcDot(Transverse, Target.Transverse)), LC_PI * 0.5f);

		for (int Turn = 0; Turn < 4; Turn++)
		{
			Rotations.push_back(lcMul(Rotation, lcMatrix33FromAxisAngle(Target.Direction, Turn * LC_PI * 0.5f)));

			if (AlignTurn && fabsf(Angle) > lcConnectionSeating::TurnTolerance)
				Rotations.push_back(lcMul(Rotation, lcMatrix33FromAxisAngle(Target.Direction, Angle + Turn * LC_PI * 0.5f)));
		}
	};

	if (Request.Rotation)
		Rotations.push_back(lcMul(lcMatrix33AffineInverse(lcMatrix33(Request.StartTransform)), *Request.Rotation));
	else
	{
		// The axis of a ball has no other end, so an angle never means that the piece is upside down.
		const lcConnectorType TargetType = GetType(*Target.Connection);
		const bool KeepsAxis = StudPair || (Request.Angle && (TargetType == lcConnectorType::Ball || TargetType == lcConnectorType::Socket));

		if (KeepsOrientation(*Moving.Connection) || KeepsOrientation(*Target.Connection))
			AddTurns(lcMatrix33Identity(), false);

		AddTurns(lcConnectionSeating::GetStudAxisRotation(MovingFrame, Target.Direction), true);

		if (!KeepsAxis)
			AddTurns(lcConnectionSeating::GetStudAxisRotation(MovingFrame, -Target.Direction), true);
	}

	// Things on a bar or an axle go next to the point if there is one.
	lcVector3 Position = Target.Position;

	if (Request.TargetNear && !StudPair)
		Position += lcClamp(lcDot(*Request.TargetNear - Position, Target.Direction), -Target.Reach, Target.Reach) * Target.Direction;

	std::vector<lcMatrix44> Corrections;

	for (const lcMatrix33& Rotation : Rotations)
	{
		const lcMatrix44 Turned(Rotation, Position - lcMul(Moving.Position, Rotation));
		ConnectionPoint Point = Moving;

		Point.Transform(Turned);

		const std::optional<lcConnectionSeating::SnapCorrection> Correction = lcConnectionSeating::GetSnapCorrection(Point, Target, false, MaxDistance, std::nullopt, std::nullopt);

		if (!Correction)
		{
			// Studs don't meet with another direction at all.
			FixedAngle |= Request.Rotation.has_value();
			continue;
		}

		if ((Request.Angle || Request.Rotation) && GetRotationAngle(Correction->Transform) > MaxTurn)
		{
			FixedAngle = true;
			continue;
		}

		Corrections.push_back(lcMul(Turned, Correction->Transform));
	}

	return Corrections;
}

float lcConnectionPlacement::GetRotationAngle(const lcMatrix44& Transform)
{
	return acosf(lcClamp((Transform[0][0] + Transform[1][1] + Transform[2][2] - 1.0f) * 0.5f, -1.0f, 1.0f));
}

// Returns true if a hinge or something like it would be folded, so that most of one part is inside of the box of the other one.
bool lcConnectionPlacement::IsFolded(const lcPieceData* PieceData, const lcMatrix44& Transform, const lcPiece* Target)
{
	const lcBoundingBox& TargetBox = Target->GetBoundingBox();
	const lcBoundingBox Box = lcTransformBox(PieceData->GetBoundingBox(), lcMul(Transform, lcMatrix44AffineInverse(Target->mModelWorld)));
	float Shared = 1.0f;

	for (int Axis = 0; Axis < 3; Axis++)
	{
		const float Size = std::min(Box.Max[Axis] - Box.Min[Axis], TargetBox.Max[Axis] - TargetBox.Min[Axis]);

		Shared *= std::max(std::min(Box.Max[Axis], TargetBox.Max[Axis]) - std::max(Box.Min[Axis], TargetBox.Min[Axis]), 0.0f) / std::max(Size, 1.0f);
	}

	return Shared > 0.5f;
}

lcSeatResult lcConnectionPlacement::FindSeats(const lcModel& Model, const lcSeatRequest& Request)
{
	constexpr int MaxTilt = 10; // About 8 degrees.
	lcSeatResult Result;
	QElapsedTimer Timer;
	std::vector<ConnectionEndpoint> Moving;
	std::vector<ConnectionEndpoint> Targets;

	Timer.start();
	AddEndpoints(Moving, Request.MovingPiece, Request.PieceData, Request.StartTransform);
	AddEndpoints(Targets, Request.TargetPiece, Request.TargetPiece->mPieceData.Get(), Request.TargetPiece->mModelWorld);

	const std::vector<const ConnectionEndpoint*> FreeMoving = GetFreeEndpoints(Moving, Request.PieceData, Request.MovingConnector);
	const std::vector<const ConnectionEndpoint*> FreeTargets = GetFreeEndpoints(Targets, Request.TargetPiece->mPieceData.Get(), Request.TargetConnector);
	const std::vector<Candidate> Candidates = GetCandidates(FreeMoving, FreeTargets, Request, Result);

	if (Candidates.empty())
	{
		Result.Compatible = AreCompatible(Moving, Targets, Request);
		Result.Taken = Result.Compatible;

		return Result;
	}

	Result.Compatible = true;

	// The piece can't reach further than this from any of the targets.
	lcVector3 Corners[8];
	float Radius = 0.0f;

	lcBoundingBox MovingBox = lcTransformBox(Request.PieceData->GetBoundingBox(), Request.StartTransform);

	for (const lcPiece* Piece : Request.MovingGroup)
	{
		const lcBoundingBox Box = lcTransformBox(Piece->GetBoundingBox(), Piece->mModelWorld);

		MovingBox.Min = lcMin(MovingBox.Min, Box.Min);
		MovingBox.Max = lcMax(MovingBox.Max, Box.Max);
	}

	lcGetBoxCorners(MovingBox, Corners);

	lcBoundingBox Region = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

	for (const Candidate& Candidate : Candidates)
	{
		const ConnectionPoint& Target = Candidate.Target->Connection;

		for (const lcVector3& Corner : Corners)
			Radius = std::max(Radius, lcLength(Corner - Candidate.Moving->Connection.Position) + Candidate.Moving->Connection.Reach + Target.Reach);

		Region.Min = lcMin(Region.Min, Target.Position);
		Region.Max = lcMax(Region.Max, Target.Position);
	}

	Region.Min = Region.Min - lcVector3(Radius, Radius, Radius);
	Region.Max = Region.Max + lcVector3(Radius, Radius, Radius);

	const Neighbours RegionNeighbours = GetNeighbours(Model, GetMovingPieces(Request.MovingPiece, Request.MovingGroup), Region);
	const NeighbourGrid Grid(RegionNeighbours.Endpoints);
	const NeighbourGrid MovingGrid(Moving);
	std::map<const ConnectionEndpoint*, bool> TakenTargets;
	std::vector<RankedSeat> Ranked;
	std::set<std::array<int, 12>> Known;

	for (const Candidate& Candidate : Candidates)
	{
		// The search for overlaps needs the remaining time.
		if (Timer.elapsed() > (Ranked.empty() ? Request.MaxTime : Request.MaxTime / 2) && &Candidate != &Candidates.front())
		{
			Result.Complete = false;
			break;
		}

		const ConnectionPoint& Target = Candidate.Target->Connection;
		const auto [Taken, Inserted] = TakenTargets.emplace(Candidate.Target, false);

		if (Inserted && Target.Type != lcStudType::None)
		{
			ConnectionEndpoint Endpoint = *Candidate.Target;
			const Neighbours Others = Grid.GetNeighbours({ Endpoint }, lcMatrix44Identity());

			Taken->second = lcConnectionSeating::GetOccupancy(Endpoint, Others.Endpoints, true, Others.Reach).Exclusive;
		}

		if (Taken->second)
		{
			Result.Taken = true;
			continue;
		}

		const bool MovingStud = Candidate.Moving->Connection.Type != lcStudType::None;
		const bool TargetStud = Target.Type != lcStudType::None;
		const bool HollowStud = GetType(*Candidate.Moving->Connection.Connection) == lcConnectorType::BarHole || GetType(*Target.Connection) == lcConnectorType::BarHole;
		const bool Unusual = MovingStud != TargetStud || HollowStud || Candidate.Moving->Connection.Type == lcStudType::Male;

		for (const lcMatrix44& Correction : GetCorrections(Candidate.Moving->Connection, Target, Request, Result.FixedAngle))
		{
			const lcMatrix44 Transform = CleanTransform(lcMul(Request.StartTransform, Correction));
			std::array<int, 12> Key;

			for (int Row = 0; Row < 4; Row++)
				for (int Column = 0; Column < 3; Column++)
					Key[Row * 3 + Column] = static_cast<int>(floorf(Transform[Row][Column] * (Row < 3 ? 1000.0f : 20.0f) + 0.5f));

			// The other studs of a brick lead to the same place.
			if (!Known.insert(Key).second)
				continue;

			std::vector<ConnectionEndpoint> Meeting = MovingGrid.GetMeeting(Grid, Correction);
			Neighbours Others = Grid.GetNeighbours(Meeting, Correction);

			if (!lcConnectionSeating::CanSeat(Meeting, Others.Endpoints, Others.Reach, Correction, nullptr))
			{
				Result.Taken = true;
				continue;
			}

			size_t ContactCount = 0;

			for (const ConnectionEndpoint& Endpoint : Meeting)
			{
				ConnectionPoint Point = Endpoint.Connection;

				Point.Transform(Correction);
				ContactCount += !GetMates(Point, Others).empty();
			}

			if (!ContactCount)
				continue;

			// A piece that is already in the model has the right direction, but a new hinge could be folded.
			const bool Folded = !(MovingStud && TargetStud) && !Request.MovingPiece && IsFolded(Request.PieceData, Transform, Request.TargetPiece);
			const lcVector3 Up(Request.StartTransform[2]);
			const int Tilt = Request.MovingPiece ? 0 : static_cast<int>((1.0f - lcDot(lcNormalize(Up), lcNormalize(lcMul30(Up, Correction)))) * 1000.0f + 0.5f);
			const int Turn = static_cast<int>(GetRotationAngle(Correction) * LC_RTOD * 10.0f + 0.5f);

			StudPlace Place = StudPlace::OnTop;

			if (IsStudPair(Candidate.Moving->Connection, Target))
			{
				if (Candidate.Moving->Connection.Type == lcStudType::Male)
					Place = StudPlace::Below;
				else if (Tilt > MaxTilt)
					Place = StudPlace::Tilted;
			}

			Ranked.push_back({ { static_cast<uint32_t>(Candidate.Moving->Index), static_cast<uint32_t>(Candidate.Target->Index), Transform, ContactCount, {} }, Candidate.Distance, Place, Candidate.Level, Unusual, Folded, Tilt, Turn });
		}
	}

	std::stable_sort(Ranked.begin(), Ranked.end(), [](const RankedSeat& First, const RankedSeat& Second)
	{
		return std::make_tuple(First.Distance, First.Place, First.Level, Second.Seat.ContactCount, First.Unusual, First.Folded, First.Tilt, First.Turn, First.Seat.TargetConnector, First.Seat.MovingConnector) <
			std::make_tuple(Second.Distance, Second.Place, Second.Level, First.Seat.ContactCount, Second.Unusual, Second.Folded, Second.Tilt, Second.Turn, Second.Seat.TargetConnector, Second.Seat.MovingConnector);
	});

	FindOverlaps(Model, Request, Ranked, Region, Timer, Result);

	return Result;
}

lcMatrix44 lcConnectionPlacement::CleanTransform(const lcMatrix44& Transform)
{
	constexpr float Tolerance = 0.002f;
	lcMatrix33 Rotation(Transform);
	lcVector3 Position = Transform.GetTranslation();

	Rotation.SnapToAxisAligned();

	for (int Axis = 0; Axis < 3; Axis++)
		if (fabsf(Position[Axis] - roundf(Position[Axis])) < Tolerance)
			Position[Axis] = roundf(Position[Axis]) + 0.0f;

	return lcMatrix44(Rotation, Position);
}

// Uses the same rules as the check of the model to find the first seats without overlaps.
void lcConnectionPlacement::FindOverlaps(const lcModel& Model, const lcSeatRequest& Request, std::vector<RankedSeat>& Ranked, const lcBoundingBox& Region, const QElapsedTimer& Timer,
	lcSeatResult& Result)
{
	const lcModelCheckSnapshot MovingParts(Request.PieceData, Request.MovingGroup, lcMatrix44AffineInverse(Request.StartTransform));
	const lcModelCheckSnapshot OtherParts(&Model, GetMovingPieces(Request.MovingPiece, Request.MovingGroup), Region);
	const lcOverlapSearch Search(MovingParts, OtherParts);

	const auto GetOverlaps = [&Model, &Search](const lcConnectionSeat& Seat, size_t MaxPieces)
	{
		std::vector<const lcPiece*> Pieces;

		for (lcObjectId Id : Search.FindPieces(Seat.Transform, MaxPieces))
			Pieces.push_back(Model.GetPieceList().Find(static_cast<uint32_t>(Id)));

		return Pieces;
	};

	size_t Tried = 0;

	for (; Tried < Ranked.size() && Result.Seats.size() < Request.MaxSeats; Tried++)
	{
		// The best place is always tried.
		if (Tried && Timer.elapsed() > Request.MaxTime)
			break;

		lcConnectionSeat& Seat = Ranked[Tried].Seat;

		Seat.Overlaps = GetOverlaps(Seat, 1);

		if (Seat.Overlaps.empty())
			Result.Seats.push_back(Seat);
	}

	if (Tried < Ranked.size())
		Result.Complete = false;

	Result.PlaceCount = Tried;

	if (!Result.Seats.empty())
		return;

	for (size_t Index = 0; Index < std::min(Tried, Request.MaxSeats); Index++)
	{
		if (Index < lcConnectionPlacementMaxOverlapSeats)
			Ranked[Index].Seat.Overlaps = GetOverlaps(Ranked[Index].Seat, std::numeric_limits<size_t>::max());

		Result.Seats.push_back(Ranked[Index].Seat);
	}
}

std::vector<lcConnectionAxis> lcConnectionPlacement::GetAxes(const lcModel& Model, const std::vector<const lcPiece*>& Pieces)
{
	constexpr size_t MaxAxes = 1000;
	const std::set<const lcPiece*> PieceSet(Pieces.begin(), Pieces.end());
	lcBoundingBox Region = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };
	std::vector<lcConnectionAxis> Axes;

	for (const lcPiece* Piece : Pieces)
	{
		const lcBoundingBox Box = lcTransformBox(Piece->GetBoundingBox(), Piece->mModelWorld);

		Region.Min = lcMin(Region.Min, Box.Min);
		Region.Max = lcMax(Region.Max, Box.Max);
	}

	const Neighbours RegionNeighbours = GetNeighbours(Model, PieceSet, Region);
	const NeighbourGrid Grid(RegionNeighbours.Endpoints);

	const auto IsStud = [](lcConnectorType Type)
	{
		return Type == lcConnectorType::Stud || Type == lcConnectorType::Tube;
	};

	const auto IsSameAxis = [](const lcConnectionAxis& First, const lcConnectionAxis& Second)
	{
		const lcVector3 Offset = Second.Position - First.Position;
		const bool FirstBall = First.Type == lcConnectorType::Ball || First.Type == lcConnectorType::Socket;
		const bool SecondBall = Second.Type == lcConnectorType::Ball || Second.Type == lcConnectorType::Socket;

		if (FirstBall || SecondBall)
			return FirstBall == SecondBall && lcLength(Offset) < lcConnectionSeating::Tolerance;

		return fabsf(lcDot(First.Axis, Second.Axis)) > 0.999f && lcLength(Offset - First.Axis * lcDot(Offset, First.Axis)) < lcConnectionSeating::Tolerance;
	};

	for (const lcPiece* Piece : Pieces)
	{
		std::vector<ConnectionEndpoint> Endpoints;

		AddEndpoints(Endpoints, Piece, Piece->mPieceData.Get(), Piece->mModelWorld);

		for (const ConnectionEndpoint& Endpoint : Endpoints)
		{
			const ConnectionPoint& Point = Endpoint.Connection;

			if (GetMates(Point, Grid.GetNeighbours({ Endpoint }, lcMatrix44Identity())).empty())
				continue;

			const lcConnectionAxis Axis = { Point.Position, Point.Direction, GetType(*Point.Connection), Piece };
			const auto Existing = std::find_if(Axes.begin(), Axes.end(), [&Axis, &IsSameAxis](const lcConnectionAxis& Other) { return IsSameAxis(Other, Axis); });

			if (Existing == Axes.end())
			{
				if (Axes.size() < MaxAxes)
					Axes.push_back(Axis);
			}
			else if (IsStud(Existing->Type) && !IsStud(Axis.Type))
				*Existing = Axis;
		}
	}

	std::stable_partition(Axes.begin(), Axes.end(), [&IsStud](const lcConnectionAxis& Axis) { return !IsStud(Axis.Type); });

	return Axes;
}
