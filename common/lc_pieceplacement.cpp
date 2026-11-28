#include "lc_global.h"
#include "lc_model.h"
#include "lc_pieceplacement.h"
#include "lc_view.h"
#include "lc_traintrack.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "object.h"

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

void lcPiecePlacementResult::GetLegacyApplicationFlags(lcPlacementApplicationMode ApplicationMode, bool& IsConnection, bool& UsePlacementTransform)
{
	switch (ApplicationMode)
	{
	case lcPlacementApplicationMode::Grid:
		IsConnection = false;
		UsePlacementTransform = false;
		break;
	case lcPlacementApplicationMode::PlacementTransform:
		IsConnection = false;
		UsePlacementTransform = true;
		break;
	case lcPlacementApplicationMode::Connection:
		IsConnection = true;
		UsePlacementTransform = true;
		break;
	case lcPlacementApplicationMode::TrainTrackConnection:
		IsConnection = true;
		UsePlacementTransform = false;
		break;
	}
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

void lcPiecePlacement::AddConnectionEndpoints(std::vector<lcConnectionDragState::Endpoint>& Endpoints, const lcPiece* Piece,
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

std::vector<lcConnectionDragState::Endpoint> lcPiecePlacement::GetMovingConnectionEndpoints(const lcModel& Model,
	const lcPieceData* InsertData, const lcMatrix44& InsertTransform)
{
	std::vector<lcConnectionDragState::Endpoint> Endpoints;
	if (InsertData)
		AddConnectionEndpoints(Endpoints, nullptr, InsertData, InsertTransform);
	else
		for (const std::unique_ptr<lcPiece>& Piece : Model.GetPieces())
			if (Piece->IsSelected())
				AddConnectionEndpoints(Endpoints, Piece.get(), Piece->mPieceData.Get(), Piece->mModelWorld);

	return Endpoints;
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

	using EndpointId = lcConnectionDragState::EndpointId;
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

	for (const lcConnectionDragState::Endpoint& Stationary : mConnectionState.Stationary)
		mConnectionState.StationaryReach = lcMax(mConnectionState.StationaryReach, Stationary.Connection.Reach);

	std::stable_sort(mConnectionState.Stationary.begin(), mConnectionState.Stationary.end(), [](const lcConnectionDragState::Endpoint& A,
		const lcConnectionDragState::Endpoint& B)
	{
		return A.Connection.Position.x < B.Connection.Position.x;
	});

	if (RetainedTarget)
	{
		std::vector<lcConnectionDragState::Endpoint> Moving = GetMovingConnectionEndpoints(Model, InsertData, mConnectionState.SnappedTransform);
		const auto MovingMatch = std::find_if(Moving.cbegin(), Moving.cend(), [&](const lcConnectionDragState::Endpoint& Endpoint)
		{
			return Endpoint.GetId() == *mConnectionState.MovingConnection;
		});
		const auto TargetMatch = std::find_if(mConnectionState.Stationary.cbegin(), mConnectionState.Stationary.cend(), [&](const lcConnectionDragState::Endpoint& Endpoint)
		{
			return Endpoint.GetId() == *RetainedTarget;
		});

		if (MovingMatch != Moving.cend() && TargetMatch != mConnectionState.Stationary.cend())
		{
			mConnectionState.Pair = std::make_pair(static_cast<size_t>(MovingMatch - Moving.cbegin()), static_cast<size_t>(TargetMatch - mConnectionState.Stationary.cbegin()));
			if (lcConnectionInfo::IsSnapSeated(Moving, mConnectionState))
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
	std::vector<lcConnectionDragState::Endpoint> Moving = GetMovingConnectionEndpoints(Model, InsertData, InsertTransform);

	if (Moving.empty())
	{
		mConnectionState.Pair.reset();
		mConnectionState.MovingConnection.reset();
		return std::nullopt;
	}

	const std::optional<lcMatrix44> Correction = lcConnectionInfo::FindSnap(Moving, MovingToProposed, Context, mConnectionState);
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

std::optional<lcPiecePlacementResult> lcPiecePlacement::TryStudPlacementOnFace(const lcStudMatingFace& MatingFace, const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest)
{
	const lcPlacementDrag* Drag = mDrag ? &*mDrag : nullptr;
	lcPieceData* PieceData = Drag ? Drag->Piece->mPieceData.Get() : mInsertOptions.PieceData.Get();
	lcPiece* MovingPiece = Drag ? Drag->Piece : nullptr;
	const lcVector3 GrabOffset = Drag ? Drag->GrabOffset : lcVector3(0, 0, 0);
	const lcMatrix44& SurfaceTransform = ObjectRayTest.PieceRayTest.Transform;
	const lcPiece* MousePiece = static_cast<const lcPiece*>(ObjectRayTest.ObjectSection.Object);
	const lcMatrix33 NoRotation = lcMatrix33Identity();
	const lcMatrix33 GrabRotation = MovingPiece ? lcConnectionInfo::GetStudAxisRotation(PlacementRotation, lcVector3(SurfaceTransform[2])) : NoRotation;
	const lcVector3 FacePoint = lcMul31(lcVector3(0, 0, MatingFace.PlaneZ), SurfaceTransform);
	const lcVector3 FaceDirection = lcNormalize(lcVector3(SurfaceTransform[2]));
	const lcStudType TargetType = MatingFace.IsTop ? lcStudType::Male : lcStudType::Female;

	auto TryMatingPose = [&](const lcMatrix33& Rotation)
	{
		const lcMatrix33 SnapRotation = lcMul(PlacementRotation, Rotation);

		if (MovingPiece && mConnectionState.Pair && !lcMatrix33Similar(mConnectionState.ProposalRotation, SnapRotation))
			mConnectionState.Pair.reset();

		const lcVector3 RotatedGrabOffset = MovingPiece ? lcMul(GrabOffset, Rotation) : lcVector3(0, 0, 0);
		const lcMatrix44 ProposedTransform = lcConnectionInfo::GetStudMatingTransform(MatingFace, SurfaceTransform, SnapRotation, RotatedGrabOffset, PlacementOffset, PieceData->GetConnections());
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

		MatingFace = lcConnectionInfo::FindStudMatingFace(*SurfaceConnections, Position, LocalRayDirection, ObjectRayTest.Distance, SurfaceBounds, HasVerticalStuds);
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
		return lcConnectionInfo::CanSnapToRay(Connection);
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
