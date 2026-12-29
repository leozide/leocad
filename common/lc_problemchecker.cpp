#include "lc_global.h"
#include "lc_problemchecker.h"
#include "lc_model.h"
#include "lc_modelproxy.h"
#include "lc_piecedata.h"

constexpr size_t lcProblemMaxResults = 1000; // Of each type, in the list.
constexpr qint64 lcProblemMaxTime = 5 * 60 * 1000;

lcProblemChecker::lcProblemChecker(std::function<const lcModel*()> GetModel, QObject* Parent)
	: QObject(Parent), mGetModel(std::move(GetModel))
{
	mTimer.setSingleShot(true);

	connect(&mTimer, &QTimer::timeout, this, &lcProblemChecker::StartCheck);
	connect(&mWatcher, &QFutureWatcherBase::finished, this, &lcProblemChecker::CheckFinished);
}

lcProblemChecker::~lcProblemChecker()
{
	CancelCheck();
	mWatcher.waitForFinished();
}

void lcProblemChecker::SetState(lcState State)
{
	mState = State;

	emit ProblemsChanged();
}

void lcProblemChecker::SetEnabled(bool Enabled)
{
	if (Enabled == (mState != lcState::Disabled))
		return;

	mTimer.stop();
	CancelCheck();
	mProblems.reset();
	mShapeCache.Clear();
	mIgnoreLimit = false;
	mSeenModel = nullptr;
	mSeenChange = 0;

	SetState(Enabled ? lcState::Waiting : lcState::Disabled);
	ModelChanged();
}

quint64 lcProblemChecker::GetRevision(const lcModel* Model)
{
	lcModelProxy& Proxy = Model->GetProxy();

	Proxy.Update();

	return Proxy.GetRevision();
}

bool lcProblemChecker::IsLoading(const lcModel* Model)
{
	const std::vector<lcPieceDataRef> RequiredPieceData = Model->GetRequiredPieceData();

	return std::any_of(RequiredPieceData.begin(), RequiredPieceData.end(), [](const lcPieceDataRef& PieceData)
	{
		return PieceData->GetAssetState() == lcAssetState::Loading;
	});
}

void lcProblemChecker::ModelChanged()
{
	if (mState == lcState::Disabled)
		return;

	const lcModel* const Model = mGetModel();
	const quint64 Change = lcModelProxy::GetChangeCount();

	if (Model == mSeenModel && Change == mSeenChange)
		return;

	// Changes of other models, or parts that were loaded for something else.
	const bool SameModel = Model && Model == mSeenModel;

	mSeenModel = Model;
	mSeenChange = Change;

	if (SameModel && mState != lcState::Waiting && GetRevision(Model) == mRevision)
		return;

	CancelCheck();
	mTimer.stop();
	mIgnoreLimit = false;

	// The ids of the last results still find most of the same parts after a change.
	if (!SameModel)
		mProblems.reset();

	if (Model)
		mTimer.start(mDelay);

	SetState(lcState::Waiting);
}

void lcProblemChecker::CheckNow()
{
	if (mState == lcState::Disabled || mState == lcState::Checking || !mGetModel())
		return;

	mIgnoreLimit = true;
	mTimer.start(0);
	SetState(lcState::Waiting);
}

void lcProblemChecker::CancelCheck()
{
	if (mCancel)
		*mCancel = true;

	mCancel.reset();
}

void lcProblemChecker::StartCheck()
{
	const lcModel* const Model = mGetModel();

	if (mState == lcState::Disabled || !Model)
		return;

	// CheckFinished() starts the next check.
	if (mWatcher.isRunning())
		return;

	// Pieces move with the mouse, and parts that are still loading are not in the way of others yet.
	if (QGuiApplication::mouseButtons() != Qt::NoButton || IsLoading(Model))
	{
		mTimer.start(mDelay);
		return;
	}

	mRevision = GetRevision(Model);

	// Undone, or only something changed that the check doesn't look at.
	if (mProblems && mProblems->Model == Model && mProblems->Revision == mRevision && mProblems->IsComplete)
	{
		SetState(lcState::Finished);
		return;
	}

	const double MaxPartCount = mIgnoreLimit ? lcModelCheck::MaxParts : mMaxPartCount;

	if (lcModelCheckSnapshot::CountParts(Model) > MaxPartCount)
	{
		mProblems.reset();
		SetState(lcState::TooLarge);
		return;
	}

	std::shared_ptr<lcModelCheckSnapshot> Snapshot = std::make_shared<lcModelCheckSnapshot>(Model, &mShapeCache, lcProblemMaxTime);
	const quint64 Revision = mRevision;

	mSnapshotTime = Snapshot->GetTime();
	mCheckCount++;
	mCancel = std::make_shared<std::atomic<bool>>(false);

	mWatcher.setFuture(QtConcurrent::run([Snapshot = std::move(Snapshot), Cancel = mCancel, Model, Revision]() mutable -> std::shared_ptr<const lcProblemSet>
	{
		const std::shared_ptr<lcProblemSet> Problems = FindProblems(std::move(Snapshot), Cancel);

		if (Problems)
		{
			Problems->Model = Model;
			Problems->Revision = Revision;
		}

		return Problems;
	}));

	SetState(lcState::Checking);
}

void lcProblemChecker::CheckFinished()
{
	// The timer can already be over if the check was canceled.
	if (mState != lcState::Checking)
	{
		if (mState == lcState::Waiting && !mTimer.isActive())
			mTimer.start(0);

		return;
	}

	mCancel.reset();
	mProblems = mWatcher.result();

	SetState(lcState::Finished);
}

std::shared_ptr<lcProblemSet> lcProblemChecker::FindProblems(std::shared_ptr<const lcModelCheckSnapshot> Snapshot, std::shared_ptr<const std::atomic<bool>> Cancel)
{
	const lcModelCheck Check(std::move(Snapshot), lcModelCheckOptions{ lcProblemMaxResults, std::nullopt, lcProblemMaxTime, Cancel, true });

	if (Cancel && *Cancel)
		return nullptr;

	std::shared_ptr<lcProblemSet> Problems = std::make_shared<lcProblemSet>();

	Problems->PartCount = Check.GetPartCount();
	Problems->OverlapCount = Check.GetOverlapCount();
	Problems->LooseCount = Check.GetHoldCount(lcModelCheck::lcHold::Loose);
	Problems->UncheckedCount = Check.GetHoldCount(lcModelCheck::lcHold::UncheckedStud) + Check.GetHoldCount(lcModelCheck::lcHold::UncheckedTouch);
	Problems->PartsWithoutData = Check.GetPartsWithoutData();
	Problems->HasMoreOverlaps = Check.GetCrowdedCount() != 0;
	Problems->IsComplete = !Check.IsStopped();

	for (const lcModelCheck::lcOverlap& Overlap : Check.GetOverlaps())
		Problems->Problems.push_back(lcProblem{ lcProblemType::Overlap, { Check.GetPath(Overlap.First), Check.GetPath(Overlap.Second) }, 2, true });

	for (const lcModelCheck::lcLooseGroup& Group : Check.GetLooseGroups())
	{
		lcProblem Problem{ lcProblemType::Loose, {}, Group.PartCount, Group.TouchesOthers };

		for (uint32_t Part : Group.Parts)
			Problem.Parts.push_back(Check.GetPath(Part));

		Problems->Problems.push_back(std::move(Problem));
	}

	for (size_t Part = 0; Part < Check.GetPartCount(); Part++)
	{
		const lcPartProblems PartProblems = Check.GetProblems(static_cast<uint32_t>(Part));

		if (!(PartProblems & (lcPartProblem::Overlap | lcPartProblem::Loose)))
			continue;

		const std::vector<lcObjectId> Path = Check.GetPath(static_cast<uint32_t>(Part));
		lcProblemNode* Node = &Problems->Root;

		for (size_t Index = 0; Index + 1 < Path.size(); Index++)
		{
			std::unique_ptr<lcProblemNode>& Child = Node->Submodels[Path[Index]];

			if (!Child)
				Child = std::make_unique<lcProblemNode>();

			Node = Child.get();
		}

		Node->Parts.emplace(Path.back(), PartProblems);
	}

	return Problems;
}
