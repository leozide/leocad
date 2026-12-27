#include "lc_global.h"
#include "lc_model.h"
#include "lc_placement.h"
#include "lc_view.h"
#include "lc_traintrack.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "object.h"
#include "project.h"

constexpr float lcPlacementScreenLimit = 12.0f;
constexpr float lcPlacementSwitchMargin = 3.0f;
constexpr float lcPlacementDepthLimit = 8.0f;
constexpr float lcPlacementWorldLimit = 20.0f;
constexpr float lcPlacementOccupiedTolerance = 0.1f;
constexpr float lcPlacementStudTurnTolerance = 0.001f;
constexpr float lcPlacementHalfStudPitch = 10.0f;
constexpr float lcPlacementMaxStudTurn = LC_PI / 4.0f;
constexpr float lcPlacementStudTurnNeighborDistance = 4.0f * lcPlacementHalfStudPitch;
constexpr float lcPlacementStudTurnGrabScreenLimit = 2.0f * lcPlacementScreenLimit;
constexpr size_t lcPlacementMaxStudTurnAnchors = 8;

float lcPlacementSolver::RetainedSnap::GetReleaseDistanceSquared(const lcVector2& Cursor) const
{
	const float X = Cursor.x - ReleaseCenter.x;
	const float Y = Cursor.y - ReleaseCenter.y;

	return X * X + Y * Y;
}

bool lcPlacementSolver::RetainedSnap::IsWithinReleaseRadius(const lcVector2& Cursor) const
{
	return GetReleaseDistanceSquared(Cursor) < ReleaseRadius * ReleaseRadius;
}

lcPlacementSolver::ConnectionPoint::ConnectionPoint(const lcConnection& SourceConnection, const lcMatrix44& PieceTransform)
	: Type(lcStudType::None), Connection(&SourceConnection), Reach(SourceConnection.GetAxialReach())
{
	const lcMatrix44 Frame = lcMul(SourceConnection.Frame, PieceTransform);
	Position = Frame.GetTranslation();
	Direction = lcNormalize(lcVector3(Frame[2]));
	Transverse = lcNormalize(lcVector3(Frame[0]) - lcDot(lcVector3(Frame[0]), Direction) * Direction);

	if (const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&SourceConnection.Shape))
		Type = Cylinder->StudType;
}

void lcPlacementSolver::ConnectionPoint::Transform(const lcMatrix44& Transform)
{
	Position = lcMul31(Position, Transform);
	Direction = lcMul30(Direction, Transform);
	Transverse = lcMul30(Transverse, Transform);
}

bool lcPlacementSolver::AreConnectionsMated(const lcConnection& First, const lcMatrix44& FirstTransform, const lcConnection& Second, const lcMatrix44& SecondTransform)
{
	return GetSnapCorrection(ConnectionPoint(First, FirstTransform), ConnectionPoint(Second, SecondTransform), true, std::nullopt, std::nullopt).has_value();
}

bool lcPlacementSolver::AreStudDirectionsAligned(const lcVector3& FirstDirection, const lcVector3& SecondDirection)
{
	// The male axis points out from its base and the receiver axis points in from its opening.
	constexpr float MinAlignment = 0.9999f;
	const float Alignment = lcDot(FirstDirection, SecondDirection) / (FirstDirection.Length() * SecondDirection.Length());

	return std::isfinite(Alignment) && Alignment >= MinAlignment;
}

std::optional<lcPlacementSolver::SnapCorrection> lcPlacementSolver::GetSnapCorrection(const lcPlacementSolver::ConnectionPoint& Moving,
	const lcPlacementSolver::ConnectionPoint& Target, bool AlreadySeated, std::optional<float> PickedBarPosition, const std::optional<BoreEndPreference>& PreferredBoreEnd)
{
	const bool StudPair = Moving.Type != lcStudType::None && Target.Type != lcStudType::None;
	const float BaseDistance = AlreadySeated ? lcPlacementOccupiedTolerance : lcPlacementWorldLimit;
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
		if (PickedBarPosition && fabsf(*PickedBarPosition - Mating.SecondOffset) > Mating.ClipBarHalfSpan + lcPlacementOccupiedTolerance)
			continue;

		if (PreferredBoreEnd)
		{
			const BoreEndPreference& Preference = *PreferredBoreEnd;
			const float SeatedSplit = Mating.SecondOffset + Mating.Direction * (Preference.ShaftSplit - Mating.FirstOffset);
			if (Mating.Direction != Preference.MatingDirection ||
				Preference.EntryDirection * (SeatedSplit - Preference.BoreCenter) > lcPlacementOccupiedTolerance)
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
			if (AlreadySeated && fabsf(Angle) > lcPlacementStudTurnTolerance)
				continue;

			if (!AlreadySeated)
				Rotation = lcMul(Rotation, lcMatrix33FromAxisAngle(Axis, Angle));
		}

		lcVector3 MovingAnchor = Moving.Position + Mating.FirstOffset * Moving.Direction;
		lcVector3 Seated = Target.Position + Mating.SecondOffset * Target.Direction;
		const bool SlidesOnMoving = Mating.Travel > lcPlacementOccupiedTolerance && Mating.TravelOnFirst;
		const bool SlidesOnTarget = Mating.Travel > lcPlacementOccupiedTolerance && !Mating.TravelOnFirst;
		if (SlidesOnMoving)
			MovingAnchor += lcClamp(lcDot(Seated - MovingAnchor, Moving.Direction), -Mating.Travel, Mating.Travel) * Moving.Direction;
		if (SlidesOnTarget)
			Seated += lcClamp(lcDot(MovingAnchor - Seated, Target.Direction), -Mating.Travel, Mating.Travel) * Target.Direction;

		const float Distance = lcLengthSquared(Seated - MovingAnchor);
		if (AlreadySeated && Distance > lcPlacementOccupiedTolerance * lcPlacementOccupiedTolerance)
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

lcMatrix33 lcPlacementSolver::GetStudAxisRotation(const lcMatrix33& StartRotation, const lcVector3& TargetDirection)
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

struct lcPlacementCylinderPickingRay
{
	lcPlacementCylinderPickingRay(const lcConnection& Connection, const lcVector3& Position, const lcVector3& PointDirection,
		const lcVector3& Transverse, const lcPlacementConnectionSnapRay& Ray, float RayLength)
	{
		const lcVector3 Across = lcCross(PointDirection, Transverse);
		const lcVector3& Scale = Connection.Scale;
		auto ToLocal = [&](const lcVector3& Vector)
		{
			return lcVector3(lcDot(Vector, Transverse) / Scale.x, lcDot(Vector, Across) / Scale.y, lcDot(Vector, PointDirection));
		};
		Start = ToLocal(Ray.Start - Position);
		Direction = ToLocal((Ray.End - Ray.Start) / RayLength);
		LocalDistancePerUnit = lcLength(Direction);
		Length = RayLength;
		VisibleDepth = lcMin(Length, Ray.HitDistance + lcPlacementOccupiedTolerance);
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

lcPlacementResult lcPlacementResult::FromPrimaryPiece(const lcPlacementPieceInfo& PrimaryPiece, lcPlacementResultMode ResultMode)
{
	lcPlacementResult Result;
	Result.PrimaryPiece = PrimaryPiece;
	Result.ResultMode = ResultMode;
	return Result;
}

std::optional<lcPlacementResult> lcPlacementResult::FromOrderedPieces(std::vector<lcPlacementPieceInfo>&& Pieces, lcPlacementResultMode ResultMode)
{
	if (Pieces.empty())
		return std::nullopt;

	lcPlacementResult Result;
	Result.PrimaryPiece = Pieces.back();
	Pieces.pop_back();
	Result.AdditionalPieces = std::move(Pieces);
	Result.ResultMode = ResultMode;
	return Result;
}

std::vector<lcPlacementPieceInfo> lcPlacementResult::GetPreviewPieces(bool IncludePrimaryPiece) const
{
	std::vector<lcPlacementPieceInfo> PreviewPieces = AdditionalPieces;
	if (IncludePrimaryPiece)
		PreviewPieces.push_back(PrimaryPiece);
	return PreviewPieces;
}

lcPlacementSolver::lcPlacementSolver(lcView* View)
	: mView(View)
{
}

void lcPlacementSolver::Reset()
{
	mEndpoints = EndpointCache();
	mRetained.reset();
	mInsertOptions = lcPlacementOptions();
	mDrag.reset();
}

void lcPlacementSolver::SetInsertOptions(const lcPlacementOptions& Options)
{
	mInsertOptions = Options;
}

void lcPlacementSolver::SetInsertPieceData(const lcPieceDataRef& PieceData)
{
	mInsertOptions.PieceData = PieceData;
}


std::optional<lcPlacementResult> lcPlacementSolver::GetInsertPlacement(const lcObjectRayTest& ObjectRayTest)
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
			std::optional<lcPlacementResult> TrackPlacement = lcPlacementResult::FromOrderedPieces(std::move(TrainTracks), lcPlacementResultMode::TrainTrackConnection);

			if (TrackPlacement)
				return TrackPlacement;
		}

		return GetSurfacePlacement(ObjectRayTest);
	}

	return GetPlacementWithoutHit(ObjectRayTest);
}

std::optional<lcPlacementResult> lcPlacementSolver::GetTrainTrackDragPlacement(lcModel& Model,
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

	if (std::optional<lcPlacementResult> Placement = GetTrainTrackSnapPlacement(Model, MovingPiece, ProposedTransform, Context, SnapDistance))
		return Placement;

	ProposedTransform.SetTranslation(mDrag->StartTransform.GetTranslation() + Model.SnapPosition(Distance));
	return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ MovingPiece->mPieceData.Get(), ProposedTransform, MovingPiece->GetColorIndex() }, lcPlacementResultMode::Grid);
}

std::optional<lcPlacementResult> lcPlacementSolver::GetTrainTrackSnapPlacement(lcModel& Model, lcPiece* MovingPiece,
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

	return lcPlacementResult::FromOrderedPieces(std::move(BestPieces), lcPlacementResultMode::TrainTrackConnection);
}

void lcPlacementSolver::BeginDrag(lcPiece* Piece, const lcMatrix44& StartTransform, const lcVector3& GrabOffset,
                                 const std::optional<lcVector4>& TrackPlane, const lcPlacementOptions& Options)
{
	Reset();
	mDrag = lcPlacementDrag{ Piece, StartTransform, GrabOffset, TrackPlane, Options };
}

std::optional<lcPlacementResult> lcPlacementSolver::GetDragPlacement(const lcObjectRayTest& ObjectRayTest)
{
	if (!mDrag || !mDrag->Piece)
		return std::nullopt;

	if (ObjectRayTest.ObjectSection.Object)
		return GetSurfacePlacement(ObjectRayTest);

	return GetPlacementWithoutHit(ObjectRayTest);
}



lcVector3 lcPlacementSolver::GetViewDirection() const
{
	const lcMatrix44 InverseSubmodelTransform = lcMatrix44AffineInverse(mView->GetActiveSubmodelTransform());
	return lcNormalize(lcMul30(mView->GetWorldCameraDirection(), InverseSubmodelTransform));
}

lcVector2 lcPlacementSolver::GetCursor() const
{
	const float DeviceScale = mView->GetUIScale();
	return lcVector2(mView->GetMouseX() / DeviceScale, mView->GetMouseY() / DeviceScale);
}

lcVector3 lcPlacementSolver::GetFallbackPosition() const
{
	const lcMatrix44 InverseSubmodelTransform = lcMatrix44AffineInverse(mView->GetActiveSubmodelTransform());
	return lcMul31(mView->UnprojectPoint(lcVector3((float)mView->GetMouseX(), (float)mView->GetMouseY(), 0.9f)), InverseSubmodelTransform);
}

lcPlacementConnectionSnapRay lcPlacementSolver::GetRayAtPoint(const lcVector3& Point) const
{
	const lcVector3 Screen = mView->ProjectPoint(lcMul31(Point, mView->GetActiveSubmodelTransform()));
	const lcObjectRayTest Ray = mView->RayTestAt(lcVector2(Screen.x, Screen.y), true, true);
	return lcPlacementConnectionSnapRay{ Ray.Start, Ray.End, Point, Ray.Distance, static_cast<const lcPiece*>(Ray.ObjectSection.Object), false };
}

bool lcPlacementSolver::RetainConnectionPlacement(const lcPieceData* InsertData)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	if (mRetained && mRetained->IsWithinReleaseRadius(GetCursor()))
	{
		RefreshConnectionPlacement(ActiveModel, InsertData);
		return mRetained.has_value();
	}

	mRetained.reset();

	return false;
}

static const lcModel* lcConnectionModel(const lcPieceData* PieceData)
{
	return PieceData->IsProject() ? PieceData->GetProject()->GetMainModel() : PieceData->GetModel();
}

template<typename Visitor>
static void lcVisitConnectionParts(const lcPieceData* PieceData, const lcMatrix44& Transform, const Visitor& Visit)
{
	if (const lcModel* Model = lcConnectionModel(PieceData))
	{
		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			if (Piece->IsVisibleInSubModel())
				lcVisitConnectionParts(Piece->mPieceData.Get(), lcMul(Piece->GetWorldMatrixAtStep(LC_STEP_MAX), Transform), Visit);
	}
	else
		Visit(PieceData, Transform);
}

void lcPlacementSolver::AddConnectionEndpoints(std::vector<lcPlacementSolver::ConnectionEndpoint>& Endpoints, const lcPiece* Piece,
	const lcPieceData* PieceData, const lcMatrix44& Transform)
{
	// Keep the top-level piece for picking, but distinguish repeated parts inside it for occupancy and retention.
	size_t Instance = 0;
	lcVisitConnectionParts(PieceData, Transform, [&](const lcPieceData* Part, const lcMatrix44& World)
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

std::vector<lcPlacementSolver::ConnectionEndpoint> lcPlacementSolver::GetMovingConnectionEndpoints(const lcModel& Model,
	const lcPieceData* InsertData, const lcMatrix44& InsertTransform)
{
	std::vector<lcPlacementSolver::ConnectionEndpoint> Endpoints;
	if (InsertData)
		AddConnectionEndpoints(Endpoints, nullptr, InsertData, InsertTransform);
	else
		for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
			if (Piece->IsSelected())
				AddConnectionEndpoints(Endpoints, Piece.get(), Piece->mPieceData.Get(), Piece->mModelWorld);

	return Endpoints;
}

std::vector<lcPlacementSolver::ConnectionEndpoint>::const_iterator lcPlacementSolver::FindEndpointByX(const std::vector<lcPlacementSolver::ConnectionEndpoint>& Endpoints, float X)
{
	return std::lower_bound(Endpoints.cbegin(), Endpoints.cend(), X, [](const lcPlacementSolver::ConnectionEndpoint& Point, float Value)
	{
		return Point.Connection.Position.x < Value;
	});
}

std::pair<float, float> lcPlacementSolver::GetSeatedSpan(const lcPlacementSolver::ConnectionPoint& Host, const lcPlacementSolver::ConnectionPoint& Mate)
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

bool lcPlacementSolver::ConnectionOccupancy::Overlaps(const std::pair<float, float>& Span) const
{
	return std::any_of(SlidingSpans.begin(), SlidingSpans.end(), [&Span](const std::pair<float, float>& Other)
	{
		return lcMin(Span.second, Other.second) - lcMax(Span.first, Other.first) > lcPlacementOccupiedTolerance;
	});
}

const lcPlacementSolver::ConnectionOccupancy& lcPlacementSolver::GetOccupancy(lcPlacementSolver::ConnectionEndpoint& Point,
	const std::vector<lcPlacementSolver::ConnectionEndpoint>& Endpoints, bool Sorted, float Reach)
{
	if (!Point.Occupied)
	{
		const float X = Point.Connection.Position.x;
		const float Range = Point.Connection.Reach + Reach + lcPlacementOccupiedTolerance;
		lcPlacementSolver::ConnectionOccupancy& Occupied = Point.Occupied.emplace();

		for (auto Other = Sorted ? FindEndpointByX(Endpoints, X - Range) : Endpoints.cbegin(); Other != Endpoints.cend(); ++Other)
		{
			if (Sorted && Other->Connection.Position.x > X + Range)
				break;

			const std::optional<SnapCorrection> Correction = (Point.Piece != Other->Piece || Point.Instance != Other->Instance)
				? GetSnapCorrection(Point.Connection, Other->Connection, true, std::nullopt, std::nullopt) : std::nullopt;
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

bool lcPlacementSolver::CanSeat(std::vector<ConnectionEndpoint>& MovingEndpoints,
	const lcMatrix44& MovingToSnapped, size_t* ContactCount)
{
	std::unordered_set<size_t> MatchedTargets;

	for (lcPlacementSolver::ConnectionEndpoint& Moving : MovingEndpoints)
	{
		lcPlacementSolver::ConnectionPoint Proposed = Moving.Connection;
		Proposed.Transform(MovingToSnapped);

		const float X = Proposed.Position.x;
		const float Range = Proposed.Reach + mEndpoints.StationaryReach + lcPlacementOccupiedTolerance;
		bool Matched = false;

		for (auto Target = FindEndpointByX(mEndpoints.Stationary, X - Range);
			Target != mEndpoints.Stationary.cend() && Target->Connection.Position.x <= X + Range; ++Target)
		{
			const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Target->Connection, true, std::nullopt, std::nullopt);
			if (!Correction)
				continue;

			const size_t TargetIndex = static_cast<size_t>(Target - mEndpoints.Stationary.cbegin());
			lcPlacementSolver::ConnectionEndpoint& Stationary = mEndpoints.Stationary[TargetIndex];

			const lcPlacementSolver::ConnectionOccupancy& MovingOccupancy = GetOccupancy(Moving, MovingEndpoints, false, 0.0f);
			const lcPlacementSolver::ConnectionOccupancy& StationaryOccupancy = GetOccupancy(Stationary, mEndpoints.Stationary, true, mEndpoints.StationaryReach);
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

size_t lcPlacementSolver::CountStudContacts(std::vector<ConnectionEndpoint>& MovingEndpoints,
	const lcMatrix44& MovingToSnapped)
{
	size_t Count = 0;
	CanSeat(MovingEndpoints, MovingToSnapped, &Count);
	return Count;
}

bool lcPlacementSolver::HasConnectionPlacementContext(const lcModel& Model, const lcPieceData* InsertData) const
{
	return mEndpoints.Model == &Model && mEndpoints.Step == Model.GetCurrentStep() && mEndpoints.InsertData == InsertData &&
		mEndpoints.HistoryRevision == Model.GetCurrentHistoryHeadRevision();
}

std::unordered_map<const lcPieceData*, quint64> lcPlacementSolver::GetConnectionSourceRevisions(const lcModel& Model,
	const lcPieceData* InsertData, bool& HasSubmodels)
{
	std::unordered_map<const lcPieceData*, quint64> Revisions;
	HasSubmodels = false;
	const auto Collect = [&](const auto& Self, const lcPieceData* Data) -> void
	{
		const lcModel* Child = lcConnectionModel(Data);
		if (!Revisions.try_emplace(Data, Child ? Child->GetCurrentHistoryHeadRevision() : Data->GetConnectionRevision()).second || !Child)
			return;

		HasSubmodels = true;
		for (const std::unique_ptr<lcPiece>& Piece : Child->GetPieces())
			if (Piece->IsVisibleInSubModel())
				Self(Self, Piece->mPieceData.Get());
	};

	if (InsertData)
		Collect(Collect, InsertData);

	for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
		if (Piece->IsVisibleInEditor(Model.GetCurrentStep()))
			Collect(Collect, Piece->mPieceData.Get());

	return Revisions;
}

bool lcPlacementSolver::IsConnectionPlacementCurrent(const lcModel& Model, const lcPieceData* InsertData) const
{
	bool HasSubmodels;
	return HasConnectionPlacementContext(Model, InsertData) &&
		((!mEndpoints.HasSubmodels && mEndpoints.ConnectionsRevision == lcPieceData::GetConnectionsRevision()) ||
		 mEndpoints.SourceRevisions == GetConnectionSourceRevisions(Model, InsertData, HasSubmodels));
}

void lcPlacementSolver::RefreshConnectionPlacement(const lcModel& Model, const lcPieceData* InsertData)
{
	const quint64 ConnectionsRevision = lcPieceData::GetConnectionsRevision();
	const bool SameContext = HasConnectionPlacementContext(Model, InsertData);

	if (SameContext && !mEndpoints.HasSubmodels && mEndpoints.ConnectionsRevision == ConnectionsRevision)
		return;

	std::unordered_map<const lcPieceData*, quint64> SourceRevisions = GetConnectionSourceRevisions(Model, InsertData, mEndpoints.HasSubmodels);

	if (SameContext && mEndpoints.SourceRevisions == SourceRevisions)
	{
		mEndpoints.ConnectionsRevision = ConnectionsRevision;
		return;
	}

	using EndpointId = lcPlacementSolver::ConnectionEndpointId;
	std::optional<EndpointId> RetainedTarget;

	if (SameContext && mRetained && mRetained->MovingConnection && mRetained->Pair.second < mEndpoints.Stationary.size())
	{
		const EndpointId Target = mEndpoints.Stationary[mRetained->Pair.second].GetId();
		auto IsSourceUnchanged = [&](const EndpointId& Endpoint)
		{
			const auto Previous = mEndpoints.SourceRevisions.find(Endpoint.PieceData);
			const auto Current = SourceRevisions.find(Endpoint.PieceData);
			return Previous != mEndpoints.SourceRevisions.end() && Current != SourceRevisions.end() && Previous->second == Current->second;
		};
		if (IsSourceUnchanged(Target) && IsSourceUnchanged(*mRetained->MovingConnection))
			RetainedTarget = Target;
	}

	mEndpoints.Model = &Model;
	mEndpoints.Step = Model.GetCurrentStep();
	mEndpoints.InsertData = InsertData;
	mEndpoints.HistoryRevision = Model.GetCurrentHistoryHeadRevision();
	mEndpoints.ConnectionsRevision = ConnectionsRevision;
	mEndpoints.SourceRevisions = std::move(SourceRevisions);
	mEndpoints.Stationary.clear();
	mEndpoints.StationaryReach = 0.0f;

	for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
		if (Piece->IsVisibleInEditor(Model.GetCurrentStep()) && (InsertData || !Piece->IsSelected()))
			AddConnectionEndpoints(mEndpoints.Stationary, Piece.get(), Piece->mPieceData.Get(), Piece->mModelWorld);

	for (const lcPlacementSolver::ConnectionEndpoint& Stationary : mEndpoints.Stationary)
		mEndpoints.StationaryReach = lcMax(mEndpoints.StationaryReach, Stationary.Connection.Reach);

	std::stable_sort(mEndpoints.Stationary.begin(), mEndpoints.Stationary.end(), [](const lcPlacementSolver::ConnectionEndpoint& A,
		const lcPlacementSolver::ConnectionEndpoint& B)
	{
		return A.Connection.Position.x < B.Connection.Position.x;
	});

	if (RetainedTarget)
	{
		std::vector<lcPlacementSolver::ConnectionEndpoint> Moving = GetMovingConnectionEndpoints(Model, InsertData, mRetained->SnappedTransform);
		const auto MovingMatch = std::find_if(Moving.cbegin(), Moving.cend(), [&](const lcPlacementSolver::ConnectionEndpoint& Endpoint)
		{
			return Endpoint.GetId() == *mRetained->MovingConnection;
		});
		const auto TargetMatch = std::find_if(mEndpoints.Stationary.cbegin(), mEndpoints.Stationary.cend(), [&](const lcPlacementSolver::ConnectionEndpoint& Endpoint)
		{
			return Endpoint.GetId() == *RetainedTarget;
		});

		if (MovingMatch != Moving.cend() && TargetMatch != mEndpoints.Stationary.cend())
		{
			if (GetSnapCorrection(MovingMatch->Connection, TargetMatch->Connection, true, std::nullopt, std::nullopt).has_value() &&
				CanSeat(Moving, lcMatrix44Identity(), nullptr))
			{
				mRetained->Pair = std::make_pair(static_cast<size_t>(MovingMatch - Moving.cbegin()), static_cast<size_t>(TargetMatch - mEndpoints.Stationary.cbegin()));
				return;
			}
		}
	}

	mRetained.reset();
}

std::optional<lcMatrix44> lcPlacementSolver::GetConnectionSnapTransform(const lcModel& Model, const lcMatrix44& MovingToProposed,
	const lcMatrix44& ProposedTransform, const lcPlacementConnectionSnapContext& Context, const lcPlacementPieceInfo* InsertPiece)
{
	if (Context.LogicalViewportSize.x <= 0.0f || Context.LogicalViewportSize.y <= 0.0f)
		return std::nullopt;

	const lcPieceData* InsertData = InsertPiece ? InsertPiece->PieceData : nullptr;
	const lcMatrix44 InsertTransform = InsertPiece ? InsertPiece->Transform : lcMatrix44Identity();
	RefreshConnectionPlacement(Model, InsertData);
	std::vector<lcPlacementSolver::ConnectionEndpoint> Moving = GetMovingConnectionEndpoints(Model, InsertData, InsertTransform);

	if (Moving.empty())
	{
		mRetained.reset();
		return std::nullopt;
	}

	const std::optional<lcMatrix44> Correction = FindSnap(Moving, MovingToProposed, Context);
	if (mRetained && mRetained->Pair.first < Moving.size())
		mRetained->MovingConnection = Moving[mRetained->Pair.first].GetId();
	else
		mRetained.reset();

	if (Correction && mRetained)
		mRetained->SnappedTransform = lcMul(ProposedTransform, *Correction);

	return Correction;
}

std::optional<lcPlacementResult> lcPlacementSolver::TryConnectionPlacement(const lcMatrix44& ProposedTransform, const lcPiece* SurfacePiece, bool HasSurfaceHit, const std::optional<lcPlacementStudTurnContext>& Turn, const lcObjectRayTest& ObjectRayTest)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	const int ColorIndex = Drag ? Drag->Options.ColorIndex : mInsertOptions.ColorIndex;
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);

	// The matcher reprojects the grip of a turned snap before checking its release radius.
	if (!mRetained || mRetained->TurnAngle == 0.0f)
		RetainConnectionPlacement(MovingPiece ? nullptr : PieceData);

	const std::optional<std::pair<size_t, size_t>> PreviousPair = mRetained ? std::optional(mRetained->Pair) : std::nullopt;
	const float PreviousTurn = mRetained ? mRetained->TurnAngle : 0.0f;
	const lcMatrix44 MovingToProposed = MovingPiece ? lcMul(lcMatrix44AffineInverse(MovingPiece->mModelWorld), ProposedTransform) : lcMatrix44Identity();
	std::optional<lcPlacementConnectionSnapRay> SnapRay;
	const lcVector3 ProposedGrab = ProposedTransform.GetTranslation() - (MovingPiece ? GrabOffset : lcVector3(0, 0, 0));
	const lcPiece* HitPiece = static_cast<const lcPiece*>(ObjectRayTest.ObjectSection.Object);
	SnapRay = lcPlacementConnectionSnapRay{ ObjectRayTest.Start, ObjectRayTest.End, ProposedGrab, ObjectRayTest.Distance, HitPiece, !MovingPiece && !HasSurfaceHit };

	const float DeviceScale = mView->GetUIScale();
	const lcMatrix44 ModelToClip = lcMul(lcMul(mView->GetActiveSubmodelTransform(), mView->GetWorldViewMatrix()), mView->GetProjectionMatrix());
	const lcVector2 LogicalViewportSize(mView->GetWidth() / DeviceScale, mView->GetHeight() / DeviceScale);
	lcPlacementConnectionSnapContext Context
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

	mRetained->ProposalRotation = lcMatrix33(ProposedTransform);

	if (mRetained->TurnAngle == 0.0f && (mRetained->IsClipSnap || mRetained->Pair != PreviousPair || PreviousTurn != 0.0f))
	{
		const lcVector2 Cursor = GetCursor();
		mRetained->ReleaseCenter = lcVector2(Cursor.x + mRetained->ScreenCorrection.x, Cursor.y + mRetained->ScreenCorrection.y);
	}

	return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, mRetained->SnappedTransform, ColorIndex }, lcPlacementResultMode::Connection);
}

std::optional<lcPlacementSolver::StudMatingFace> lcPlacementSolver::FindStudMatingFace(const lcConnections& SurfaceConnections, const lcVector3& HitPosition,
	const lcVector3& RayDirection, float HitDistance, const lcBoundingBox& SurfaceBounds, bool& HasVerticalStuds)
{
	// The ray can enter the bounding box through a side before hitting the studded face.
	constexpr float StudHeight = 4.0f;
	constexpr float SurfaceTolerance = 0.1f;

	for (const lcConnection& Connection : SurfaceConnections)
	{
		const lcPlacementSolver::ConnectionPoint Point(Connection, lcMatrix44Identity());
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
			return lcPlacementSolver::StudMatingFace{ Opening, Point.Position.z, IsTop };
	}

	return std::nullopt;
}

lcMatrix44 lcPlacementSolver::GetStudMatingTransform(const lcPlacementSolver::StudMatingFace& Face, const lcMatrix44& SurfaceTransform,
	const lcMatrix33& SnapRotation, const lcVector3& GrabOffset, float PlacementOffset, const lcPieceData* MovingData)
{
	const lcStudType MovingType = Face.IsTop ? lcStudType::Female : lcStudType::Male;
	const float MatingOffset = GetStudMatingOffset(MovingData, MovingType, SnapRotation, lcVector3(SurfaceTransform[2]), PlacementOffset);
	const lcVector3 LocalGrabOffset = lcMul30(GrabOffset, lcMatrix44AffineInverse(SurfaceTransform));

	// Project anchors at mating depth even when the ray hits the top of a raised stud.
	const lcVector3 Position(Face.Point.x + LocalGrabOffset.x, Face.Point.y + LocalGrabOffset.y, Face.PlaneZ + MatingOffset);
	return lcMatrix44(SnapRotation, lcMul31(Position, SurfaceTransform));
}

float lcPlacementSolver::GetStudMatingOffset(const lcPieceData* MovingData, lcStudType Type, const lcMatrix33& Rotation,
	const lcVector3& SurfaceAxis, float PlacementOffset)
{
	float MatingOffset = PlacementOffset;
	float BestOffsetDifference = std::numeric_limits<float>::infinity();

	lcVisitConnectionParts(MovingData, lcMatrix44Identity(), [&](const lcPieceData* Part, const lcMatrix44& Transform)
	{
		for (const lcConnection& Connection : Part->GetConnections())
		{
			const lcPlacementSolver::ConnectionPoint Point(Connection, Transform);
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
	});

	return MatingOffset;
}

std::optional<lcPlacementResult> lcPlacementSolver::TryStudPlacementOnFace(const lcPlacementSolver::StudMatingFace& MatingFace, const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest)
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

		if (MovingPiece && mRetained && !lcMatrix33Similar(mRetained->ProposalRotation, SnapRotation))
			mRetained.reset();

		const lcVector3 RotatedGrabOffset = MovingPiece ? lcMul(GrabOffset, Rotation) : lcVector3(0, 0, 0);
		const lcMatrix44 ProposedTransform = GetStudMatingTransform(MatingFace, SurfaceTransform, SnapRotation, RotatedGrabOffset, PlacementOffset, PieceData);
		std::optional<lcPlacementStudTurnContext> Turn;
		if (MovingPiece)
			Turn = lcPlacementStudTurnContext{ ProposedTransform.GetTranslation() - RotatedGrabOffset, FacePoint, FaceDirection, TargetType };

		return TryConnectionPlacement(ProposedTransform, MousePiece, true, Turn, ObjectRayTest);
	};

	const bool CanTryTilt = MovingPiece && !lcIsZero(GrabRotation[2] - NoRotation[2]);
	const bool RetainedTilt = CanTryTilt && mRetained &&
		lcMatrix33Similar(mRetained->ProposalRotation, lcMul(PlacementRotation, GrabRotation)) &&
		!lcMatrix33Similar(mRetained->ProposalRotation, PlacementRotation);
	const std::optional<lcPlacementResult> Snap = TryMatingPose(RetainedTilt ? GrabRotation : NoRotation);
	if (Snap || !CanTryTilt)
		return Snap;

	return TryMatingPose(RetainedTilt ? NoRotation : GrabRotation);
}

std::optional<lcPlacementResult> lcPlacementSolver::GetSurfacePlacement(const lcObjectRayTest& ObjectRayTest)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	const lcPlacementOptions& Options = Drag ? Drag->Options : mInsertOptions;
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

	std::optional<lcPlacementSolver::StudMatingFace> MatingFace;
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
		std::optional<lcPlacementResult> Snap = TryStudPlacementOnFace(*MatingFace, PlacementRotation, PlacementOffset, ObjectRayTest);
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

		std::optional<lcPlacementResult> Snap = TryConnectionPlacement(lcMatrix44(PlacementRotation, lcMul31(ProposedPosition, SurfaceTransform)), MatingFace ? nullptr : MousePiece, true, std::nullopt, ObjectRayTest);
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

	const lcPlacementResultMode ResultMode = UsePlacementTransform ? lcPlacementResultMode::PlacementTransform : lcPlacementResultMode::Grid;
	return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, WorldMatrix, ColorIndex }, ResultMode);
}

std::optional<lcPlacementResult> lcPlacementSolver::GetPlacementWithoutHit(const lcObjectRayTest& ObjectRayTest)
{
	lcModel& ActiveModel = *mView->GetActiveModel();
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	const lcPlacementOptions& Options = Drag ? Drag->Options : mInsertOptions;
	const int ColorIndex = Options.ColorIndex;
	const bool AllowConnectionSnap = Options.AllowConnectionSnap;
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcMatrix44 StartTransform = Drag ? Drag->StartTransform : lcMatrix44Identity();
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);
	const lcMatrix33 StartRotation = MovingPiece ? lcMatrix33(StartTransform) : lcMatrix33Identity();
	const lcBoundingBox& BoundingBox = MovingPiece ? MovingPiece->GetBoundingBox() : PieceData->GetBoundingBox();

	const bool RetainedInsert = !MovingPiece && RetainConnectionPlacement(PieceData);
	if (RetainedInsert && !mRetained->IsClipSnap)
		return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, mRetained->SnappedTransform, ColorIndex }, lcPlacementResultMode::Connection);

	const std::vector<lcConnection>& Connections = PieceData->GetConnections();
	if (!MovingPiece && (lcConnectionModel(PieceData) || std::any_of(Connections.begin(), Connections.end(), [](const lcConnection& Connection)
	{
		return Connection.CanSnapToRay();
	})))
	{
		const lcMatrix44 Proposed(StartRotation, ObjectRayTest.Start);
		std::optional<lcPlacementResult> Snap = TryConnectionPlacement(Proposed, nullptr, false, std::nullopt, ObjectRayTest);
		if (Snap)
			return Snap;
	}

	if (RetainedInsert && mRetained)
		return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, mRetained->SnappedTransform, ColorIndex }, lcPlacementResultMode::Connection);

	const std::array<lcVector3, 2> ClickPoints = { ObjectRayTest.Start, ObjectRayTest.End };

	if (MovingPiece && AllowConnectionSnap)
	{
		// Keep the mating depth across a face edge while the pointer remains in the release radius.
		const bool Retained = RetainConnectionPlacement(nullptr) && lcMatrix33Similar(lcMatrix33(mRetained->SnappedTransform), StartRotation);
		const lcVector3 GrabStart = (Retained ? mRetained->SnappedTransform : StartTransform).GetTranslation() - GrabOffset;
		const lcVector3 DragNormal = Retained ? mEndpoints.Stationary[mRetained->Pair.second].Connection.Direction : lcVector3(0, 0, 1);
		const lcVector3 ViewDirection = GetViewDirection();
		lcVector3 ProposedPosition;

		if (!lcLineSegmentPlaneIntersection(&ProposedPosition, ClickPoints[0], ClickPoints[1], lcVector4(DragNormal, -lcDot(DragNormal, GrabStart))) &&
			!lcLineSegmentPlaneIntersection(&ProposedPosition, ClickPoints[0], ClickPoints[1], lcVector4(ViewDirection, -lcDot(ViewDirection, GrabStart))))
		{
			ProposedPosition = GetFallbackPosition();
		}

		std::optional<lcPlacementResult> Snap = TryConnectionPlacement(lcMatrix44(StartRotation, ProposedPosition + GrabOffset), nullptr, false, std::nullopt, ObjectRayTest);
		if (Snap)
			return Snap;

		mRetained.reset();
	}

	lcVector3 Intersection;
	const lcVector3 PlacementGrabOffset = MovingPiece && AllowConnectionSnap ? GrabOffset : lcVector3(0, 0, 0);

	if (lcLineSegmentPlaneIntersection(&Intersection, ClickPoints[0], ClickPoints[1], lcVector4(0, 0, 1, BoundingBox.Min.z)))
	{
		Intersection.x += PlacementGrabOffset.x;
		Intersection.y += PlacementGrabOffset.y;
		Intersection = ActiveModel.SnapPosition(Intersection);
		return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, lcMatrix44(StartRotation, Intersection), ColorIndex }, lcPlacementResultMode::Grid);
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
		return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, lcMatrix44(StartRotation, Intersection), ColorIndex }, lcPlacementResultMode::Grid);
	}

	const lcVector3 FallbackPosition = GetFallbackPosition();

	return lcPlacementResult::FromPrimaryPiece(lcPlacementPieceInfo{ PieceData, lcMatrix44(StartRotation, FallbackPosition + PlacementGrabOffset), ColorIndex }, lcPlacementResultMode::Grid);
}

bool lcPlacementSolver::IsStudTurnTarget(const lcPlacementSolver::ConnectionEndpoint& Target, const lcPlacementConnectionSnapContext& Context)
{
	if (!Context.Turn || Target.Piece != Context.SurfacePiece)
		return false;

	const lcPlacementStudTurnContext& Turn = *Context.Turn;
	return Target.Connection.Type == Turn.TargetType && AreStudDirectionsAligned(Target.Connection.Direction, Turn.FaceDirection) &&
		fabsf(lcDot(Target.Connection.Position - Turn.FacePoint, Turn.FaceDirection)) <= lcPlacementOccupiedTolerance;
}

lcMatrix44 lcPlacementSolver::GetStudTurnCorrection(const lcVector3& MovingAnchor, const lcPlacementSolver::ConnectionPoint& Target, float Angle)
{
	const lcMatrix33 Rotation = lcMatrix33FromAxisAngle(Target.Direction, Angle);
	return lcMatrix44(Rotation, Target.Position - lcMul(MovingAnchor, Rotation));
}

std::vector<float> lcPlacementSolver::GetStudTurnAngles(const std::vector<lcPlacementSolver::ConnectionEndpoint>& MovingEndpoints, const std::vector<lcPlacementSolver::ConnectionEndpoint>& StationaryEndpoints, const StudSnapAnchor& Anchor, const lcMatrix44& MovingToProposed)
{
	const lcPlacementSolver::ConnectionEndpoint& MovingAnchor = MovingEndpoints[Anchor.Pair.first];
	const lcPlacementSolver::ConnectionEndpoint& TargetAnchor = StationaryEndpoints[Anchor.Pair.second];
	const lcVector3 Axis = lcNormalize(TargetAnchor.Connection.Direction);
	std::vector<float> Angles;

	for (const lcPlacementSolver::ConnectionEndpoint& Moving : MovingEndpoints)
	{
		if (Moving.Connection.Type != MovingAnchor.Connection.Type)
			continue;

		const lcVector3 MovingOffset = lcMul30(Moving.Connection.Position - MovingAnchor.Connection.Position, MovingToProposed);
		const float Distance = MovingOffset.Length();
		if (Distance <= lcPlacementOccupiedTolerance || Distance > lcPlacementStudTurnNeighborDistance + lcPlacementOccupiedTolerance || fabsf(lcDot(MovingOffset, Axis)) > lcPlacementOccupiedTolerance)
			continue;

		if (!AreStudDirectionsAligned(lcMul30(Moving.Connection.Direction, MovingToProposed), Axis))
			continue;

		const float X = TargetAnchor.Connection.Position.x;
		const float Range = Distance + lcPlacementOccupiedTolerance;
		for (auto Target = FindEndpointByX(StationaryEndpoints, X - Range); Target != StationaryEndpoints.cend() && Target->Connection.Position.x <= X + Range; ++Target)
		{
			if (Target->Connection.Type != TargetAnchor.Connection.Type)
				continue;

			const lcVector3 TargetOffset = Target->Connection.Position - TargetAnchor.Connection.Position;
			if (fabsf(lcDot(TargetOffset, Axis)) > lcPlacementOccupiedTolerance || fabsf(TargetOffset.Length() - Distance) > lcPlacementOccupiedTolerance ||
				!AreStudDirectionsAligned(Target->Connection.Direction, Axis))
				continue;

			const float Angle = atan2f(lcDot(Axis, lcCross(MovingOffset, TargetOffset)), lcDot(MovingOffset, TargetOffset));
			if (fabsf(Angle) <= lcPlacementStudTurnTolerance || fabsf(Angle) > lcPlacementMaxStudTurn + lcPlacementStudTurnTolerance)
				continue;

			if (std::none_of(Angles.begin(), Angles.end(), [Angle](float Other) { return fabsf(Angle - Other) < lcPlacementStudTurnTolerance; }))
				Angles.push_back(Angle);
		}
	}

	return Angles;
}

std::optional<lcPlacementSolver::StudSnapCandidate> lcPlacementSolver::FindStudSnapWithTurn(std::vector<lcPlacementSolver::ConnectionEndpoint>& MovingEndpoints, const std::vector<StudSnapAnchor>& Anchors, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, const lcVector2& GrabScreen, const lcMatrix44* UnturnedCorrection)
{
	std::optional<StudSnapCandidate> BestTurn;
	size_t BestCount = 1;
	constexpr float GrabLimitSquared = lcPlacementStudTurnGrabScreenLimit * lcPlacementStudTurnGrabScreenLimit;

	auto CountContacts = [&](const lcMatrix44& Correction)
	{
		return CountStudContacts(MovingEndpoints, lcMul(MovingToProposed, Correction));
	};

	for (size_t Index = 0; Index < Anchors.size(); Index++)
	{
		const StudSnapAnchor& Anchor = Anchors[Index];
		const lcPlacementSolver::ConnectionPoint& Target = mEndpoints.Stationary[Anchor.Pair.second].Connection;
		for (float Angle : GetStudTurnAngles(MovingEndpoints, mEndpoints.Stationary, Anchor, MovingToProposed))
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
		const lcVector3 Position = mEndpoints.Stationary[Anchor.Pair.second].Connection.Position;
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

std::optional<lcVector2> lcPlacementSolver::ProjectEndpoint(const lcPlacementConnectionSnapContext& Context, const lcVector3& Position)
{
	const lcVector4 Clip = lcMul4(lcVector4(Position, 1.0f), Context.ModelToClip);

	if (!(Clip.w > LC_EPSILON && fabsf(Clip.z) <= Clip.w))
		return std::nullopt;

	return lcVector2((Clip.x / Clip.w + 1.0f) * Context.LogicalViewportSize.x * 0.5f, (Clip.y / Clip.w + 1.0f) * Context.LogicalViewportSize.y * 0.5f);
}

std::optional<float> lcPlacementSolver::GetStudGrabScreenDistanceSquared(const lcMatrix44& Correction, const lcPlacementConnectionSnapContext& Context, const lcVector2& GrabScreen, lcVector2& SnappedGrabScreen)
{
	const lcVector3& GrabPoint = Context.Turn->GrabPoint;
	const lcVector3 SnappedGrab = lcMul31(GrabPoint, Correction);
	if (lcLengthSquared(SnappedGrab - GrabPoint) > lcPlacementWorldLimit * lcPlacementWorldLimit)
		return std::nullopt;

	const std::optional<lcVector2> SnappedScreen = ProjectEndpoint(Context, SnappedGrab);
	if (!SnappedScreen)
		return std::nullopt;

	SnappedGrabScreen = *SnappedScreen;
	const float X = SnappedGrabScreen.x - GrabScreen.x;
	const float Y = SnappedGrabScreen.y - GrabScreen.y;
	return X * X + Y * Y;
}

std::optional<float> lcPlacementSolver::GetPairScreenDistanceSquared(const lcPlacementSolver::ConnectionPoint& Proposed, const lcPlacementSolver::ConnectionEndpoint& Target, const SnapCorrection& Correction, const lcPlacementConnectionSnapContext& Context, bool Retained, lcVector2& ScreenCorrection)
{
	const lcVector3 Difference = Correction.SeatedAnchor - Correction.ProposedAnchor;
	const float WorldDistanceSquared = lcLengthSquared(Difference);
	const bool OnMatingPlane = fabsf(lcDot(Difference, Target.Connection.Direction)) <= lcPlacementOccupiedTolerance;
	// A ray hit establishes which surface is under the cursor. On that same
	// mating plane, cover the gaps between studs even when zoomed in.
	const bool StudPair = Proposed.Type != lcStudType::None && Target.Connection.Type != lcStudType::None;
	const bool HoveredPiece = Context.HasSurfaceHit && Target.Piece == Context.SurfacePiece;
	const bool OnHoveredFace = StudPair && HoveredPiece && OnMatingPlane &&
		WorldDistanceSquared <= 2.0f * lcPlacementHalfStudPitch * lcPlacementHalfStudPitch + lcPlacementOccupiedTolerance;

	// The ray disambiguates depth for the hovered piece. A studded face has
	// its own depth check so the tilt and release behavior stays consistent.
	const bool DepthValid = Retained && !Context.HasSurfaceHit ? OnMatingPlane :
		OnHoveredFace || (HoveredPiece && !StudPair) || fabsf(lcDot(Difference, Context.ViewDirection)) <= lcPlacementDepthLimit;

	if (WorldDistanceSquared > lcPlacementWorldLimit * lcPlacementWorldLimit || !DepthValid)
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


bool lcPlacementSolver::IsClipMateVisible(const lcPlacementSolver::ConnectionEndpoint& Target, const lcVector3& Seat, const lcPlacementConnectionSnapRay& Ray)
{
	const float RayLength = lcLength(Ray.End - Ray.Start);
	if (RayLength <= LC_EPSILON)
		return false;

	const lcPlacementSolver::ConnectionPoint& Point = Target.Connection;
	const lcPlacementCylinderPickingRay Pick(*Point.Connection, Point.Position, Point.Direction, Point.Transverse, Ray, RayLength);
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
		if (Section.Profile == lcCylinderConnection::SectionProfile::Round && AxialSeat >= Start - lcPlacementOccupiedTolerance && AxialSeat <= Start + Length + lcPlacementOccupiedTolerance)
		{
			const std::optional<float> Depth = Pick.Intersect(Start, Length, Section.Radius);
			if (Depth && *Depth <= Pick.VisibleDepth)
				return true;
		}
		Start += Length;
	}

	return false;
}

bool lcPlacementSolver::RaySnapCandidate::IsAfter(bool OtherDirectHit, float OtherDepth) const
{
	if (DirectHit != OtherDirectHit)
		return OtherDirectHit;

	return Depth > OtherDepth;
}

bool lcPlacementSolver::RaySnapCandidate::NeedsMoreCorrection(float OtherDistanceSquared, const lcMatrix44& OtherTransform) const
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

std::optional<lcPlacementSolver::RaySnapCandidate> lcPlacementSolver::FindBoreSnap(std::vector<lcPlacementSolver::ConnectionEndpoint>& MovingEndpoints, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, const lcPiece* GrabbedPiece)
{
	if (!Context.PlacementRay)
		return std::nullopt;

	constexpr float CaptureExtension = 6.0f;
	constexpr float CaptureMargin = 3.0f;

	struct InsertCandidate
	{
		size_t Index;
		lcPlacementSolver::ConnectionPoint Proposed;
		lcVector3 VolumeCenter;
		float VolumeRadius;
		bool UniformShaft;
		std::optional<float> GripEnd;
		float ShaftSplit;
	};

	std::vector<InsertCandidate> Inserts;
	for (size_t Index = 0; Index < MovingEndpoints.size(); Index++)
	{
		lcPlacementSolver::ConnectionPoint Proposed = MovingEndpoints[Index].Connection;
		const lcCylinderConnection* Insert = Proposed.Connection->GetBoreInsert();
		if (!Insert)
			continue;

		Proposed.Transform(MovingToProposed);
		const bool UniformShaft = Insert->Sections.size() == 1 && Insert->Caps == lcCylinderConnection::CylinderCaps::None;
		std::optional<float> GripEnd;
		float ShaftSplit = 0.0f;
		if (GrabbedPiece && MovingEndpoints[Index].Piece == GrabbedPiece && !UniformShaft && Insert->Caps == lcCylinderConnection::CylinderCaps::None)
		{
			// A flange divides a stepped pin into its two insertion ends.
			float Position = Insert->Centered ? -Proposed.Reach : 0.0f;
			ShaftSplit = Insert->Centered ? 0.0f : Proposed.Reach * 0.5f;
			float LargestRadius = lcMax(Insert->GetNominalSection(0).Radius, Insert->GetNominalSection(Insert->Sections.size() - 1).Radius);
			for (size_t SectionIndex = 0; SectionIndex < Insert->Sections.size(); SectionIndex++)
			{
				const lcCylinderConnection::Section& Section = Insert->Sections[SectionIndex];
				const float Length = Section.Length * Proposed.Connection->Scale.z;
				if (&Section == &Insert->GetNominalSection(SectionIndex) && Section.Radius > LargestRadius)
				{
					LargestRadius = Section.Radius;
					ShaftSplit = Position + Length * 0.5f;
				}

				Position += Length;
			}

			const float GripOffset = lcDot(Context.PlacementRay->ProposedGrab - Proposed.Position, Proposed.Direction) - ShaftSplit;
			if (fabsf(GripOffset) > lcPlacementOccupiedTolerance)
				GripEnd = GripOffset > 0.0f ? 1.0f : -1.0f;
		}

		const float HalfLength = Insert->Centered ? Proposed.Reach : Proposed.Reach * 0.5f;
		lcVector3 VolumeCenter = Proposed.Position;
		if (!Insert->Centered)
			VolumeCenter += HalfLength * Proposed.Direction;

		float Radius = 0.0f;
		for (const lcCylinderConnection::Section& Section : Insert->Sections)
			Radius = lcMax(Radius, Section.Radius);
		Radius *= lcMax(Proposed.Connection->Scale.x, Proposed.Connection->Scale.y);
		const float VolumeRadius = std::hypot(HalfLength, Radius);
		Inserts.push_back({ Index, Proposed, VolumeCenter, VolumeRadius, UniformShaft, GripEnd, ShaftSplit });
	}

	if (Inserts.empty())
		return std::nullopt;

	const lcPlacementConnectionSnapRay& Ray = *Context.PlacementRay;
	const float RayLength = lcLength(Ray.End - Ray.Start);
	if (RayLength <= LC_EPSILON)
		return std::nullopt;

	const lcVector3 RayDirection = (Ray.End - Ray.Start) / RayLength;
	const float VisibleDepth = lcMin(RayLength, Ray.HitDistance + lcPlacementOccupiedTolerance);
	float BestDistance = std::numeric_limits<float>::infinity();
	std::optional<RaySnapCandidate> Best;

	// Test the visible opening once per stationary bore before checking fit.
	for (size_t TargetIndex = 0; TargetIndex < mEndpoints.Stationary.size(); TargetIndex++)
	{
		lcPlacementSolver::ConnectionEndpoint& Target = mEndpoints.Stationary[TargetIndex];
		const lcPlacementSolver::ConnectionPoint& Bore = Target.Connection;
		const lcCylinderConnection* Cylinder = Bore.Connection->GetBoreOpening();
		if (!Cylinder)
			continue;

		const float Approach = lcDot(Bore.Direction, RayDirection);
		const float Length = Bore.Reach * (Cylinder->Centered ? 2.0f : 1.0f);
		const lcVector3 Start = Cylinder->Centered ? Bore.Position - Bore.Reach * Bore.Direction : Bore.Position;
		bool FromStart = Approach > 0.0f;
		std::optional<float> CaptureDepth;

		if (Context.RayAtPoint && Cylinder->Caps == lcCylinderConnection::CylinderCaps::None)
		{
			const lcConnection& Connection = *Bore.Connection;
			const lcPlacementCylinderPickingRay Pick(Connection, Start, Bore.Direction, Bore.Transverse, Ray, RayLength);
			const lcCylinderConnection::Section& First = Cylinder->Sections.front();
			const lcCylinderConnection::Section& Last = Cylinder->Sections.back();
			using Profile = lcCylinderConnection::SectionProfile;
			const float RadialMargin = CaptureMargin / lcMax(Connection.Scale.x, Connection.Scale.y);
			if (First.Profile == Profile::Round && Last.Profile == Profile::Round)
			{
				// Cover the entire bore, including the space beyond both mouths.
				const float Radius = lcMin(First.Radius, Last.Radius) + RadialMargin;
				const std::optional<float> Depth = Pick.Intersect(-CaptureExtension, Length + 2.0f * CaptureExtension, Radius);
				if (Depth && *Depth <= VisibleDepth)
				{
					CaptureDepth = Depth;
					const float AxialPosition = lcDot(Ray.Start + *Depth * RayDirection - Start, Bore.Direction);
					const float OffsetFromCenter = AxialPosition - Length * 0.5f;
					if (fabsf(OffsetFromCenter) > lcPlacementOccupiedTolerance)
						FromStart = OffsetFromCenter < 0.0f;
				}
			}
			else
			{
				const bool ApproachFromStart = FromStart;
				for (bool FromThisEnd : { ApproachFromStart, !ApproachFromStart })
				{
					const lcCylinderConnection::Section& Section = FromThisEnd ? First : Last;
					if (Section.Profile != Profile::Round)
						continue;

					const float CaptureStart = FromThisEnd ? -CaptureExtension : Length;
					const std::optional<float> Depth = Pick.Intersect(CaptureStart, CaptureExtension, Section.Radius + RadialMargin);
					if (Depth && *Depth <= VisibleDepth && (!CaptureDepth || *Depth < *CaptureDepth))
					{
						CaptureDepth = Depth;
						FromStart = FromThisEnd;
					}
				}
			}
		}

		if (!CaptureDepth && fabsf(Approach) <= LC_EPSILON)
			continue;

		if (Cylinder->IsCapped(FromStart ? lcCylinderConnection::CylinderCaps::A : lcCylinderConnection::CylinderCaps::B))
			continue;

		const lcVector3 Mouth = FromStart ? Start : Start + Length * Bore.Direction;
		const std::optional<lcVector2> MouthScreen = ProjectEndpoint(Context, Mouth);
		if (!MouthScreen)
			continue;

		const float X = Context.Cursor.x - MouthScreen->x;
		const float Y = Context.Cursor.y - MouthScreen->y;
		const float Distance = X * X + Y * Y;
		bool DirectHit = true;
		float Depth;
		if (CaptureDepth)
			Depth = *CaptureDepth;
		else
		{
			Depth = lcDot(Mouth - Ray.Start, Bore.Direction) / Approach;
			if (Depth < 0.0f || Depth > VisibleDepth)
				continue;

			const lcCylinderConnection::Section& MouthSection = FromStart ? Cylinder->Sections.front() : Cylinder->Sections.back();
			const lcVector3 RayOffset = Mouth - (Ray.Start + Depth * RayDirection);
			const lcVector3 Across = lcCross(Bore.Direction, Bore.Transverse);
			const float RadialX = lcDot(RayOffset, Bore.Transverse) / Bore.Connection->Scale.x;
			const float RadialY = lcDot(RayOffset, Across) / Bore.Connection->Scale.y;
			if (MouthSection.Profile == lcCylinderConnection::SectionProfile::Square)
				DirectHit = fabsf(RadialX) <= MouthSection.Radius && fabsf(RadialY) <= MouthSection.Radius;
			else
				DirectHit = RadialX * RadialX + RadialY * RadialY <= MouthSection.Radius * MouthSection.Radius;

			// Allow screen-space tolerance for empty space and hits on the rim plane.
			const bool HitOffRim = Ray.HitPiece && (Target.Piece != Ray.HitPiece || fabsf(Depth - Ray.HitDistance) > lcPlacementOccupiedTolerance);
			if (!DirectHit && (Distance > lcPlacementScreenLimit * lcPlacementScreenLimit || HitOffRim))
				continue;
		}

		if (Best && !Best->IsAfter(DirectHit, Depth) &&
			(Best->DirectHit != DirectHit || Best->Depth != Depth || Distance >= BestDistance))
			continue;

		const lcVector3 BoreVolumeCenter = Start + 0.5f * Length * Bore.Direction;
		float BoreCaptureRadius = 0.0f;
		if (CaptureDepth)
		{
			const float MouthRadius = lcMax(Cylinder->Sections.front().Radius, Cylinder->Sections.back().Radius);
			const float RadialExtent = MouthRadius * lcMax(Bore.Connection->Scale.x, Bore.Connection->Scale.y) + CaptureMargin;
			BoreCaptureRadius = std::hypot(0.5f * Length + CaptureExtension, RadialExtent);
		}

		for (const InsertCandidate& Insert : Inserts)
		{
			const lcPlacementSolver::ConnectionPoint& Proposed = Insert.Proposed;
			const bool UseVolumeCapture = CaptureDepth && MovingEndpoints[Insert.Index].Piece;
			if (UseVolumeCapture)
			{
				// Compare the volumes where the ray places the grip. Their extents
				// allow the held end to reach the bore even when the shaft is sideways.
				const lcVector3 GripAtCapture = Ray.Start + *CaptureDepth * RayDirection;
				const lcVector3 CenterAtCapture = Insert.VolumeCenter + GripAtCapture - Ray.ProposedGrab;
				const float Range = Insert.VolumeRadius + BoreCaptureRadius + lcPlacementOccupiedTolerance;
				if (lcLengthSquared(CenterAtCapture - BoreVolumeCenter) > Range * Range)
					continue;
			}

			const bool AimAtBoreCenter = Insert.UniformShaft && Cylinder->Caps == lcCylinderConnection::CylinderCaps::None;
			const lcVector3 AimPoint = AimAtBoreCenter ? BoreVolumeCenter : Mouth;
			const float AimDepth = lcDot(AimPoint - Ray.Start, RayDirection);
			const lcVector3 BaseShift = Ray.Start + AimDepth * RayDirection - Ray.ProposedGrab;
			lcVector3 Shift = BaseShift;
			if (!Insert.UniformShaft)
				Shift -= lcDot(Proposed.Position + Shift - AimPoint, Bore.Direction) * Bore.Direction;
			if (UseVolumeCapture)
			{
				const lcVector3 CenterDelta = BoreVolumeCenter - (Insert.VolumeCenter + Shift);
				Shift += CenterDelta - lcDot(CenterDelta, Bore.Direction) * Bore.Direction;
			}

			const lcMatrix44 ToBore = lcMatrix44Translation(Shift);
			lcPlacementSolver::ConnectionPoint NearBore = Proposed;
			NearBore.Transform(ToBore);

			std::array<std::optional<BoreEndPreference>, 3> Preferences{};
			size_t PreferenceCount = 1;
			if (Insert.GripEnd)
			{
				const float EntryDirection = FromStart ? 1.0f : -1.0f;
				const float BoreCenter = Cylinder->Centered ? 0.0f : Length * 0.5f;
				const float PreferredDirection = EntryDirection * *Insert.GripEnd;
				Preferences[0] = BoreEndPreference{ PreferredDirection, EntryDirection, Insert.ShaftSplit, BoreCenter };
				Preferences[1] = BoreEndPreference{ -PreferredDirection, EntryDirection, Insert.ShaftSplit, BoreCenter };
				PreferenceCount = Preferences.size();
			}

			for (size_t PreferenceIndex = 0; PreferenceIndex < PreferenceCount; PreferenceIndex++)
			{
				const std::optional<SnapCorrection> Correction = GetSnapCorrection(NearBore, Bore, false, std::nullopt, Preferences[PreferenceIndex]);
				if (!Correction)
					continue;

				const lcVector3 AnchorDelta = Correction->SeatedAnchor - Correction->ProposedAnchor;
				lcVector3 LimitedDelta = AnchorDelta;

				// The shaft origin can be far outside a blind bore when its tip is seated.
				if (Insert.UniformShaft && !AimAtBoreCenter)
					LimitedDelta -= lcDot(LimitedDelta, Bore.Direction) * Bore.Direction;

				if (!UseVolumeCapture && lcLengthSquared(LimitedDelta) > lcPlacementWorldLimit * lcPlacementWorldLimit)
					continue;

				if (GetOccupancy(Target, mEndpoints.Stationary, true, mEndpoints.StationaryReach).Exclusive ||
					GetOccupancy(MovingEndpoints[Insert.Index], MovingEndpoints, false, 0.0f).Exclusive)
					break;

				const lcMatrix44 Transform = lcMul(ToBore, Correction->Transform);
				if (!CanSeat(MovingEndpoints, lcMul(MovingToProposed, Transform), nullptr))
					continue;

				const float CorrectionDistanceSquared = lcLengthSquared(Shift - BaseShift + AnchorDelta);
				if (Best && Best->Pair.second == TargetIndex && !Best->NeedsMoreCorrection(CorrectionDistanceSquared, Correction->Transform))
					break;

				BestDistance = Distance;
				Best = RaySnapCandidate{ Transform, std::make_pair(Insert.Index, TargetIndex), Depth, DirectHit, CorrectionDistanceSquared };
				break;
			}
		}
	}

	return Best;
}

std::optional<lcPlacementSolver::RaySnapCandidate> lcPlacementSolver::FindClipSnap(std::vector<lcPlacementSolver::ConnectionEndpoint>& MovingEndpoints, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context)
{
	if (!Context.PlacementRay)
		return std::nullopt;

	using Endpoint = lcPlacementSolver::ConnectionEndpoint;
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

	const lcPlacementConnectionSnapRay& Ray = *Context.PlacementRay;
	const float RayLength = lcLength(Ray.End - Ray.Start);
	if (RayLength <= LC_EPSILON)
		return std::nullopt;

	const lcVector3 RayDirection = (Ray.End - Ray.Start) / RayLength;
	const std::optional<std::pair<size_t, size_t>> Retained = mRetained && mRetained->IsClipSnap ? std::optional(mRetained->Pair) : std::nullopt;
	std::optional<RaySnapCandidate> Best;

	for (size_t TargetIndex = 0; TargetIndex < mEndpoints.Stationary.size(); TargetIndex++)
	{
		Endpoint& Target = mEndpoints.Stationary[TargetIndex];
		const lcPlacementSolver::ConnectionPoint& Point = Target.Connection;
		const lcConnection& Connection = *Point.Connection;
		const lcClipConnection* Clip = MovingBars.empty() ? nullptr : std::get_if<lcClipConnection>(&Connection.Shape);
		const lcCylinderConnection* Bar = MovingClips.empty() ? nullptr : Connection.GetClipBar();
		if (!Clip && !Bar)
			continue;

		const lcPlacementCylinderPickingRay Pick(*Point.Connection, Point.Position, Point.Direction, Point.Transverse, Ray, RayLength);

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
				if (Hit.z >= -lcPlacementOccupiedTolerance && Hit.z <= Length + lcPlacementOccupiedTolerance &&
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
				lcPlacementSolver::ConnectionPoint Proposed = Moving.Connection;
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

				const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Point, false, PickedBarPosition, std::nullopt);
				if (!Correction || lcLengthSquared(Correction->SeatedAnchor - Correction->ProposedAnchor) > lcPlacementWorldLimit * lcPlacementWorldLimit)
					continue;

				const float CorrectionDistanceSquared = lcLengthSquared(Offset - Shift + Correction->SeatedAnchor - Correction->ProposedAnchor);
				if (IsSameHit() && BestRetained == ThisRetained && !Best->NeedsMoreCorrection(CorrectionDistanceSquared, Correction->Transform))
					continue;

				const lcMatrix44 Transform = lcMul(ToTarget, Correction->Transform);
				if (!CanSeat(MovingEndpoints, lcMul(MovingToProposed, Transform), nullptr))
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

const lcGenericConnection* lcPlacementSolver::GetRayPickableGeneric(const lcConnection& Connection)
{
	const lcGenericConnection* Generic = std::get_if<lcGenericConnection>(&Connection.Shape);
	using Bounds = lcGenericConnection::Bounds;
	if (Generic && (Generic->BoundsShape == Bounds::Sphere || Generic->BoundsShape == Bounds::Cylinder ||
		Generic->BoundsShape == Bounds::Cube || Generic->BoundsShape == Bounds::Box))
		return Generic;

	return nullptr;
}

lcVector3 lcPlacementSolver::GetPickCenter(const ConnectionPoint& Point)
{
	const lcFingersConnection* Fingers = std::get_if<lcFingersConnection>(&Point.Connection->Shape);
	if (Fingers && !Fingers->Centered)
		return Point.Position + Point.Reach * 0.5f * Point.Direction;

	return Point.Position;
}

bool lcPlacementSolver::HasMatchingBounds(const lcConnection& First, const lcConnection& Second)
{
	if (std::holds_alternative<lcFingersConnection>(First.Shape) && std::holds_alternative<lcFingersConnection>(Second.Shape))
		return true;

	const lcGenericConnection* FirstBounds = GetRayPickableGeneric(First);
	const lcGenericConnection* SecondBounds = GetRayPickableGeneric(Second);
	return FirstBounds && SecondBounds && FirstBounds->BoundsShape == SecondBounds->BoundsShape;
}

std::optional<lcPlacementConnectionSnapRay> lcPlacementSolver::GetVolumeRay(const ConnectionPoint& Proposed, const lcPlacementConnectionSnapContext& Context)
{
	if (!Context.RayAtPoint ||
		(!GetRayPickableGeneric(*Proposed.Connection) && !std::holds_alternative<lcFingersConnection>(Proposed.Connection->Shape)))
		return std::nullopt;

	const lcVector3 Center = GetPickCenter(Proposed);
	if (!ProjectEndpoint(Context, Center))
		return std::nullopt;

	return Context.RayAtPoint(Center);
}

std::optional<lcPlacementSolver::VolumeHit> lcPlacementSolver::PickVolume(const ConnectionPoint& Proposed, const ConnectionEndpoint& Target, std::pair<size_t, size_t> Pair,
		const lcPlacementConnectionSnapRay& VolumeRay, const lcPlacementConnectionSnapContext& Context, std::optional<lcMatrix44>& ClipToModel)
{
	auto GetUnoccludedRay = [&](const lcVector2& Screen) -> std::optional<lcPlacementConnectionSnapRay>
	{
		if (!ClipToModel)
			ClipToModel = lcMatrix44Inverse(Context.ModelToClip);

		const float X = 2.0f * Screen.x / Context.LogicalViewportSize.x - 1.0f;
		const float Y = 2.0f * Screen.y / Context.LogicalViewportSize.y - 1.0f;
		const lcVector4 Start = lcMul4(lcVector4(X, Y, -1.0f, 1.0f), *ClipToModel);
		const lcVector4 End = lcMul4(lcVector4(X, Y, 1.0f, 1.0f), *ClipToModel);
		if (fabsf(Start.w) <= std::numeric_limits<float>::min() || fabsf(End.w) <= std::numeric_limits<float>::min())
			return std::nullopt;

		return lcPlacementConnectionSnapRay{ lcVector3(Start / Start.w), lcVector3(End / End.w), lcVector3(0, 0, 0),
			std::numeric_limits<float>::infinity(), nullptr, false };
	};

	const lcConnection& First = *Proposed.Connection;
	const lcConnection& Second = *Target.Connection.Connection;
	const lcGenericConnection* Generic = GetRayPickableGeneric(Second);
	const lcFingersConnection* Fingers = std::get_if<lcFingersConnection>(&Second.Shape);
	if (!First.IsCompatibleWith(Second))
		return std::nullopt;

	const lcPlacementConnectionSnapRay* PickRay = &VolumeRay;
	std::optional<lcPlacementConnectionSnapRay> GripRay;
	const lcVector3 ProposedCenter = GetPickCenter(Proposed);
	const lcVector3 TargetCenter = GetPickCenter(Target.Connection);
	lcVector3 ScreenAnchor = ProposedCenter;
	lcVector3 Dimensions;
	if (Fingers)
		Dimensions = lcVector3(Fingers->Radius * Second.Scale.x, Fingers->Radius * Second.Scale.y,
			Target.Connection.Reach * (Fingers->Centered ? 2.0f : 1.0f));
	else
		Dimensions = Generic->GetScaledDimensions(Second.Scale);

	using Bounds = lcGenericConnection::Bounds;
	const bool BoxBounds = Generic && (Generic->BoundsShape == Bounds::Box || Generic->BoundsShape == Bounds::Cube);
	float Depth;
	if (Fingers || Generic->BoundsShape == Bounds::Cylinder)
	{
		// Expand the picking volume without changing the connector's mating frame.
		constexpr float CaptureMargin = 6.0f;
		constexpr float WallAllowance = 2.0f + lcPlacementOccupiedTolerance;
		const float CaptureLength = Dimensions.z + 2.0f * CaptureMargin;
		const float ConnectorRadius = Fingers ? Fingers->Radius : Generic->Dimensions.x;
		const float CaptureRadius = ConnectorRadius + CaptureMargin / lcMax(Second.Scale.x, Second.Scale.y);
		const ConnectionPoint& Point = Target.Connection;
		auto PickCylinder = [&](const lcPlacementConnectionSnapRay& Ray) -> std::optional<float>
		{
			const float RayLength = lcLength(Ray.End - Ray.Start);
			if (RayLength <= LC_EPSILON)
				return std::nullopt;

			const lcPlacementCylinderPickingRay Pick(Second, TargetCenter, Point.Direction, Point.Transverse, Ray, RayLength);
			const std::optional<float> HitDepth = Pick.Intersect(-CaptureLength * 0.5f, CaptureLength, CaptureRadius);
			if (HitDepth && *HitDepth <= Pick.VisibleDepth)
				return HitDepth;

			// The target hinge can hide its own connector behind its sleeve.
			if (Ray.HitPiece != Target.Piece || Ray.HitDistance > RayLength)
				return std::nullopt;

			const lcVector3 Hit = Pick.Start + Ray.HitDistance * Pick.Direction;
			const float WallX = Hit.x * Second.Scale.x / (Dimensions.x + WallAllowance);
			const float WallY = Hit.y * Second.Scale.y / (Dimensions.y + WallAllowance);
			if (fabsf(Hit.z) <= Dimensions.z * 0.5f + WallAllowance && WallX * WallX + WallY * WallY <= 1.0f)
				return Ray.HitDistance;

			return std::nullopt;
		};

		std::optional<float> HitDepth = PickCylinder(*PickRay);
		if (!HitDepth)
		{
			if (!Context.PlacementRay)
				return std::nullopt;

			const lcPlacementConnectionSnapRay& CursorRay = *Context.PlacementRay;
			const lcVector3 GripToAnchor = ProposedCenter - CursorRay.ProposedGrab;
			if (lcLengthSquared(GripToAnchor) <= lcPlacementWorldLimit * lcPlacementWorldLimit)
				HitDepth = PickCylinder(CursorRay);

			if (HitDepth)
				PickRay = &CursorRay;
			else
			{
				// Reproject a remote grip at the depth where its hinge would mate.
				const lcVector3 GripPlanePoint = TargetCenter - GripToAnchor;
				const lcVector4 GripPlane(Context.ViewDirection, -lcDot(GripPlanePoint, Context.ViewDirection));
				lcVector3 GripAtDepth;
				if (!lcLineSegmentPlaneIntersection(&GripAtDepth, CursorRay.Start, CursorRay.End, GripPlane))
					return std::nullopt;

				ScreenAnchor = GripAtDepth + GripToAnchor;
				const std::optional<lcVector2> Screen = ProjectEndpoint(Context, ScreenAnchor);
				if (!Screen)
					return std::nullopt;

				const std::optional<lcPlacementConnectionSnapRay> BoundsRay = GetUnoccludedRay(*Screen);
				if (!BoundsRay)
					return std::nullopt;

				const float BoundsRayLength = lcLength(BoundsRay->End - BoundsRay->Start);
				if (BoundsRayLength <= LC_EPSILON)
					return std::nullopt;

				// Include the sleeve in the coarse pick before ray testing the scene.
				const float BoundsRadius = lcMax(CaptureRadius, ConnectorRadius + WallAllowance / lcMin(Second.Scale.x, Second.Scale.y));
				const lcPlacementCylinderPickingRay BoundsPick(Second, TargetCenter, Point.Direction, Point.Transverse, *BoundsRay, BoundsRayLength);
				if (!BoundsPick.Intersect(-CaptureLength * 0.5f, CaptureLength, BoundsRadius))
					return std::nullopt;

				GripRay = Context.RayAtPoint(ScreenAnchor);
				HitDepth = PickCylinder(*GripRay);
				if (!HitDepth)
					return std::nullopt;

				PickRay = &*GripRay;
			}
		}

		Depth = *HitDepth;
	}
	else if (BoxBounds)
	{
		const lcPlacementConnectionSnapRay& Ray = *PickRay;
		const ConnectionPoint& Point = Target.Connection;
		const lcVector3 Across = lcCross(Point.Direction, Point.Transverse);
		auto ToLocal = [&](const lcVector3& Position)
		{
			const lcVector3 Offset = Position - Point.Position;
			return lcVector3(lcDot(Offset, Point.Transverse), lcDot(Offset, Across), lcDot(Offset, Point.Direction));
		};

		if (!lcBoundingBoxRayIntersectDistance(-Dimensions, Dimensions, ToLocal(Ray.Start), ToLocal(Ray.End), &Depth, nullptr, nullptr) ||
			Depth > lcMin(lcLength(Ray.End - Ray.Start), Ray.HitDistance + lcPlacementOccupiedTolerance))
			return std::nullopt;
	}
	else
	{
		const lcPlacementConnectionSnapRay& Ray = *PickRay;
		const float RayLength = lcLength(Ray.End - Ray.Start);
		const float Radius = lcMin(Dimensions.x, lcMin(Dimensions.y, Dimensions.z));
		if (RayLength <= LC_EPSILON || Radius <= 0.0f ||
			!lcSphereRayMinIntersectDistance(Target.Connection.Position, Radius, Ray.Start, Ray.End, &Depth) ||
			Depth > lcMin(RayLength, Ray.HitDistance + lcPlacementOccupiedTolerance))
			return std::nullopt;
	}

	// Bring the proposed anchor to the target's depth on the ray that picked it.
	const lcVector3 RayDirection = lcNormalize(PickRay->End - PickRay->Start);
	const float VolumeDepth = lcDot(PickRay->Start + Depth * RayDirection, Context.ViewDirection);
	lcVector3 Shift = lcDot(TargetCenter - ProposedCenter, RayDirection) * RayDirection;
	if (BoxBounds)
	{
		// A visible hit within the box establishes the allowed capture distance.
		Shift = Target.Connection.Position - Proposed.Position;
	}
	else if (PickRay != &VolumeRay)
	{
		const lcVector3 AimPoint = PickRay->Start + lcDot(TargetCenter - PickRay->Start, RayDirection) * RayDirection;
		Shift = AimPoint - ProposedCenter;
	}
	const lcMatrix44 ToTargetDepth = lcMatrix44Translation(Shift);
	ConnectionPoint NearTarget = Proposed;
	NearTarget.Transform(ToTargetDepth);
	std::optional<SnapCorrection> Correction = GetSnapCorrection(NearTarget, Target.Connection, false, std::nullopt, std::nullopt);
	if (!Correction)
		return std::nullopt;

	Correction->Transform = lcMul(ToTargetDepth, Correction->Transform);
	const std::optional<lcVector2> From = ProjectEndpoint(Context, ScreenAnchor);
	lcVector3 SnappedCenter = Correction->SeatedAnchor;
	if (Fingers)
		SnappedCenter = lcMul31(ProposedCenter, Correction->Transform);
	const std::optional<lcVector2> To = ProjectEndpoint(Context, SnappedCenter);
	if (!From || !To)
		return std::nullopt;

	lcVector2 VolumePickScreen = *From;
	if (Context.PlacementRay && PickRay == &*Context.PlacementRay)
		VolumePickScreen = Context.Cursor;

	const lcVector2 ScreenCorrection = lcVector2(To->x - From->x, To->y - From->y);
	const float DistanceSquared = ScreenCorrection.x * ScreenCorrection.x + ScreenCorrection.y * ScreenCorrection.y;

	if (!std::isfinite(VolumeDepth) || !std::isfinite(VolumePickScreen.x) || !std::isfinite(VolumePickScreen.y))
		return std::nullopt;

	return VolumeHit{ SnapCandidate{ Pair, Correction->Transform, DistanceSquared, ScreenCorrection }, VolumePickScreen, VolumeDepth, false };
}

void lcPlacementSolver::FindVolumeHits(std::vector<ConnectionEndpoint>& MovingEndpoints, size_t MovingIndex, const ConnectionPoint& Proposed,
		const lcPlacementConnectionSnapRay& Ray, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context, std::vector<VolumeHit>& Hits)
{
	// Equivalent projected rays share a depth test. Quantize to hundredths of a logical pixel.
	std::map<std::pair<float, float>, VolumeHit> Visible;
	std::optional<lcMatrix44> ClipToModel;
	for (size_t Index = 0; Index < mEndpoints.Stationary.size(); Index++)
	{
		ConnectionEndpoint& Target = mEndpoints.Stationary[Index];
		if (!HasMatchingBounds(*Proposed.Connection, *Target.Connection.Connection))
			continue;

		std::optional<VolumeHit> Hit = PickVolume(Proposed, Target, { MovingIndex, Index }, Ray, Context, ClipToModel);
		if (!Hit)
			continue;

		const SnapCandidate& Candidate = Hit->Candidate;
		Hit->Retained = mRetained && mRetained->Pair == Candidate.Pair && mRetained->TurnAngle == 0.0f &&
			Candidate.DistanceSquared < mRetained->ReleaseRadius * mRetained->ReleaseRadius;
		const std::pair<float, float> Key(roundf(Hit->Screen.x * 100.0f), roundf(Hit->Screen.y * 100.0f));
		const auto Existing = Visible.find(Key);
		if (Existing != Visible.end())
		{
			const VolumeHit& Other = Existing->second;
			if (Hit->Depth > Other.Depth || (Hit->Depth == Other.Depth &&
				(Candidate.DistanceSquared > Other.Candidate.DistanceSquared ||
				 (Candidate.DistanceSquared == Other.Candidate.DistanceSquared && !Hit->Retained))))
				continue;
		}

		if (GetOccupancy(MovingEndpoints[MovingIndex], MovingEndpoints, false, 0.0f).Exclusive ||
			GetOccupancy(Target, mEndpoints.Stationary, true, mEndpoints.StationaryReach).Exclusive ||
			!CanSeat(MovingEndpoints, lcMul(MovingToProposed, Candidate.Transform), nullptr))
			continue;

		Visible.insert_or_assign(Key, *Hit);
	}

	for (const auto& Entry : Visible)
		Hits.push_back(Entry.second);
}

std::optional<lcMatrix44> lcPlacementSolver::RetainStudTurn(std::vector<ConnectionEndpoint>& MovingEndpoints, const ConnectionPoint& Proposed,
	const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context)
{
	const ConnectionEndpoint& Endpoint = mEndpoints.Stationary[mRetained->Pair.second];
	if (!IsStudTurnTarget(Endpoint, Context))
		return std::nullopt;

	const ConnectionPoint& Target = Endpoint.Connection;
	const lcVector3 Delta = Target.Position - Proposed.Position;
	const bool DepthValid = fabsf(lcDot(Delta, Target.Direction)) <= lcPlacementOccupiedTolerance ||
		fabsf(lcDot(Delta, Context.ViewDirection)) <= lcPlacementDepthLimit;
	if (!DepthValid || Proposed.Type == lcStudType::None || Proposed.Type == Target.Type ||
		!AreStudDirectionsAligned(Proposed.Direction, Target.Direction) || !Proposed.Connection->IsCompatibleWith(*Target.Connection))
		return std::nullopt;

	const lcMatrix44 Correction = GetStudTurnCorrection(Proposed.Position, Target, mRetained->TurnAngle);
	const std::optional<lcVector2> Grab = ProjectEndpoint(Context, lcMul31(Context.Turn->GrabPoint, Correction));
	if (!Grab)
		return std::nullopt;

	const float X = Context.Cursor.x - Grab->x;
	const float Y = Context.Cursor.y - Grab->y;
	const float DistanceSquared = X * X + Y * Y;
	if (!(DistanceSquared < mRetained->ReleaseRadius * mRetained->ReleaseRadius) ||
		CountStudContacts(MovingEndpoints, lcMul(MovingToProposed, Correction)) < 2)
		return std::nullopt;

	mRetained->ReleaseCenter = *Grab;

	// The larger radius only covers the initial move to the seated grip.
	if (DistanceSquared < RetainedSnap::DefaultReleaseRadius * RetainedSnap::DefaultReleaseRadius)
		mRetained->ReleaseRadius = RetainedSnap::DefaultReleaseRadius;

	return Correction;
}

std::optional<lcMatrix44> lcPlacementSolver::FindRaySnap(std::vector<ConnectionEndpoint>& MovingEndpoints,
	const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context)
{
	const std::optional<RaySnapCandidate> Clip = FindClipSnap(MovingEndpoints, MovingToProposed, Context);
	std::optional<RaySnapCandidate> Bore;
	const bool KeepClip = Clip && mRetained && mRetained->IsClipSnap && Clip->Pair == mRetained->Pair;
	if (!KeepClip)
		Bore = FindBoreSnap(MovingEndpoints, MovingToProposed, Context, mDrag ? mDrag->Piece : nullptr);

	const bool PickClip = Clip && (!Bore || Bore->IsAfter(Clip->DirectHit, Clip->Depth));
	const std::optional<RaySnapCandidate>& Best = PickClip ? Clip : Bore;
	if (!Best)
		return std::nullopt;

	if (!mRetained)
		mRetained.emplace();

	mRetained->Pair = Best->Pair;
	mRetained->ReleaseRadius = RetainedSnap::DefaultReleaseRadius;
	mRetained->ScreenCorrection = lcVector2(0.0f, 0.0f);
	mRetained->TurnAngle = 0.0f;
	mRetained->IsClipSnap = PickClip;
	return Best->Transform;
}

std::optional<lcPlacementSolver::SnapCandidate> lcPlacementSolver::GetNearbyCandidate(std::vector<ConnectionEndpoint>& MovingEndpoints, std::pair<size_t, size_t> Pair,
	const ConnectionPoint& Proposed, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context,
	float RadiusSquared, bool Retained, std::vector<StudSnapAnchor>* TurnAnchors, float SearchRadiusSquared)
{
	ConnectionEndpoint& Moving = MovingEndpoints[Pair.first];
	ConnectionEndpoint& Target = mEndpoints.Stationary[Pair.second];

	// A new pin or axle snap needs a visible opening when placement has a picking ray.
	if (!Retained && Context.PlacementRay && Proposed.Connection->GetBoreInsert() && Target.Connection.Connection->GetBoreOpening())
		return std::nullopt;

	const lcConnection& First = *Proposed.Connection;
	const lcConnection& Second = *Target.Connection.Connection;
	const bool CheckClipVisibility = Context.PlacementRay &&
		((std::holds_alternative<lcClipConnection>(First.Shape) && Second.GetClipBar()) ||
			 (std::holds_alternative<lcClipConnection>(Second.Shape) && First.GetClipBar()));
	if (CheckClipVisibility && (!Moving.Piece || !Context.RayAtPoint))
		return std::nullopt;

	const std::optional<SnapCorrection> Correction = GetSnapCorrection(Proposed, Target.Connection, false, std::nullopt, std::nullopt);
	if (!Correction)
		return std::nullopt;

	lcVector2 ScreenCorrection;
	const std::optional<float> DistanceSquared = GetPairScreenDistanceSquared(Proposed, Target, *Correction, Context, Retained, ScreenCorrection);
	if (!DistanceSquared)
		return std::nullopt;

	const bool Wins = *DistanceSquared < RadiusSquared;

	const bool TryTurn = Proposed.Type != lcStudType::None && TurnAnchors &&
		*DistanceSquared < SearchRadiusSquared && IsStudTurnTarget(Target, Context) &&
		(TurnAnchors->size() < lcPlacementMaxStudTurnAnchors || *DistanceSquared < TurnAnchors->back().DistanceSquared);
	if (!TryTurn && !Wins)
		return std::nullopt;

	if (CheckClipVisibility && !IsClipMateVisible(Target, Correction->SeatedAnchor, Context.RayAtPoint(Correction->SeatedAnchor)))
		return std::nullopt;

	if (GetOccupancy(Moving, MovingEndpoints, false, 0.0f).Exclusive || GetOccupancy(Target, mEndpoints.Stationary, true, mEndpoints.StationaryReach).Exclusive)
		return std::nullopt;

	if (TryTurn)
	{
		// Keep the search local even when the hovered piece has thousands of studs.
		const StudSnapAnchor Candidate{ Pair, Proposed.Position, *DistanceSquared };
		const auto Position = std::upper_bound(TurnAnchors->begin(), TurnAnchors->end(), *DistanceSquared,
			[](float Distance, const StudSnapAnchor& Other) { return Distance < Other.DistanceSquared; });
		TurnAnchors->insert(Position, Candidate);
		if (TurnAnchors->size() > lcPlacementMaxStudTurnAnchors)
			TurnAnchors->pop_back();
	}

	if (!Wins || !CanSeat(MovingEndpoints, lcMul(MovingToProposed, Correction->Transform), nullptr))
		return std::nullopt;

	return SnapCandidate{ Pair, Correction->Transform, *DistanceSquared, ScreenCorrection };
}

std::optional<lcMatrix44> lcPlacementSolver::FindSnap(std::vector<lcPlacementSolver::ConnectionEndpoint>& MovingEndpoints, const lcMatrix44& MovingToProposed, const lcPlacementConnectionSnapContext& Context)
{
	const bool RayOnly = Context.PlacementRay && Context.PlacementRay->RayOnly;
	const bool RetainedClip = mRetained && mRetained->IsClipSnap;
	const bool RayFirst = Context.PlacementRay && (RayOnly || RetainedClip || (!Context.HasSurfaceHit && !mRetained));
	if (RayFirst)
	{
		const std::optional<lcMatrix44> Correction = FindRaySnap(MovingEndpoints, MovingToProposed, Context);
		if (Correction || RayOnly)
			return Correction;
	}

	const std::optional<lcVector2> GrabScreen = Context.Turn && Context.SurfacePiece ? ProjectEndpoint(Context, Context.Turn->GrabPoint) : std::nullopt;
	std::vector<StudSnapAnchor> TurnAnchors;
	if (GrabScreen)
		TurnAnchors.reserve(lcPlacementMaxStudTurnAnchors + 1);

	std::optional<SnapCandidate> Best;
	float SearchRadiusSquared = std::numeric_limits<float>::infinity();
	std::vector<VolumeHit> VolumeHits;
	auto BestDistance = [&]() { return Best ? Best->DistanceSquared : std::numeric_limits<float>::infinity(); };

	if (mRetained)
	{
		const auto [MovingIndex, TargetIndex] = mRetained->Pair;

		if (MovingIndex < MovingEndpoints.size() && TargetIndex < mEndpoints.Stationary.size())
		{
			lcPlacementSolver::ConnectionPoint Proposed = MovingEndpoints[MovingIndex].Connection;

			Proposed.Transform(MovingToProposed);

			const float RadiusSquared = mRetained->ReleaseRadius * mRetained->ReleaseRadius;
			if (mRetained->TurnAngle == 0.0f)
			{
				const std::optional<lcPlacementConnectionSnapRay> Ray = GetVolumeRay(Proposed, Context);
				if (!Ray || !HasMatchingBounds(*Proposed.Connection, *mEndpoints.Stationary[TargetIndex].Connection.Connection))
					Best = GetNearbyCandidate(MovingEndpoints, mRetained->Pair, Proposed, MovingToProposed, Context,
						RadiusSquared, true, nullptr, RadiusSquared);
			}
			else if (const std::optional<lcMatrix44> Turn = RetainStudTurn(MovingEndpoints, Proposed, MovingToProposed, Context))
				return Turn;
		}
	}

	if (Best)
	{
		const float SwitchRadius = lcMax(sqrtf(Best->DistanceSquared) - lcPlacementSwitchMargin, 0.0f);
		SearchRadiusSquared = SwitchRadius * SwitchRadius;
	}

	for (size_t MovingIndex = 0; MovingIndex < MovingEndpoints.size() && SearchRadiusSquared > 0.0f; MovingIndex++)
	{
		lcPlacementSolver::ConnectionPoint Proposed = MovingEndpoints[MovingIndex].Connection;

		Proposed.Transform(MovingToProposed);

		const std::optional<lcPlacementConnectionSnapRay> VolumeRay = GetVolumeRay(Proposed, Context);
		const float Range = lcPlacementWorldLimit + Proposed.Reach + mEndpoints.StationaryReach;
		for (auto Target = FindEndpointByX(mEndpoints.Stationary, Proposed.Position.x - Range);
			Target != mEndpoints.Stationary.cend() && Target->Connection.Position.x <= Proposed.Position.x + Range; ++Target)
		{
			if (VolumeRay && HasMatchingBounds(*Proposed.Connection, *Target->Connection.Connection))
				continue;

			const size_t TargetIndex = static_cast<size_t>(Target - mEndpoints.Stationary.cbegin());
			const std::optional<SnapCandidate> Candidate = GetNearbyCandidate(MovingEndpoints, { MovingIndex, TargetIndex }, Proposed,
				MovingToProposed, Context, lcMin(SearchRadiusSquared, BestDistance()), false, GrabScreen ? &TurnAnchors : nullptr, SearchRadiusSquared);
			if (Candidate)
				Best = Candidate;
		}

		if (VolumeRay)
			FindVolumeHits(MovingEndpoints, MovingIndex, Proposed, *VolumeRay, MovingToProposed, Context, VolumeHits);
	}

	// Apply the switch margin only after finding the frontmost valid hit on
	// each ray. An occluded retained pair no longer sets the search radius.
	for (const VolumeHit& Hit : VolumeHits)
		if (Hit.Retained)
		{
			const float SwitchRadius = lcMax(sqrtf(Hit.Candidate.DistanceSquared) - lcPlacementSwitchMargin, 0.0f);
			SearchRadiusSquared = SwitchRadius * SwitchRadius;
			if (BestDistance() >= SearchRadiusSquared)
				Best = Hit.Candidate;
			break;
		}

	for (const VolumeHit& Hit : VolumeHits)
		if (Hit.Candidate.DistanceSquared < lcMin(SearchRadiusSquared, BestDistance()))
			Best = Hit.Candidate;

	if (GrabScreen && !TurnAnchors.empty())
	{
		const std::optional<StudSnapCandidate> Turn = FindStudSnapWithTurn(MovingEndpoints, TurnAnchors,
			MovingToProposed, Context, *GrabScreen, Best ? &Best->Transform : nullptr);
		if (Turn)
			Best = SnapCandidate{ TurnAnchors[Turn->AnchorIndex].Pair, Turn->Correction, Turn->GrabDistanceSquared,
				lcVector2(Turn->SnappedGrabScreen.x - GrabScreen->x, Turn->SnappedGrabScreen.y - GrabScreen->y), Turn->Angle };
	}

	if (!Best)
	{
		const std::optional<lcMatrix44> Correction = RayFirst ? std::nullopt : FindRaySnap(MovingEndpoints, MovingToProposed, Context);
		if (!Correction)
			mRetained.reset();
		return Correction;
	}

	// RetainStudTurn already returned for a held turn. Any turn selected here is a fresh acquisition.
	const bool RetainedUnturned = mRetained && mRetained->TurnAngle == 0.0f && Best->TurnAngle == 0.0f && Best->Pair == mRetained->Pair;
	if (!mRetained)
		mRetained.emplace();

	mRetained->Pair = Best->Pair;
	mRetained->TurnAngle = Best->TurnAngle;
	mRetained->IsClipSnap = false;
	mRetained->ScreenCorrection = Best->ScreenCorrection;
	if (Best->TurnAngle != 0.0f)
	{
		mRetained->ReleaseCenter = lcVector2(GrabScreen->x + Best->ScreenCorrection.x, GrabScreen->y + Best->ScreenCorrection.y);
		Best->DistanceSquared = mRetained->GetReleaseDistanceSquared(Context.Cursor);
	}

	if (!RetainedUnturned)
	{
		constexpr float DefaultRadius = RetainedSnap::DefaultReleaseRadius;
		mRetained->ReleaseRadius = DefaultRadius;
		if (Best->TurnAngle == 0.0f || Best->DistanceSquared >= DefaultRadius * DefaultRadius)
			mRetained->ReleaseRadius = lcMax(DefaultRadius, sqrtf(Best->DistanceSquared) + 4.0f);
	}

	return Best->Transform;
}
