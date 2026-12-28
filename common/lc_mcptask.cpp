#include "lc_global.h"
#include "lc_mcptask.h"
#include "lc_application.h"
#include "lc_model.h"
#include "lc_problemchecker.h"
#include "project.h"

lcMcpModelTask::lcMcpModelTask(const lcModel* Model, const QString& ToolName, lcMcpModelWork Work)
	: mModel(Model), mToolName(ToolName), mWork(std::move(Work)), mCancel(std::make_shared<std::atomic<bool>>(false))
{
	mReadTimer.setSingleShot(true);
	mChangeTimer.setSingleShot(true);

	connect(&mReadTimer, &QTimer::timeout, this, &lcMcpModelTask::ReadModel);
	connect(&mChangeTimer, &QTimer::timeout, this, &lcMcpModelTask::CheckModel);
	connect(&mWatcher, &QFutureWatcherBase::finished, this, &lcMcpModelTask::WorkFinished);

	const lcProjectNotifier* const Notifier = gApplication->GetProjectNotifier();

	connect(Notifier, &lcProjectNotifier::ModelChanged, this, &lcMcpModelTask::ModelChanged);

	connect(Notifier, &lcProjectNotifier::ModelsChanged, this, [this](const Project* CurrentProject)
	{
		const std::vector<std::unique_ptr<lcModel>>& Models = CurrentProject->GetModels();

		if (std::none_of(Models.begin(), Models.end(), [this](const std::unique_ptr<lcModel>& ProjectModel) { return ProjectModel.get() == mModel; }))
			Stop(QString::fromLatin1("The model was removed from the project before %1 was done.").arg(mToolName));
		else
			mChangeTimer.start(0);
	});

	connect(Notifier, &lcProjectNotifier::ProjectClosing, this, [this]()
	{
		Stop(QString::fromLatin1("The project was closed before %1 was done.").arg(mToolName));
	});
}

lcMcpModelTask::~lcMcpModelTask()
{
	Cancel();
}

QThreadPool* lcMcpModelTask::GetThreadPool()
{
	static QThreadPool* const Pool = new QThreadPool(QCoreApplication::instance());

	return Pool;
}

void lcMcpModelTask::Start()
{
	mReadTimer.start(0);
}

void lcMcpModelTask::Cancel()
{
	// The thread only uses what belongs to its function, so there is no need to wait for it.
	*mCancel = true;
	mReadTimer.stop();
	mChangeTimer.stop();
	mWatcher.disconnect(this);
}

lcMcpToolResult lcMcpModelTask::Run()
{
	mReadTimer.stop();

	return mWork.RunGuarded([this]()
	{
		mModel->WaitForAssets();
		mWork.Read(mCancel)();

		return mWork.GetResult();
	});
}

void lcMcpModelTask::ReadModel()
{
	constexpr int LoadingInterval = 20;

	// The other parts of LeoCAD can go on until everything is loaded.
	if (lcProblemChecker::IsLoading(mModel))
	{
		mReadTimer.start(LoadingInterval);
		return;
	}

	std::function<void()> Function;

	const lcMcpToolResult Result = mWork.RunGuarded([this, &Function]()
	{
		mModel->WaitForAssets();
		mRevision = lcProblemChecker::GetRevision(mModel);
		mChanged = false;
		Function = mWork.Read(mCancel);

		return lcMcpToolResult::Success(QString());
	});

	if (!Result.Ok)
	{
		Finish(Result);
		return;
	}

	mWatcher.setFuture(QtConcurrent::run(GetThreadPool(), [Function = std::move(Function)]()
	{
		try
		{
			Function();

			return true;
		}
		catch (const std::bad_alloc&)
		{
			return false;
		}
	}));
}

void lcMcpModelTask::WorkFinished()
{
	// The change could be the event before this one.
	if (mChangeTimer.isActive())
	{
		mChangeTimer.stop();
		CheckModel();

		if (mFinished)
			return;
	}

	Finish(mWatcher.result() ? mWork.RunGuarded(mWork.GetResult) : lcMcpToolResult::Error(QLatin1String("There is not enough memory for this.")));
}

void lcMcpModelTask::ModelChanged(const lcModel* Model, lcModelChange Change)
{
	if (Change != lcModelChange::Pieces)
		return;

	// The signal is sent in the middle of a change. It can also be a submodel of the model.
	mChanged |= mWork.AnyChange && Model == mModel;
	mChangeTimer.start(0);
}

void lcMcpModelTask::CheckModel()
{
	if (mRevision && (mChanged || lcProblemChecker::GetRevision(mModel) != mRevision))
		Stop(QString::fromLatin1("The model was changed in LeoCAD before %1 was done, so the result would be wrong. Nothing was changed by this tool, try again.").arg(mToolName));
}
