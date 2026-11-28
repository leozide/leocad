#include "lc_global.h"
#include "lc_connectioninfo.h"

float lcConnectionDragState::GetReleaseDistanceSquared(const lcVector2& Cursor) const
{
	const float X = Cursor.x - ReleaseCenter.x;
	const float Y = Cursor.y - ReleaseCenter.y;

	return X * X + Y * Y;
}

bool lcConnectionDragState::IsWithinReleaseRadius(const lcVector2& Cursor) const
{
	return GetReleaseDistanceSquared(Cursor) < ReleaseRadius * ReleaseRadius;
}

bool lcConnectionInfo::AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection)
{
	// The male axis points out from its base and the receiver axis points in from its opening.
	constexpr float MinAlignment = 0.9999f;
	const float Alignment = lcDot(FirstDirection, SecondDirection) / (FirstDirection.Length() * SecondDirection.Length());

	return std::isfinite(Alignment) && Alignment >= MinAlignment;
}

lcConnectionPoint::lcConnectionPoint(const lcConnection& SourceConnection, const lcMatrix44& PieceTransform)
	: Type(lcStudType::None), Connection(&SourceConnection), Reach(SourceConnection.GetAxialReach())
{
	const lcMatrix44 Frame = lcMul(SourceConnection.Frame, PieceTransform);
	Position = Frame.GetTranslation();
	Direction = lcNormalize(lcVector3(Frame[2]));
	Transverse = lcNormalize(lcVector3(Frame[0]) - lcDot(lcVector3(Frame[0]), Direction) * Direction);

	if (const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&SourceConnection.Shape))
		Type = Cylinder->StudType;
}

void lcConnectionPoint::Transform(const lcMatrix44& Transform)
{
	Position = lcMul31(Position, Transform);
	Direction = lcMul30(Direction, Transform);
	Transverse = lcMul30(Transverse, Transform);
}

std::optional<lcConnectionInfo::SnapCorrection> lcConnectionInfo::GetSnapCorrection(const lcConnectionPoint& Moving, const lcConnectionPoint& Target, bool AlreadySeated, std::optional<float> PickedBarPosition)
{
	const bool StudPair = Moving.Type != lcStudType::None && Target.Type != lcStudType::None;
	const float BaseDistance = AlreadySeated ? lcConnectionInfo::OccupiedTolerance : lcConnectionInfo::WorldLimit;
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
		if (PickedBarPosition && fabsf(*PickedBarPosition - Mating.SecondOffset) > Mating.ClipBarHalfSpan + lcConnectionInfo::OccupiedTolerance)
			continue;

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
			if (AlreadySeated && fabsf(Angle) > lcConnectionInfo::StudTurnTolerance)
				continue;

			if (!AlreadySeated)
				Rotation = lcMul(Rotation, lcMatrix33FromAxisAngle(Axis, Angle));
		}

		lcVector3 MovingAnchor = Moving.Position + Mating.FirstOffset * Moving.Direction;
		lcVector3 Seated = Target.Position + Mating.SecondOffset * Target.Direction;
		const bool SlidesOnMoving = Mating.Travel > lcConnectionInfo::OccupiedTolerance && Mating.TravelOnFirst;
		const bool SlidesOnTarget = Mating.Travel > lcConnectionInfo::OccupiedTolerance && !Mating.TravelOnFirst;
		if (SlidesOnMoving)
			MovingAnchor += lcClamp(lcDot(Seated - MovingAnchor, Moving.Direction), -Mating.Travel, Mating.Travel) * Moving.Direction;
		if (SlidesOnTarget)
			Seated += lcClamp(lcDot(MovingAnchor - Seated, Target.Direction), -Mating.Travel, Mating.Travel) * Target.Direction;

		const float Distance = lcLengthSquared(Seated - MovingAnchor);
		if (AlreadySeated && Distance > lcConnectionInfo::OccupiedTolerance * lcConnectionInfo::OccupiedTolerance)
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

std::optional<lcStudMatingFace> lcConnectionInfo::FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition, const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds)
{
	// The ray can enter the bounding box through a side before hitting the studded face.
	constexpr float StudHeight = 4.0f;
	constexpr float SurfaceTolerance = 0.1f;

	for (const lcConnection& Connection : SurfaceConnections)
	{
		const lcConnectionPoint Point(Connection, lcMatrix44Identity());
		if (Point.Type == lcStudType::None || !AreStudDirectionsAligned(Point.Direction, lcVector3(0, 0, 1)))
			continue;

		HasVerticalStuds = true;
		const bool IsTop = Point.Type == lcStudType::Male;
		const float Height = HitPosition.z - Point.Position.z;
		lcVector3 Opening = HitPosition;
		bool HitReceiverFace = false;

		if (!IsTop && RayDirection.z > LC_EPSILON && Height >= -SurfaceTolerance)
		{
			// The mesh hit can be inside the cavity behind the receiver opening.
			const float DistanceToOpening = Height / RayDirection.z;
			Opening = HitPosition - DistanceToOpening * RayDirection;
			HitReceiverFace = DistanceToOpening <= HitDistance &&
				Opening.x >= SurfaceBounds.Min.x - SurfaceTolerance && Opening.x <= SurfaceBounds.Max.x + SurfaceTolerance &&
				Opening.y >= SurfaceBounds.Min.y - SurfaceTolerance && Opening.y <= SurfaceBounds.Max.y + SurfaceTolerance;
		}

		if ((IsTop && RayDirection.z < 0.0f && Height >= -SurfaceTolerance && Height <= StudHeight + SurfaceTolerance) || HitReceiverFace)
			return lcStudMatingFace{ Opening, Point.Position.z, IsTop };
	}

	return std::nullopt;
}

lcMatrix44 lcConnectionInfo::GetStudMatingTransform(const lcStudMatingFace& Face, const lcMatrix44& SurfaceTransform, const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcConnections& MovingConnections)
{
	const lcStudType MovingType = Face.IsTop ? lcStudType::Female : lcStudType::Male;
	const float MatingOffset = GetStudMatingOffset(MovingConnections, MovingType, SnapRotation, lcVector3(SurfaceTransform[2]), PlacementOffset);
	const lcVector3 LocalGrabOffset = lcMul30(GrabOffset, lcMatrix44AffineInverse(SurfaceTransform));

	// Project anchors at mating depth even when the ray hits the top of a raised stud.
	const lcVector3 Position(Face.Point.x + LocalGrabOffset.x, Face.Point.y + LocalGrabOffset.y, Face.PlaneZ + MatingOffset);
	return lcMatrix44(SnapRotation, lcMul31(Position, SurfaceTransform));
}

float lcConnectionInfo::GetStudMatingOffset(const lcConnections& Connections, lcStudType Type, const lcMatrix33& Rotation, const lcVector3& SurfaceAxis, float PlacementOffset)
{
	float MatingOffset = PlacementOffset;
	float BestOffsetDifference = std::numeric_limits<float>::infinity();

	for (const lcConnection& Connection : Connections)
	{
		const lcConnectionPoint Point(Connection, lcMatrix44Identity());
		if (Point.Type != Type || !AreStudDirectionsAligned(lcMul(Point.Direction, Rotation), SurfaceAxis))
			continue;

		const float Offset = -lcDot(lcMul(Point.Position, Rotation), SurfaceAxis);
		const float Difference = fabsf(Offset - PlacementOffset);

		if (Difference < BestOffsetDifference)
		{
			BestOffsetDifference = Difference;
			MatingOffset = Offset;
		}
	}

	return MatingOffset;
}

lcMatrix33 lcConnectionInfo::GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection)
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

std::vector<lcConnectionDragState::Endpoint>::const_iterator lcConnectionInfo::FindEndpointByX(const std::vector<lcConnectionDragState::Endpoint>& Endpoints, float X)
{
	using Endpoint = lcConnectionDragState::Endpoint;
	return std::lower_bound(Endpoints.cbegin(), Endpoints.cend(), X, [](const Endpoint& Point, float Value)
	{
		return Point.Connection.Position.x < Value;
	});
}

std::pair<float, float> lcConnectionInfo::GetSeatedSpan(const lcConnectionPoint& Host, const lcConnectionPoint& Mate)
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

bool lcConnectionDragState::Occupancy::Overlaps(const std::pair<float, float>& Span) const
{
	return std::any_of(SlidingSpans.begin(), SlidingSpans.end(), [&Span](const std::pair<float, float>& Other)
	{
		return lcMin(Span.second, Other.second) - lcMax(Span.first, Other.first) > lcConnectionInfo::OccupiedTolerance;
	});
}

const lcConnectionDragState::Occupancy& lcConnectionInfo::GetOccupancy(lcConnectionDragState::Endpoint& Point, const std::vector<lcConnectionDragState::Endpoint>& Endpoints, bool Sorted, float Reach)
{
	if (!Point.Occupied)
	{
		const float X = Point.Connection.Position.x;
		const float Range = Point.Connection.Reach + Reach + lcConnectionInfo::OccupiedTolerance;
		lcConnectionDragState::Occupancy& Occupied = Point.Occupied.emplace();

		for (auto Other = Sorted ? FindEndpointByX(Endpoints, X - Range) : Endpoints.cbegin(); Other != Endpoints.cend(); ++Other)
		{
			if (Sorted && Other->Connection.Position.x > X + Range)
				break;

			const std::optional<SnapCorrection> Correction = Point.Piece != Other->Piece
				? GetSnapCorrection(Point.Connection, Other->Connection, true, std::nullopt) : std::nullopt;
			if (!Correction)
				continue;

			if (!Correction->SlidesOnMoving)
			{
				Occupied.Exclusive = true;
				break;
			}

			Occupied.SlidingSpans.push_back(GetSeatedSpan(Point.Connection, Other->Connection));
		}
	}

	return *Point.Occupied;
}

std::optional<size_t> lcConnectionInfo::GetSnapContactCount(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints, std::vector<lcConnectionDragState::Endpoint>& StationaryEndpoints, const lcMatrix44& MovingToSnapped, float StationaryReach, bool CountContacts)
{
	using Endpoint = lcConnectionDragState::Endpoint;
	std::unordered_set<size_t> MatchedTargets;

	for (Endpoint& Moving : MovingEndpoints)
	{
		lcConnectionPoint Proposed = Moving.Connection;
		Proposed.Transform(MovingToSnapped);

		const float X = Proposed.Position.x;
		const float Range = Proposed.Reach + StationaryReach + lcConnectionInfo::OccupiedTolerance;
		bool Matched = false;

		for (auto Target = FindEndpointByX(StationaryEndpoints, X - Range);
			Target != StationaryEndpoints.cend() && Target->Connection.Position.x <= X + Range; ++Target)
		{
			const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Target->Connection, true, std::nullopt);
			if (!Correction)
				continue;

			const size_t TargetIndex = static_cast<size_t>(Target - StationaryEndpoints.cbegin());
			Endpoint& Stationary = StationaryEndpoints[TargetIndex];

			const lcConnectionDragState::Occupancy& MovingOccupancy = GetOccupancy(Moving, MovingEndpoints, false, 0.0f);
			const lcConnectionDragState::Occupancy& StationaryOccupancy = GetOccupancy(Stationary, StationaryEndpoints, true, StationaryReach);
			if (MovingOccupancy.Exclusive || StationaryOccupancy.Exclusive ||
				(!MovingOccupancy.SlidingSpans.empty() && MovingOccupancy.Overlaps(GetSeatedSpan(Proposed, Stationary.Connection))) ||
				(!StationaryOccupancy.SlidingSpans.empty() && StationaryOccupancy.Overlaps(GetSeatedSpan(Stationary.Connection, Proposed))))
				return std::nullopt;

			if (CountContacts && Proposed.Type != lcStudType::None && Target->Connection.Type != lcStudType::None && !Matched)
				Matched = MatchedTargets.insert(TargetIndex).second;
		}
	}

	return MatchedTargets.size();
}

bool lcConnectionInfo::IsSnapSeated(std::vector<lcConnectionDragState::Endpoint>& MovingEndpoints, lcConnectionDragState& DragState)
{
	if (!DragState.Pair || DragState.Pair->first >= MovingEndpoints.size() || DragState.Pair->second >= DragState.Stationary.size())
		return false;

	const auto [Moving, Target] = *DragState.Pair;
	return GetSnapCorrection(MovingEndpoints[Moving].Connection, DragState.Stationary[Target].Connection, true, std::nullopt).has_value() &&
		GetSnapContactCount(MovingEndpoints, DragState.Stationary, lcMatrix44Identity(), DragState.StationaryReach, false).has_value();
}

lcMatrix44 lcConnectionInfo::GetStudTurnCorrection(const lcVector3& MovingAnchor, const lcConnectionPoint& Target, float Angle)
{
	const lcMatrix33 Rotation = lcMatrix33FromAxisAngle(Target.Direction, Angle);
	return lcMatrix44(Rotation, Target.Position - lcMul(MovingAnchor, Rotation));
}

const lcCylinderConnection* lcConnectionInfo::GetBoreInsert(const lcConnection& Connection)
{
	const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);
	if (Cylinder && Cylinder->Gender == lcConnectionGender::Male && Cylinder->Caps != lcCylinderConnection::CylinderCaps::Both &&
		!Cylinder->Sections.empty() && Cylinder->StudType != lcStudType::Male)
		return Cylinder;

	return nullptr;
}

const lcCylinderConnection* lcConnectionInfo::GetClipBar(const lcConnection& Connection)
{
	const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);
	if (Cylinder && Cylinder->Gender == lcConnectionGender::Male && std::any_of(Cylinder->Sections.begin(), Cylinder->Sections.end(), [](const lcCylinderConnection::Section& Section)
	{
		return Section.Profile == lcCylinderConnection::SectionProfile::Round;
	}))
		return Cylinder;

	return nullptr;
}

bool lcConnectionInfo::CanSnapToRay(const lcConnection& Connection)
{
	return std::holds_alternative<lcClipConnection>(Connection.Shape) || GetBoreInsert(Connection) || GetClipBar(Connection);
}

const lcCylinderConnection* lcConnectionInfo::GetThroughBore(const lcConnection& Connection)
{
	const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);
	if (Cylinder && Cylinder->Gender == lcConnectionGender::Female && Cylinder->Caps == lcCylinderConnection::CylinderCaps::None && !Cylinder->Sections.empty())
		return Cylinder;

	return nullptr;
}
