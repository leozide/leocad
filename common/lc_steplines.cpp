#include "lc_global.h"
#include "lc_steplines.h"

enum class lcStepLine
{
	None,
	Step,
	Rotation
};

static lcStepLine lcGetStepLine(const QString& Line)
{
	QString Text = Line;
	QTextStream LineStream(&Text, QIODevice::ReadOnly);
	QString Token;

	LineStream >> Token;

	if (Token != QLatin1String("0"))
		return lcStepLine::None;

	LineStream >> Token;

	if (Token == QLatin1String("STEP"))
		return lcStepLine::Step;

	return Token == QLatin1String("ROTSTEP") ? lcStepLine::Rotation : lcStepLine::None;
}

bool lcStepLineWriter::IsRotation(const QString& Line)
{
	return lcGetStepLine(Line) == lcStepLine::Rotation;
}

lcStepLineWriter::lcStepLineWriter(const lcStepLineFile& File, const std::vector<lcStepLinePiece>& Pieces, lcStep LastStep, lcEmptyStepsFunction EmptyStepsFunction, lcWriteFunction WriteFunction)
	: mFile(File), mLastStep(LastStep), mEmptyStepsFunction(std::move(EmptyStepsFunction)), mWriteFunction(std::move(WriteFunction))
{
	FindStepEnds();
	FindRotations(Pieces);
}

void lcStepLineWriter::FindStepEnds()
{
	bool AfterStep = true;
	int LastLine = -1;

	for (int Line = 0; Line < mFile.Lines.size(); Line++)
	{
		const lcStepLine StepLine = lcGetStepLine(mFile.Lines[Line]);

		if (StepLine == lcStepLine::None)
			continue;

		const auto Piece = std::upper_bound(mFile.PieceLines.begin(), mFile.PieceLines.end(), LastLine);
		const bool HasPieces = Piece != mFile.PieceLines.end() && *Piece <= Line;

		LastLine = Line;

		if (StepLine == lcStepLine::Step)
			mStepEnds.push_back({ Line, -1, HasPieces, false });
		else if (HasPieces || !AfterStep)
			mStepEnds.push_back({ Line, Line, HasPieces, false });
		else if (!mStepEnds.empty())
			mStepEnds.back().RotationLine = Line;
		else
			mFirstLines = Line + 1;

		AfterStep = StepLine == lcStepLine::Step;
	}
}

// Finds out where most of the pieces of each step in the file are now.
std::vector<lcStepLineWriter::lcStepTarget> lcStepLineWriter::FindTargets(const std::vector<lcStepLinePiece>& Pieces) const
{
	std::vector<std::map<lcStep, size_t>> StepCounts(mStepEnds.size());

	for (const lcStepLinePiece& Piece : Pieces)
	{
		if (Piece.OriginalFileLine < 0)
			continue;

		const auto StepEnd = std::partition_point(mStepEnds.begin(), mStepEnds.end(), [&Piece](const lcStepEnd& Current) { return Current.FirstLine < Piece.OriginalFileLine; });

		if (StepEnd != mStepEnds.end())
			StepCounts[StepEnd - mStepEnds.begin()][Piece.Step]++;
	}

	std::vector<lcStepTarget> Targets(mStepEnds.size());

	for (size_t Index = 0; Index < mStepEnds.size(); Index++)
		for (const auto& [Step, PieceCount] : StepCounts[Index])
			if (PieceCount > Targets[Index].PieceCount)
				Targets[Index] = { Step, PieceCount };

	return Targets;
}

void lcStepLineWriter::FindRotations(const std::vector<lcStepLinePiece>& Pieces)
{
	if (std::none_of(mStepEnds.begin(), mStepEnds.end(), [](const lcStepEnd& StepEnd) { return StepEnd.RotationLine >= 0; }))
		return;

	const std::vector<lcStepTarget> Targets = FindTargets(Pieces);

	for (size_t Index = 0; Index < mStepEnds.size(); Index++)
	{
		if (mStepEnds[Index].RotationLine < 0 || !Targets[Index].Step)
			continue;

		const auto [Entry, New] = mRotations.emplace(Targets[Index].Step, Index);

		if (!New && Targets[Index].PieceCount >= Targets[Entry->second].PieceCount)
			Entry->second = Index;
	}

	PlaceEmptyRotations(Targets, Pieces);
}

// Finds steps for the rotations of steps that had no pieces in the file.
void lcStepLineWriter::PlaceEmptyRotations(const std::vector<lcStepTarget>& Targets, const std::vector<lcStepLinePiece>& Pieces)
{
	std::set<lcStep> PieceSteps;

	for (const lcStepLinePiece& Piece : Pieces)
		PieceSteps.insert(Piece.Step);

	const lcStep LastPieceStep = PieceSteps.empty() ? 1 : *PieceSteps.rbegin();
	const lcStep MaxStep = LastPieceStep + mEmptyStepsFunction(LastPieceStep);
	lcStep PreviousStep = 0;

	for (size_t Index = 0; Index < mStepEnds.size(); Index++)
	{
		if (mStepEnds[Index].HasPieces)
		{
			PreviousStep = Targets[Index].Step ? Targets[Index].Step : PreviousStep;
			continue;
		}

		if (PreviousStep)
			PreviousStep++;

		if (mStepEnds[Index].RotationLine < 0)
			continue;

		for (const lcStep Step : { static_cast<lcStep>(Index + 1), PreviousStep })
			if (Step && Step < MaxStep && PieceSteps.find(Step) == PieceSteps.end() && mRotations.emplace(Step, Index).second)
				break;
	}
}

// Writes the end of the current step, or returns false if it's the last one that is needed. The end of a step at this place in the file is used if there is one.
bool lcStepLineWriter::EndStep(lcStepEnd* FileStepEnd)
{
	if (mLastStep && mStep >= mLastStep)
	{
		mFinished = true;
		return false;
	}

	const auto Rotation = mRotations.find(mStep++);

	if (Rotation == mRotations.end())
	{
		WriteLine(FileStepEnd && FileStepEnd->RotationLine < 0 ? mFile.Lines[FileStepEnd->FirstLine] : QString(QLatin1String("0 STEP\r\n")));
		mAfterStep = true;

		return true;
	}

	lcStepEnd& StepEnd = mStepEnds[Rotation->second];

	if (StepEnd.FirstLine == StepEnd.RotationLine && mAfterStep)
		WriteLine(QLatin1String("0 STEP\r\n"));

	WriteLine(mFile.Lines[StepEnd.FirstLine]);

	if (&StepEnd == FileStepEnd)
		StepEnd.InPlace = true;
	else if (StepEnd.RotationLine > StepEnd.FirstLine)
		WriteLine(mFile.Lines[StepEnd.RotationLine]);

	mAfterStep = false;

	return true;
}

// Writes the next line if it isn't the end of a step. Returns false if it is.
bool lcStepLineWriter::WriteOtherLine()
{
	while (mNextStepEnd < mStepEnds.size() && std::max(mStepEnds[mNextStepEnd].FirstLine, mStepEnds[mNextStepEnd].RotationLine) < mLine)
		mNextStepEnd++;

	if (mNextStepEnd < mStepEnds.size())
	{
		const lcStepEnd& StepEnd = mStepEnds[mNextStepEnd];

		if (StepEnd.FirstLine == mLine)
			return false;

		if (StepEnd.RotationLine == mLine && !StepEnd.InPlace)
		{
			mLine++;
			return true;
		}
	}

	if (mLine < mFirstLines && IsRotation(mFile.Lines[mLine]))
		mAfterStep = false;

	WriteLine(mFile.Lines[mLine++]);

	if (mAddedSteps > 0)
		mAddedSteps--;

	return true;
}

bool lcStepLineWriter::BeginPiece(const lcStepLinePiece& Piece)
{
	// These would end a step after a piece.
	while (mLine < mFirstLines)
		WriteOtherLine();

	while (mLine < Piece.FileLine && mLine < mFile.Lines.size())
	{
		if (WriteOtherLine())
			continue;

		if (Piece.Step > mStep)
		{
			if (!EndStep(&mStepEnds[mNextStepEnd]))
				return false;

			if (mAddedSteps > 0)
				mAddedSteps--;
		}

		mLine++;
	}

	if (mLastStep && Piece.Step > mLastStep)
		return false;

	while (Piece.Step > mStep)
	{
		EndStep(nullptr);
		mAddedSteps++;
	}

	mAfterStep = false;

	return true;
}

void lcStepLineWriter::Finish()
{
	const lcStep LastPieceStep = mStep;
	const lcStep MaxStep = mLastStep ? LC_STEP_MAX : mStep + mEmptyStepsFunction(mStep);
	int SkippedSteps = mAddedSteps;

	mAddedSteps = 0;

	while (!mFinished && mLine < mFile.Lines.size())
	{
		if (WriteOtherLine())
			continue;

		if (SkippedSteps > 0)
			SkippedSteps--;
		else if (mStep < MaxStep)
			EndStep(&mStepEnds[mNextStepEnd]);

		mLine++;
	}

	// A rotation also ends the last step if the file has no other line for it.
	for (auto Rotation = mRotations.lower_bound(mStep); !mFinished && Rotation != mRotations.end() && (Rotation->first == LastPieceStep || Rotation->first < MaxStep); ++Rotation)
		while (mStep <= Rotation->first && EndStep(nullptr))
			;
}
