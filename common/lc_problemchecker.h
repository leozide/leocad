#pragma once

#include "lc_modelcheck.h"

enum class lcProblemType
{
	Overlap,
	Loose
};

struct lcProblem
{
	lcProblemType Type;
	std::vector<std::vector<lcObjectId>> Parts; // The paths of two overlapping parts, or of the first parts of a group that nothing holds.
	size_t PartCount;
	bool TouchesOthers;
};

// The parts with problems in a model, and the submodels with some inside.
struct lcProblemNode
{
	std::unordered_map<lcObjectId, lcPartProblems> Parts;
	std::unordered_map<lcObjectId, std::unique_ptr<lcProblemNode>> Submodels;
};

// The results of a check. The parts are only known by the ids of the pieces that lead to them, because the pieces can be deleted at any time.
struct lcProblemSet
{
	const lcModel* Model = nullptr; // Only to compare it, the model can be deleted.
	quint64 Revision = 0;
	lcProblemNode Root;
	std::vector<lcProblem> Problems; // Only the first ones of each type.
	size_t PartCount = 0;
	size_t OverlapCount = 0;
	size_t LooseCount = 0;
	size_t UncheckedCount = 0;
	std::set<QString> PartsWithoutData;
	bool HasMoreOverlaps = false; // Some parts overlap so many others that not all of them were counted.
	bool IsComplete = true; // False if the check needed too much time, only some of the overlaps are known then.
};

// Looks for problems in the current model on another thread, some time after each change.
class lcProblemChecker : public QObject
{
	Q_OBJECT

public:
	enum class lcState
	{
		Disabled,
		Waiting, // For the end of the changes, for parts that are loading, or for the thread.
		Checking,
		Finished,
		TooLarge
	};

	// The function returns the model to check, or null.
	lcProblemChecker(std::function<const lcModel*()> GetModel, QObject* Parent);
	~lcProblemChecker();

	lcProblemChecker(const lcProblemChecker&) = delete;
	lcProblemChecker& operator=(const lcProblemChecker&) = delete;

	void SetEnabled(bool Enabled);

	// Must be called whenever the model could be different, doesn't take time if it isn't.
	void ModelChanged();

	// Also checks models that are too large to do it after each change.
	void CheckNow();

	lcState GetState() const
	{
		return mState;
	}

	// The last results. They are from before the last change until the state is Finished. Null if there are none.
	const lcProblemSet* GetProblems() const
	{
		return mProblems.get();
	}

	// The same, to keep them.
	std::shared_ptr<const lcProblemSet> GetSharedProblems() const
	{
		return mProblems;
	}

	void SetDelay(int Delay)
	{
		mDelay = Delay;
	}

	void SetMaxPartCount(double MaxPartCount)
	{
		mMaxPartCount = MaxPartCount;
	}

	// Number of checks that were started.
	int GetCheckCount() const
	{
		return mCheckCount;
	}

	// The time that the last check took on the thread of the window, in milliseconds.
	qint64 GetSnapshotTime() const
	{
		return mSnapshotTime;
	}

	// Can run on any thread. Returns null if the check was canceled.
	static std::shared_ptr<lcProblemSet> FindProblems(std::shared_ptr<const lcModelCheckSnapshot> Snapshot, std::shared_ptr<const std::atomic<bool>> Cancel);

	// Changes whenever anything is different in the model or its submodels.
	static quint64 GetRevision(const lcModel* Model);

	// Returns true if parts of the model are still loading.
	static bool IsLoading(const lcModel* Model);

signals:
	// The results or the state are different.
	void ProblemsChanged();

protected:
	void StartCheck();
	void CheckFinished();
	void CancelCheck();
	void SetState(lcState State);

	const std::function<const lcModel*()> mGetModel;
	lcState mState = lcState::Disabled;
	QTimer mTimer;
	int mDelay = 400;
	double mMaxPartCount = 500000.0; // Reading them takes about 35 ms on the thread of the window, see docs/large-models.md.
	bool mIgnoreLimit = false;
	int mCheckCount = 0;
	qint64 mSnapshotTime = 0;

	const lcModel* mSeenModel = nullptr; // Only to compare it.
	quint64 mSeenChange = 0;
	quint64 mRevision = 0; // What the state is about.

	QFutureWatcher<std::shared_ptr<const lcProblemSet>> mWatcher;
	std::shared_ptr<std::atomic<bool>> mCancel; // Null if no check is running, or if it was canceled.
	std::shared_ptr<const lcProblemSet> mProblems;
	lcModelCheckSnapshot::lcShapeCache mShapeCache;
};
