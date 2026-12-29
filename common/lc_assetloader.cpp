#include "lc_global.h"
#include "lc_assetloader.h"
#include "lc_colors.h"
#include "lc_file.h"
#include "lc_library.h"
#include "lc_mesh.h"
#include "lc_texture.h"
#include "lc_synth.h"
#include "piece.h"

constexpr QEvent::Type lcAssetLoaderCompletionEvent = static_cast<QEvent::Type>(QEvent::User + 1);

// Normal part flow: queue -> build and convert -> finalize sections -> settle textures -> publish -> notify.
// Workers own private build data. Publication and deferred notifications stay on the UI thread.
lcAssetLoader::lcAssetLoader(lcPiecesLibrary* Library)
	: mLibrary(Library)
{
	Q_ASSERT(QThread::currentThread() == Library->thread());

	mClock.start();
	mRetryTimer.setSingleShot(true);
	mRetryTimer.setTimerType(Qt::PreciseTimer);
	connect(&mRetryTimer, &QTimer::timeout, this, &lcAssetLoader::ProcessCompletions);
}

lcAssetLoader::~lcAssetLoader()
{
	Q_ASSERT(QThread::currentThread() == thread());

	Shutdown();
}

void lcAssetLoader::RequestPieceLoad(lcPieceData* PieceData, lcLoadPriority LoadPriority)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (mStopping)
		return;

	const auto Existing = mPieceRequests.find(PieceData);

	if (Existing != mPieceRequests.end())
	{
		if (Existing->second->LoadPriority < LoadPriority)
		{
			PromotePiecePriority(Existing->second, LoadPriority);
			DispatchJobs();
		}

		return;
	}

	std::shared_ptr<PieceRequest> RequestedPiece = std::make_shared<PieceRequest>();

	RequestedPiece->PieceData = lcPieceDataRef(PieceData);
	RequestedPiece->Source = mLibrary->SnapshotPieceDataSource(PieceData);
	RequestedPiece->LoadPriority = LoadPriority;
	RequestedPiece->QueuedAt = mClock.elapsed();

	mPieceRequests.emplace(PieceData, RequestedPiece);

	if (!QueuePieceJob(RequestedPiece))
		DispatchJobs();

	emit mLibrary->AssetStatusChanged(PieceData);
}

void lcAssetLoader::PromotePiecePriority(const std::shared_ptr<PieceRequest>& RequestedPiece, lcLoadPriority LoadPriority)
{
	Q_ASSERT(QThread::currentThread() == thread());

	RequestedPiece->LoadPriority = std::max(RequestedPiece->LoadPriority, LoadPriority);

	if (!RequestedPiece->StagedMesh)
		return;

	for (const lcMeshLod& Lod : RequestedPiece->StagedMesh->mLods)
	{
		for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
		{
			const auto It = mTextureRequests.find(Lod.Sections[SectionIdx].Texture.Get());

			if (It != mTextureRequests.end())
				It->second->LoadPriority = std::max(It->second->LoadPriority, RequestedPiece->LoadPriority);
		}
	}
}

void lcAssetLoader::RequestSynthMesh(lcPiece* Piece, lcPieceData* PieceData, std::shared_ptr<const lcSynthInfo> SynthInfo, std::vector<lcPieceControlPoint> ControlPoints)
{
	Q_ASSERT(QThread::currentThread() == thread());

	CancelSynthMesh(Piece);

	if (!SynthInfo)
		return;

	std::shared_ptr<SynthRequest> RequestedSynth = std::make_shared<SynthRequest>();
	RequestedSynth->Piece = Piece;
	RequestedSynth->PieceData = PieceData;
	RequestedSynth->SynthInfo = std::move(SynthInfo);
	RequestedSynth->ControlPoints = std::move(ControlPoints);
	RequestedSynth->LoadPriority = lcLoadPriority::Normal;
	RequestedSynth->QueuedAt = mClock.elapsed();

	if (mStopping)
		return;

	mSynthRequests.emplace(Piece, RequestedSynth);

	DispatchJobs();
}

void lcAssetLoader::RequestTextureLoad(lcTexture* Texture, lcFileSource Source, lcLoadPriority LoadPriority)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (mStopping || Texture->IsReady() || Texture->mState == lcAssetState::Failed)
		return;

	const auto Existing = mTextureRequests.find(Texture);

	if (Existing != mTextureRequests.end())
	{
		if (Existing->second->LoadPriority < LoadPriority)
		{
			Existing->second->LoadPriority = LoadPriority;
			DispatchJobs();
		}

		return;
	}

	Texture->mState = lcAssetState::Loading;

	std::shared_ptr<TextureRequest> RequestedTexture = std::make_shared<TextureRequest>();

	RequestedTexture->Texture = lcTextureRef(Texture);
	RequestedTexture->Source = std::move(Source);
	RequestedTexture->LoadPriority = LoadPriority;
	RequestedTexture->QueuedAt = mClock.elapsed();

	mTextureRequests.emplace(Texture, RequestedTexture);

	DispatchJobs();
}

// Each ten seconds of waiting promotes one priority level.
qint64 lcAssetLoader::GetJobScore(const RequestBase& Request, qint64 Now)
{
	return qMin<qint64>(static_cast<qint64>(lcLoadPriority::Blocking), static_cast<qint64>(Request.LoadPriority) + qMax<qint64>(0, Now - Request.QueuedAt) / 10000);
}

void lcAssetLoader::StartWorkers()
{
	const int MaxWorkers = qMax(1, QThread::idealThreadCount() - 1);
	const int AdditionalWorkers = qMin(MaxWorkers - mActiveWorkers, static_cast<int>(mBuildQueue.size()));

	if (AdditionalWorkers > 0)
	{
		mFutures.erase(std::remove_if(mFutures.begin(), mFutures.end(), [](const QFuture<void>& Future)
		{
			return Future.isFinished();
		}), mFutures.end());
	}

	for (int Worker = 0; Worker < AdditionalWorkers; Worker++)
	{
		mActiveWorkers++;
		mFutures.emplace_back(QtConcurrent::run([this]() { RunWorker(); }));
	}
}

// Adds a new request to the end of the queue if its place is there, because DispatchJobs() looks at all requests. That takes too long when a project requests many parts.
bool lcAssetLoader::QueuePieceJob(const std::shared_ptr<PieceRequest>& RequestedPiece)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const qint64 Now = mClock.elapsed();
	QMutexLocker CompletionLock(&mCompletionMutex);

	if (mPaused || mStopping || (!mBuildQueue.empty() && GetJobScore(*GetJobRequest(mBuildQueue.back()), Now) < GetJobScore(*RequestedPiece, Now)))
		return false;

	Completion Job;

	Job.RequestedPiece = RequestedPiece;
	mBuildQueue.push_back(std::move(Job));
	RequestedPiece->State = RequestState::AwaitingCompletion;
	mOutstandingJobs++;

	StartWorkers();

	return true;
}

void lcAssetLoader::DispatchJobs()
{
	Q_ASSERT(QThread::currentThread() == thread());

	const qint64 Now = mClock.elapsed();

	const auto Score = [Now](const RequestBase* Request)
	{
		return GetJobScore(*Request, Now);
	};

	// Workers only take prepared jobs under this mutex; request state remains UI-owned.
	QMutexLocker CompletionLock(&mCompletionMutex);

	for (auto It = mBuildQueue.begin(); It != mBuildQueue.end();)
	{
		RequestBase* Request = GetJobRequest(*It);

		if (mStopping || Request->State == RequestState::Cancelled)
		{
			Request->State = RequestState::Cancelled;
			mCompletions.push_back(std::move(*It));
			It = mBuildQueue.erase(It);
		}
		else if (mPaused)
		{
			Request->State = RequestState::Queued;
			mOutstandingJobs--;
			It = mBuildQueue.erase(It);
		}
		else
			++It;
	}

	if (mPaused || mStopping)
		return;

	const auto PrepareRequests = [this](const auto& Requests, auto RequestMember)
	{
		for (const auto& [Key, Request] : Requests)
		{
			if (Request->State != RequestState::Queued)
				continue;

			Completion Job;
			Job.*RequestMember = Request;
			mBuildQueue.push_back(std::move(Job));
			Request->State = RequestState::AwaitingCompletion;
			mOutstandingJobs++;
		}
	};

	PrepareRequests(mPieceRequests, &Completion::RequestedPiece);
	PrepareRequests(mTextureRequests, &Completion::RequestedTexture);
	PrepareRequests(mSynthRequests, &Completion::RequestedSynth);

	const auto HigherPriority = [&Score](const Completion& Left, const Completion& Right)
	{
		const RequestBase* LeftRequest = GetJobRequest(Left);
		const RequestBase* RightRequest = GetJobRequest(Right);

		if (Score(LeftRequest) != Score(RightRequest))
			return Score(LeftRequest) > Score(RightRequest);

		if (LeftRequest->QueuedAt != RightRequest->QueuedAt)
			return LeftRequest->QueuedAt < RightRequest->QueuedAt;

		if (bool(Left.RequestedTexture) != bool(Right.RequestedTexture))
			return bool(Left.RequestedTexture);

		return bool(Left.RequestedSynth) && !Right.RequestedSynth;
	};

	if (!std::is_sorted(mBuildQueue.begin(), mBuildQueue.end(), HigherPriority))
		std::stable_sort(mBuildQueue.begin(), mBuildQueue.end(), HigherPriority);

	StartWorkers();
}

lcAssetLoader::RequestBase* lcAssetLoader::GetJobRequest(const Completion& Job)
{
	if (Job.RequestedPiece)
		return Job.RequestedPiece.get();

	if (Job.RequestedTexture)
		return Job.RequestedTexture.get();

	return Job.RequestedSynth.get();
}

void lcAssetLoader::RunWorker()
{
	for (;;)
	{
		Completion Completed;

		mCompletionMutex.lock();

		if (mBuildQueue.empty())
		{
			mActiveWorkers--;
			mCompletionMutex.unlock();
			return;
		}

		Completed = std::move(mBuildQueue.front());
		mBuildQueue.pop_front();
		mCompletionMutex.unlock();

		try
		{
			if (Completed.RequestedPiece)
				Completed.PieceResult = mLibrary->BuildPieceData(Completed.RequestedPiece->Source);
			else if (Completed.RequestedTexture)
				Completed.TextureResult = mLibrary->BuildTextureData(Completed.RequestedTexture->Source);
			else
				Completed.SynthMesh = Completed.RequestedSynth->SynthInfo->BuildMesh(Completed.RequestedSynth->ControlPoints, Completed.RequestedSynth->Cancelled);
		}
		catch (...)
		{
			// Empty mesh results already signal failure. Always hand the job back to the UI.
			if (Completed.RequestedTexture)
				Completed.TextureResult.Error = lcTextureLoadError::DecodeFailed;
		}

		mCompletionMutex.lock();
		mCompletions.push_back(std::move(Completed));
		mCompletionReady.wakeAll();
		mCompletionMutex.unlock();

		QCoreApplication::postEvent(this, new QEvent(lcAssetLoaderCompletionEvent));
	}
}

void lcAssetLoader::ProcessCompletions()
{
	// Bounded UI-thread publication also runs during scoped waits, without public callbacks.
	Q_ASSERT(QThread::currentThread() == thread());

	QElapsedTimer Timer;
	Timer.start();

	// Always process one result, even if a single upload/publication exceeds the budget.
	for (int Processed = 0; Processed == 0 || Timer.elapsed() < PublicationBudgetMs; Processed++)
	{
		Completion Completed;
		std::shared_ptr<TextureRequest> Retry;
		const qint64 Now = mClock.elapsed();

		for (const TextureRequestMap::value_type& Entry : mTextureRequests)
		{
			const std::shared_ptr<TextureRequest>& Candidate = Entry.second;

			if (Candidate->RetryAt && Candidate->RetryAt <= Now &&
				(!Retry || Candidate->LoadPriority > Retry->LoadPriority ||
					(Candidate->LoadPriority == Retry->LoadPriority && Candidate->RetryAt < Retry->RetryAt)))
				Retry = Candidate;
		}

		const auto PriorityOf = [](const Completion& Item)
		{
			if (Item.RequestedPiece)
				return Item.RequestedPiece->LoadPriority;

			return Item.RequestedTexture ? Item.RequestedTexture->LoadPriority : Item.RequestedSynth->LoadPriority;
		};

		{
			QMutexLocker CompletionLock(&mCompletionMutex);

			// Looking at all of them each time takes too long if there are many.
			constexpr size_t MaxCandidates = 1000;
			const auto CandidatesEnd = mCompletions.begin() + std::min(mCompletions.size(), MaxCandidates);
			const auto Best = std::max_element(mCompletions.begin(), CandidatesEnd, [&PriorityOf](const Completion& Left, const Completion& Right)
			{
				return PriorityOf(Left) < PriorityOf(Right);
			});

			if (Retry && (Best == CandidatesEnd || Retry->LoadPriority >= PriorityOf(*Best)))
				Retry->RetryAt = 0;
			else
			{
				Retry.reset();

				if (Best == CandidatesEnd)
					break;

				Completed = std::move(*Best);
				mCompletions.erase(Best);
			}
		}

		if (Retry)
		{
			UploadTextureRequest(Retry);

			continue;
		}

		// The result is consumed; texture dependencies and retries are no longer outstanding jobs.
		mOutstandingJobs--;

		if (Completed.RequestedTexture)
			ProcessTextureCompletion(Completed);
		else if (Completed.RequestedSynth)
			ProcessSynthCompletion(Completed);
		else
			ProcessPieceCompletion(Completed);
	}

	DispatchJobs();

	// Recheck the deadline after every wakeup, including an early timer firing.
	const int RetryDelay = NextRetryDelay();

	if (RetryDelay < 0)
		mRetryTimer.stop();
	else if (RetryDelay > 0 && (!mRetryTimer.isActive() || mRetryTimer.remainingTime() > RetryDelay))
		mRetryTimer.start(RetryDelay);

	mCompletionMutex.lock();
	const bool NeedsPump = !mCompletions.empty() || RetryDelay == 0;
	mCompletionMutex.unlock();

	if (NeedsPump)
		QCoreApplication::postEvent(this, new QEvent(lcAssetLoaderCompletionEvent));
}

void lcAssetLoader::ProcessPieceCompletion(Completion& Completed)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const std::shared_ptr<PieceRequest>& RequestedPiece = Completed.RequestedPiece;
	lcPieceData* PieceData = RequestedPiece->PieceData.Get();
	const auto It = mPieceRequests.find(PieceData);
	const bool Current = It != mPieceRequests.end() && It->second == RequestedPiece;
	const bool Stale = mStopping || !Current;
	RequestedPiece->State = Stale ? RequestState::Cancelled : RequestState::AwaitingPublication;

	const bool HasConsumer = RequestedPiece->PieceData.HasOtherReferences();

	if (Stale || !HasConsumer)
	{
		if (Current)
		{
			mPieceRequests.erase(It);
			mLibrary->PieceDataLoadCancelled(PieceData);
		}

		RequestedPiece->State = RequestState::Cancelled;

		RequestedPiece->PieceData.Reset();

		return;
	}

	RequestedPiece->Error = Completed.PieceResult.Error;
	RequestedPiece->EmptyGeometry = Completed.PieceResult.EmptyGeometry;
	RequestedPiece->Connections = std::move(Completed.PieceResult.Connections);

	if (RequestedPiece->Error.isEmpty() && Completed.PieceResult.Mesh)
	{
		RequestedPiece->StagedMesh = std::move(Completed.PieceResult.Mesh);

		RequestedPiece->StagedMesh->FinalizeSections();

		RequestedPiece->SaveCache = !Completed.PieceResult.FromCache && RequestedPiece->Source.UnavailableTextures.empty();
	}

	// A private mesh cannot be published until all its declared textures settle.
	if (RequestedPiece->StagedMesh)
	{
		const bool Ready = ResolveAndQueueMeshTextures(*RequestedPiece->StagedMesh, RequestedPiece->Source,
			RequestedPiece->LoadPriority, RequestedPiece->Error);

		if (RequestedPiece->Error.isEmpty() && !Ready)
			return;
	}

	CompletePieceRequest(RequestedPiece);
}

void lcAssetLoader::ProcessSynthCompletion(Completion& Completed)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const std::shared_ptr<SynthRequest>& RequestedSynth = Completed.RequestedSynth;
	const SynthRequestMap::iterator It = mSynthRequests.find(RequestedSynth->Piece);
	const bool Stale = mStopping || RequestedSynth->Cancelled.load(std::memory_order_relaxed) ||
		It == mSynthRequests.end() || It->second != RequestedSynth;
	if (Stale && It != mSynthRequests.end() && It->second == RequestedSynth)
		mSynthRequests.erase(It);
	RequestedSynth->State = Stale ? RequestState::Cancelled : RequestState::AwaitingPublication;

	if (Stale)
		return;

	if (!Completed.SynthMesh)
	{
		CompleteSynthRequest(RequestedSynth);
		return;
	}

	RequestedSynth->StagedMesh = std::move(Completed.SynthMesh);
	RequestedSynth->StagedMesh->FinalizeSections();

	const bool Ready = ResolveAndQueueMeshTextures(*RequestedSynth->StagedMesh, lcPieceSourceSnapshot(),
		RequestedSynth->LoadPriority, RequestedSynth->Error);

	if (!RequestedSynth->Error.isEmpty() || Ready)
		CompleteSynthRequest(RequestedSynth);
}

void lcAssetLoader::ProcessTextureCompletion(Completion& Completed)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const std::shared_ptr<TextureRequest>& RequestedTexture = Completed.RequestedTexture;
	lcTexture* Texture = RequestedTexture->Texture.Get();
	const auto It = mTextureRequests.find(Texture);
	const bool Stale = mStopping || It == mTextureRequests.end() || It->second != RequestedTexture ||
		!RequestedTexture->Texture.HasOtherReferences();
	if (Stale && It != mTextureRequests.end() && It->second == RequestedTexture)
		mTextureRequests.erase(It);
	RequestedTexture->State = Stale ? RequestState::Cancelled : RequestState::AwaitingPublication;

	if (Stale)
	{
		RequestedTexture->Texture.Reset();
		return;
	}

	mLibrary->PublishTexture(Texture, std::move(Completed.TextureResult));

	if (Texture->NeedsUpload())
		UploadTextureRequest(RequestedTexture);
	else
		CompleteTextureRequest(RequestedTexture);
}

bool lcAssetLoader::ResolveAndQueueMeshTextures(lcMesh& Mesh, const lcPieceSourceSnapshot& Source, lcLoadPriority LoadPriority, QString& Error)
{
	Q_ASSERT(QThread::currentThread() == thread());

	for (lcMeshLod& Lod : Mesh.mLods)
		for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
		{
			lcMeshSection& Section = Lod.Sections[SectionIdx];

			if (Section.TextureName.isEmpty())
				continue;

			lcFileSource TextureSource;
			Section.Texture = mLibrary->AcquireTexture(Section.TextureName.toLatin1().constData(), Source.TextureSearchDirectories, Source.EmbeddedData.Get(), TextureSource);

			if (Section.Texture && !Section.Texture->IsReady() && Section.Texture->mState != lcAssetState::Failed)
				RequestTextureLoad(Section.Texture.Get(), std::move(TextureSource), LoadPriority);
		}

	return MeshTexturesSettled(Mesh, Error);
}

bool lcAssetLoader::MeshTexturesSettled(const lcMesh& Mesh, QString& Error)
{
	bool Ready = true;

	for (const lcMeshLod& Lod : Mesh.mLods)
		for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
		{
			const lcMeshSection& Section = Lod.Sections[SectionIdx];
			lcTexture* Texture = Section.Texture.Get();

			if (!Texture)
			{
				if (!Section.TextureName.isEmpty())
					Error = tr("Missing texture '%1'.").arg(Section.TextureName);
			}
			else if (Texture->mState == lcAssetState::Failed)
				Error = Texture->GetLoadError();
			else if (!Texture->IsReady())
				Ready = false;
		}

	return Ready;
}

void lcAssetLoader::UploadTextureRequest(const std::shared_ptr<TextureRequest>& RequestedTexture)
{
	Q_ASSERT(QThread::currentThread() == thread());

	lcTexture* Texture = RequestedTexture->Texture.Get();

	RequestedTexture->UploadAttempts++;

	QOpenGLContext* PreviousContext = QOpenGLContext::currentContext();
	QSurface* PreviousSurface = PreviousContext ? PreviousContext->surface() : nullptr;

	if (lcContext* Context = lcContext::GetGlobalOffscreenContext())
	{
		Context->MakeCurrent();

		if (QOpenGLContext::currentContext() == Context->GetGLContext())
			Texture->Upload(Context);
		else
		{
			Texture->SetFailed(lcTextureLoadError::ContextActivationFailed, QString());
		}
	}
	else
	{
		Texture->SetFailed(lcTextureLoadError::ContextUnavailable, QString());
	}

	if (PreviousContext && PreviousSurface)
		PreviousContext->makeCurrent(PreviousSurface);
	else if (QOpenGLContext::currentContext())
		QOpenGLContext::currentContext()->doneCurrent();

	constexpr int MaxUploadAttempts = 3;

	if (!Texture->IsReady() && RequestedTexture->UploadAttempts < MaxUploadAttempts)
	{
		// Only the loader may retry. Keep dependent parts awaiting this texture.
		Texture->mState = lcAssetState::Loading;

		const int Delay = RequestedTexture->UploadAttempts == 1 ? 50 : 200;

		RequestedTexture->RetryAt = mClock.elapsed() + Delay;

		return;
	}

	if (!Texture->IsReady())
	{
		lcTextureLoadError Error = Texture->mLoadFailure;

		if (Error == lcTextureLoadError::None)
			Error = lcTextureLoadError::UploadFailed;

		Texture->SetFailed(Error, Texture->mLoadFailureDetails);
		Texture->DiscardDecodedImage();
	}

	CompleteTextureRequest(RequestedTexture);
}

void lcAssetLoader::CompleteTextureRequest(const std::shared_ptr<TextureRequest>& RequestedTexture)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const auto It = mTextureRequests.find(RequestedTexture->Texture.Get());
	if (It != mTextureRequests.end() && It->second == RequestedTexture)
		mTextureRequests.erase(It);
	RequestedTexture->State = RequestedTexture->Texture->IsReady() ? RequestState::Succeeded : RequestState::Failed;

	RequestedTexture->Texture.Reset();

	FinishPiecesWithSettledTextures();
	FinishSynthsWithSettledTextures();
}

void lcAssetLoader::FinishPiecesWithSettledTextures()
{
	Q_ASSERT(QThread::currentThread() == thread());

	std::vector<std::shared_ptr<PieceRequest>> Waiting;

	for (const PieceRequestMap::value_type& Entry : mPieceRequests)
		if (Entry.second->StagedMesh)
			Waiting.push_back(Entry.second);

	for (const std::shared_ptr<PieceRequest>& RequestedPiece : Waiting)
	{
		const bool Ready = MeshTexturesSettled(*RequestedPiece->StagedMesh, RequestedPiece->Error);

		if (!RequestedPiece->Error.isEmpty() || Ready)
			CompletePieceRequest(RequestedPiece);
	}
}

void lcAssetLoader::FinishSynthsWithSettledTextures()
{
	Q_ASSERT(QThread::currentThread() == thread());

	std::vector<std::shared_ptr<SynthRequest>> Waiting;

	for (const SynthRequestMap::value_type& Entry : mSynthRequests)
		if (Entry.second->StagedMesh)
			Waiting.push_back(Entry.second);

	for (const std::shared_ptr<SynthRequest>& RequestedSynth : Waiting)
	{
		const SynthRequestMap::iterator It = mSynthRequests.find(RequestedSynth->Piece);
		const bool Current = It != mSynthRequests.end() && It->second == RequestedSynth;

		if (!Current)
			continue;

		const bool Ready = MeshTexturesSettled(*RequestedSynth->StagedMesh, RequestedSynth->Error);

		if (!RequestedSynth->Error.isEmpty() || Ready)
			CompleteSynthRequest(RequestedSynth);
	}
}

bool lcAssetLoader::RetryPieceWithTextureFallback(const std::shared_ptr<PieceRequest>& RequestedPiece)
{
	if (mStopping || mLibrary->ShouldCancelLoading() || RequestedPiece->Error.isEmpty() || !RequestedPiece->StagedMesh)
		return false;

	bool Retry = false;

	for (const lcMeshLod& Lod : RequestedPiece->StagedMesh->mLods)
		for (int Index = 0; Index < Lod.NumSections; Index++)
		{
			const lcMeshSection& Section = Lod.Sections[Index];

			if (!Section.TextureName.isEmpty() && (!Section.Texture || Section.Texture->mState == lcAssetState::Failed))
				Retry |= RequestedPiece->Source.UnavailableTextures.insert(Section.TextureName.toLatin1().constData()).second;
		}

	if (!Retry)
		return false;

	qWarning().noquote() << tr("Retrying '%1' with TEXMAP fallback: %2").arg(RequestedPiece->Source.FileName, RequestedPiece->Error);

	RequestedPiece->StagedMesh.reset();
	RequestedPiece->Connections = lcConnections();
	RequestedPiece->Error.clear();
	RequestedPiece->SaveCache = false;
	RequestedPiece->State = RequestState::Queued;

	DispatchJobs();

	return true;
}

void lcAssetLoader::CompletePieceRequest(const std::shared_ptr<PieceRequest>& RequestedPiece)
{
	if (RetryPieceWithTextureFallback(RequestedPiece))
		return;

	Q_ASSERT(QThread::currentThread() == thread());

	lcPieceData* PieceData = RequestedPiece->PieceData.Get();
	QString& LoadError = RequestedPiece->Error;

	if (LoadError.isEmpty() && !RequestedPiece->StagedMesh && !RequestedPiece->EmptyGeometry)
		LoadError = tr("Could not load piece '%1'.").arg(RequestedPiece->Source.FileName);

	if (LoadError.isEmpty() && RequestedPiece->SaveCache && RequestedPiece->StagedMesh)
		mLibrary->SaveBuiltPieceDataCache(RequestedPiece->Source, *RequestedPiece->StagedMesh, RequestedPiece->Connections);

	const bool Loaded = mLibrary->PublishPieceDataMesh(PieceData, std::move(RequestedPiece->StagedMesh), std::move(RequestedPiece->Connections), LoadError);

	const auto It = mPieceRequests.find(PieceData);
	if (It != mPieceRequests.end() && It->second == RequestedPiece)
		mPieceRequests.erase(It);
	RequestedPiece->State = Loaded ? RequestState::Succeeded : RequestState::Failed;

	mPieceNotifications.push_back(RequestedPiece);

	QCoreApplication::postEvent(this, new QEvent(lcAssetLoaderCompletionEvent));
}

void lcAssetLoader::CompleteSynthRequest(const std::shared_ptr<SynthRequest>& RequestedSynth)
{
	Q_ASSERT(QThread::currentThread() == thread());

	lcPiece* Piece = RequestedSynth->Piece;
	lcPieceData* PieceData = RequestedSynth->PieceData;
	const bool Loaded = mLibrary->PublishSynthMesh(Piece, std::move(RequestedSynth->StagedMesh), RequestedSynth->Error);

	const SynthRequestMap::iterator It = mSynthRequests.find(Piece);

	if (It != mSynthRequests.end() && It->second == RequestedSynth)
		mSynthRequests.erase(It);

	RequestedSynth->State = Loaded ? RequestState::Succeeded : RequestState::Failed;

	mSynthNotifications.push_back({ RequestedSynth, lcPieceDataRef(PieceData) });

	QCoreApplication::postEvent(this, new QEvent(lcAssetLoaderCompletionEvent));
}

void lcAssetLoader::DispatchNotifications()
{
	// Event-handler delivery avoids reentering consumers inside a synchronous readiness wait.
	Q_ASSERT(QThread::currentThread() == thread());

	QElapsedTimer Timer;
	Timer.start();

	for (int Delivered = 0; !mPieceNotifications.empty() && (Delivered == 0 || Timer.elapsed() < PublicationBudgetMs); Delivered++)
	{
		const std::shared_ptr<PieceRequest> RequestedPiece = std::move(mPieceNotifications.front());

		mPieceNotifications.pop_front();

		lcPieceData* PieceData = RequestedPiece->PieceData.Get();

		if (RequestedPiece->State == RequestState::Cancelled || !RequestedPiece->PieceData.HasOtherReferences())
		{
			RequestedPiece->PieceData.Reset();

			continue;
		}

		QPointer<lcAssetLoader> LoaderGuard(this);
		QPointer<lcPiecesLibrary> LibraryGuard(mLibrary);

		if (RequestedPiece->State == RequestState::Succeeded)
			emit mLibrary->PartLoaded(PieceData);
		else
			emit mLibrary->PartLoadFailed(PieceData, RequestedPiece->Error);

		if (!LoaderGuard || !LibraryGuard)
		{
			// Library teardown can delete the definition while delivering this callback.
			RequestedPiece->PieceData.Release();
			return;
		}

		RequestedPiece->PieceData.Reset();
	}

	for (int Delivered = 0; !mSynthNotifications.empty() && (Delivered == 0 || Timer.elapsed() < PublicationBudgetMs); Delivered++)
	{
		SynthNotification Notification = std::move(mSynthNotifications.front());

		mSynthNotifications.pop_front();

		if (!Notification.RequestedSynth->Cancelled.load(std::memory_order_relaxed) && Notification.PieceData.HasOtherReferences())
		{
			QPointer<lcAssetLoader> LoaderGuard(this);
			QPointer<lcPiecesLibrary> LibraryGuard(mLibrary);

			emit mLibrary->GeneratedMeshSettled(Notification.RequestedSynth->Piece);

			if (!LoaderGuard || !LibraryGuard)
			{
				// Library teardown can delete the definition while delivering this callback.
				Notification.PieceData.Release();
				return;
			}
		}
	}

	if (!mPieceNotifications.empty() || !mSynthNotifications.empty())
		QCoreApplication::postEvent(this, new QEvent(lcAssetLoaderCompletionEvent));
}

bool lcAssetLoader::event(QEvent* Event)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (Event->type() == lcAssetLoaderCompletionEvent)
	{
		ProcessCompletions();
		DispatchNotifications();

		return true;
	}

	return QObject::event(Event);
}

int lcAssetLoader::NextRetryDelay() const
{
	qint64 EarliestRetry = -1;

	for (const TextureRequestMap::value_type& Entry : mTextureRequests)
	{
		const qint64 RetryAt = Entry.second->RetryAt;

		if (RetryAt && (EarliestRetry == -1 || RetryAt < EarliestRetry))
			EarliestRetry = RetryAt;
	}

	if (EarliestRetry == -1)
		return -1;

	return static_cast<int>(qMax<qint64>(0, EarliestRetry - mClock.elapsed()));
}

void lcAssetLoader::WaitForCompletionOrRetry()
{
	Q_ASSERT(QThread::currentThread() == thread());

	const int Delay = NextRetryDelay();

	// Check and wait under the handoff mutex so a worker wakeup cannot be lost.
	QMutexLocker CompletionLock(&mCompletionMutex);

	if (!mCompletions.empty())
		return;

	if (Delay < 0)
		mCompletionReady.wait(&mCompletionMutex);
	else if (Delay > 0)
		mCompletionReady.wait(&mCompletionMutex, static_cast<unsigned long>(Delay));
}

bool lcAssetLoader::WaitForPieces(const std::vector<lcPieceData*>& Pieces)
{
	Q_ASSERT(QThread::currentThread() == thread());

	std::vector<lcPieceData*> Required = Pieces;
	std::sort(Required.begin(), Required.end());

	Required.erase(std::unique(Required.begin(), Required.end()), Required.end());

	std::vector<std::shared_ptr<PieceRequest>> Requests;

	for (lcPieceData* PieceData : Required)
	{
		const auto It = mPieceRequests.find(PieceData);

		if (It == mPieceRequests.end())
			continue;

		PromotePiecePriority(It->second, lcLoadPriority::Blocking);
		Requests.push_back(It->second);
	}

	DispatchJobs();

	QOpenGLContext* const PreviousContext = QOpenGLContext::currentContext();
	QSurface* const PreviousSurface = PreviousContext ? PreviousContext->surface() : nullptr;

	bool Ready = true;

	for (const std::shared_ptr<PieceRequest>& RequestedPiece : Requests)
	{
		for (;;)
		{
			ProcessCompletions();

			if (mStopping || RequestedPiece->IsFinished())
				break;

			WaitForCompletionOrRetry();
		}

		Ready = RequestedPiece->State == RequestState::Succeeded && Ready;
	}

	if (PreviousContext && PreviousSurface && (QOpenGLContext::currentContext() != PreviousContext || PreviousContext->surface() != PreviousSurface))
		PreviousContext->makeCurrent(PreviousSurface);

	return Ready;
}

bool lcAssetLoader::WaitForSynthMeshes(const std::vector<lcPiece*>& Pieces)
{
	Q_ASSERT(QThread::currentThread() == thread());

	std::vector<std::shared_ptr<SynthRequest>> Required;

	for (lcPiece* Piece : Pieces)
	{
		const SynthRequestMap::iterator It = mSynthRequests.find(Piece);

		if (It == mSynthRequests.end())
			continue;

		const std::shared_ptr<SynthRequest>& RequestedSynth = It->second;
		RequestedSynth->LoadPriority = lcLoadPriority::Blocking;
		Required.push_back(RequestedSynth);

		if (RequestedSynth->StagedMesh)
			for (const lcMeshLod& Lod : RequestedSynth->StagedMesh->mLods)
				for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
				{
					const TextureRequestMap::iterator TextureIt = mTextureRequests.find(Lod.Sections[SectionIdx].Texture.Get());

					if (TextureIt != mTextureRequests.end())
						TextureIt->second->LoadPriority = lcLoadPriority::Blocking;
				}
	}

	DispatchJobs();

	QOpenGLContext* const PreviousContext = QOpenGLContext::currentContext();
	QSurface* const PreviousSurface = PreviousContext ? PreviousContext->surface() : nullptr;

	bool Ready = true;

	for (const std::shared_ptr<SynthRequest>& RequestedSynth : Required)
	{
		for (;;)
		{
			ProcessCompletions();

			if (mStopping || RequestedSynth->IsFinished())
				break;

			WaitForCompletionOrRetry();
		}

		Ready = RequestedSynth->State == RequestState::Succeeded && Ready;
	}

	if (PreviousContext && PreviousSurface && (QOpenGLContext::currentContext() != PreviousContext || PreviousContext->surface() != PreviousSurface))
		PreviousContext->makeCurrent(PreviousSurface);

	return Ready;
}

bool lcAssetLoader::WaitForTexture(lcTexture* Texture, lcFileSource Source)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (Texture->IsReady())
		return true;

	RequestTextureLoad(Texture, std::move(Source), lcLoadPriority::Blocking);

	for (;;)
	{
		ProcessCompletions();

		if (Texture->IsReady() || Texture->mState == lcAssetState::Failed)
			break;

		if (mStopping || mTextureRequests.find(Texture) == mTextureRequests.end())
			break;

		WaitForCompletionOrRetry();
	}

	return Texture->IsReady();
}

void lcAssetLoader::WaitForAllWork()
{
	Q_ASSERT(QThread::currentThread() == thread());

	for (;;)
	{
		ProcessCompletions();

		if (!HasPendingWork())
			break;

		WaitForCompletionOrRetry();
	}

	for (QFuture<void>& Future : mFutures)
		Future.waitForFinished();

	mFutures.clear();
}

bool lcAssetLoader::HasPendingWork()
{
	Q_ASSERT(QThread::currentThread() == thread());

	return !mPieceRequests.empty() || !mTextureRequests.empty() || !mSynthRequests.empty() || mOutstandingJobs != 0;
}

void lcAssetLoader::InvalidatePieceLoad(lcPieceData* PieceData)
{
	Q_ASSERT(QThread::currentThread() == thread());

	for (const std::shared_ptr<PieceRequest>& Pending : mPieceNotifications)
		if (Pending->PieceData == PieceData)
			Pending->State = RequestState::Cancelled;

	const auto It = mPieceRequests.find(PieceData);

	if (It != mPieceRequests.end())
		DiscardPieceRequest(It->second);

	emit mLibrary->AssetStatusChanged(PieceData);
}

bool lcAssetLoader::RemovePreparedJob(RequestBase* Request)
{
	QMutexLocker CompletionLock(&mCompletionMutex);
	const auto Prepared = std::find_if(mBuildQueue.begin(), mBuildQueue.end(), [Request](const Completion& Job)
	{
		return GetJobRequest(Job) == Request;
	});

	if (Prepared == mBuildQueue.end())
		return false;

	mBuildQueue.erase(Prepared);
	mOutstandingJobs--;
	Request->State = RequestState::Queued;
	return true;
}

void lcAssetLoader::CancelPieceLoad(lcPieceData* PieceData)
{
	// Ordinary running builds finish privately; discard them if their last consumer is gone.
	Q_ASSERT(QThread::currentThread() == thread());

	const auto It = mPieceRequests.find(PieceData);

	if (It == mPieceRequests.end())
		return;

	if (It->second->State == RequestState::AwaitingCompletion && !RemovePreparedJob(It->second.get()))
		return;

	mLibrary->PieceDataLoadCancelled(PieceData);

	DiscardPieceRequest(It->second);
}

void lcAssetLoader::CancelSynthMesh(lcPiece* Piece)
{
	// Remove queued work immediately; running synth builds notice cancellation cooperatively.
	Q_ASSERT(QThread::currentThread() == thread());

	for (SynthNotification& Pending : mSynthNotifications)
		if (Pending.RequestedSynth->Piece == Piece)
			Pending.RequestedSynth->Cancelled.store(true, std::memory_order_relaxed);

	const SynthRequestMap::iterator It = mSynthRequests.find(Piece);

	if (It == mSynthRequests.end())
		return;

	const std::shared_ptr<SynthRequest> Removed = It->second;
	Removed->Cancelled.store(true, std::memory_order_relaxed);
	const bool HasOutstandingWork = Removed->State == RequestState::AwaitingCompletion;
	Removed->State = RequestState::Cancelled;
	mSynthRequests.erase(It);

	if (!HasOutstandingWork)
		Removed->StagedMesh.reset();
}

void lcAssetLoader::DiscardPieceRequest(std::shared_ptr<PieceRequest> Request)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const bool HasOutstandingWork = Request->State == RequestState::AwaitingCompletion;

	Request->State = RequestState::Cancelled;
	mPieceRequests.erase(Request->PieceData.Get());

	// Running builds retain their hold until their stale completion arrives.
	if (!HasOutstandingWork)
	{
		Request->StagedMesh.reset();
		Request->Connections = lcConnections();
		Request->PieceData.Reset();
	}
}

void lcAssetLoader::CancelTextureLoad(lcTexture* Texture)
{
	Q_ASSERT(QThread::currentThread() == thread());

	const auto It = mTextureRequests.find(Texture);

	if (It == mTextureRequests.end())
		return;

	if (It->second->State == RequestState::AwaitingCompletion && !RemovePreparedJob(It->second.get()))
		return;

	const std::shared_ptr<TextureRequest> Request = std::move(It->second);
	mTextureRequests.erase(It);
	Request->State = RequestState::Cancelled;
	Texture->DiscardDecodedImage();
	Request->Texture.Reset();
}

void lcAssetLoader::PauseQueuedWork()
{
	Q_ASSERT(QThread::currentThread() == thread());

	// Pending jobs stay queued until UI-thread dispatch resumes.
	mPaused = true;

	for (;;)
	{
		ProcessCompletions();

		if (mOutstandingJobs == 0)
			break;

		WaitForCompletionOrRetry();
	}

	// A mesh awaiting textures was built with the previous stud settings.
	// Rebuild it after the settings change instead of publishing stale geometry.
	for (const PieceRequestMap::value_type& Entry : mPieceRequests)
	{
		const std::shared_ptr<PieceRequest>& RequestedPiece = Entry.second;

		if (!RequestedPiece->StagedMesh)
			continue;

		RequestedPiece->StagedMesh.reset();
		RequestedPiece->Connections = lcConnections();
		RequestedPiece->State = RequestState::Queued;
	}

	// Pending generated meshes are restarted after the new stud style is installed.
	for (const SynthRequestMap::value_type& Entry : mSynthRequests)
	{
		const std::shared_ptr<SynthRequest>& RequestedSynth = Entry.second;

		if (!RequestedSynth->StagedMesh)
			continue;

		RequestedSynth->StagedMesh.reset();
		RequestedSynth->State = RequestState::Queued;
	}
}

void lcAssetLoader::ResumeQueuedWork()
{
	Q_ASSERT(QThread::currentThread() == thread());

	for (const PieceRequestMap::value_type& Entry : mPieceRequests)
		if (Entry.second->State == RequestState::Queued)
			Entry.second->Source = mLibrary->SnapshotPieceDataSource(Entry.second->PieceData.Get());

	mPaused = false;
	DispatchJobs();
}

void lcAssetLoader::Shutdown()
{
	// Shutdown/reload joins obsolete workers and releases holds without requiring GL success.
	Q_ASSERT(QThread::currentThread() == thread());

	const bool WasCancelled = mLibrary->mCancelLoading.exchange(true);
	mLibrary->mPrimitiveLoaded.wakeAll();

	std::deque<std::shared_ptr<PieceRequest>> Cancelled;
	std::deque<std::shared_ptr<TextureRequest>> CancelledTextures;

	mStopping = true;

	for (auto It = mPieceRequests.begin(); It != mPieceRequests.end();)
	{
		if (It->second->State == RequestState::AwaitingCompletion)
			++It;
		else
		{
			It->second->State = RequestState::Cancelled;
			mLibrary->PieceDataLoadCancelled(It->second->PieceData.Get());

			Cancelled.push_back(It->second);

			It = mPieceRequests.erase(It);
		}
	}

	for (auto It = mTextureRequests.begin(); It != mTextureRequests.end();)
	{
		if (It->second->State == RequestState::AwaitingCompletion)
			++It;
		else
		{
			It->second->State = RequestState::Cancelled;
			CancelledTextures.push_back(It->second);

			It = mTextureRequests.erase(It);
		}
	}

	for (SynthRequestMap::iterator It = mSynthRequests.begin(); It != mSynthRequests.end();)
	{
		if (It->second->State == RequestState::AwaitingCompletion)
		{
			It->second->Cancelled.store(true, std::memory_order_relaxed);
			++It;
		}
		else
		{
			It->second->State = RequestState::Cancelled;
			It = mSynthRequests.erase(It);
		}
	}

	for (const std::shared_ptr<PieceRequest>& RequestedPiece : Cancelled)
		RequestedPiece->PieceData.Reset();

	for (const std::shared_ptr<TextureRequest>& RequestedTexture : CancelledTextures)
		RequestedTexture->Texture.Reset();

	WaitForAllWork();

	while (!mPieceNotifications.empty())
	{
		const std::shared_ptr<PieceRequest> RequestedPiece = std::move(mPieceNotifications.front());

		mPieceNotifications.pop_front();

		RequestedPiece->PieceData.Reset();
	}

	while (!mSynthNotifications.empty())
		mSynthNotifications.pop_front();

	mLibrary->mCancelLoading.store(WasCancelled);
}
