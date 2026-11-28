#pragma once

#include "lc_connectioninfo.h"
#include "lc_assettypes.h"
#include "lc_math.h"

struct lcObjectRayTest;
struct lcStudMatingFace;

struct lcPlacementPieceInfo
{
	lcPieceData* PieceData;
	lcMatrix44 Transform;
	int ColorIndex;
};

enum class lcPlacementApplicationMode
{
	Grid,
	PlacementTransform,
	Connection,
	TrainTrackConnection
};

struct lcPiecePlacementResult
{
	lcPlacementPieceInfo PrimaryPiece { nullptr, lcMatrix44Identity(), 0 };
	std::vector<lcPlacementPieceInfo> AdditionalPieces;
	lcPlacementApplicationMode ApplicationMode = lcPlacementApplicationMode::Grid;

	static lcPiecePlacementResult FromPrimaryPiece(const lcPlacementPieceInfo& PrimaryPiece, lcPlacementApplicationMode ApplicationMode);
	static std::optional<lcPiecePlacementResult> FromOrderedPieces(std::vector<lcPlacementPieceInfo>&& Pieces, lcPlacementApplicationMode ApplicationMode);
	std::vector<lcPlacementPieceInfo> GetPreviewPieces(bool IncludePrimaryPiece) const;
	static void GetLegacyApplicationFlags(lcPlacementApplicationMode ApplicationMode, bool& IsConnection, bool& UsePlacementTransform);
};

struct lcPiecePlacementOptions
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
	lcPiecePlacementOptions Options;
};

class lcPiecePlacement
{
public:
	explicit lcPiecePlacement(lcView* View);

	const lcPlacementDrag* GetDrag() const
	{
		return mDrag ? &*mDrag : nullptr;
	}

	const lcConnectionDragState& GetConnectionState() const
	{
		return mConnectionState;
	}

	void Reset();

	void SetInsertOptions(const lcPiecePlacementOptions& Options);
	void SetInsertPieceData(const lcPieceDataRef& PieceData);
	std::optional<lcPiecePlacementResult> GetInsertPlacement(const lcObjectRayTest& ObjectRayTest);

	void BeginDrag(lcPiece* Piece, const lcMatrix44& StartTransform, const lcVector3& GrabOffset,
		const std::optional<lcVector4>& TrackPlane, const lcPiecePlacementOptions& Options);
	std::optional<lcPiecePlacementResult> GetDragPlacement(const lcObjectRayTest& ObjectRayTest);

	bool IsConnectionPlacementCurrent(const lcModel& Model, const lcPieceData* InsertData) const;
	void RefreshConnectionPlacement(const lcModel& Model, const lcPieceData* InsertData);
	std::optional<lcMatrix44> GetConnectionSnapTransform(const lcModel& Model, const lcMatrix44& MovingToProposed,
		const lcMatrix44& ProposedTransform, const lcConnectionSnapContext& Context, const lcPlacementPieceInfo* InsertPiece);

private:
	bool HasConnectionPlacementContext(const lcModel& Model, const lcPieceData* InsertData) const;
	static std::unordered_map<const lcPieceData*, quint64> GetConnectionSourceRevisions(const lcModel& Model, const lcPieceData* InsertData);
	static std::vector<lcConnectionDragState::Endpoint> GetMovingConnectionEndpoints(const lcModel& Model, const lcPieceData* InsertData, const lcMatrix44& InsertTransform);
	static void AddConnectionEndpoints(std::vector<lcConnectionDragState::Endpoint>& Endpoints, const lcPiece* Piece, const lcPieceData* PieceData, const lcMatrix44& Transform);
	void StoreSnappedTransform(const lcMatrix44& ProposedTransform, const lcMatrix44& Correction);

	lcVector3 GetViewDirection() const;
	lcVector2 GetCursor() const;
	lcVector3 GetFallbackPosition() const;
	lcConnectionSnapRay GetRayAtPoint(const lcVector3& Point) const;

	bool RetainConnectionPlacement(const lcPieceData* InsertData);
	std::optional<lcPiecePlacementResult> TryConnectionPlacement(const lcMatrix44& ProposedTransform,
		const lcPiece* SurfacePiece, bool HasSurfaceHit,
		const std::optional<lcStudTurnContext>& Turn, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> TryStudPlacementOnFace(const lcStudMatingFace& MatingFace,
		const lcMatrix33& PlacementRotation, float PlacementOffset, const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> GetSurfacePlacement(const lcObjectRayTest& ObjectRayTest);
	std::optional<lcPiecePlacementResult> GetPlacementWithoutHit(const lcObjectRayTest& ObjectRayTest);

	lcConnectionDragState mConnectionState;
	lcPiecePlacementOptions mInsertOptions;
	std::optional<lcPlacementDrag> mDrag;
	lcView* mView;
};
