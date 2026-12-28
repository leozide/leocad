#pragma once

#include <QFuture>
#include <QSemaphore>
#include <QThreadPool>
#include <QtConcurrent>
#include "lc_mcptask.h"

// Keeps all threads of the tools busy, so that a tool that needs one takes as long as the test wants.
class lcMcpTestThreads
{
public:
	lcMcpTestThreads()
	{
		// The thread that waits for work to end would also count, so don't use more than one.
		mPreviousCount = lcMcpModelTask::GetThreadPool()->maxThreadCount();
		lcMcpModelTask::GetThreadPool()->waitForDone();
		lcMcpModelTask::GetThreadPool()->setMaxThreadCount(1);

		mFuture = QtConcurrent::run(lcMcpModelTask::GetThreadPool(), [this]() { mRelease.acquire(); });
	}

	~lcMcpTestThreads()
	{
		Release();
		lcMcpModelTask::GetThreadPool()->setMaxThreadCount(mPreviousCount);
	}

	void Release()
	{
		if (!mReleased)
			mRelease.release();

		mReleased = true;
		mFuture.waitForFinished();
	}

protected:
	QSemaphore mRelease;
	QFuture<void> mFuture;
	int mPreviousCount;
	bool mReleased = false;
};
