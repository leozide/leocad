#include "lc_global.h"
#include "lc_model.h"
#include "lc_pieceplacement.h"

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
