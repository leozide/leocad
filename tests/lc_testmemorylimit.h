#pragma once

#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
#include <sys/resource.h>
#include <unistd.h>
#endif

// Limits the memory of the process until it's deleted.
class lcTestMemoryLimit
{
public:
	explicit lcTestMemoryLimit(quint64 FreeSize)
	{
#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
		QFile File("/proc/self/statm");

		if (getrlimit(RLIMIT_AS, &mOldLimit) || !File.open(QIODevice::ReadOnly))
			return;

		// The memory that earlier tests used can be free but still belong to the process, so take it first.
		constexpr size_t BlockSize = 8 * 1024 * 1024;
		const quint64 UsedSize = File.readAll().split(' ').first().toULongLong() * static_cast<quint64>(sysconf(_SC_PAGESIZE));
		rlimit Limit = mOldLimit;

		mBlocks.reserve(100000);
		Limit.rlim_cur = UsedSize + BlockSize / 2;

		if (setrlimit(RLIMIT_AS, &Limit))
			return;

		for (const size_t Size : { BlockSize, BlockSize / 128 })
			while (void* Block = mBlocks.size() < mBlocks.capacity() ? malloc(Size) : nullptr)
				mBlocks.push_back(Block);

		Limit.rlim_cur = UsedSize + FreeSize;
		mValid = setrlimit(RLIMIT_AS, &Limit) == 0;
#else
		Q_UNUSED(FreeSize);
#endif
	}

	~lcTestMemoryLimit()
	{
#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
		if (mOldLimit.rlim_max)
			setrlimit(RLIMIT_AS, &mOldLimit);

		for (void* Block : mBlocks)
			free(Block);
#endif
	}

	lcTestMemoryLimit(const lcTestMemoryLimit&) = delete;
	lcTestMemoryLimit& operator=(const lcTestMemoryLimit&) = delete;

	bool IsValid() const
	{
		return mValid;
	}

protected:
	bool mValid = false;
#if defined(Q_OS_LINUX) && !defined(__SANITIZE_ADDRESS__)
	rlimit mOldLimit = {};
	std::vector<void*> mBlocks;
#endif
};
