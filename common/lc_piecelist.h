#pragma once

// Owns the pieces of a model in the order in which they are saved. They are sorted by the step that shows them,
// and new pieces are added behind the other ones of their step.
class lcPieceList
{
public:
	lcPieceList() = default;
	~lcPieceList();

	lcPieceList(const lcPieceList&) = delete;
	lcPieceList(lcPieceList&&) = delete;
	lcPieceList& operator=(const lcPieceList&) = delete;
	lcPieceList& operator=(lcPieceList&& Other);

	const std::vector<std::unique_ptr<lcPiece>>& GetPieces() const
	{
		return mPieces;
	}

	std::vector<std::unique_ptr<lcPiece>>::const_iterator begin() const
	{
		return mPieces.begin();
	}

	std::vector<std::unique_ptr<lcPiece>>::const_iterator end() const
	{
		return mPieces.end();
	}

	bool empty() const
	{
		return mPieces.empty();
	}

	size_t size() const
	{
		return mPieces.size();
	}

	const std::unique_ptr<lcPiece>& operator[](size_t Index) const
	{
		return mPieces[Index];
	}

	const std::unique_ptr<lcPiece>& back() const
	{
		return mPieces.back();
	}

	void Clear();

	// Adds a piece behind the other ones of its step and returns its index.
	size_t Add(std::unique_ptr<lcPiece> Piece);

	// Has the same result as adding each piece in order.
	void Add(std::vector<std::unique_ptr<lcPiece>> Pieces);

	// Adds a piece at an index that must be right for its step.
	void Insert(std::unique_ptr<lcPiece> Piece, size_t Index);

	// Removes and returns the pieces that a function returns true for. The function can change the step of these pieces.
	// It must not read the list, because some of the pieces were already moved out of it while the function runs.
	std::vector<std::unique_ptr<lcPiece>> TakeIf(const std::function<bool(lcPiece*)>& Function);

	// Returns true if any pieces were deleted. The function must not read the list, like in TakeIf().
	bool RemoveIf(const std::function<bool(lcPiece*)>& Function);

	// Lets a function change anything in the list, including the ids of the pieces. They must be sorted by step at the end.
	void Modify(const std::function<void(std::vector<std::unique_ptr<lcPiece>>&)>& Function);

	// Returns nullptr if there is no piece with this id.
	lcPiece* Find(uint32_t Id) const;

	// Changes whenever the list or anything that is visible of its pieces changes.
	quint64 GetRevision() const
	{
		return mRevision;
	}

	void SetChanged();

	// Returns false if the pieces aren't sorted, or don't match the ones that Find() returns.
	bool IsConsistent() const;

protected:
	void SetOwner();

	std::vector<std::unique_ptr<lcPiece>> mPieces;
	quint64 mRevision = 1;

	// Many models are never searched, so this is empty until the first call of Find(). After that it's updated with the list.
	mutable std::unordered_map<uint32_t, lcPiece*> mPiecesById;
	mutable bool mPiecesByIdValid = false;
};
