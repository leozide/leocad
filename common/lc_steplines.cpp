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

lcStepLineWriter::lcStepLineWriter(const QStringList& Lines, const std::vector<lcStepLinePiece>& Pieces, lcStep LastStep, lcWriteFunction WriteFunction)
	: mLines(Lines), mLastStep(LastStep), mWriteFunction(std::move(WriteFunction))
{
	std::vector<int> PieceLines;

	PieceLines.reserve(Pieces.size());

	for (const lcStepLinePiece& Piece : Pieces)
		if (Piece.FileLine >= 0)
			PieceLines.push_back(Piece.FileLine);

	std::sort(PieceLines.begin(), PieceLines.end());

	FindStepEnds(PieceLines);
	FindRotations(Pieces);
}

void lcStepLineWriter::FindStepEnds(const std::vector<int>& PieceLines)
{
	bool AfterStep = true;
	bool CanAttach = false;
	int LastLine = -1;

	for (int Line = 0; Line < mLines.size(); Line++)
	{
		const lcStepLine StepLine = lcGetStepLine(mLines[Line]);

		if (StepLine == lcStepLine::None)
			continue;

		const auto Piece = std::upper_bound(PieceLines.begin(), PieceLines.end(), LastLine);

		if (Piece != PieceLines.end() && *Piece <= Line)
			AfterStep = CanAttach = false;

		LastLine = Line;

		if (StepLine == lcStepLine::Step)
		{
			mStepEnds.push_back({ Line, -1, 0, false, false });
			AfterStep = CanAttach = true;
		}
		else
		{
			// Before the first piece it isn't the end of a step.
			if (AfterStep && CanAttach)
				mStepEnds.back().RotationLine = Line;
			else if (!AfterStep)
				mStepEnds.push_back({ Line, Line, 0, false, false });

			AfterStep = CanAttach = false;
		}
	}
}

// Finds out where the pieces of the steps with a rotation are now.
void lcStepLineWriter::FindRotations(const std::vector<lcStepLinePiece>& Pieces)
{
	if (std::none_of(mStepEnds.begin(), mStepEnds.end(), [](const lcStepEnd& StepEnd) { return StepEnd.RotationLine >= 0; }))
		return;

	std::vector<std::map<lcStep, size_t>> StepCounts(mStepEnds.size());

	for (const lcStepLinePiece& Piece : Pieces)
	{
		if (Piece.FileLine < 0)
			continue;

		const auto StepEnd = std::partition_point(mStepEnds.begin(), mStepEnds.end(), [&Piece](const lcStepEnd& Current) { return Current.FirstLine < Piece.FileLine; });

		if (StepEnd != mStepEnds.end() && StepEnd->RotationLine >= 0)
			StepCounts[StepEnd - mStepEnds.begin()][Piece.Step]++;
	}

	for (size_t Index = 0; Index < mStepEnds.size(); Index++)
	{
		if (StepCounts[Index].empty())
			continue;

		const auto Largest = std::max_element(StepCounts[Index].begin(), StepCounts[Index].end(), [](const auto& First, const auto& Second) { return First.second < Second.second; });
		const auto [Entry, New] = mRotations.emplace(Largest->first, Index);

		mStepEnds[Index].Step = Largest->first;

		if (New)
			continue;

		// A step can only have one, use the one of the most pieces, or the last one.
		const size_t Other = Entry->second;

		if (Largest->second < StepCounts[Other][Largest->first])
			mStepEnds[Index].IsUsed = true;
		else
		{
			mStepEnds[Other].IsUsed = true;
			Entry->second = Index;
		}
	}
}

// Returns the rotation of the current step if it wasn't written yet.
lcStepLineWriter::lcStepEnd* lcStepLineWriter::FindRotation()
{
	const auto Entry = mRotations.find(mStep);

	return Entry != mRotations.end() && !mStepEnds[Entry->second].IsUsed ? &mStepEnds[Entry->second] : nullptr;
}

// Writes the end of the current step, or returns false if it's the last one that is needed. In place only the first line is written, the lines after it follow.
bool lcStepLineWriter::EndStep(lcStepEnd* StepEnd, bool InPlace)
{
	if (mLastStep && mStep >= mLastStep)
	{
		mFinished = true;
		return false;
	}

	mStep++;

	if (!StepEnd)
	{
		WriteLine(QLatin1String("0 STEP\r\n"));
		mAfterStep = true;

		return true;
	}

	StepEnd->IsUsed = true;
	StepEnd->InPlace = InPlace;

	if (StepEnd->FirstLine == StepEnd->RotationLine && mAfterStep)
		WriteLine(QLatin1String("0 STEP\r\n"));

	WriteLine(mLines[StepEnd->FirstLine]);

	if (!InPlace && StepEnd->RotationLine > StepEnd->FirstLine)
		WriteLine(mLines[StepEnd->RotationLine]);

	mAfterStep = StepEnd->RotationLine < 0;

	return true;
}

// Writes a line that isn't the beginning of the end of a step. Returns false if it is.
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

	if (IsRotation(mLines[mLine]))
		mAfterStep = false;

	WriteLine(mLines[mLine++]);

	if (mAddedSteps > 0)
		mAddedSteps--;

	return true;
}

bool lcStepLineWriter::BeginPiece(const lcStepLinePiece& Piece)
{
	while (mLine < Piece.FileLine && mLine < mLines.size())
	{
		if (WriteOtherLine())
			continue;

		lcStepEnd& StepEnd = mStepEnds[mNextStepEnd];

		if (!StepEnd.IsUsed && Piece.Step > mStep && (!StepEnd.Step || StepEnd.Step == mStep))
		{
			lcStepEnd* const Rotation = FindRotation();

			// The next line of the file can still end one of the steps after this one.
			if (Rotation && Rotation != &StepEnd)
			{
				if (!EndStep(Rotation, false))
					return false;

				continue;
			}

			if (!EndStep(&StepEnd, true))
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
		lcStepEnd* const Rotation = FindRotation();

		EndStep(Rotation, false);
		mAddedSteps += !Rotation;
	}

	mAfterStep = false;

	return true;
}

void lcStepLineWriter::FinishLines(lcStep MaxStep)
{
	mAddedSteps = -mAddedSteps; // Not changed by other lines anymore.

	while (!mFinished && mLine < mLines.size())
	{
		if (WriteOtherLine())
			continue;

		lcStepEnd& StepEnd = mStepEnds[mNextStepEnd];

		if (!StepEnd.IsUsed && StepEnd.Step == mStep)
			EndStep(&StepEnd, true);
		else if (!StepEnd.IsUsed && !StepEnd.Step)
		{
			if (mAddedSteps < 0)
				mAddedSteps++;
			else if (mStep < MaxStep)
			{
				lcStepEnd* const Rotation = FindRotation();

				if (Rotation)
				{
					EndStep(Rotation, false);
					continue;
				}

				EndStep(&StepEnd, true);
			}
		}

		mLine++;
	}

	lcStepEnd* const Rotation = mFinished ? nullptr : FindRotation();

	if (Rotation)
		EndStep(Rotation, false);
}
