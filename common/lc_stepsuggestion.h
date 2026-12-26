#pragma once

#include "lc_math.h"
#include "lc_result.h"

class lcBoxGrid;

struct lcStepSuggestionOptions
{
	size_t MaxPieces = 8; // Of a step.
	bool UseConnections = true; // Otherwise the pieces are only sorted by their height.
	qint64 MaxTime = 60000; // Milliseconds.
};

// What can be difficult to build with the steps of a model. The numbers are the places of the pieces in the model.
struct lcStepReport
{
	std::vector<size_t> StepSizes; // Can have empty steps.
	std::vector<uint32_t> Blocked; // Placed below a piece of an earlier step. This only compares their boxes, so it can also find pieces that fit.
	size_t HangingCount = 0; // The blocked ones that are connected to a piece above them and have none below them, so they are pushed on from below.
	std::vector<uint32_t> Floating; // Nothing that is there after their step connects them to the ground or to an earlier step.
};

// Suggests the building steps of a model: from the bottom to the top, and only pieces that are connected to the ones that are already there.
// Each piece of the model is only one item, so a submodel is added in one step and has steps of its own. Doesn't change the model.
class lcStepSuggestion
{
public:
	static constexpr size_t MaxModelPieces = 200000; // 28 s for flat 1 x 1 plates. Models with high stacks can reach the time limit before this.
	static constexpr double MaxModelParts = 1000000.0; // With the ones in submodels.

	// Waits for the parts to load. Fails if the model is too large, if there wasn't enough time, or if the steps can't be changed.
	static lcResult<std::unique_ptr<lcStepSuggestion>> Create(const lcModel* Model, const lcStepSuggestionOptions& Options);

	lcStepSuggestion(const lcStepSuggestion&) = delete;
	lcStepSuggestion& operator=(const lcStepSuggestion&) = delete;
	~lcStepSuggestion();

	// The step of each piece, in the order of the model. There are no empty steps.
	const std::vector<lcStep>& GetSteps() const
	{
		return mSteps;
	}

	const lcStepReport& GetReport() const
	{
		return mReport;
	}

	// The same for the steps that the model had.
	const lcStepReport& GetPreviousReport() const
	{
		return mPreviousReport;
	}

	// Number of pieces that aren't connected to another one by the data that LeoCAD has, but touch one. They are treated as if they were connected.
	size_t GetUncheckedCount() const
	{
		return mUncheckedCount;
	}

protected:
	struct lcNode
	{
		lcBoundingBox Box;
		uint32_t Kind; // The first piece with the same part and color.
		uint32_t Group; // Pieces that are connected with each other.
		bool IsSubmodel;
		bool IsPlaced = false;
		bool IsReady = false;
		bool HasPiecesBelow = false; // The list is only made if it's needed.
		bool HasMoreBelow = false; // Than the ones in the list.
		std::vector<uint32_t> PiecesBelow;
	};

	using lcNodeList = std::vector<uint32_t>;

	// Thrown when the time is over.
	struct lcTimeout
	{
	};

	explicit lcStepSuggestion(const lcStepSuggestionOptions& Options);

	static lcResult<void> CheckModel(const lcModel* Model);
	void CheckTime() const;
	void Run(const lcModel* Model);
	void AddNodes(const lcModel* Model);
	void AddConnections(const lcModel* Model);
	std::vector<lcNodeList> FindGroups();
	std::vector<lcNodeList> SortGroups(std::vector<lcNodeList> Groups);
	std::vector<lcNodeList> SortGroupsByHeight(std::vector<lcNodeList> Groups) const;
	void AddGroupSteps(const lcNodeList& Group);
	lcNodeList GetNextStep(const lcNodeList& Ready, const lcVector3& Center);
	bool IsWaiting(uint32_t Node);
	void JoinSteps();
	bool CanJoinSteps(const lcNodeList& First, const lcNodeList& Second) const;
	bool AreNeighbours(uint32_t First, uint32_t Second) const;
	lcStepReport CreateReport(const std::vector<lcStep>& Steps);

	static bool IsBelow(const lcBoundingBox& Lower, const lcBoundingBox& Upper);

	// Calls a function for each piece that is completely above or below another one. The function returns false to stop.
	template<typename Function>
	void ForEachAbove(uint32_t Node, Function Callback) const;
	template<typename Function>
	void ForEachBelow(uint32_t Node, Function Callback) const;

	const lcStepSuggestionOptions mOptions;
	QElapsedTimer mTimer;
	mutable uint32_t mTimeCounter = 0;
	std::vector<lcNode> mNodes;
	std::vector<lcNodeList> mNeighbours;
	std::unique_ptr<lcBoxGrid> mGrid;
	lcBoundingBox mModelBox;
	size_t mUncheckedCount = 0;
	std::vector<lcNodeList> mStepNodes;
	std::vector<lcStep> mSteps;
	lcStepReport mReport;
	lcStepReport mPreviousReport;
};
