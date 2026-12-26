#pragma once

struct lcStepLinePiece
{
	int FileLine; // The number of lines before the piece in the file, or negative if it wasn't there.
	lcStep Step;
};

// Writes the lines of a file that aren't pieces between the pieces of the changed model, and ends the steps of the pieces with the same lines as in the file if possible.
// Other programs end a step with ROTSTEP instead of STEP, or write it directly after STEP, if the step is shown from another side. This line stays with the pieces of its step.
class lcStepLineWriter
{
public:
	using lcWriteFunction = std::function<void(const QString& Line)>;

	// The pieces are all the ones of the model in any order. Nothing after the end of the last step is written, if there is one.
	lcStepLineWriter(const QStringList& Lines, const std::vector<lcStepLinePiece>& Pieces, lcStep LastStep, lcWriteFunction WriteFunction);

	// Writes the lines before a piece. Returns false if this piece and the ones after it are not needed.
	bool BeginPiece(const lcStepLinePiece& Piece);

	// Writes the lines after the last piece, with the ends of up to a number of empty steps.
	template<typename Function>
	void Finish(Function GetEmptySteps)
	{
		FinishLines(mLastStep ? LC_STEP_MAX : mStep + GetEmptySteps(mStep));
	}

	static bool IsRotation(const QString& Line);

protected:
	// The end of a step in the file.
	struct lcStepEnd
	{
		int FirstLine;
		int RotationLine; // Or negative.
		lcStep Step; // With most of the pieces of this step that have a rotation at its end, or 0.
		bool IsUsed;
		bool InPlace;
	};

	void FindStepEnds(const std::vector<int>& PieceLines);
	void FindRotations(const std::vector<lcStepLinePiece>& Pieces);
	bool WriteOtherLine();
	lcStepEnd* FindRotation();
	bool EndStep(lcStepEnd* StepEnd, bool InPlace);
	void FinishLines(lcStep MaxStep);

	void WriteLine(const QString& Line)
	{
		mWriteFunction(Line);
	}

	const QStringList& mLines;
	const lcStep mLastStep;
	const lcWriteFunction mWriteFunction;
	std::vector<lcStepEnd> mStepEnds; // In the order of the file.
	std::map<lcStep, size_t> mRotations;
	size_t mNextStepEnd = 0;
	int mLine = 0;
	lcStep mStep = 1;
	int mAddedSteps = 0;
	bool mAfterStep = true; // There are no pieces since the last STEP, so ROTSTEP doesn't end another one.
	bool mFinished = false;
};
