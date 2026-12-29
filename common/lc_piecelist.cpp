#include "lc_global.h"
#include "lc_piecelist.h"
#include "lc_modelproxy.h"
#include "piece.h"

lcPieceList::~lcPieceList() = default;

lcPieceList& lcPieceList::operator=(lcPieceList&& Other)
{
	if (this != &Other)
	{
		mPieces = std::move(Other.mPieces);
		Other.mPieces.clear();
		mPiecesById.clear();
		mPiecesByIdValid = false;
		Other.mPiecesById.clear();
		Other.mPiecesByIdValid = false;
		Other.SetChanged();
		SetOwner();
	}

	return *this;
}

void lcPieceList::Clear()
{
	mPiecesById.clear();
	mPiecesByIdValid = false;
	mPieces.clear();
	SetChanged();
}

void lcPieceList::SetChanged()
{
	mRevision++;
	lcModelProxy::SetChanged();
}

void lcPieceList::SetOwner()
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Piece->SetPieceList(this);

	SetChanged();
}

size_t lcPieceList::Add(std::unique_ptr<lcPiece> Piece)
{
	size_t Index = mPieces.size();

	// Files have the pieces in order, so most of them go to the end.
	if (!mPieces.empty() && mPieces.back()->GetStepShow() > Piece->GetStepShow())
	{
		const auto Position = std::upper_bound(mPieces.begin(), mPieces.end(), Piece->GetStepShow(), [](lcStep Step, const std::unique_ptr<lcPiece>& Other)
		{
			return Step < Other->GetStepShow();
		});

		Index = Position - mPieces.begin();
	}

	Insert(std::move(Piece), Index);

	return Index;
}

void lcPieceList::Add(std::vector<std::unique_ptr<lcPiece>> Pieces)
{
	if (Pieces.empty())
		return;

	std::stable_sort(Pieces.begin(), Pieces.end(), [](const std::unique_ptr<lcPiece>& First, const std::unique_ptr<lcPiece>& Second)
	{
		return First->GetStepShow() < Second->GetStepShow();
	});

	for (const std::unique_ptr<lcPiece>& Piece : Pieces)
		Piece->SetPieceList(this);

	SetChanged();

	if (mPiecesByIdValid)
		for (const std::unique_ptr<lcPiece>& Piece : Pieces)
			mPiecesById.emplace(static_cast<uint32_t>(Piece->GetId()), Piece.get());

	std::vector<std::unique_ptr<lcPiece>> Merged;
	auto NextPiece = Pieces.begin();

	Merged.reserve(mPieces.size() + Pieces.size());

	for (std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		while (NextPiece != Pieces.end() && (*NextPiece)->GetStepShow() < Piece->GetStepShow())
			Merged.emplace_back(std::move(*NextPiece++));

		Merged.emplace_back(std::move(Piece));
	}

	while (NextPiece != Pieces.end())
		Merged.emplace_back(std::move(*NextPiece++));

	mPieces = std::move(Merged);
}

void lcPieceList::Insert(std::unique_ptr<lcPiece> Piece, size_t Index)
{
	if (mPiecesByIdValid)
		mPiecesById.emplace(static_cast<uint32_t>(Piece->GetId()), Piece.get());

	Piece->SetPieceList(this);
	mPieces.insert(mPieces.begin() + Index, std::move(Piece));
	SetChanged();
}

std::vector<std::unique_ptr<lcPiece>> lcPieceList::TakeIf(const std::function<bool(lcPiece*)>& Function)
{
	std::vector<std::unique_ptr<lcPiece>> Pieces;
	size_t Count = 0;

	for (std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Function(Piece.get()))
		{
			if (mPiecesByIdValid)
				mPiecesById.erase(static_cast<uint32_t>(Piece->GetId()));

			Piece->SetPieceList(nullptr);
			Pieces.emplace_back(std::move(Piece));
		}
		else
		{
			if (&mPieces[Count] != &Piece)
				mPieces[Count] = std::move(Piece);

			Count++;
		}
	}

	mPieces.resize(Count);

	if (!Pieces.empty())
		SetChanged();

	return Pieces;
}

bool lcPieceList::RemoveIf(const std::function<bool(lcPiece*)>& Function)
{
	return !TakeIf(Function).empty();
}

void lcPieceList::Modify(const std::function<void(std::vector<std::unique_ptr<lcPiece>>&)>& Function)
{
	mPiecesById.clear();
	mPiecesByIdValid = false;

	Function(mPieces);
	SetOwner();
}

lcPiece* lcPieceList::Find(uint32_t Id) const
{
	if (!mPiecesByIdValid)
	{
		mPiecesById.reserve(mPieces.size());

		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			mPiecesById.emplace(static_cast<uint32_t>(Piece->GetId()), Piece.get());

		mPiecesByIdValid = true;
	}

	const auto Piece = mPiecesById.find(Id);

	return Piece != mPiecesById.end() ? Piece->second : nullptr;
}

bool lcPieceList::IsConsistent() const
{
	const auto IsLater = [](const std::unique_ptr<lcPiece>& First, const std::unique_ptr<lcPiece>& Second)
	{
		return First->GetStepShow() > Second->GetStepShow();
	};

	if (std::adjacent_find(mPieces.begin(), mPieces.end(), IsLater) != mPieces.end())
		return false;

	if (!mPiecesByIdValid)
		return mPiecesById.empty();

	if (mPiecesById.size() != mPieces.size())
		return false;

	return std::all_of(mPieces.begin(), mPieces.end(), [this](const std::unique_ptr<lcPiece>& Piece)
	{
		const auto Entry = mPiecesById.find(static_cast<uint32_t>(Piece->GetId()));

		return Entry != mPiecesById.end() && Entry->second == Piece.get();
	});
}
