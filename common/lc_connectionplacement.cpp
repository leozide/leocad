#include "lc_global.h"
#include "lc_connectionplacement.h"
#include "lc_piecedata.h"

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

void lcConnectionSeating::AddConnectionEndpoints(std::vector<ConnectionEndpoint>& Endpoints, const lcPiece* Piece,
	const lcPieceData* PieceData, const lcMatrix44& Transform)
{
	const lcConnections& Connections = PieceData->GetConnections();
	for (size_t Index = 0; Index < Connections.size(); Index++)
	{
		const ConnectionPoint Point(Connections[Index], Transform);
		const lcVector3& Position = Point.Position;
		if (std::isfinite(Position.x) && std::isfinite(Position.y) && std::isfinite(Position.z))
			Endpoints.push_back({ Piece, Point, std::nullopt, PieceData, Index });
	}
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

			const std::optional<SnapCorrection> Correction = Point.Piece != Other->Piece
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
