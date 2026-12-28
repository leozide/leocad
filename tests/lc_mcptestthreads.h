#pragma once

#include <QFuture>
#include <QSemaphore>
#include <QThreadPool>
#include <QtConcurrent>

// Keeps all threads of the pool busy, so that a tool that needs one takes as long as the test wants.
class lcMcpTestThreads
{
public:
	lcMcpTestThreads()
	{
		// The thread that waits for work to end would also count, so don't use more than one.
		mPreviousCount = QThreadPool::globalInstance()->maxThreadCount();
		QThreadPool::globalInstance()->waitForDone();
		QThreadPool::globalInstance()->setMaxThreadCount(1);

		mFuture = QtConcurrent::run([this]() { mRelease.acquire(); });
	}

	~lcMcpTestThreads()
	{
		Release();
		QThreadPool::globalInstance()->setMaxThreadCount(mPreviousCount);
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
