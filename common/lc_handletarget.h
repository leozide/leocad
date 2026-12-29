#pragma once

// Borrowed handles keep a weak identity, never the native object itself.
// Only objects exposed to scripts need a token. The disabled build uses
// an empty base so even large models pay no per-piece storage cost.
class lcHandleTarget
{
protected:
	lcHandleTarget() = default;
	~lcHandleTarget() = default;
	lcHandleTarget(const lcHandleTarget&) = delete;
	lcHandleTarget& operator=(const lcHandleTarget&) = delete;

public:
#ifdef LC_ENABLE_PYTHON
	struct Lifetime {};

	std::weak_ptr<Lifetime> GetHandleLifetime()
	{
		if (!mLifetime)
			mLifetime = std::make_shared<Lifetime>();

		return mLifetime;
	}

	bool HasHandleLifetime() const { return bool(mLifetime); }
	void InvalidateHandles() { mLifetime.reset(); }

private:
	std::shared_ptr<Lifetime> mLifetime;
#else
	void InvalidateHandles() {}
#endif
};
