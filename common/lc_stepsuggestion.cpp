#include "lc_global.h"
#include "lc_stepsuggestion.h"
#include "lc_boxgrid.h"
#include "lc_connectiongraph.h"
#include "lc_model.h"
#include "lc_modelcheck.h"
#include "lc_piecedata.h"
#include "piece.h"
#include <numeric>
#include <unordered_set>

constexpr float lcStepLevelHeight = 1.0f;       // Pieces with a smaller difference are on the same level.
constexpr float lcStepStudHeight = 6.0f;        // The box of a piece has its studs, which are inside of the piece above.
constexpr float lcStepMinShared = 2.0f;         // Pieces that share less than this in a horizontal direction are next to each other.
constexpr float lcStepTouchDistance = 1.0f;
constexpr int lcStepMaxStack = 2;               // Number of pieces that are stacked in a step.
constexpr size_t lcStepMaxCandidates = 1000;    // Of a level, the nearest ones are used if there are more.
constexpr size_t lcStepMaxSearch = 100;         // Pieces to look at to find out if a piece can be placed in another way.
constexpr size_t lcStepMaxShapesInPlace = 100;
constexpr size_t lcStepMaxTouching = 200;       // Neighbours that a piece without known connections gets.
constexpr size_t lcStepMaxBelow = 500;          // Pieces below another one that are remembered.
constexpr size_t lcStepMaxGroupPairs = 2000000; // Groups that are above each other, usually there are only a few.

lcStepSuggestion::lcStepSuggestion(const lcModel* Model, const lcStepSuggestionOptions& Options)
	: mOptions(Options), mModelName(Model->GetFileName())
{
	mTimer.start();
}

lcStepSuggestion::~lcStepSuggestion()
{
}

lcResult<void> lcStepSuggestion::CheckModel(const lcModel* Model)
{
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();

	if (Pieces.empty())
		return lcUnexpected(QCoreApplication::translate("lcStepSuggestion", "The model '%1' has no pieces.").arg(Model->GetFileName()));

	if (Model->IsInlinePart())
		return lcUnexpected(QCoreApplication::translate("lcStepSuggestion", "The model '%1' has drawn geometry, so it is a single part without steps.").arg(Model->GetFileName()));

	if (Pieces.size() > MaxModelPieces)
		return lcUnexpected(QCoreApplication::translate("lcStepSuggestion", "The model '%1' has %2 pieces, but steps can only be suggested for models with up to %3. Move parts of it to submodels, which have steps of their own.")
			.arg(Model->GetFileName(), QString::number(Pieces.size()), QString::number(MaxModelPieces)));

	const double PartCount = lcModelCheckSnapshot::CountParts(Model);

	if (PartCount > MaxModelParts)
		return lcUnexpected(QCoreApplication::translate("lcStepSuggestion", "The model '%1' has %2 parts with the ones in its submodels, but steps can only be suggested for models with up to %3. The submodels can have steps of their own.")
			.arg(Model->GetFileName(), QString::number(PartCount, 'f', 0), QString::number(MaxModelParts, 'f', 0)));

	// These have numbers of steps that would be wrong afterwards.
	const auto AnimatedPiece = std::find_if(Pieces.begin(), Pieces.end(), [](const std::unique_ptr<lcPiece>& Piece) { return Piece->GetStepHide() != LC_STEP_MAX || Piece->HasTransformKeyFrames(); });

	if (AnimatedPiece != Pieces.end())
	{
		const lcPiece* const Piece = AnimatedPiece->get();

		return lcUnexpected(QCoreApplication::translate("lcStepSuggestion", "The piece %1 in step %2 (id %3) has key frames or is removed in a later step, so the steps of the model '%4' can't be changed.")
			.arg(Piece->GetName(), QString::number(Piece->GetStepShow()), QString::number(static_cast<uint32_t>(Piece->GetId())), Model->GetFileName()));
	}

	return lcResult<void>();
}

QString lcStepSuggestion::GetMemoryError(const QString& ModelName)
{
	return QCoreApplication::translate("lcStepSuggestion", "There is not enough memory to suggest steps for the model '%1'.").arg(ModelName);
}

QString lcStepSuggestion::GetTimeError() const
{
	return QCoreApplication::translate("lcStepSuggestion", "The steps of the model '%1' took more than %2 seconds. Move parts of it to submodels, which have steps of their own.").arg(mModelName, QString::number(mOptions.MaxTime / 1000));
}

lcResult<std::unique_ptr<lcStepSuggestion>> lcStepSuggestion::Create(const lcModel* Model, const lcStepSuggestionOptions& Options)
{
	lcResult<std::unique_ptr<lcStepSuggestion>> Suggestion = Read(Model, Options);

	if (!Suggestion)
		return Suggestion;

	if (const lcResult<void> Result = Suggestion.value()->Compute(); !Result)
		return lcUnexpected(Result.error());

	return Suggestion;
}

lcResult<std::unique_ptr<lcStepSuggestion>> lcStepSuggestion::Read(const lcModel* Model, const lcStepSuggestionOptions& Options)
{
	const lcResult<void> ModelResult = CheckModel(Model);

	if (!ModelResult)
		return lcUnexpected(ModelResult.error());

	Model->WaitForAssets();

	std::unique_ptr<lcStepSuggestion> Suggestion;

	try
	{
		Suggestion.reset(new lcStepSuggestion(Model, Options));
		Suggestion->ReadModel(Model);
	}
	catch (const lcTimeout&)
	{
		return lcUnexpected(Suggestion->GetTimeError());
	}
	catch (const std::bad_alloc&)
	{
		Suggestion.reset();

		return lcUnexpected(GetMemoryError(Model->GetFileName()));
	}

	return Suggestion;
}

lcResult<void> lcStepSuggestion::Compute()
{
	try
	{
		Run();
	}
	catch (const lcTimeout&)
	{
		return lcUnexpected(GetTimeError());
	}
	catch (const std::bad_alloc&)
	{
		mSnapshot.reset();
		mGrid.reset();
		mNeighbours = std::vector<lcNodeList>();

		return lcUnexpected(GetMemoryError(mModelName));
	}

	return lcResult<void>();
}

void lcStepSuggestion::CheckTime() const
{
	// Reading the time takes longer than most of the work between two calls.
	if (++mTimeCounter % 1024 == 0 && (mTimer.elapsed() > mOptions.MaxTime || (mOptions.Cancel && *mOptions.Cancel)))
		throw lcTimeout();
}

void lcStepSuggestion::ReadModel(const lcModel* Model)
{
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	std::map<std::pair<const lcPieceData*, quint32>, uint32_t> Kinds;

	mNodes.reserve(Pieces.size());
	mPieceIds.reserve(Pieces.size());
	mPreviousSteps.reserve(Pieces.size());

	for (const std::unique_ptr<lcPiece>& Piece : Pieces)
	{
		lcNode Node;

		Node.Box = lcTransformBox(Piece->GetBoundingBox(), Piece->GetWorldMatrixAtStep(LC_STEP_MAX));

		// Parts that couldn't be loaded can have an empty box.
		if (!(Node.Box.Min.x <= Node.Box.Max.x && Node.Box.Min.y <= Node.Box.Max.y && Node.Box.Min.z <= Node.Box.Max.z))
			Node.Box.Min = Node.Box.Max = Piece->GetWorldMatrixAtStep(LC_STEP_MAX).GetTranslation();

		Node.Kind = Kinds.emplace(std::make_pair(Piece->mPieceData.Get(), Piece->GetColorCode()), static_cast<uint32_t>(mNodes.size())).first->second;
		Node.Group = 0;
		Node.IsSubmodel = Piece->mPieceData->IsModel() && !Piece->mPieceData->GetModel()->IsInlinePart();

		mNodes.push_back(std::move(Node));
		mPieceIds.push_back(static_cast<uint32_t>(Piece->GetId()));
		mPreviousSteps.push_back(Piece->GetStepShow());
	}

	mSnapshot = std::make_unique<lcModelCheckSnapshot>(Model, nullptr, mOptions.MaxTime - mTimer.elapsed());

	if (mSnapshot->IsStopped())
		throw lcTimeout();
}

void lcStepSuggestion::Run()
{
	std::vector<lcBoundingBox> Boxes;

	Boxes.reserve(mNodes.size());
	mModelBox = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

	for (const lcNode& Node : mNodes)
	{
		mModelBox.Min = lcMin(mModelBox.Min, Node.Box.Min);
		mModelBox.Max = lcMax(mModelBox.Max, Node.Box.Max);
		Boxes.push_back(Node.Box);
	}

	mGrid = std::make_unique<lcBoxGrid>(std::move(Boxes));

	AddConnections();

	for (const lcNodeList& Group : SortGroups(FindGroups()))
		AddGroupSteps(Group);

	JoinSteps();

	mSteps.resize(mNodes.size());

	for (size_t StepIndex = 0; StepIndex < mStepNodes.size(); StepIndex++)
		for (uint32_t Node : mStepNodes[StepIndex])
			mSteps[Node] = static_cast<lcStep>(StepIndex + 1);

	mReport = CreateReport(mSteps);
	mPreviousReport = CreateReport(mPreviousSteps);
}

void lcStepSuggestion::AddConnections()
{
	mNeighbours.resize(mNodes.size());

	std::vector<bool> OnlyStuds(mNodes.size(), true); // Or nothing.

	std::unordered_map<uint32_t, uint32_t> NodesById;

	for (size_t Index = 0; Index < mPieceIds.size(); Index++)
		NodesById.emplace(mPieceIds[Index], static_cast<uint32_t>(Index));

	{
		const std::unique_ptr<const lcModelCheckSnapshot> Snapshot = std::move(mSnapshot);

		// The parts of a submodel belong to the piece in this model. They have the order of the pieces.
		std::vector<lcConnectionGraph::lcShape> Shapes;

		for (size_t PartIndex = 0; PartIndex < Snapshot->GetParts().size(); PartIndex++)
		{
			const lcModelCheckSnapshot::lcPart& Part = Snapshot->GetParts()[PartIndex];

			if (Part.Shape->Connections.empty())
				continue;

			const uint32_t Node = NodesById.at(static_cast<uint32_t>(Snapshot->GetPath(static_cast<uint32_t>(PartIndex)).front()));

			OnlyStuds[Node] = OnlyStuds[Node] && std::all_of(Part.Shape->Connections.begin(), Part.Shape->Connections.end(), [](const lcConnection& Connection)
			{
				return Connection.GetStudType() == lcStudType::Male;
			});

			Shapes.push_back({ &Part.Shape->Connections, &Part.World, Node });
		}

		const lcConnectionGraph Graph(std::move(Shapes));

		Graph.ForEachConnection(lcStepMaxShapesInPlace, [this](uint32_t, uint32_t) { CheckTime(); return true; }, [this](uint32_t First, uint32_t Second)
		{
			// Submodels can be connected in many places.
			if (!mNeighbours[First].empty() && mNeighbours[First].back() == Second)
				return;

			mNeighbours[First].push_back(Second);
			mNeighbours[Second].push_back(First);
		});
	}

	// Nothing is known about how these are held, or only the studs on top of them.
	std::vector<std::pair<uint32_t, bool>> Unchecked;

	for (size_t Index = 0; Index < mNodes.size(); Index++)
		if (mNeighbours[Index].empty() || OnlyStuds[Index])
			Unchecked.emplace_back(static_cast<uint32_t>(Index), !mNeighbours[Index].empty());

	for (const auto& [Node, OnlyBelow] : Unchecked)
	{
		const lcVector3 Margin(lcStepTouchDistance, lcStepTouchDistance, lcStepTouchDistance);
		size_t TouchingCount = 0;

		mGrid->ForEachBox({ mNodes[Node].Box.Min - Margin, mNodes[Node].Box.Max + Margin }, [this, Node = Node, OnlyBelow = OnlyBelow, &TouchingCount](size_t Other)
		{
			CheckTime();

			if (Other == Node || (OnlyBelow && !IsBelow(mNodes[Other].Box, mNodes[Node].Box)))
				return true;

			TouchingCount++;
			mNeighbours[Node].push_back(static_cast<uint32_t>(Other));
			mNeighbours[Other].push_back(Node);

			return TouchingCount < lcStepMaxTouching;
		});

		mUncheckedCount += TouchingCount != 0;
	}

	for (lcNodeList& Neighbours : mNeighbours)
	{
		CheckTime();
		std::sort(Neighbours.begin(), Neighbours.end());
		Neighbours.erase(std::unique(Neighbours.begin(), Neighbours.end()), Neighbours.end());
	}
}

bool lcStepSuggestion::AreNeighbours(uint32_t First, uint32_t Second) const
{
	return std::binary_search(mNeighbours[First].begin(), mNeighbours[First].end(), Second);
}

bool lcStepSuggestion::IsBelow(const lcBoundingBox& Lower, const lcBoundingBox& Upper)
{
	if (Lower.Max.z > Upper.Min.z + lcStepStudHeight)
		return false;

	// Two thin pieces in the same place could both be below the other one.
	if (Lower.Min.z >= Upper.Min.z)
		return false;

	return std::min(Lower.Max.x, Upper.Max.x) - std::max(Lower.Min.x, Upper.Min.x) > lcStepMinShared && std::min(Lower.Max.y, Upper.Max.y) - std::max(Lower.Min.y, Upper.Min.y) > lcStepMinShared;
}

template<typename Function>
void lcStepSuggestion::ForEachAbove(uint32_t Node, Function Callback) const
{
	lcBoundingBox Box = mNodes[Node].Box;

	Box.Max.z = mModelBox.Max.z;

	mGrid->ForEachBox(Box, [this, Node, &Callback](size_t Other)
	{
		CheckTime();

		return Other == Node || !IsBelow(mNodes[Node].Box, mNodes[Other].Box) || Callback(static_cast<uint32_t>(Other));
	});
}

template<typename Function>
void lcStepSuggestion::ForEachBelow(uint32_t Node, Function Callback) const
{
	lcBoundingBox Box = mNodes[Node].Box;

	Box.Min.z = mModelBox.Min.z;

	mGrid->ForEachBox(Box, [this, Node, &Callback](size_t Other)
	{
		CheckTime();

		return Other == Node || !IsBelow(mNodes[Other].Box, mNodes[Node].Box) || Callback(static_cast<uint32_t>(Other));
	});
}

// Returns the pieces that are connected with each other.
std::vector<lcStepSuggestion::lcNodeList> lcStepSuggestion::FindGroups()
{
	std::vector<lcNodeList> Groups;

	if (!mOptions.UseConnections)
	{
		lcNodeList Group(mNodes.size());

		std::iota(Group.begin(), Group.end(), 0);
		Groups.push_back(std::move(Group));

		return Groups;
	}

	std::vector<bool> Found(mNodes.size(), false);

	for (size_t Index = 0; Index < mNodes.size(); Index++)
	{
		if (Found[Index])
			continue;

		lcNodeList Group = { static_cast<uint32_t>(Index) };

		Found[Index] = true;

		for (size_t GroupIndex = 0; GroupIndex < Group.size(); GroupIndex++)
		{
			mNodes[Group[GroupIndex]].Group = static_cast<uint32_t>(Groups.size());

			for (uint32_t Neighbour : mNeighbours[Group[GroupIndex]])
			{
				CheckTime();

				if (!Found[Neighbour])
				{
					Found[Neighbour] = true;
					Group.push_back(Neighbour);
				}
			}
		}

		std::sort(Group.begin(), Group.end());
		Groups.push_back(std::move(Group));
	}

	return Groups;
}

// Puts the groups in the order in which they are built: the largest one first, but not before the ones that go below it.
std::vector<lcStepSuggestion::lcNodeList> lcStepSuggestion::SortGroups(std::vector<lcNodeList> Groups)
{
	if (Groups.size() < 2)
		return Groups;

	const uint32_t Largest = static_cast<uint32_t>(std::max_element(Groups.begin(), Groups.end(), [](const lcNodeList& First, const lcNodeList& Second) { return First.size() < Second.size(); }) - Groups.begin());

	// The number of times that a piece of a group is above one of another group, without the times that it's the other way around.
	std::vector<std::map<uint32_t, int64_t>> Above(Groups.size());
	size_t PairCount = 0;
	const auto AddPair = [this, &Above, &PairCount](uint32_t Lower, uint32_t Upper)
	{
		const uint32_t LowerGroup = mNodes[Lower].Group;
		const uint32_t UpperGroup = mNodes[Upper].Group;

		if (LowerGroup != UpperGroup)
		{
			const auto [Entry, New] = Above[UpperGroup].try_emplace(LowerGroup, 0);

			Entry->second++;
			Above[LowerGroup][UpperGroup]--;
			PairCount += New;
		}

		return PairCount <= lcStepMaxGroupPairs;
	};

	for (uint32_t Index = 0; Index < static_cast<uint32_t>(mNodes.size()); Index++)
	{
		if (mNodes[Index].Group == Largest)
			continue;

		ForEachBelow(Index, [Index, &AddPair](uint32_t Lower)
		{
			return AddPair(Lower, Index);
		});

		if (PairCount <= lcStepMaxGroupPairs)
		{
			ForEachAbove(Index, [this, Index, Largest, &AddPair](uint32_t Upper)
			{
				// The others already have this pair.
				return mNodes[Upper].Group != Largest || AddPair(Index, Upper);
			});
		}

		if (PairCount > lcStepMaxGroupPairs)
			return SortGroupsByHeight(std::move(Groups));
	}

	std::vector<int64_t> Waiting(Groups.size(), 0);

	for (size_t Index = 0; Index < Groups.size(); Index++)
		for (const auto& [Other, Count] : Above[Index])
			Waiting[Index] += Count;

	using lcKey = std::tuple<bool, int64_t, uint32_t, uint32_t>;
	const auto GetKey = [this, &Groups, &Waiting](uint32_t Index)
	{
		return lcKey(Waiting[Index] > 0, -static_cast<int64_t>(Groups[Index].size()), mNodes[Groups[Index].front()].Kind, Index);
	};

	std::set<lcKey> Queue;
	std::vector<lcNodeList> Sorted;

	for (uint32_t Index = 0; Index < static_cast<uint32_t>(Groups.size()); Index++)
		Queue.insert(GetKey(Index));

	while (!Queue.empty())
	{
		const uint32_t Index = std::get<3>(*Queue.begin());

		Queue.erase(Queue.begin());
		Sorted.push_back(std::move(Groups[Index]));
		Groups[Index].clear();

		for (const auto& [Other, Count] : Above[Index])
		{
			CheckTime();

			if (Groups[Other].empty())
				continue;

			const auto Entry = Queue.find(GetKey(Other));

			Queue.erase(Entry);
			Waiting[Other] += Count;
			Queue.insert(GetKey(Other));
		}
	}

	return Sorted;
}

std::vector<lcStepSuggestion::lcNodeList> lcStepSuggestion::SortGroupsByHeight(std::vector<lcNodeList> Groups) const
{
	std::vector<std::pair<float, uint32_t>> Order;
	std::vector<lcNodeList> Sorted;

	Order.reserve(Groups.size());
	Sorted.reserve(Groups.size());

	for (uint32_t Index = 0; Index < static_cast<uint32_t>(Groups.size()); Index++)
	{
		float Bottom = FLT_MAX;

		for (uint32_t Node : Groups[Index])
			Bottom = std::min(Bottom, mNodes[Node].Box.Min.z);

		Order.emplace_back(Bottom, Index);
	}

	std::sort(Order.begin(), Order.end());

	for (const auto& [Bottom, Index] : Order)
		Sorted.push_back(std::move(Groups[Index]));

	return Sorted;
}

// The lowest pieces that are connected to one that is already there come next. Pieces that hang on another one are ready after it, and then they are the lowest.
void lcStepSuggestion::AddGroupSteps(const lcNodeList& Group)
{
	lcNodeList Sorted = Group;

	std::sort(Sorted.begin(), Sorted.end(), [this](uint32_t First, uint32_t Second)
	{
		return std::make_pair(mNodes[First].Box.Min.z, First) < std::make_pair(mNodes[Second].Box.Min.z, Second);
	});

	std::unordered_map<uint32_t, uint32_t> Levels;
	std::vector<lcNodeList> Ready;
	std::set<uint32_t> ReadyLevels;
	float LevelBottom = 0.0f;

	Levels.reserve(Sorted.size());

	const auto SetReady = [this, &Levels, &Ready, &ReadyLevels](uint32_t Node)
	{
		if (mNodes[Node].IsReady)
			return;

		const uint32_t Level = Levels.at(Node);

		mNodes[Node].IsReady = true;
		Ready[Level].push_back(Node);
		ReadyLevels.insert(Level);
	};

	for (uint32_t Node : Sorted)
	{
		const float Bottom = mNodes[Node].Box.Min.z;

		if (Ready.empty() || Bottom > LevelBottom + lcStepLevelHeight)
		{
			Ready.emplace_back();
			LevelBottom = Bottom;
		}

		Levels[Node] = static_cast<uint32_t>(Ready.size() - 1);
	}

	for (uint32_t Node : Sorted)
		if (!mOptions.UseConnections || Levels.at(Node) == 0)
			SetReady(Node);

	const auto GetCenter = [this](uint32_t Node)
	{
		return (mNodes[Node].Box.Min + mNodes[Node].Box.Max) * 0.5f;
	};

	const auto GetArea = [this](uint32_t Node)
	{
		const lcVector3 Size = mNodes[Node].Box.Max - mNodes[Node].Box.Min;

		return Size.x * Size.y;
	};

	std::optional<lcVector3> Center;

	while (!ReadyLevels.empty())
	{
		const uint32_t Level = *ReadyLevels.begin();
		lcNodeList& LevelNodes = Ready[Level];
		lcNodeList Candidates;

		if (mOptions.UseConnections)
			std::copy_if(LevelNodes.begin(), LevelNodes.end(), std::back_inserter(Candidates), [this](uint32_t Node) { CheckTime(); return !IsWaiting(Node); });

		if (Candidates.empty())
			Candidates = LevelNodes;

		// The first step has the largest piece.
		if (!Center)
		{
			Center = GetCenter(*std::min_element(Candidates.begin(), Candidates.end(), [&GetArea](uint32_t First, uint32_t Second)
			{
				return std::make_pair(-GetArea(First), First) < std::make_pair(-GetArea(Second), Second);
			}));
		}

		lcNodeList Step = GetNextStep(Candidates, Center.value());

		for (uint32_t Node : Step)
		{
			mNodes[Node].IsPlaced = true;
			mNodes[Node].PiecesBelow = lcNodeList();
		}

		LevelNodes.erase(std::remove_if(LevelNodes.begin(), LevelNodes.end(), [this](uint32_t Node) { return mNodes[Node].IsPlaced; }), LevelNodes.end());

		if (LevelNodes.empty())
			ReadyLevels.erase(Level);

		for (uint32_t Node : Step)
			for (uint32_t Neighbour : mNeighbours[Node])
				SetReady(Neighbour);

		Center = GetCenter(Step.front());
		mStepNodes.push_back(std::move(Step));
	}
}

// Returns the pieces next to a point, but all pieces that have the same part and color go together.
lcStepSuggestion::lcNodeList lcStepSuggestion::GetNextStep(const lcNodeList& Ready, const lcVector3& Center)
{
	std::vector<std::pair<float, uint32_t>> Candidates;

	Candidates.reserve(Ready.size());

	for (uint32_t Node : Ready)
	{
		CheckTime();
		Candidates.emplace_back(lcLengthSquared((mNodes[Node].Box.Min + mNodes[Node].Box.Max) * 0.5f - Center), Node);
	}

	const size_t MaxCandidates = std::max(lcStepMaxCandidates, mOptions.MaxPieces);

	if (Candidates.size() > MaxCandidates)
	{
		std::nth_element(Candidates.begin(), Candidates.begin() + MaxCandidates, Candidates.end());
		Candidates.resize(MaxCandidates);
	}

	std::sort(Candidates.begin(), Candidates.end());

	std::vector<lcNodeList> Kinds;
	std::unordered_map<uint32_t, size_t> KindIndices;

	for (const auto& [Distance, Node] : Candidates)
	{
		const auto [Entry, New] = KindIndices.try_emplace(mNodes[Node].Kind, Kinds.size());

		if (New)
			Kinds.emplace_back();

		Kinds[Entry->second].push_back(Node);
	}

	lcNodeList Step;

	for (const lcNodeList& Kind : Kinds)
	{
		// Only the first kind can be divided.
		if (!Step.empty() && Step.size() + Kind.size() > mOptions.MaxPieces)
			continue;

		Step.insert(Step.end(), Kind.begin(), Kind.begin() + std::min(Kind.size(), mOptions.MaxPieces));
	}

	return Step;
}

// Returns true if a piece has to wait for one below it that is still missing, and that another piece of the same level can hold.
bool lcStepSuggestion::IsWaiting(uint32_t Node)
{
	lcNodeList& PiecesBelow = mNodes[Node].PiecesBelow;
	bool Search = !mNodes[Node].HasPiecesBelow;
	const uint32_t Group = mNodes[Node].Group;
	const float MaxBottom = mNodes[Node].Box.Min.z + lcStepLevelHeight;
	const auto IsPlaced = [this](uint32_t Other) { return mNodes[Other].IsPlaced; };

	if (!Search)
	{
		PiecesBelow.erase(std::remove_if(PiecesBelow.begin(), PiecesBelow.end(), IsPlaced), PiecesBelow.end());
		Search = PiecesBelow.empty() && mNodes[Node].HasMoreBelow;
	}

	if (Search)
	{
		ForEachBelow(Node, [this, Group, &PiecesBelow](uint32_t Other)
		{
			if (!mNodes[Other].IsPlaced && mNodes[Other].Group == Group)
				PiecesBelow.push_back(Other);

			return PiecesBelow.size() < lcStepMaxBelow;
		});

		mNodes[Node].HasPiecesBelow = true;
		mNodes[Node].HasMoreBelow = PiecesBelow.size() == lcStepMaxBelow;
	}

	if (PiecesBelow.empty())
		return false;

	std::unordered_set<uint32_t> Found(PiecesBelow.begin(), PiecesBelow.end());
	lcNodeList Queue = PiecesBelow;

	std::sort(Queue.begin(), Queue.end());
	Found.insert(Node);

	for (size_t Index = 0; Index < Queue.size() && Index < lcStepMaxSearch; Index++)
	{
		if (mNodes[Queue[Index]].IsReady)
			return true;

		for (uint32_t Neighbour : mNeighbours[Queue[Index]])
		{
			CheckTime();

			if (mNodes[Neighbour].Box.Min.z <= MaxBottom && Found.insert(Neighbour).second)
				Queue.push_back(Neighbour);
		}
	}

	return false;
}

bool lcStepSuggestion::CanJoinSteps(const lcNodeList& First, const lcNodeList& Second) const
{
	if (First.size() + Second.size() > mOptions.MaxPieces)
		return false;

	const auto IsSingle = [this, &First](uint32_t Node)
	{
		return mNeighbours[Node].empty() && mNodes[Node].Kind == mNodes[First.front()].Kind && !mNodes[Node].IsSubmodel;
	};

	// Equal parts that nothing holds, such as loose accessories.
	if (std::all_of(First.begin(), First.end(), IsSingle) && std::all_of(Second.begin(), Second.end(), IsSingle))
		return true;

	// They must be next to each other: connected, or connected to the same piece.
	std::set<uint32_t> Near(First.begin(), First.end());

	for (uint32_t Node : First)
		Near.insert(mNeighbours[Node].begin(), mNeighbours[Node].end());

	if (std::none_of(Second.begin(), Second.end(), [this, &Near](uint32_t Node)
	{
		return Near.count(Node) || std::any_of(mNeighbours[Node].begin(), mNeighbours[Node].end(), [&Near](uint32_t Neighbour) { return Near.count(Neighbour) != 0; });
	}))
		return false;

	lcNodeList Nodes = First;

	Nodes.insert(Nodes.end(), Second.begin(), Second.end());
	std::sort(Nodes.begin(), Nodes.end(), [this](uint32_t Left, uint32_t Right) { return std::make_pair(mNodes[Left].Box.Min.z, Left) < std::make_pair(mNodes[Right].Box.Min.z, Right); });

	std::vector<int> Heights(Nodes.size(), 1);

	for (size_t Upper = 0; Upper < Nodes.size(); Upper++)
	{
		for (size_t Lower = 0; Lower < Upper; Lower++)
			if (AreNeighbours(Nodes[Upper], Nodes[Lower]) && IsBelow(mNodes[Nodes[Lower]].Box, mNodes[Nodes[Upper]].Box))
				Heights[Upper] = std::max(Heights[Upper], Heights[Lower] + 1);

		if (Heights[Upper] > lcStepMaxStack)
			return false;
	}

	return true;
}

void lcStepSuggestion::JoinSteps()
{
	std::vector<lcNodeList> Steps;

	for (lcNodeList& Step : mStepNodes)
	{
		CheckTime();

		if (!Steps.empty() && CanJoinSteps(Steps.back(), Step))
			Steps.back().insert(Steps.back().end(), Step.begin(), Step.end());
		else
			Steps.push_back(std::move(Step));
	}

	mStepNodes = std::move(Steps);
}

lcStepReport lcStepSuggestion::CreateReport(const std::vector<lcStep>& Steps)
{
	lcStepReport Report;
	lcNodeList Order(Steps.size());

	std::iota(Order.begin(), Order.end(), 0);
	std::stable_sort(Order.begin(), Order.end(), [&Steps](uint32_t First, uint32_t Second) { return Steps[First] < Steps[Second]; });

	std::vector<bool> Held(Steps.size(), false);

	for (size_t Begin = 0; Begin < Order.size(); )
	{
		const lcStep Step = Steps[Order[Begin]];
		size_t End = Begin;
		lcNodeList Queue;

		while (End < Order.size() && Steps[Order[End]] == Step)
			End++;

		// Files can have large numbers of steps without pieces.
		if (Step <= Order.size())
		{
			Report.StepSizes.resize(Step, 0);
			Report.StepSizes[Step - 1] = End - Begin;
		}
		else
			Report.StepSizes.push_back(End - Begin);

		for (size_t Index = Begin; Index < End; Index++)
		{
			const uint32_t Node = Order[Index];
			bool IsBlocked = false;
			bool HangsOnPiece = false;

			ForEachAbove(Node, [this, Node, Step, &Steps, &IsBlocked, &HangsOnPiece](uint32_t Upper)
			{
				if (Steps[Upper] < Step)
				{
					IsBlocked = true;
					HangsOnPiece = AreNeighbours(Node, Upper);
				}

				return !HangsOnPiece;
			});

			if (IsBlocked)
			{
				Report.Blocked.push_back(Node);

				if (HangsOnPiece)
				{
					bool HasPieceBelow = false;

					ForEachBelow(Node, [Step, &Steps, &HasPieceBelow](uint32_t Lower)
					{
						HasPieceBelow = Steps[Lower] < Step;

						return !HasPieceBelow;
					});

					Report.HangingCount += !HasPieceBelow;
				}
			}

			const bool IsHeld = Begin == 0 || mNodes[Node].Box.Min.z <= mModelBox.Min.z + lcStepLevelHeight ||
				std::any_of(mNeighbours[Node].begin(), mNeighbours[Node].end(), [Step, &Steps](uint32_t Neighbour) { return Steps[Neighbour] < Step; });

			if (IsHeld)
			{
				Held[Node] = true;
				Queue.push_back(Node);
			}
		}

		// The pieces of a step can hold each other.
		while (!Queue.empty())
		{
			const uint32_t Node = Queue.back();

			Queue.pop_back();

			for (uint32_t Neighbour : mNeighbours[Node])
			{
				CheckTime();

				if (Steps[Neighbour] == Step && !Held[Neighbour])
				{
					Held[Neighbour] = true;
					Queue.push_back(Neighbour);
				}
			}
		}

		for (size_t Index = Begin; Index < End; Index++)
			if (!Held[Order[Index]])
				Report.Floating.push_back(Order[Index]);

		Begin = End;
	}

	return Report;
}
