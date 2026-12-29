#pragma once

struct lcStepLinePiece
{
	int FileLine; // The number of lines before the piece in the file, or negative if it isn't at this place anymore.
	int OriginalFileLine; // Still there if the piece was moved to another step, or negative if it wasn't in the file.
	lcStep Step;
};

// The lines of a file that aren't pieces, and where its pieces were.
struct lcStepLineFile
{
	const QStringList& Lines;
	const std::vector<int>& PieceLines; // The number of lines before each piece, in ascending order. Also of the ones that are deleted now, and only needed if there are rotations.
};

// Writes the lines of a file that aren't pieces between the pieces of the changed model, and ends the steps of the pieces with the same lines as in the file if possible.
// Other programs end a step with ROTSTEP instead of STEP, or write it directly after STEP, if the step is shown from another side. This rotation follows the pieces of its step:
// - It ends the step that has most of the pieces that were in its step, or the first one of these. If several rotations want the same step, the one with the most pieces there is used, or the last one of these.
// - If its step had no pieces, it ends the step with the same number, or the one that is as far after the last step before it that has pieces, if this step has no pieces either.
// - Otherwise it isn't written. It never ends a step with pieces if none of them were in its step.
class lcStepLineWriter
{
public:
	using lcWriteFunction = std::function<void(const QString& Line)>;
	using lcEmptyStepsFunction = std::function<lcStep(lcStep LastPieceStep)>;

	// The pieces are all the ones of the model in any order. Nothing after the end of the last step is written, if there is one.
	// The other function returns how many steps without pieces can follow the last one with pieces.
	lcStepLineWriter(const lcStepLineFile& File, const std::vector<lcStepLinePiece>& Pieces, lcStep LastStep, lcEmptyStepsFunction EmptyStepsFunction, lcWriteFunction WriteFunction);

	// Writes the lines before a piece. Returns false if this piece and the ones after it are not needed.
	bool BeginPiece(const lcStepLinePiece& Piece);

	// Writes the lines after the last piece, with the ends of the empty steps.
	void Finish();

	static bool IsRotation(const QString& Line);

protected:
	// The end of a step in the file.
	struct lcStepEnd
	{
		int FirstLine;
		int RotationLine; // Or negative.
		bool HasPieces; // In the file.
		bool InPlace; // The first line was written at its place in the file, and the rotation follows.
	};

	// The step that has most of the pieces of a step in the file.
	struct lcStepTarget
	{
		lcStep Step = 0; // Or 0 if there are none.
		size_t PieceCount = 0;
	};

	void FindStepEnds();
	void FindRotations(const std::vector<lcStepLinePiece>& Pieces);
	std::vector<lcStepTarget> FindTargets(const std::vector<lcStepLinePiece>& Pieces) const;
	void PlaceEmptyRotations(const std::vector<lcStepTarget>& Targets, const std::vector<lcStepLinePiece>& Pieces);
	bool WriteOtherLine();
	bool EndStep(lcStepEnd* FileStepEnd);

	void WriteLine(const QString& Line)
	{
		mWriteFunction(Line);
	}

	const lcStepLineFile mFile;
	const lcStep mLastStep;
	const lcEmptyStepsFunction mEmptyStepsFunction;
	const lcWriteFunction mWriteFunction;
	std::vector<lcStepEnd> mStepEnds; // In the order of the file.
	std::map<lcStep, size_t> mRotations; // The ends with a rotation for the steps of the model.
	size_t mNextStepEnd = 0;
	int mLine = 0;
	int mFirstLines = 0; // The lines up to a rotation that is before the first piece and doesn't end a step.
	lcStep mStep = 1;
	int mAddedSteps = 0;
	bool mAfterStep = true; // There are no pieces since the last STEP, so ROTSTEP doesn't end another one.
	bool mFinished = false;
};
