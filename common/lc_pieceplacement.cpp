#include "lc_global.h"
#include "lc_model.h"
#include "lc_pieceplacement.h"
#include "lc_view.h"
#include "lc_traintrack.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "object.h"

constexpr float lcPlacementScreenLimit = 12.0f;
constexpr float lcPlacementSwitchMargin = 3.0f;
constexpr float lcPlacementDepthLimit = 8.0f;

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
constexpr float lcPlacementHalfStudPitch = 10.0f;
constexpr float lcPlacementMaxStudTurn = LC_PI / 4.0f;
constexpr float lcPlacementStudTurnNeighborDistance = 4.0f * lcPlacementHalfStudPitch;
constexpr float lcPlacementStudTurnGrabScreenLimit = 2.0f * lcPlacementScreenLimit;
constexpr size_t lcPlacementMaxStudTurnAnchors = 8;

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

bool lcPiecePlacement::AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection)
{
	// The male axis points out from its base and the receiver axis points in from its opening.
	constexpr float MinAlignment = 0.9999f;
	const float Alignment = lcDot(FirstDirection, SecondDirection) / (FirstDirection.Length() * SecondDirection.Length());

	return std::isfinite(Alignment) && Alignment >= MinAlignment;
}

std::optional<lcPiecePlacement::SnapCorrection> lcPiecePlacement::GetSnapCorrection(const lcConnectionPoint& Moving,
	const lcConnectionPoint& Target, bool AlreadySeated, std::optional<float> PickedBarPosition)
{
	const bool StudPair = Moving.Type != lcStudType::None && Target.Type != lcStudType::None;
	const float BaseDistance = AlreadySeated ? OccupiedTolerance : WorldLimit;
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
		if (PickedBarPosition && fabsf(*PickedBarPosition - Mating.SecondOffset) > Mating.ClipBarHalfSpan + OccupiedTolerance)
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
			if (AlreadySeated && fabsf(Angle) > StudTurnTolerance)
				continue;

			if (!AlreadySeated)
				Rotation = lcMul(Rotation, lcMatrix33FromAxisAngle(Axis, Angle));
		}

		lcVector3 MovingAnchor = Moving.Position + Mating.FirstOffset * Moving.Direction;
		lcVector3 Seated = Target.Position + Mating.SecondOffset * Target.Direction;
		const bool SlidesOnMoving = Mating.Travel > OccupiedTolerance && Mating.TravelOnFirst;
		const bool SlidesOnTarget = Mating.Travel > OccupiedTolerance && !Mating.TravelOnFirst;
		if (SlidesOnMoving)
			MovingAnchor += lcClamp(lcDot(Seated - MovingAnchor, Moving.Direction), -Mating.Travel, Mating.Travel) * Moving.Direction;
		if (SlidesOnTarget)
			Seated += lcClamp(lcDot(MovingAnchor - Seated, Target.Direction), -Mating.Travel, Mating.Travel) * Target.Direction;

		const float Distance = lcLengthSquared(Seated - MovingAnchor);
		if (AlreadySeated && Distance > OccupiedTolerance * OccupiedTolerance)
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

lcMatrix33 lcPiecePlacement::GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection)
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

struct lcPlacementClipPickingRay
{
	lcPlacementClipPickingRay(const lcConnectionPoint& Point, const lcConnectionSnapRay& Ray, float RayLength)
	{
		const lcVector3 Across = lcCross(Point.Direction, Point.Transverse);
		const lcVector3& Scale = Point.Connection->Scale;
		auto ToLocal = [&](const lcVector3& Vector)
		{
			return lcVector3(lcDot(Vector, Point.Transverse) / Scale.x, lcDot(Vector, Across) / Scale.y, lcDot(Vector, Point.Direction));
		};
		Start = ToLocal(Ray.Start - Point.Position);
		Direction = ToLocal((Ray.End - Ray.Start) / RayLength);
		LocalDistancePerUnit = lcLength(Direction);
		Length = RayLength;
		VisibleDepth = lcMin(Length, Ray.HitDistance + lcPiecePlacement::OccupiedTolerance);
	}

	std::optional<float> Intersect(float AxialStart, float AxialLength, float Radius) const
	{
		const lcVector3 VolumeStart = Start - lcVector3(0, 0, AxialStart);
		float LocalDistance;
		if (!lcCylinderRayMinIntersectDistance(Radius, AxialLength, VolumeStart, VolumeStart + Direction, &LocalDistance))
			return std::nullopt;

		const float Depth = LocalDistance / LocalDistancePerUnit;
		return Depth <= Length ? std::optional<float>(Depth) : std::nullopt;
	}

	lcVector3 Start, Direction;
	float LocalDistancePerUnit, Length, VisibleDepth;
};

lcPiecePlacementResult lcPiecePlacementResult::FromPrimaryPiece(const lcPlacementPieceInfo& PrimaryPiece, lcPlacementApplicationMode ApplicationMode)
{
	lcPiecePlacementResult Result;
	Result.PrimaryPiece = PrimaryPiece;
	Result.ApplicationMode = ApplicationMode;
	return Result;
}

std::optional<lcPiecePlacementResult> lcPiecePlacementResult::FromOrderedPieces(std::vector<lcPlacementPieceInfo>&& Pieces, lcPlacementApplicationMode ApplicationMode)
{
	if (Pieces.empty())
		return std::nullopt;

	lcPiecePlacementResult Result;
	Result.PrimaryPiece = Pieces.back();
	Pieces.pop_back();
	Result.AdditionalPieces = std::move(Pieces);
	Result.ApplicationMode = ApplicationMode;
	return Result;
}

std::vector<lcPlacementPieceInfo> lcPiecePlacementResult::GetPreviewPieces(bool IncludePrimaryPiece) const
{
	std::vector<lcPlacementPieceInfo> PreviewPieces = AdditionalPieces;
	if (IncludePrimaryPiece)
		PreviewPieces.push_back(PrimaryPiece);
	return PreviewPieces;
}

lcPiecePlacement::lcPiecePlacement(lcView* View)
	: mView(View)
{
}

void lcPiecePlacement::Reset()
{
	mConnectionState = lcConnectionDragState();
	mInsertOptions = lcPiecePlacementOptions();
	mDrag.reset();
}

void lcPiecePlacement::SetInsertOptions(const lcPiecePlacementOptions& Options)
{
	mInsertOptions = Options;
}

void lcPiecePlacement::SetInsertPieceData(const lcPieceDataRef& PieceData)
{
	mInsertOptions.PieceData = PieceData;
}


std::optional<lcPiecePlacementResult> lcPiecePlacement::GetInsertPlacement(const lcObjectRayTest& ObjectRayTest)
{
	if (ObjectRayTest.ObjectSection.Object)
	{
		lcPiece* MousePiece = reinterpret_cast<lcPiece*>(ObjectRayTest.ObjectSection.Object);
		lcTrainTrackInfo* RayTrackInfo = MousePiece->mPieceData->GetTrainTrackInfo();
		lcPieceData* PieceData = mInsertOptions.PieceData.Get();
		lcTrainTrackInfo* InfoTrackInfo = PieceData->GetTrainTrackInfo();

		if (RayTrackInfo && InfoTrackInfo)
		{
			lcModel* ActiveModel = mView->GetActiveModel();

			ActiveModel->UpdateTrainTrackConnections(MousePiece, ObjectRayTest.IgnoreSelected);

			lcVector3 ClosestPoint = ObjectRayTest.Start + lcNormalize(ObjectRayTest.End - ObjectRayTest.Start) * ObjectRayTest.Distance;
			quint32 FocusSection = MousePiece->GetFocusSection();
			const int ColorIndex = mInsertOptions.ColorIndex;
			const bool AllowNewPieces = mInsertOptions.AllowNewPieces;

			std::vector<lcPlacementPieceInfo> TrainTracks = lcTrainTrackInfo::GetInsertPieceInfo(MousePiece, PieceData, ColorIndex, FocusSection, AllowNewPieces, ClosestPoint);
			std::optional<lcPiecePlacementResult> TrackPlacement = lcPiecePlacementResult::FromOrderedPieces(std::move(TrainTracks), lcPlacementApplicationMode::TrainTrackConnection);

			if (TrackPlacement)
				return TrackPlacement;
		}

		return GetSurfacePlacement(ObjectRayTest);
	}

	return GetPlacementWithoutHit(ObjectRayTest);
}

std::optional<lcPiecePlacementResult> lcPiecePlacement::GetTrainTrackDragPlacement(lcModel& Model,
	const lcPlacementRay& CurrentRay, const lcPlacementRay& MouseDownRay,
	const lcMatrix44& ActiveSubmodelTransform, const lcTrainTrackSnapContext& Context, float SnapDistance)
{
	if (!mDrag || !mDrag->Piece || !mDrag->TrackPlane || !mDrag->Piece->mPieceData->GetTrainTrackInfo())
		return std::nullopt;

	lcPiece* MovingPiece = mDrag->Piece;
	const lcVector4& Plane = mDrag->TrackPlane.value();
	lcVector3 Intersection, MoveStart;
	if (!lcLineSegmentPlaneIntersection(&Intersection, CurrentRay.Start, CurrentRay.End, Plane) ||
		!lcLineSegmentPlaneIntersection(&MoveStart, MouseDownRay.Start, MouseDownRay.End, Plane))
		return std::nullopt;

	lcVector3 Distance = Intersection - MoveStart;
	Distance = lcMul30(Distance, lcMatrix44AffineInverse(ActiveSubmodelTransform));

	// The stored plane passes through the captured grab point; apply its ray delta to the start pose.
	lcMatrix44 ProposedTransform = mDrag->StartTransform;
	ProposedTransform.SetTranslation(mDrag->StartTransform.GetTranslation() + Distance);

	if (std::optional<lcPiecePlacementResult> Placement = GetTrainTrackSnapPlacement(Model, MovingPiece, ProposedTransform, Context, SnapDistance))
		return Placement;

	ProposedTransform.SetTranslation(mDrag->StartTransform.GetTranslation() + Model.SnapPosition(Distance));
	return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ MovingPiece->mPieceData.Get(), ProposedTransform, MovingPiece->GetColorIndex() }, lcPlacementApplicationMode::Grid);
}

std::optional<lcPiecePlacementResult> lcPiecePlacement::GetTrainTrackSnapPlacement(lcModel& Model, lcPiece* MovingPiece,
	const lcMatrix44& MovingTransform, const lcTrainTrackSnapContext& Context, float SnapDistance)
{
	const lcTrainTrackInfo* MovingTrackInfo = MovingPiece->mPieceData->GetTrainTrackInfo();
	if (!MovingTrackInfo || !MovingPiece->IsSelected() || SnapDistance <= 0.0f || Context.LogicalViewportSize.x <= 0.0f || Context.LogicalViewportSize.y <= 0.0f)
		return std::nullopt;

	Model.UpdateSelectedPiecesTrainTrackConnections();

	const std::vector<lcTrainTrackConnection>& MovingConnections = MovingTrackInfo->GetConnections();
	float BestDistanceSquared = SnapDistance * SnapDistance;
	std::vector<lcPlacementPieceInfo> BestPieces;

	for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
	{
		const lcTrainTrackInfo* TrackInfo = Piece->mPieceData->GetTrainTrackInfo();

		if (Piece.get() == MovingPiece || Piece->IsSelected() || !Piece->IsVisible(Model.GetCurrentStep()) || !TrackInfo)
			continue;

		const std::vector<lcTrainTrackConnection>& Connections = TrackInfo->GetConnections();
		bool ConnectionsUpdated = false;

		for (quint32 ConnectionIndex = 0; ConnectionIndex < Connections.size(); ConnectionIndex++)
		{
			const lcTrainTrackConnection& Connection = Connections[ConnectionIndex];

			for (quint32 MovingIndex = 0; MovingIndex < MovingConnections.size(); MovingIndex++)
			{
				const lcTrainTrackConnection& MovingConnection = MovingConnections[MovingIndex];

				if (MovingPiece->IsTrainTrackConnected(MovingIndex))
					continue;

				const std::optional<float> DistanceSquared = lcTrainTrackInfo::GetSnapDistanceSquared(Connection, Piece->mModelWorld, MovingConnection, MovingTransform, Context);

				if (!DistanceSquared || DistanceSquared.value() >= BestDistanceSquared)
					continue;

				if (!ConnectionsUpdated)
				{
					Model.UpdateTrainTrackConnections(Piece.get(), true);
					ConnectionsUpdated = true;
				}

				if (Piece->IsTrainTrackConnected(ConnectionIndex))
					continue;

				std::vector<lcPlacementPieceInfo> Pieces = lcTrainTrackInfo::GetConnectionPieceInfo(Piece.get(), ConnectionIndex, MovingPiece->mPieceData.Get(), MovingIndex, MovingPiece->GetColorIndex());

				if (!Pieces.empty())
				{
					BestDistanceSquared = DistanceSquared.value();
					BestPieces = std::move(Pieces);
				}
			}
		}
	}

	return lcPiecePlacementResult::FromOrderedPieces(std::move(BestPieces), lcPlacementApplicationMode::TrainTrackConnection);
}

void lcPiecePlacement::BeginDrag(lcPiece* Piece, const lcMatrix44& StartTransform, const lcVector3& GrabOffset,
                                 const std::optional<lcVector4>& TrackPlane, const lcPiecePlacementOptions& Options)
{
	Reset();
	mDrag = lcPlacementDrag{ Piece, StartTransform, GrabOffset, TrackPlane, Options };
}

std::optional<lcPiecePlacementResult> lcPiecePlacement::GetDragPlacement(const lcObjectRayTest& ObjectRayTest)
{
	if (!mDrag || !mDrag->Piece)
		return std::nullopt;

	if (ObjectRayTest.ObjectSection.Object)
		return GetSurfacePlacement(ObjectRayTest);

	return GetPlacementWithoutHit(ObjectRayTest);
}



lcVector3 lcPiecePlacement::GetViewDirection() const
{
	const lcMatrix44 InverseSubmodelTransform = lcMatrix44AffineInverse(mView->GetActiveSubmodelTransform());
	return lcNormalize(lcMul30(mView->GetWorldCameraDirection(), InverseSubmodelTransform));
}

lcVector2 lcPiecePlacement::GetCursor() const
{
	const float DeviceScale = mView->GetUIScale();
	return lcVector2(mView->GetMouseX() / DeviceScale, mView->GetMouseY() / DeviceScale);
}

lcVector3 lcPiecePlacement::GetFallbackPosition() const
{
	const lcMatrix44 InverseSubmodelTransform = lcMatrix44AffineInverse(mView->GetActiveSubmodelTransform());
	return lcMul31(mView->UnprojectPoint(lcVector3((float)mView->GetMouseX(), (float)mView->GetMouseY(), 0.9f)), InverseSubmodelTransform);
}

lcConnectionSnapRay lcPiecePlacement::GetRayAtPoint(const lcVector3& Point) const
{
	const lcVector3 Screen = mView->ProjectPoint(lcMul31(Point, mView->GetActiveSubmodelTransform()));
	const lcObjectRayTest Ray = mView->RayTestAt(lcVector2(Screen.x, Screen.y), true, true);
	return lcConnectionSnapRay{ Ray.Start, Ray.End, Point, Ray.Distance, static_cast<const lcPiece*>(Ray.ObjectSection.Object), false };
}

bool lcPiecePlacement::RetainConnectionPlacement(const lcPieceData* InsertData)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	if (mConnectionState.Pair && mConnectionState.IsWithinReleaseRadius(GetCursor()))
	{
		RefreshConnectionPlacement(ActiveModel, InsertData);
		return mConnectionState.Pair.has_value();
	}

	mConnectionState.Pair.reset();

	return false;
}

void lcPiecePlacement::AddConnectionEndpoints(std::vector<lcConnectionEndpoint>& Endpoints, const lcPiece* Piece,
	const lcPieceData* PieceData, const lcMatrix44& Transform)
{
	const lcConnections& Connections = PieceData->GetConnections();
	for (size_t Index = 0; Index < Connections.size(); Index++)
	{
		const lcConnectionPoint Point(Connections[Index], Transform);
		const lcVector3& Position = Point.Position;
		if (std::isfinite(Position.x) && std::isfinite(Position.y) && std::isfinite(Position.z))
			Endpoints.push_back({ Piece, Point, std::nullopt, PieceData, Index });
	}
}

void lcPiecePlacement::StoreSnappedTransform(const lcMatrix44& ProposedTransform, const lcMatrix44& Correction)
{
	mConnectionState.SnappedTransform = lcMul(ProposedTransform, Correction);
}

std::vector<lcConnectionEndpoint> lcPiecePlacement::GetMovingConnectionEndpoints(const lcModel& Model,
	const lcPieceData* InsertData, const lcMatrix44& InsertTransform)
{
	std::vector<lcConnectionEndpoint> Endpoints;
	if (InsertData)
		AddConnectionEndpoints(Endpoints, nullptr, InsertData, InsertTransform);
	else
		for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
			if (Piece->IsSelected())
				AddConnectionEndpoints(Endpoints, Piece.get(), Piece->mPieceData.Get(), Piece->mModelWorld);

	return Endpoints;
}

std::vector<lcConnectionEndpoint>::const_iterator lcPiecePlacement::FindEndpointByX(const std::vector<lcConnectionEndpoint>& Endpoints, float X)
{
	return std::lower_bound(Endpoints.cbegin(), Endpoints.cend(), X, [](const lcConnectionEndpoint& Point, float Value)
	{
		return Point.Connection.Position.x < Value;
	});
}

std::pair<float, float> lcPiecePlacement::GetSeatedSpan(const lcConnectionPoint& Host, const lcConnectionPoint& Mate)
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

bool lcConnectionOccupancy::Overlaps(const std::pair<float, float>& Span) const
{
	return std::any_of(SlidingSpans.begin(), SlidingSpans.end(), [&Span](const std::pair<float, float>& Other)
	{
		return lcMin(Span.second, Other.second) - lcMax(Span.first, Other.first) > lcPiecePlacement::OccupiedTolerance;
	});
}

const lcConnectionOccupancy& lcPiecePlacement::GetOccupancy(lcConnectionEndpoint& Point,
	const std::vector<lcConnectionEndpoint>& Endpoints, bool Sorted, float Reach)
{
	if (!Point.Occupied)
	{
		const float X = Point.Connection.Position.x;
		const float Range = Point.Connection.Reach + Reach + OccupiedTolerance;
		lcConnectionOccupancy& Occupied = Point.Occupied.emplace();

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

std::optional<size_t> lcPiecePlacement::GetSnapContactCount(std::vector<lcConnectionEndpoint>& MovingEndpoints,
	std::vector<lcConnectionEndpoint>& StationaryEndpoints, const lcMatrix44& MovingToSnapped, float StationaryReach, bool CountContacts)
{
	std::unordered_set<size_t> MatchedTargets;

	for (lcConnectionEndpoint& Moving : MovingEndpoints)
	{
		lcConnectionPoint Proposed = Moving.Connection;
		Proposed.Transform(MovingToSnapped);

		const float X = Proposed.Position.x;
		const float Range = Proposed.Reach + StationaryReach + OccupiedTolerance;
		bool Matched = false;

		for (auto Target = FindEndpointByX(StationaryEndpoints, X - Range);
			Target != StationaryEndpoints.cend() && Target->Connection.Position.x <= X + Range; ++Target)
		{
			const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Target->Connection, true, std::nullopt);
			if (!Correction)
				continue;

			const size_t TargetIndex = static_cast<size_t>(Target - StationaryEndpoints.cbegin());
			lcConnectionEndpoint& Stationary = StationaryEndpoints[TargetIndex];

			const lcConnectionOccupancy& MovingOccupancy = GetOccupancy(Moving, MovingEndpoints, false, 0.0f);
			const lcConnectionOccupancy& StationaryOccupancy = GetOccupancy(Stationary, StationaryEndpoints, true, StationaryReach);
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

bool lcPiecePlacement::HasConnectionPlacementContext(const lcModel& Model, const lcPieceData* InsertData) const
{
	return mConnectionState.Model == &Model && mConnectionState.Step == Model.GetCurrentStep() && mConnectionState.InsertData == InsertData &&
		mConnectionState.HistoryRevision == Model.GetCurrentHistoryHeadRevision();
}

std::unordered_map<const lcPieceData*, quint64> lcPiecePlacement::GetConnectionSourceRevisions(const lcModel& Model,
	const lcPieceData* InsertData)
{
	std::unordered_map<const lcPieceData*, quint64> Revisions;
	if (InsertData)
		Revisions.try_emplace(InsertData, InsertData->GetConnectionRevision());

	for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
		if (Piece->IsVisibleInEditor(Model.GetCurrentStep()))
		{
			const lcPieceData* PieceData = Piece->mPieceData.Get();
			Revisions.try_emplace(PieceData, PieceData->GetConnectionRevision());
		}

	return Revisions;
}

bool lcPiecePlacement::IsConnectionPlacementCurrent(const lcModel& Model, const lcPieceData* InsertData) const
{
	return HasConnectionPlacementContext(Model, InsertData) &&
		(mConnectionState.ConnectionsRevision == lcPieceData::GetConnectionsRevision() ||
		 mConnectionState.SourceRevisions == GetConnectionSourceRevisions(Model, InsertData));
}

void lcPiecePlacement::RefreshConnectionPlacement(const lcModel& Model, const lcPieceData* InsertData)
{
	const quint64 ConnectionsRevision = lcPieceData::GetConnectionsRevision();
	const bool SameContext = HasConnectionPlacementContext(Model, InsertData);

	if (SameContext && mConnectionState.ConnectionsRevision == ConnectionsRevision)
		return;

	std::unordered_map<const lcPieceData*, quint64> SourceRevisions = GetConnectionSourceRevisions(Model, InsertData);

	if (SameContext && mConnectionState.SourceRevisions == SourceRevisions)
	{
		mConnectionState.ConnectionsRevision = ConnectionsRevision;
		return;
	}

	using EndpointId = lcConnectionEndpointId;
	std::optional<EndpointId> RetainedTarget;

	if (SameContext && mConnectionState.Pair && mConnectionState.MovingConnection && mConnectionState.Pair->second < mConnectionState.Stationary.size())
	{
		const EndpointId Target = mConnectionState.Stationary[mConnectionState.Pair->second].GetId();
		auto IsSourceUnchanged = [&](const EndpointId& Endpoint)
		{
			const auto Previous = mConnectionState.SourceRevisions.find(Endpoint.PieceData);
			const auto Current = SourceRevisions.find(Endpoint.PieceData);
			return Previous != mConnectionState.SourceRevisions.end() && Current != SourceRevisions.end() && Previous->second == Current->second;
		};
		if (IsSourceUnchanged(Target) && IsSourceUnchanged(*mConnectionState.MovingConnection))
			RetainedTarget = Target;
	}

	if (!SameContext)
		mConnectionState = lcConnectionDragState();

	mConnectionState.Model = &Model;
	mConnectionState.Step = Model.GetCurrentStep();
	mConnectionState.InsertData = InsertData;
	mConnectionState.HistoryRevision = Model.GetCurrentHistoryHeadRevision();
	mConnectionState.ConnectionsRevision = ConnectionsRevision;
	mConnectionState.SourceRevisions = std::move(SourceRevisions);
	mConnectionState.Pair.reset();
	mConnectionState.Stationary.clear();
	mConnectionState.StationaryReach = 0.0f;

	for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
		if (Piece->IsVisibleInEditor(Model.GetCurrentStep()) && (InsertData || !Piece->IsSelected()))
			AddConnectionEndpoints(mConnectionState.Stationary, Piece.get(), Piece->mPieceData.Get(), Piece->mModelWorld);

	for (const lcConnectionEndpoint& Stationary : mConnectionState.Stationary)
		mConnectionState.StationaryReach = lcMax(mConnectionState.StationaryReach, Stationary.Connection.Reach);

	std::stable_sort(mConnectionState.Stationary.begin(), mConnectionState.Stationary.end(), [](const lcConnectionEndpoint& A,
		const lcConnectionEndpoint& B)
	{
		return A.Connection.Position.x < B.Connection.Position.x;
	});

	if (RetainedTarget)
	{
		std::vector<lcConnectionEndpoint> Moving = GetMovingConnectionEndpoints(Model, InsertData, mConnectionState.SnappedTransform);
		const auto MovingMatch = std::find_if(Moving.cbegin(), Moving.cend(), [&](const lcConnectionEndpoint& Endpoint)
		{
			return Endpoint.GetId() == *mConnectionState.MovingConnection;
		});
		const auto TargetMatch = std::find_if(mConnectionState.Stationary.cbegin(), mConnectionState.Stationary.cend(), [&](const lcConnectionEndpoint& Endpoint)
		{
			return Endpoint.GetId() == *RetainedTarget;
		});

		if (MovingMatch != Moving.cend() && TargetMatch != mConnectionState.Stationary.cend())
		{
			mConnectionState.Pair = std::make_pair(static_cast<size_t>(MovingMatch - Moving.cbegin()), static_cast<size_t>(TargetMatch - mConnectionState.Stationary.cbegin()));
			const lcConnectionPoint& MovingPoint = Moving[mConnectionState.Pair->first].Connection;
			const lcConnectionPoint& TargetPoint = mConnectionState.Stationary[mConnectionState.Pair->second].Connection;
			if (GetSnapCorrection(MovingPoint, TargetPoint, true, std::nullopt).has_value() &&
				GetSnapContactCount(Moving, mConnectionState.Stationary, lcMatrix44Identity(), mConnectionState.StationaryReach, false).has_value())
				return;

			mConnectionState.Pair.reset();
		}
	}

	mConnectionState.MovingConnection.reset();
	mConnectionState.TurnAngle = 0.0f;
	mConnectionState.IsClipSnap = false;
	mConnectionState.ReleaseRadius = lcConnectionDragState::DefaultReleaseRadius;
}

std::optional<lcMatrix44> lcPiecePlacement::GetConnectionSnapTransform(const lcModel& Model, const lcMatrix44& MovingToProposed,
	const lcMatrix44& ProposedTransform, const lcConnectionSnapContext& Context, const lcPlacementPieceInfo* InsertPiece)
{
	if (Context.LogicalViewportSize.x <= 0.0f || Context.LogicalViewportSize.y <= 0.0f)
		return std::nullopt;

	const lcPieceData* InsertData = InsertPiece ? InsertPiece->PieceData : nullptr;
	const lcMatrix44 InsertTransform = InsertPiece ? InsertPiece->Transform : lcMatrix44Identity();
	RefreshConnectionPlacement(Model, InsertData);
	std::vector<lcConnectionEndpoint> Moving = GetMovingConnectionEndpoints(Model, InsertData, InsertTransform);

	if (Moving.empty())
	{
		mConnectionState.Pair.reset();
		mConnectionState.MovingConnection.reset();
		return std::nullopt;
	}

	const std::optional<lcMatrix44> Correction = FindSnap(Moving, MovingToProposed, Context);
	if (mConnectionState.Pair && mConnectionState.Pair->first < Moving.size())
		mConnectionState.MovingConnection = Moving[mConnectionState.Pair->first].GetId();
	else
	{
		mConnectionState.Pair.reset();
		mConnectionState.MovingConnection.reset();
	}

	if (Correction)
		StoreSnappedTransform(ProposedTransform, *Correction);

	return Correction;
}

std::optional<lcPiecePlacementResult> lcPiecePlacement::TryConnectionPlacement(const lcMatrix44& ProposedTransform, const lcPiece* SurfacePiece, bool HasSurfaceHit, const std::optional<lcStudTurnContext>& Turn, const lcObjectRayTest& ObjectRayTest)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	const int ColorIndex = Drag ? Drag->Options.ColorIndex : mInsertOptions.ColorIndex;
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);

	// The matcher reprojects the grip of a turned snap before checking its release radius.
	if (mConnectionState.TurnAngle == 0.0f)
		RetainConnectionPlacement(MovingPiece ? nullptr : PieceData);

	const std::optional<std::pair<size_t, size_t>> PreviousPair = mConnectionState.Pair;
	const float PreviousTurn = mConnectionState.TurnAngle;
	const lcMatrix44 MovingToProposed = MovingPiece ? lcMul(lcMatrix44AffineInverse(MovingPiece->mModelWorld), ProposedTransform) : lcMatrix44Identity();
	std::optional<lcConnectionSnapRay> SnapRay;
	const lcVector3 ProposedGrab = ProposedTransform.GetTranslation() - (MovingPiece ? GrabOffset : lcVector3(0, 0, 0));
	const lcPiece* HitPiece = static_cast<const lcPiece*>(ObjectRayTest.ObjectSection.Object);
	SnapRay = lcConnectionSnapRay{ ObjectRayTest.Start, ObjectRayTest.End, ProposedGrab, ObjectRayTest.Distance, HitPiece, !MovingPiece && !HasSurfaceHit };

	const float DeviceScale = mView->GetUIScale();
	const lcMatrix44 ModelToClip = lcMul(lcMul(mView->GetActiveSubmodelTransform(), mView->GetWorldViewMatrix()), mView->GetProjectionMatrix());
	const lcVector2 LogicalViewportSize(mView->GetWidth() / DeviceScale, mView->GetHeight() / DeviceScale);
	lcConnectionSnapContext Context
	{
		ModelToClip,
		LogicalViewportSize,
		GetViewDirection(),
		SurfacePiece,
		HasSurfaceHit,
		Turn,
		GetCursor(),
		SnapRay
	};

	if (MovingPiece)
		Context.RayAtPoint = [this](const lcVector3& Point) { return GetRayAtPoint(Point); };

	const lcPlacementPieceInfo ProposedInsert { PieceData, ProposedTransform, ColorIndex };
	const std::optional<lcMatrix44> Correction = GetConnectionSnapTransform(ActiveModel, MovingToProposed, ProposedTransform, Context, MovingPiece ? nullptr : &ProposedInsert);

	if (!Correction)
		return std::nullopt;

	mConnectionState.ProposalRotation = lcMatrix33(ProposedTransform);

	if (mConnectionState.TurnAngle == 0.0f && (mConnectionState.IsClipSnap || mConnectionState.Pair != PreviousPair || PreviousTurn != 0.0f))
	{
		const lcVector2 Cursor = GetCursor();
		mConnectionState.ReleaseCenter = lcVector2(Cursor.x + mConnectionState.ScreenCorrection.x, Cursor.y + mConnectionState.ScreenCorrection.y);
	}

	return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, mConnectionState.SnappedTransform, ColorIndex }, lcPlacementApplicationMode::Connection);
}

std::optional<lcStudMatingFace> lcPiecePlacement::FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition,
	const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds)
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

lcMatrix44 lcPiecePlacement::GetStudMatingTransform(const lcStudMatingFace& Face, const lcMatrix44& SurfaceTransform,
	const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcConnections& MovingConnections)
{
	const lcStudType MovingType = Face.IsTop ? lcStudType::Female : lcStudType::Male;
	const float MatingOffset = GetStudMatingOffset(MovingConnections, MovingType, SnapRotation, lcVector3(SurfaceTransform[2]), PlacementOffset);
	const lcVector3 LocalGrabOffset = lcMul30(GrabOffset, lcMatrix44AffineInverse(SurfaceTransform));

	// Project anchors at mating depth even when the ray hits the top of a raised stud.
	const lcVector3 Position(Face.Point.x + LocalGrabOffset.x, Face.Point.y + LocalGrabOffset.y, Face.PlaneZ + MatingOffset);
	return lcMatrix44(SnapRotation, lcMul31(Position, SurfaceTransform));
}

float lcPiecePlacement::GetStudMatingOffset(const lcConnections& Connections, lcStudType Type, const lcMatrix33& Rotation,
	const lcVector3& SurfaceAxis, float PlacementOffset)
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

std::optional<lcPiecePlacementResult> lcPiecePlacement::TryStudPlacementOnFace(const lcStudMatingFace& MatingFace, const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest)
{
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);
	const lcMatrix44& SurfaceTransform = ObjectRayTest.PieceRayTest.Transform;
	const lcPiece* MousePiece = static_cast<const lcPiece*>(ObjectRayTest.ObjectSection.Object);
	const lcMatrix33 NoRotation = lcMatrix33Identity();
	const lcMatrix33 GrabRotation = MovingPiece ? GetStudAxisRotation(PlacementRotation, lcVector3(SurfaceTransform[2])) : NoRotation;
	const lcVector3 FacePoint = lcMul31(lcVector3(0, 0, MatingFace.PlaneZ), SurfaceTransform);
	const lcVector3 FaceDirection = lcNormalize(lcVector3(SurfaceTransform[2]));
	const lcStudType TargetType = MatingFace.IsTop ? lcStudType::Male : lcStudType::Female;

	auto TryMatingPose = [&](const lcMatrix33& Rotation)
	{
		const lcMatrix33 SnapRotation = lcMul(PlacementRotation, Rotation);

		if (MovingPiece && mConnectionState.Pair && !lcMatrix33Similar(mConnectionState.ProposalRotation, SnapRotation))
			mConnectionState.Pair.reset();

		const lcVector3 RotatedGrabOffset = MovingPiece ? lcMul(GrabOffset, Rotation) : lcVector3(0, 0, 0);
		const lcMatrix44 ProposedTransform = GetStudMatingTransform(MatingFace, SurfaceTransform, SnapRotation, RotatedGrabOffset, PlacementOffset, PieceData->GetConnections());
		std::optional<lcStudTurnContext> Turn;
		if (MovingPiece)
			Turn = lcStudTurnContext{ ProposedTransform.GetTranslation() - RotatedGrabOffset, FacePoint, FaceDirection, TargetType };

		return TryConnectionPlacement(ProposedTransform, MousePiece, true, Turn, ObjectRayTest);
	};

	const bool CanTryTilt = MovingPiece && !lcIsZero(GrabRotation[2] - NoRotation[2]);
	const bool RetainedTilt = CanTryTilt && mConnectionState.Pair &&
		lcMatrix33Similar(mConnectionState.ProposalRotation, lcMul(PlacementRotation, GrabRotation)) &&
		!lcMatrix33Similar(mConnectionState.ProposalRotation, PlacementRotation);
	const std::optional<lcPiecePlacementResult> Snap = TryMatingPose(RetainedTilt ? GrabRotation : NoRotation);
	if (Snap || !CanTryTilt)
		return Snap;

	return TryMatingPose(RetainedTilt ? NoRotation : GrabRotation);
}

std::optional<lcPiecePlacementResult> lcPiecePlacement::GetSurfacePlacement(const lcObjectRayTest& ObjectRayTest)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	const lcPiecePlacementOptions& Options = Drag ? Drag->Options : mInsertOptions;
	const int ColorIndex = Options.ColorIndex;
	const bool AllowConnectionSnap = Options.AllowConnectionSnap;
	const bool RelativeTransform = Options.RelativeTransform;
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcMatrix44 StartTransform = Drag ? Drag->StartTransform : lcMatrix44Identity();
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);
	const lcMatrix33 StartRotation = MovingPiece ? lcMatrix33(StartTransform) : lcMatrix33Identity();
	const lcBoundingBox& BoundingBox = MovingPiece ? MovingPiece->GetBoundingBox() : PieceData->GetBoundingBox();

	const lcMatrix44& SurfaceTransform = ObjectRayTest.PieceRayTest.Transform;
	const lcVector3& Face = ObjectRayTest.PieceRayTest.Plane;
	const lcPieceData* SurfacePieceData = ObjectRayTest.PieceRayTest.PieceData;
	const lcConnections* SurfaceConnections = SurfacePieceData && !SurfacePieceData->GetConnections().empty() ?
		&SurfacePieceData->GetConnections() : nullptr;
	const lcPiece* MousePiece = static_cast<const lcPiece*>(ObjectRayTest.ObjectSection.Object);
	lcVector3 Position = Face;
	int FaceAxis = 2;
	float FaceSign = Face.z;

	if (Face.x != 0.0f)
	{
		FaceAxis = 0;
		FaceSign = Face.x;
	}
	else if (Face.y != 0.0f)
	{
		FaceAxis = 1;
		FaceSign = Face.y;
	}

	std::optional<lcStudMatingFace> MatingFace;
	bool HasVerticalStuds = false;
	const lcMatrix44 ModelToSurface = lcMatrix44AffineInverse(SurfaceTransform);

	if (AllowConnectionSnap && SurfaceConnections)
	{
		const lcVector3 RayDirection = lcNormalize(ObjectRayTest.End - ObjectRayTest.Start);
		const lcVector3 HitPoint = ObjectRayTest.Start + RayDirection * ObjectRayTest.Distance;
		Position = lcMul31(HitPoint, ModelToSurface);
		const lcVector3 LocalRayDirection = lcMul30(RayDirection, ModelToSurface);
		const lcBoundingBox& SurfaceBounds = SurfacePieceData->GetBoundingBox();

		MatingFace = FindStudMatingFace(*SurfaceConnections, Position, LocalRayDirection, ObjectRayTest.Distance, SurfaceBounds, HasVerticalStuds);
		if (MatingFace)
		{
			FaceAxis = 2;
			FaceSign = MatingFace->IsTop ? 1.0f : -1.0f;
			Position = MatingFace->Point;
			Position.z = MatingFace->IsTop ? SurfaceBounds.Max.z : SurfaceBounds.Min.z;
		}
		else if (HasVerticalStuds)
		{
			// Follow the pointer horizontally along a side while keeping the parts level.
			Position[FaceAxis] = Face[FaceAxis];
			if (FaceAxis != 2)
				Position.z = Face.z;
		}
		else
			Position = Face;
	}

	const lcMatrix33 PlacementRotation = MovingPiece ? StartRotation : lcMatrix33(SurfaceTransform);

	float PlacementOffset = FaceSign > 0.0f ? fabsf(BoundingBox.Min[FaceAxis]) : (FaceSign < 0.0f ? -fabsf(BoundingBox.Max[FaceAxis]) : 0.0f);

	if (HasVerticalStuds && FaceSign != 0.0f)
	{
		// Measure the moving part's extent along the contact normal in its proposed orientation.
		const lcVector3 SurfaceAxis(SurfaceTransform[FaceAxis]);
		PlacementOffset = 0.0f;

		for (int AxisIndex = 0; AxisIndex < 3; AxisIndex++)
		{
			const float Component = lcDot(PlacementRotation[AxisIndex], SurfaceAxis);
			const float NearBound = FaceSign * Component >= 0.0f ? BoundingBox.Min[AxisIndex] : BoundingBox.Max[AxisIndex];
			PlacementOffset -= Component * NearBound;
		}
	}

	Position[FaceAxis] += PlacementOffset;

	const lcVector3 LocalGrabOffset = MovingPiece && AllowConnectionSnap ? lcMul30(GrabOffset, ModelToSurface) : lcVector3(0, 0, 0);
	if (HasVerticalStuds)
	{
		// The contact face controls the depth. The grab offset controls motion along it.
		for (int Axis = 0; Axis < 2; Axis++)
			if (Axis != FaceAxis)
				Position[Axis] += LocalGrabOffset[Axis];
	}

	if (MatingFace)
	{
		std::optional<lcPiecePlacementResult> Snap = TryStudPlacementOnFace(*MatingFace, PlacementRotation, PlacementOffset, ObjectRayTest);
		if (Snap)
			return Snap;
	}
	if (AllowConnectionSnap)
	{
		lcVector3 ProposedPosition = Position;
		if (!HasVerticalStuds)
		{
			const lcVector3 RayDirection = lcNormalize(ObjectRayTest.End - ObjectRayTest.Start);
			const lcVector3 HitPoint = ObjectRayTest.Start + RayDirection * ObjectRayTest.Distance;
			ProposedPosition = lcMul31(HitPoint, ModelToSurface) + LocalGrabOffset;
			ProposedPosition[FaceAxis] = Position[FaceAxis];

			// Keep the grab point in the ordinary placement too, with the existing contact height.
			if (MovingPiece)
			{
				Position.x = ProposedPosition.x;
				Position.y = ProposedPosition.y;
			}
		}

		std::optional<lcPiecePlacementResult> Snap = TryConnectionPlacement(lcMatrix44(PlacementRotation, lcMul31(ProposedPosition, SurfaceTransform)), MatingFace ? nullptr : MousePiece, true, std::nullopt, ObjectRayTest);
		if (Snap)
			return Snap;
	}

	const float ContactCoordinate = Position[FaceAxis];

	if (RelativeTransform)
		Position = lcMul31(ActiveModel.SnapPosition(Position), SurfaceTransform);
	else
		Position = ActiveModel.SnapPosition(lcMul31(Position, SurfaceTransform));

	const bool UsePlacementTransform = HasVerticalStuds && FaceSign != 0.0f;
	if (UsePlacementTransform)
	{
		// Grid rounding can change the depth on a tilted face. Keep it on the contact plane.
		lcVector3 LocalPosition = lcMul31(Position, ModelToSurface);
		LocalPosition[FaceAxis] = ContactCoordinate;
		if (FaceAxis != 2)
			LocalPosition.z = Face.z;

		Position = lcMul31(LocalPosition, SurfaceTransform);
	}

	const lcMatrix44 WorldMatrix(PlacementRotation, Position);

	const lcPlacementApplicationMode ApplicationMode = UsePlacementTransform ? lcPlacementApplicationMode::PlacementTransform : lcPlacementApplicationMode::Grid;
	return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, WorldMatrix, ColorIndex }, ApplicationMode);
}

std::optional<lcPiecePlacementResult> lcPiecePlacement::GetPlacementWithoutHit(const lcObjectRayTest& ObjectRayTest)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	const lcPiecePlacementOptions& Options = Drag ? Drag->Options : mInsertOptions;
	const int ColorIndex = Options.ColorIndex;
	const bool AllowConnectionSnap = Options.AllowConnectionSnap;
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcMatrix44 StartTransform = Drag ? Drag->StartTransform : lcMatrix44Identity();
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);
	const lcMatrix33 StartRotation = MovingPiece ? lcMatrix33(StartTransform) : lcMatrix33Identity();
	const lcBoundingBox& BoundingBox = MovingPiece ? MovingPiece->GetBoundingBox() : PieceData->GetBoundingBox();

	const bool RetainedInsert = !MovingPiece && RetainConnectionPlacement(PieceData);
	if (RetainedInsert && !mConnectionState.IsClipSnap)
		return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, mConnectionState.SnappedTransform, ColorIndex }, lcPlacementApplicationMode::Connection);

	const std::vector<lcConnection>& Connections = PieceData->GetConnections();
	if (!MovingPiece && std::any_of(Connections.begin(), Connections.end(), [](const lcConnection& Connection)
	{
		return Connection.CanSnapToRay();
	}))
	{
		const lcMatrix44 Proposed(StartRotation, ObjectRayTest.Start);
		std::optional<lcPiecePlacementResult> Snap = TryConnectionPlacement(Proposed, nullptr, false, std::nullopt, ObjectRayTest);
		if (Snap)
			return Snap;
	}

	if (RetainedInsert && mConnectionState.Pair)
		return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, mConnectionState.SnappedTransform, ColorIndex }, lcPlacementApplicationMode::Connection);

	const std::array<lcVector3, 2> ClickPoints = { ObjectRayTest.Start, ObjectRayTest.End };

	if (MovingPiece && AllowConnectionSnap)
	{
		// Keep the mating depth across a face edge while the pointer remains in the release radius.
		const bool Retained = RetainConnectionPlacement(nullptr) && lcMatrix33Similar(lcMatrix33(mConnectionState.SnappedTransform), StartRotation);
		const lcVector3 GrabStart = (Retained ? mConnectionState.SnappedTransform : StartTransform).GetTranslation() - GrabOffset;
		const lcVector3 DragNormal = Retained ? mConnectionState.Stationary[mConnectionState.Pair->second].Connection.Direction : lcVector3(0, 0, 1);
		const lcVector3 ViewDirection = GetViewDirection();
		lcVector3 ProposedPosition;

		if (!lcLineSegmentPlaneIntersection(&ProposedPosition, ClickPoints[0], ClickPoints[1], lcVector4(DragNormal, -lcDot(DragNormal, GrabStart))) &&
			!lcLineSegmentPlaneIntersection(&ProposedPosition, ClickPoints[0], ClickPoints[1], lcVector4(ViewDirection, -lcDot(ViewDirection, GrabStart))))
		{
			ProposedPosition = GetFallbackPosition();
		}

		std::optional<lcPiecePlacementResult> Snap = TryConnectionPlacement(lcMatrix44(StartRotation, ProposedPosition + GrabOffset), nullptr, false, std::nullopt, ObjectRayTest);
		if (Snap)
			return Snap;

		mConnectionState.Pair.reset();
	}

	lcVector3 Intersection;
	const lcVector3 PlacementGrabOffset = MovingPiece && AllowConnectionSnap ? GrabOffset : lcVector3(0, 0, 0);

	if (lcLineSegmentPlaneIntersection(&Intersection, ClickPoints[0], ClickPoints[1], lcVector4(0, 0, 1, BoundingBox.Min.z)))
	{
		Intersection.x += PlacementGrabOffset.x;
		Intersection.y += PlacementGrabOffset.y;
		Intersection = ActiveModel.SnapPosition(Intersection);
		return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, lcMatrix44(StartRotation, Intersection), ColorIndex }, lcPlacementApplicationMode::Grid);
	}

	lcVector3 Position;

	if (!ActiveModel.GetFocusPosition(Position))
		Position = ActiveModel.GetSelectionOrModelCenter();

	lcVector3 FrontVector = GetViewDirection();

	if (lcLineSegmentPlaneIntersection(&Intersection, ClickPoints[0], ClickPoints[1], lcVector4(FrontVector, -lcDot(FrontVector, Position))))
	{
		const lcVector3 PlaneNormal = lcNormalize(FrontVector);
		Intersection += PlacementGrabOffset - lcDot(PlacementGrabOffset, PlaneNormal) * PlaneNormal;
		Intersection = ActiveModel.SnapPosition(Intersection);
		return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, lcMatrix44(StartRotation, Intersection), ColorIndex }, lcPlacementApplicationMode::Grid);
	}

	const lcVector3 FallbackPosition = GetFallbackPosition();

	return lcPiecePlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, lcMatrix44(StartRotation, FallbackPosition + PlacementGrabOffset), ColorIndex }, lcPlacementApplicationMode::Grid);
}

bool lcPiecePlacement::IsStudTurnTarget(const lcConnectionEndpoint& Target, const lcConnectionSnapContext& Context)
{
	if (!Context.Turn || Target.Piece != Context.SurfacePiece)
		return false;

	const lcStudTurnContext& Turn = *Context.Turn;
	return Target.Connection.Type == Turn.TargetType && AreStudDirectionsAligned(Target.Connection.Direction, Turn.FaceDirection) &&
		fabsf(lcDot(Target.Connection.Position - Turn.FacePoint, Turn.FaceDirection)) <= OccupiedTolerance;
}

lcMatrix44 lcPiecePlacement::GetStudTurnCorrection(const lcVector3& MovingAnchor, const lcConnectionPoint& Target, float Angle)
{
	const lcMatrix33 Rotation = lcMatrix33FromAxisAngle(Target.Direction, Angle);
	return lcMatrix44(Rotation, Target.Position - lcMul(MovingAnchor, Rotation));
}

std::vector<float> lcPiecePlacement::GetStudTurnAngles(const std::vector<lcConnectionEndpoint>& MovingEndpoints, const std::vector<lcConnectionEndpoint>& StationaryEndpoints, const StudSnapAnchor& Anchor, const lcMatrix44& MovingToProposed)
{
	const lcConnectionEndpoint& MovingAnchor = MovingEndpoints[Anchor.Pair.first];
	const lcConnectionEndpoint& TargetAnchor = StationaryEndpoints[Anchor.Pair.second];
	const lcVector3 Axis = lcNormalize(TargetAnchor.Connection.Direction);
	std::vector<float> Angles;

	for (const lcConnectionEndpoint& Moving : MovingEndpoints)
	{
		if (Moving.Piece != MovingAnchor.Piece || Moving.Connection.Type != MovingAnchor.Connection.Type)
			continue;

		const lcVector3 MovingOffset = lcMul30(Moving.Connection.Position - MovingAnchor.Connection.Position, MovingToProposed);
		const float Distance = MovingOffset.Length();
		if (Distance <= OccupiedTolerance || Distance > lcPlacementStudTurnNeighborDistance + OccupiedTolerance || fabsf(lcDot(MovingOffset, Axis)) > OccupiedTolerance)
			continue;

		if (!AreStudDirectionsAligned(lcMul30(Moving.Connection.Direction, MovingToProposed), Axis))
			continue;

		const float X = TargetAnchor.Connection.Position.x;
		const float Range = Distance + OccupiedTolerance;
		for (auto Target = FindEndpointByX(StationaryEndpoints, X - Range); Target != StationaryEndpoints.cend() && Target->Connection.Position.x <= X + Range; ++Target)
		{
			if (Target->Piece != TargetAnchor.Piece || Target->Connection.Type != TargetAnchor.Connection.Type)
				continue;

			const lcVector3 TargetOffset = Target->Connection.Position - TargetAnchor.Connection.Position;
			if (fabsf(lcDot(TargetOffset, Axis)) > OccupiedTolerance || fabsf(TargetOffset.Length() - Distance) > OccupiedTolerance ||
				!AreStudDirectionsAligned(Target->Connection.Direction, Axis))
				continue;

			const float Angle = atan2f(lcDot(Axis, lcCross(MovingOffset, TargetOffset)), lcDot(MovingOffset, TargetOffset));
			if (fabsf(Angle) <= StudTurnTolerance || fabsf(Angle) > lcPlacementMaxStudTurn + StudTurnTolerance)
				continue;

			if (std::none_of(Angles.begin(), Angles.end(), [Angle](float Other) { return fabsf(Angle - Other) < StudTurnTolerance; }))
				Angles.push_back(Angle);
		}
	}

	return Angles;
}

std::optional<lcPiecePlacement::StudSnapCandidate> lcPiecePlacement::FindStudSnapWithTurn(std::vector<lcConnectionEndpoint>& MovingEndpoints, std::vector<lcConnectionEndpoint>& StationaryEndpoints, const std::vector<StudSnapAnchor>& Anchors, const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, const lcVector2& GrabScreen, float StationaryReach, const std::optional<lcMatrix44>& UnturnedCorrection)
{
	std::optional<StudSnapCandidate> BestTurn;
	size_t BestCount = 1;
	constexpr float GrabLimitSquared = lcPlacementStudTurnGrabScreenLimit * lcPlacementStudTurnGrabScreenLimit;

	auto CountContacts = [&](const lcMatrix44& Correction)
	{
		return GetSnapContactCount(MovingEndpoints, StationaryEndpoints, lcMul(MovingToProposed, Correction), StationaryReach, true).value_or(0);
	};

	for (size_t Index = 0; Index < Anchors.size(); Index++)
	{
		const StudSnapAnchor& Anchor = Anchors[Index];
		const lcConnectionPoint& Target = StationaryEndpoints[Anchor.Pair.second].Connection;
		for (float Angle : GetStudTurnAngles(MovingEndpoints, StationaryEndpoints, Anchor, MovingToProposed))
		{
			const lcMatrix44 Correction = GetStudTurnCorrection(Anchor.ProposedPosition, Target, Angle);
			lcVector2 SnappedGrabScreen;
			const std::optional<float> GrabDistance = GetStudGrabScreenDistanceSquared(Correction, Context, GrabScreen, SnappedGrabScreen);
			if (!GrabDistance || *GrabDistance > GrabLimitSquared)
				continue;

			const size_t Count = CountContacts(Correction);

			if (Count < 2 || Count < BestCount)
				continue;

			if (BestTurn && Count == BestCount && (*GrabDistance > BestTurn->GrabDistanceSquared ||
				(*GrabDistance == BestTurn->GrabDistanceSquared && fabsf(Angle) >= fabsf(BestTurn->Angle))))
				continue;

			BestCount = Count;
			BestTurn = StudSnapCandidate{ Index, Correction, Angle, SnappedGrabScreen, *GrabDistance };
		}
	}

	if (!BestTurn || (UnturnedCorrection && CountContacts(*UnturnedCorrection) >= BestCount))
		return std::nullopt;

	// On equal coverage, keep the original rotation.
	for (size_t Index = 0; Index < Anchors.size(); Index++)
	{
		const StudSnapAnchor& Anchor = Anchors[Index];
		const lcVector3 Position = StationaryEndpoints[Anchor.Pair.second].Connection.Position;
		const lcMatrix44 Correction = lcMatrix44Translation(Position - Anchor.ProposedPosition);
		lcVector2 SnappedGrabScreen;
		const std::optional<float> GrabDistance = GetStudGrabScreenDistanceSquared(Correction, Context, GrabScreen, SnappedGrabScreen);
		if (!GrabDistance || *GrabDistance > GrabLimitSquared)
			continue;

		const size_t Count = CountContacts(Correction);
		if (Count > BestCount || (Count == BestCount && BestTurn->Angle != 0.0f))
		{
			BestCount = Count;
			BestTurn = StudSnapCandidate{ Index, Correction, 0.0f, SnappedGrabScreen, *GrabDistance };
		}
	}

	return BestTurn;
}

std::optional<lcVector2> lcPiecePlacement::ProjectEndpoint(const lcConnectionSnapContext& Context, const lcVector3& Position)
{
	const lcVector4 Clip = lcMul4(lcVector4(Position, 1.0f), Context.ModelToClip);

	if (!(Clip.w > LC_EPSILON && fabsf(Clip.z) <= Clip.w))
		return std::nullopt;

	return lcVector2((Clip.x / Clip.w + 1.0f) * Context.LogicalViewportSize.x * 0.5f, (Clip.y / Clip.w + 1.0f) * Context.LogicalViewportSize.y * 0.5f);
}

std::optional<float> lcPiecePlacement::GetStudGrabScreenDistanceSquared(const lcMatrix44& Correction, const lcConnectionSnapContext& Context, const lcVector2& GrabScreen, lcVector2& SnappedGrabScreen)
{
	const lcVector3& GrabPoint = Context.Turn->GrabPoint;
	const lcVector3 SnappedGrab = lcMul31(GrabPoint, Correction);
	if (lcLengthSquared(SnappedGrab - GrabPoint) > WorldLimit * WorldLimit)
		return std::nullopt;

	const std::optional<lcVector2> SnappedScreen = ProjectEndpoint(Context, SnappedGrab);
	if (!SnappedScreen)
		return std::nullopt;

	SnappedGrabScreen = *SnappedScreen;
	const float X = SnappedGrabScreen.x - GrabScreen.x;
	const float Y = SnappedGrabScreen.y - GrabScreen.y;
	return X * X + Y * Y;
}

std::optional<float> lcPiecePlacement::GetPairScreenDistanceSquared(const lcConnectionPoint& Proposed, const lcConnectionEndpoint& Target, const SnapCorrection& Correction, const lcConnectionSnapContext& Context, bool Retained, lcVector2& ScreenCorrection)
{
	const lcVector3 Difference = Correction.SeatedAnchor - Correction.ProposedAnchor;
	const float WorldDistanceSquared = lcLengthSquared(Difference);
	const bool OnMatingPlane = fabsf(lcDot(Difference, Target.Connection.Direction)) <= OccupiedTolerance;
	// A ray hit establishes which surface is under the cursor. On that same
	// mating plane, cover the gaps between studs even when zoomed in.
	const bool StudPair = Proposed.Type != lcStudType::None && Target.Connection.Type != lcStudType::None;
	const bool HoveredPiece = Context.HasSurfaceHit && Target.Piece == Context.SurfacePiece;
	const bool OnHoveredFace = StudPair && HoveredPiece && OnMatingPlane &&
		WorldDistanceSquared <= 2.0f * lcPlacementHalfStudPitch * lcPlacementHalfStudPitch + OccupiedTolerance;

	// The ray disambiguates depth for the hovered piece. A studded face has
	// its own depth check so the tilt and release behavior stays consistent.
	const bool DepthValid = Retained && !Context.HasSurfaceHit ? OnMatingPlane :
		OnHoveredFace || (HoveredPiece && !StudPair) || fabsf(lcDot(Difference, Context.ViewDirection)) <= lcPlacementDepthLimit;

	if (WorldDistanceSquared > WorldLimit * WorldLimit || !DepthValid)
		return std::nullopt;

	const std::optional<lcVector2> TargetScreen = ProjectEndpoint(Context, Correction.SeatedAnchor);
	const std::optional<lcVector2> MovingScreen = ProjectEndpoint(Context, Correction.ProposedAnchor);

	if (!TargetScreen || !MovingScreen)
		return std::nullopt;

	const float X = TargetScreen->x - MovingScreen->x;
	const float Y = TargetScreen->y - MovingScreen->y;
	const float DistanceSquared = X * X + Y * Y;

	if (!Retained && !OnHoveredFace && DistanceSquared >= lcPlacementScreenLimit * lcPlacementScreenLimit)
		return std::nullopt;

	ScreenCorrection = lcVector2(X, Y);
	return DistanceSquared;
}


bool lcPiecePlacement::IsClipMateVisible(const lcConnectionEndpoint& Target, const lcVector3& Seat, const lcConnectionSnapRay& Ray)
{
	const float RayLength = lcLength(Ray.End - Ray.Start);
	if (RayLength <= LC_EPSILON)
		return false;

	const lcConnectionPoint& Point = Target.Connection;
	const lcPlacementClipPickingRay Pick(Point, Ray, RayLength);
	const float Scale = Point.Connection->Scale.z;
	if (const lcClipConnection* Clip = std::get_if<lcClipConnection>(&Point.Connection->Shape))
	{
		const float Length = Clip->Length * Scale;
		const std::optional<float> Depth = Pick.Intersect(Clip->Centered ? -Length * 0.5f : 0.0f, Length, Clip->Radius);
		return Depth && *Depth <= Pick.VisibleDepth;
	}

	const lcCylinderConnection* Bar = Point.Connection->GetClipBar();
	if (!Bar)
		return false;

	const float AxialSeat = lcDot(Seat - Point.Position, Point.Direction);
	float Start = Bar->Centered ? -Point.Reach : 0.0f;
	for (const lcCylinderConnection::Section& Section : Bar->Sections)
	{
		const float Length = Section.Length * Scale;
		if (Section.Profile == lcCylinderConnection::SectionProfile::Round && AxialSeat >= Start - OccupiedTolerance && AxialSeat <= Start + Length + OccupiedTolerance)
		{
			const std::optional<float> Depth = Pick.Intersect(Start, Length, Section.Radius);
			if (Depth && *Depth <= Pick.VisibleDepth)
				return true;
		}
		Start += Length;
	}

	return false;
}

bool lcPiecePlacement::RaySnapCandidate::IsAfter(bool OtherDirectHit, float OtherDepth) const
{
	if (DirectHit != OtherDirectHit)
		return OtherDirectHit;

	return Depth > OtherDepth;
}

bool lcPiecePlacement::RaySnapCandidate::NeedsMoreCorrection(float OtherDistanceSquared, const lcMatrix44& OtherTransform) const
{
	constexpr float TranslationPrecision = 0.001f;
	const float Translation = roundf(sqrtf(CorrectionDistanceSquared) / TranslationPrecision);
	const float OtherTranslation = roundf(sqrtf(OtherDistanceSquared) / TranslationPrecision);
	if (Translation != OtherTranslation)
		return Translation > OtherTranslation;

	// The trace of a rotation matrix decreases with its angle from identity.
	const float Trace = Transform[0].x + Transform[1].y + Transform[2].z;
	const float OtherTrace = OtherTransform[0].x + OtherTransform[1].y + OtherTransform[2].z;
	if (Trace != OtherTrace)
		return Trace < OtherTrace;

	return CorrectionDistanceSquared > OtherDistanceSquared;
}

std::optional<lcPiecePlacement::RaySnapCandidate> lcPiecePlacement::FindBoreSnap(std::vector<lcConnectionEndpoint>& MovingEndpoints, const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, lcConnectionDragState& DragState)
{
	if (!Context.PlacementRay)
		return std::nullopt;

	struct InsertCandidate
	{
		size_t Index;
		lcConnectionPoint Proposed;
		bool UniformShaft;
	};

	std::vector<InsertCandidate> Inserts;
	for (size_t Index = 0; Index < MovingEndpoints.size(); Index++)
	{
		lcConnectionPoint Proposed = MovingEndpoints[Index].Connection;
		const lcCylinderConnection* Insert = Proposed.Connection->GetBoreInsert();
		if (!Insert)
			continue;

		Proposed.Transform(MovingToProposed);
		const bool UniformShaft = Insert->Sections.size() == 1 && Insert->Caps == lcCylinderConnection::CylinderCaps::None;
		Inserts.push_back({ Index, Proposed, UniformShaft });
	}

	if (Inserts.empty())
		return std::nullopt;

	const lcConnectionSnapRay& Ray = *Context.PlacementRay;
	const float RayLength = lcLength(Ray.End - Ray.Start);
	if (RayLength <= LC_EPSILON)
		return std::nullopt;

	const lcVector3 RayDirection = (Ray.End - Ray.Start) / RayLength;
	const float VisibleDepth = lcMin(RayLength, Ray.HitDistance + OccupiedTolerance);
	float BestDistance = std::numeric_limits<float>::infinity();
	std::optional<RaySnapCandidate> Best;

	// Test the visible opening once per stationary bore before checking fit.
	for (size_t TargetIndex = 0; TargetIndex < DragState.Stationary.size(); TargetIndex++)
	{
		lcConnectionEndpoint& Target = DragState.Stationary[TargetIndex];
		const lcConnectionPoint& Bore = Target.Connection;
		const lcCylinderConnection* Cylinder = Bore.Connection->GetThroughBore();
		if (!Cylinder)
			continue;

		const float Approach = lcDot(Bore.Direction, RayDirection);
		if (fabsf(Approach) <= LC_EPSILON)
			continue;

		const float Length = Bore.Reach * (Cylinder->Centered ? 2.0f : 1.0f);
		const lcVector3 Start = Cylinder->Centered ? Bore.Position - Bore.Reach * Bore.Direction : Bore.Position;
		const bool FromStart = Approach > 0.0f;
		const lcVector3 Mouth = FromStart ? Start : Start + Length * Bore.Direction;
		const float Depth = lcDot(Mouth - Ray.Start, Bore.Direction) / Approach;
		if (Depth < 0.0f || Depth > VisibleDepth)
			continue;

		const std::optional<lcVector2> MouthScreen = ProjectEndpoint(Context, Mouth);
		if (!MouthScreen)
			continue;

		const float X = Context.Cursor.x - MouthScreen->x;
		const float Y = Context.Cursor.y - MouthScreen->y;
		const float Distance = X * X + Y * Y;
		// Allow screen-space tolerance for rays in empty space or on the rim plane.
		const float MouthRadius = FromStart ? Cylinder->Sections.front().Radius : Cylinder->Sections.back().Radius;
		const lcVector3 RayOffset = Mouth - (Ray.Start + Depth * RayDirection);
		const lcVector3 Across = lcCross(Bore.Direction, Bore.Transverse);
		const float RadialX = lcDot(RayOffset, Bore.Transverse) / Bore.Connection->Scale.x;
		const float RadialY = lcDot(RayOffset, Across) / Bore.Connection->Scale.y;
		const bool DirectHit = RadialX * RadialX + RadialY * RadialY <= MouthRadius * MouthRadius;
		const bool HitOffRim = Ray.HitPiece && (Target.Piece != Ray.HitPiece || fabsf(Depth - Ray.HitDistance) > OccupiedTolerance);
		if (!DirectHit && (Distance > lcPlacementScreenLimit * lcPlacementScreenLimit || HitOffRim))
			continue;

		if (Best && !Best->IsAfter(DirectHit, Depth) &&
			(Best->DirectHit != DirectHit || Best->Depth != Depth || Distance >= BestDistance))
			continue;

		for (const InsertCandidate& Insert : Inserts)
		{
			const lcConnectionPoint& Proposed = Insert.Proposed;
			const lcVector3 AimPoint = Insert.UniformShaft ? Start + 0.5f * Length * Bore.Direction : Mouth;
			const float AimDepth = lcDot(AimPoint - Ray.Start, RayDirection);
			const lcVector3 BaseShift = Ray.Start + AimDepth * RayDirection - Ray.ProposedGrab;
			lcVector3 Shift = BaseShift;
			if (!Insert.UniformShaft)
				Shift -= lcDot(Proposed.Position + Shift - AimPoint, Bore.Direction) * Bore.Direction;

			const lcMatrix44 ToBore = lcMatrix44Translation(Shift);
			lcConnectionPoint NearBore = Proposed;
			NearBore.Transform(ToBore);

			const std::optional<SnapCorrection> Correction = GetSnapCorrection(NearBore, Bore, false, std::nullopt);
			if (!Correction || lcLengthSquared(Correction->SeatedAnchor - Correction->ProposedAnchor) > WorldLimit * WorldLimit)
				continue;

			const float CorrectionDistanceSquared = lcLengthSquared(Shift - BaseShift + Correction->SeatedAnchor - Correction->ProposedAnchor);
			if ((Best && Best->Pair.second == TargetIndex && !Best->NeedsMoreCorrection(CorrectionDistanceSquared, Correction->Transform)) ||
				GetOccupancy(Target, DragState.Stationary, true, DragState.StationaryReach).Exclusive ||
				GetOccupancy(MovingEndpoints[Insert.Index], MovingEndpoints, false, 0.0f).Exclusive)
				continue;

			const lcMatrix44 Transform = lcMul(ToBore, Correction->Transform);
			if (!GetSnapContactCount(MovingEndpoints, DragState.Stationary, lcMul(MovingToProposed, Transform), DragState.StationaryReach, false))
				continue;

			BestDistance = Distance;
			Best = RaySnapCandidate{ Transform, std::make_pair(Insert.Index, TargetIndex), Depth, DirectHit, CorrectionDistanceSquared };
		}
	}

	return Best;
}

std::optional<lcPiecePlacement::RaySnapCandidate> lcPiecePlacement::FindClipSnap(std::vector<lcConnectionEndpoint>& MovingEndpoints, const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context, lcConnectionDragState& DragState)
{
	if (!Context.PlacementRay)
		return std::nullopt;

	using Endpoint = lcConnectionEndpoint;
	std::vector<size_t> MovingClips, MovingBars;
	for (size_t Index = 0; Index < MovingEndpoints.size(); Index++)
	{
		const lcConnection& Connection = *MovingEndpoints[Index].Connection.Connection;
		if (std::holds_alternative<lcClipConnection>(Connection.Shape))
			MovingClips.push_back(Index);
		else if (Connection.GetClipBar())
			MovingBars.push_back(Index);
	}

	if (MovingClips.empty() && MovingBars.empty())
		return std::nullopt;

	const lcConnectionSnapRay& Ray = *Context.PlacementRay;
	const float RayLength = lcLength(Ray.End - Ray.Start);
	if (RayLength <= LC_EPSILON)
		return std::nullopt;

	const lcVector3 RayDirection = (Ray.End - Ray.Start) / RayLength;
	const std::optional<std::pair<size_t, size_t>> Retained = DragState.IsClipSnap ? DragState.Pair : std::nullopt;
	std::optional<RaySnapCandidate> Best;

	for (size_t TargetIndex = 0; TargetIndex < DragState.Stationary.size(); TargetIndex++)
	{
		Endpoint& Target = DragState.Stationary[TargetIndex];
		const lcConnectionPoint& Point = Target.Connection;
		const lcConnection& Connection = *Point.Connection;
		const lcClipConnection* Clip = MovingBars.empty() ? nullptr : std::get_if<lcClipConnection>(&Connection.Shape);
		const lcCylinderConnection* Bar = MovingClips.empty() ? nullptr : Connection.GetClipBar();
		if (!Clip && !Bar)
			continue;

		const lcPlacementClipPickingRay Pick(Point, Ray, RayLength);

		// Pick each stationary volume once, then try the moving connectors that can mate with it.
		auto ConsiderVolume = [&](float Start, float Length, float Radius, const std::vector<size_t>& MovingIndices)
		{
			const std::optional<float> Intersection = Pick.Intersect(Start, Length, Radius);
			const bool DirectHit = Intersection.has_value();
			float Depth = Intersection.value_or(std::numeric_limits<float>::infinity());

			// The visible lip can extend beyond the authored opening.
			if (!DirectHit && Clip && Ray.HitPiece == Target.Piece && Ray.HitDistance <= RayLength)
			{
				constexpr float RimReach = 2.5f;
				const lcVector3 Hit = Pick.Start + Ray.HitDistance * Pick.Direction - lcVector3(0, 0, Start);
				const float RadialDistanceSquared = Hit.x * Hit.x + Hit.y * Hit.y;
				if (Hit.z >= -OccupiedTolerance && Hit.z <= Length + OccupiedTolerance &&
					RadialDistanceSquared >= Radius * Radius && RadialDistanceSquared <= (Radius + RimReach) * (Radius + RimReach))
					Depth = Ray.HitDistance;
			}

			const bool CanRetain = Retained && Retained->second == TargetIndex;
			auto IsSameHit = [&]()
			{
				return Best && Best->Pair.second == TargetIndex && Best->Depth == Depth && Best->DirectHit == DirectHit;
			};
			if (Depth > Pick.VisibleDepth || (Best && !Best->IsAfter(DirectHit, Depth) && !IsSameHit() && (!CanRetain || Retained == Best->Pair)))
				return;

			const float AxialPosition = Bar ? lcClamp(Pick.Start.z + Depth * Pick.Direction.z, Start, Start + Length) : Start + Length * 0.5f;
			const lcVector3 AimPoint = Point.Position + AxialPosition * Point.Direction;
			const float AimDepth = lcDot(AimPoint - Ray.Start, RayDirection);
			const lcVector3 Shift = Ray.Start + AimDepth * RayDirection - Ray.ProposedGrab;
			const std::optional<float> PickedBarPosition = Bar ? std::optional<float>(AxialPosition) : std::nullopt;

			for (size_t MovingIndex : MovingIndices)
			{
				const std::pair<size_t, size_t> Pair(MovingIndex, TargetIndex);
				const bool BestRetained = Best && Retained == Best->Pair;
				const bool ThisRetained = Retained == Pair;
				if (Best)
				{
					if (BestRetained != ThisRetained ? BestRetained : (!Best->IsAfter(DirectHit, Depth) && !IsSameHit()))
						continue;
				}

				Endpoint& Moving = MovingEndpoints[MovingIndex];
				lcConnectionPoint Proposed = Moving.Connection;
				Proposed.Transform(MovingToProposed);

				lcVector3 Offset = Shift;
				if (Bar && !Moving.Piece)
				{
					const lcClipConnection& MovingClip = std::get<lcClipConnection>(Proposed.Connection->Shape);
					const float CenterOffset = MovingClip.Centered ? 0.0f : MovingClip.Length * Proposed.Connection->Scale.z * 0.5f;
					const lcVector3 Center = Proposed.Position + CenterOffset * Proposed.Direction;
					Offset += lcDot(AimPoint - Center - Offset, Point.Direction) * Point.Direction;
				}
				const lcMatrix44 ToTarget = lcMatrix44Translation(Offset);
				Proposed.Transform(ToTarget);

				const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Point, false, PickedBarPosition);
				if (!Correction || lcLengthSquared(Correction->SeatedAnchor - Correction->ProposedAnchor) > WorldLimit * WorldLimit)
					continue;

				const float CorrectionDistanceSquared = lcLengthSquared(Offset - Shift + Correction->SeatedAnchor - Correction->ProposedAnchor);
				if (IsSameHit() && BestRetained == ThisRetained && !Best->NeedsMoreCorrection(CorrectionDistanceSquared, Correction->Transform))
					continue;

				const lcMatrix44 Transform = lcMul(ToTarget, Correction->Transform);
				if (!GetSnapContactCount(MovingEndpoints, DragState.Stationary, lcMul(MovingToProposed, Transform), DragState.StationaryReach, false))
					continue;

				Best = RaySnapCandidate{ Transform, Pair, Depth, DirectHit, CorrectionDistanceSquared };
			}
		};

		if (Clip)
		{
			const float Length = Clip->Length * Connection.Scale.z;
			ConsiderVolume(Clip->Centered ? -Length * 0.5f : 0.0f, Length, Clip->Radius, MovingBars);
		}
		else
		{
			float Start = Bar->Centered ? -Point.Reach : 0.0f;
			for (const lcCylinderConnection::Section& Section : Bar->Sections)
			{
				const float Length = Section.Length * Connection.Scale.z;
				if (Section.Profile == lcCylinderConnection::SectionProfile::Round)
					ConsiderVolume(Start, Length, Section.Radius, MovingClips);

				Start += Length;
			}
		}

		if (Best && Retained == Best->Pair)
			return Best;
	}

	return Best;
}

std::optional<lcMatrix44> lcPiecePlacement::FindSnap(std::vector<lcConnectionEndpoint>& MovingEndpoints, const lcMatrix44& MovingToProposed, const lcConnectionSnapContext& Context)
{
	const bool RayOnly = Context.PlacementRay && Context.PlacementRay->RayOnly;
	const bool RetainedClip = mConnectionState.IsClipSnap && mConnectionState.Pair.has_value();
	const bool RayFirst = Context.PlacementRay && (RayOnly || RetainedClip || (!Context.HasSurfaceHit && !mConnectionState.Pair));
	auto FindRaySnap = [&]() -> std::optional<lcMatrix44>
	{
		const std::optional<RaySnapCandidate> Clip = FindClipSnap(MovingEndpoints, MovingToProposed, Context, mConnectionState);
		std::optional<RaySnapCandidate> Bore;
		const bool KeepClip = Clip && RetainedClip && Clip->Pair == mConnectionState.Pair;
		if (!KeepClip)
			Bore = FindBoreSnap(MovingEndpoints, MovingToProposed, Context, mConnectionState);

		const bool PickClip = Clip && (!Bore || Bore->IsAfter(Clip->DirectHit, Clip->Depth));
		const std::optional<RaySnapCandidate>& Best = PickClip ? Clip : Bore;
		if (!Best)
			return std::nullopt;

		mConnectionState.Pair = Best->Pair;
		mConnectionState.ReleaseRadius = lcConnectionDragState::DefaultReleaseRadius;
		mConnectionState.ScreenCorrection = lcVector2(0.0f, 0.0f);
		mConnectionState.TurnAngle = 0.0f;
		mConnectionState.IsClipSnap = PickClip;
		return Best->Transform;
	};
	if (RayFirst)
	{
		const std::optional<lcMatrix44> Correction = FindRaySnap();
		if (Correction || RayOnly)
			return Correction;
	}

	using Endpoint = lcConnectionEndpoint;
	const std::optional<lcVector2> GrabScreen = Context.Turn && Context.SurfacePiece ? ProjectEndpoint(Context, Context.Turn->GrabPoint) : std::nullopt;
	std::vector<StudSnapAnchor> TurnAnchors;
	if (GrabScreen)
		TurnAnchors.reserve(lcPlacementMaxStudTurnAnchors + 1);

	float BestDistanceSquared = std::numeric_limits<float>::infinity();
	std::optional<lcMatrix44> BestCorrection;
	std::optional<std::pair<size_t, size_t>> BestPair;
	float BestAngle = 0.0f;
	float SearchRadiusSquared = std::numeric_limits<float>::infinity();

	auto ConsiderPair = [&](size_t MovingIndex, size_t TargetIndex, const lcConnectionPoint& Proposed, float RadiusSquared, bool Retained)
	{
		Endpoint& Moving = MovingEndpoints[MovingIndex];
		Endpoint& Target = mConnectionState.Stationary[TargetIndex];

		// A new pin or axle snap needs a visible opening when placement has a picking ray.
		if (!Retained && Context.PlacementRay && Proposed.Connection->GetBoreInsert() && Target.Connection.Connection->GetThroughBore())
			return;

		const lcConnection& First = *Proposed.Connection;
		const lcConnection& Second = *Target.Connection.Connection;
		const bool CheckClipVisibility = Context.PlacementRay &&
			((std::holds_alternative<lcClipConnection>(First.Shape) && Second.GetClipBar()) ||
				 (std::holds_alternative<lcClipConnection>(Second.Shape) && First.GetClipBar()));
		if (CheckClipVisibility && (!Moving.Piece || !Context.RayAtPoint))
			return;

		const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Target.Connection, false, std::nullopt);
		if (!Correction)
			return;

		lcVector2 ScreenCorrection;
		const std::optional<float> DistanceSquared = GetPairScreenDistanceSquared(Proposed, Target, *Correction, Context, Retained, ScreenCorrection);
		if (!DistanceSquared)
			return;

		const bool TryTurn = Proposed.Type != lcStudType::None && !Retained && GrabScreen &&
			*DistanceSquared < SearchRadiusSquared && IsStudTurnTarget(Target, Context) &&
			(TurnAnchors.size() < lcPlacementMaxStudTurnAnchors || *DistanceSquared < TurnAnchors.back().DistanceSquared);
		if (!TryTurn && !(*DistanceSquared < RadiusSquared))
			return;

		if (CheckClipVisibility && !IsClipMateVisible(Target, Correction->SeatedAnchor, Context.RayAtPoint(Correction->SeatedAnchor)))
			return;

		if (GetOccupancy(Moving, MovingEndpoints, false, 0.0f).Exclusive || GetOccupancy(Target, mConnectionState.Stationary, true, mConnectionState.StationaryReach).Exclusive)
			return;

		if (TryTurn)
		{
			// Keep the search local even when the hovered piece has thousands of studs.
			const StudSnapAnchor Candidate{ { MovingIndex, TargetIndex }, Proposed.Position, *DistanceSquared };
			const auto Position = std::upper_bound(TurnAnchors.begin(), TurnAnchors.end(), *DistanceSquared,
				[](float Distance, const StudSnapAnchor& Other) { return Distance < Other.DistanceSquared; });
			TurnAnchors.insert(Position, Candidate);
			if (TurnAnchors.size() > lcPlacementMaxStudTurnAnchors)
				TurnAnchors.pop_back();
		}

		if (!(*DistanceSquared < RadiusSquared))
			return;

		if (!GetSnapContactCount(MovingEndpoints, mConnectionState.Stationary, lcMul(MovingToProposed, Correction->Transform), mConnectionState.StationaryReach, false))
			return;

		BestCorrection = Correction->Transform;
		BestDistanceSquared = *DistanceSquared;
		BestPair = std::make_pair(MovingIndex, TargetIndex);
		mConnectionState.ScreenCorrection = ScreenCorrection;
	};

	if (mConnectionState.Pair)
	{
		const auto [MovingIndex, TargetIndex] = *mConnectionState.Pair;

		if (MovingIndex < MovingEndpoints.size() && TargetIndex < mConnectionState.Stationary.size())
		{
			lcConnectionPoint Proposed = MovingEndpoints[MovingIndex].Connection;

			Proposed.Transform(MovingToProposed);

			const float RadiusSquared = mConnectionState.ReleaseRadius * mConnectionState.ReleaseRadius;
			if (mConnectionState.TurnAngle == 0.0f)
			{
				ConsiderPair(MovingIndex, TargetIndex, Proposed, RadiusSquared, true);
			}
			else if (IsStudTurnTarget(mConnectionState.Stationary[TargetIndex], Context))
			{
				const lcConnectionPoint& Target = mConnectionState.Stationary[TargetIndex].Connection;
				const lcVector3 AnchorDelta = Target.Position - Proposed.Position;
				const bool DepthValid = fabsf(lcDot(AnchorDelta, Target.Direction)) <= OccupiedTolerance ||
					fabsf(lcDot(AnchorDelta, Context.ViewDirection)) <= lcPlacementDepthLimit;
				if (DepthValid && Proposed.Type != lcStudType::None && Proposed.Type != Target.Type &&
					AreStudDirectionsAligned(Proposed.Direction, Target.Direction) && Proposed.Connection->IsCompatibleWith(*Target.Connection))
				{
					const lcMatrix44 Correction = GetStudTurnCorrection(Proposed.Position, Target, mConnectionState.TurnAngle);
					const std::optional<lcVector2> SnappedGrab = ProjectEndpoint(Context, lcMul31(Context.Turn->GrabPoint, Correction));
					if (SnappedGrab)
					{
						mConnectionState.ReleaseCenter = *SnappedGrab;
						const float DistanceSquared = mConnectionState.GetReleaseDistanceSquared(Context.Cursor);
						if (DistanceSquared < RadiusSquared &&
							GetSnapContactCount(MovingEndpoints, mConnectionState.Stationary, lcMul(MovingToProposed, Correction), mConnectionState.StationaryReach, true).value_or(0) >= 2)
						{
							// The larger radius only covers the initial move to the seated grip.
							constexpr float DefaultRadius = lcConnectionDragState::DefaultReleaseRadius;
							if (DistanceSquared < DefaultRadius * DefaultRadius)
								mConnectionState.ReleaseRadius = DefaultRadius;

							return Correction;
						}
					}
				}
			}
		}
	}

	if (!BestPair)
		mConnectionState.Pair.reset();

	if (BestPair)
	{
		const float SwitchRadius = lcMax(sqrtf(BestDistanceSquared) - lcPlacementSwitchMargin, 0.0f);
		SearchRadiusSquared = SwitchRadius * SwitchRadius;
	}

	for (size_t MovingIndex = 0; MovingIndex < MovingEndpoints.size() && SearchRadiusSquared > 0.0f; MovingIndex++)
	{
		lcConnectionPoint Proposed = MovingEndpoints[MovingIndex].Connection;

		Proposed.Transform(MovingToProposed);

		const float Range = WorldLimit + Proposed.Reach + mConnectionState.StationaryReach;
		for (auto Target = FindEndpointByX(mConnectionState.Stationary, Proposed.Position.x - Range);
			Target != mConnectionState.Stationary.cend() && Target->Connection.Position.x <= Proposed.Position.x + Range; ++Target)
		{
			const size_t TargetIndex = static_cast<size_t>(Target - mConnectionState.Stationary.cbegin());
			ConsiderPair(MovingIndex, TargetIndex, Proposed, lcMin(SearchRadiusSquared, BestDistanceSquared), false);
		}
	}

	if (GrabScreen && !TurnAnchors.empty())
	{
		if (const std::optional<StudSnapCandidate> Candidate = FindStudSnapWithTurn(MovingEndpoints, mConnectionState.Stationary, TurnAnchors, MovingToProposed, Context, *GrabScreen, mConnectionState.StationaryReach, BestCorrection))
		{
			const StudSnapAnchor& Anchor = TurnAnchors[Candidate->AnchorIndex];
			BestAngle = Candidate->Angle;
			BestCorrection = Candidate->Correction;
			BestPair = Anchor.Pair;
			BestDistanceSquared = Candidate->GrabDistanceSquared;

			const lcVector2 SnappedGrab = Candidate->SnappedGrabScreen;
			if (BestAngle != 0.0f)
			{
				mConnectionState.ReleaseCenter = SnappedGrab;
				BestDistanceSquared = mConnectionState.GetReleaseDistanceSquared(Context.Cursor);
			}
			else
				mConnectionState.ScreenCorrection = lcVector2(SnappedGrab.x - GrabScreen->x, SnappedGrab.y - GrabScreen->y);
		}
	}

	if (BestPair)
	{
		if (BestPair != mConnectionState.Pair || BestAngle != mConnectionState.TurnAngle)
		{
			constexpr float DefaultRadius = lcConnectionDragState::DefaultReleaseRadius;
			mConnectionState.ReleaseRadius = DefaultRadius;
			if (BestAngle == 0.0f || BestDistanceSquared >= DefaultRadius * DefaultRadius)
				mConnectionState.ReleaseRadius = lcMax(DefaultRadius, sqrtf(BestDistanceSquared) + 4.0f);
		}

		mConnectionState.Pair = BestPair;
		mConnectionState.IsClipSnap = false;
	}

	mConnectionState.TurnAngle = BestAngle;
	if (!BestCorrection && !RayFirst)
		return FindRaySnap();

	return BestCorrection;
}
