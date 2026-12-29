#include "lc_global.h"
#include "lc_scenelimiter.h"
#include "lc_renderoptions.h"
#include "lc_scene.h"

// A small file can have submodels with millions of pieces, also all of them in the same place, where none of them hides the others from the renderer. The costs are
// measured with software OpenGL, where a small piece needs about 30 us, the same as one that covers 5,000 pixels.
constexpr double LC_SCENE_MAX_COST = 200000.0;
constexpr double LC_SCENE_MAX_COST_PIXELS = 16.0;        // Larger images can have one more for each of these pixels.
constexpr double LC_SCENE_MAX_SNAPSHOT_COST = 1500000.0; // For snapshots with all details, about a minute.
constexpr double LC_SCENE_MAX_EXACT_COST = 20000000.0;   // For other images with all details. The lists need more than 2 GB then.
constexpr double LC_SCENE_COST_SECONDS = 0.00003;
constexpr double LC_SCENE_COST_PIXELS = 5000.0;
constexpr double LC_SCENE_COST_VERTICES = 700.0;
constexpr int LC_SCENE_FREE_VERTICES = 1000;             // Most parts have less.
constexpr double LC_SCENE_PROXY_COST = 0.1;
constexpr double LC_SCENE_COPY_COST = 0.1;               // To find out that something is a copy.
constexpr int LC_SCENE_MAX_TRANSLUCENT_COPIES = 16;      // More of them behind each other look the same.

// Copies that are so close that they can't be told apart, for the largest distance between the same corners of their boxes.
constexpr float LC_SCENE_COPY_PIXELS = 0.5f;

// The last level only looks at so many pieces and submodels, which takes about a second.
constexpr int LC_SCENE_MAX_VISITS = 2000000;
constexpr int LC_SCENE_SIZE_RANKS = 60; // Two for each time that something is twice as large, from less than a pixel to more than the screen.
constexpr int LC_SCENE_PLACE_RANKS = 3;

struct lcSceneLimitLevel
{
	float CopyPixels;  // Copies aren't drawn again if they are closer to each other than this.
	float ProxyPixels; // Largest cells of the simplified geometry, 0 for the normal size.
};

static constexpr lcSceneLimitLevel gLimitLevels[] =
{
	{ 0.0f, 0.0f },
	{ 0.0f, 0.0f },
	{ LC_SCENE_COPY_PIXELS, 6.0f },
	{ LC_SCENE_COPY_PIXELS, 24.0f },
	{ LC_SCENE_COPY_PIXELS, 1000000.0f },
	{ LC_SCENE_COPY_PIXELS, 1000000.0f }
};

constexpr int LC_SCENE_LAST_LEVEL = static_cast<int>(std::size(gLimitLevels)) - 1;

double lcSceneLimiter::mTestMaxCost = 0.0;
double lcSceneLimiter::mTestMaxExactCost = 0.0;

void lcSceneLimiter::Reset()
{
	mLimit = lcSceneLimit::Simplify;
	mActive = false;
	mSelectedCost = 0.0;
	mLevel = 0;
	mCost = 0.0;
	mMaxCost = 0.0;
	mExceeded = false;
	mSkippedCopies = false;
	mLeftOutCount = 0;
	mRanking = false;
	mInstances.clear();
	mPlaces.clear();
	mRanks.clear();
}

void lcSceneLimiter::Begin(lcSceneLimit Limit, const lcRenderOptions& RenderOptions, double ImagePixels)
{
	Reset();

	mLimit = Limit;
	mActive = true;

	// The user expects to see all pieces of the model that is edited, and there is a line in the file for each of them. So their number doesn't matter in a view, only how much there
	// is to draw for each of them.
	mFreeEditedPieces = Limit == lcSceneLimit::Simplify && !RenderOptions.LimitCost;
	mImagePixels = ImagePixels;
	mMaxCost = LC_SCENE_MAX_COST + ImagePixels / LC_SCENE_MAX_COST_PIXELS;
	mMaxExactCost = RenderOptions.LimitCost ? LC_SCENE_MAX_SNAPSHOT_COST : LC_SCENE_MAX_EXACT_COST;

	if (mTestMaxCost > 0.0)
		mMaxCost = mTestMaxCost;

	if (mTestMaxExactCost > 0.0)
		mMaxExactCost = mTestMaxExactCost;

	if (Limit == lcSceneLimit::Count)
	{
		mLevel = 1;
		mMaxCost = mMaxExactCost;
	}
}

bool lcSceneLimiter::BeginNextLevel()
{
	mInstances.clear();
	mPlaces.clear();

	if (mRanking)
	{
		FindLastRank();
		mRanking = false;
		mNextRank = 0;
	}
	else
	{
		if (!mExceeded || mLevel == LC_SCENE_LAST_LEVEL)
		{
			mActive = false;

			return false;
		}

		if (mLimit != lcSceneLimit::Simplify && mLevel == 1)
		{
			// The image isn't drawn, so it doesn't matter how many there are.
			mLeftOutCount = 1;
			mActive = false;

			return false;
		}

		mLevel++;
		mRanking = mLevel == LC_SCENE_LAST_LEVEL;
		mSelectedCost = 0.0;
		mRankCosts.fill(0.0);
	}

	mCost = 0.0;
	mExceeded = false;
	mSkippedCopies = false;
	mVisitCount = 0;
	mLeftOutCount = 0;

	if (mLimit == lcSceneLimit::Exact)
		mMaxCost = mMaxExactCost;

	return true;
}

// Everything with a lower rank is added, and of this one as much as possible.
void lcSceneLimiter::FindLastRank()
{
	// Selected pieces are always added, but the other ones don't disappear because of them.
	mLastRankCost = qMax(mMaxCost - mSelectedCost, mMaxCost / 2.0);

	for (mLastRank = 0; mLastRank < static_cast<int>(mRankCosts.size()) - 1 && mRankCosts[mLastRank] <= mLastRankCost; mLastRank++)
		mLastRankCost -= mRankCosts[mLastRank];
}

bool lcSceneLimiter::IsExpensive(int VertexCount)
{
	return VertexCount > LC_SCENE_FREE_VERTICES;
}

double lcSceneLimiter::GetSeconds() const
{
	return mCost * LC_SCENE_COST_SECONDS;
}

bool lcSceneLimiter::IsLastLevel() const
{
	return mLevel == LC_SCENE_LAST_LEVEL;
}

float lcSceneLimiter::GetMaxCellPixels() const
{
	return gLimitLevels[mLevel].ProxyPixels;
}

bool lcSceneLimiter::AddCost(double Cost)
{
	mCost += Cost;

	if (mCost > mMaxCost)
		mExceeded = true;

	return !mExceeded;
}

// Returns about how many pixels the box covers.
double lcSceneLimiter::GetPixels(const lcSceneInstance& Instance) const
{
	const lcVector3 Size = Instance.BoundingBox.Max - Instance.BoundingBox.Min;
	const lcMatrix44& WorldMatrix = Instance.WorldMatrix;
	const float PixelsPerUnit = Instance.WorldPixels * qMax(qMax(lcVector3(WorldMatrix[0]).Length(), lcVector3(WorldMatrix[1]).Length()), lcVector3(WorldMatrix[2]).Length());
	const double Pixels = (static_cast<double>(Size.x) * Size.y + static_cast<double>(Size.y) * Size.z + static_cast<double>(Size.z) * Size.x) / 2.0 * PixelsPerUnit * PixelsPerUnit;

	return qMin(Pixels, mImagePixels);
}

bool lcSceneLimiter::IsSelected(lcRenderMeshState State)
{
	return State == lcRenderMeshState::Selected || State == lcRenderMeshState::Focused || State == lcRenderMeshState::Preview;
}

bool lcSceneLimiter::AddSubmodel(const lcSceneInstance& Instance)
{
	return AddInstance(Instance, LC_SCENE_MAX_TRANSLUCENT_COPIES);
}

bool lcSceneLimiter::AddMesh(const lcSceneInstance& Instance, int VertexCount)
{
	const double PieceCost = Instance.Edited && mFreeEditedPieces ? 0.0 : 1.0;
	const double Cost = PieceCost + qMax(0, VertexCount - LC_SCENE_FREE_VERTICES) / LC_SCENE_COST_VERTICES + GetPixels(Instance) / LC_SCENE_COST_PIXELS;

	// The user is working with these.
	if (Instance.Edited && IsSelected(Instance.State))
	{
		mCost += Cost;

		if (mRanking)
			mSelectedCost += Cost;
		else if (mLevel != LC_SCENE_LAST_LEVEL && mCost > mMaxCost)
			mExceeded = true;

		return true;
	}

	if (mLevel && !AddInstance(Instance, Instance.Translucent ? LC_SCENE_MAX_TRANSLUCENT_COPIES : 1))
		return false;

	return AddItem(Instance, Cost, 1);
}

bool lcSceneLimiter::AddProxy(const lcSceneInstance& Instance, qint64 PieceCount)
{
	if (mLevel && !AddInstance(Instance, Instance.Translucent ? LC_SCENE_MAX_TRANSLUCENT_COPIES : 1))
		return false;

	return AddItem(Instance, LC_SCENE_PROXY_COST + GetPixels(Instance) / LC_SCENE_COST_PIXELS, PieceCount);
}

bool lcSceneLimiter::AddItem(const lcSceneInstance& Instance, double Cost, qint64 PieceCount)
{
	if (mLevel != LC_SCENE_LAST_LEVEL)
		return AddCost(Cost) && mLimit != lcSceneLimit::Count;

	if (mRanking)
	{
		const quint8 Rank = GetRank(Instance);

		mRanks.push_back(Rank);
		mRankCosts[Rank] += Cost;

		return false;
	}

	const int Rank = mNextRank < mRanks.size() ? mRanks[mNextRank++] : INT_MAX;

	if (Rank > mLastRank || (Rank == mLastRank && Cost > mLastRankCost))
	{
		mLeftOutCount += PieceCount;

		return false;
	}

	if (Rank == mLastRank)
		mLastRankCost -= Cost;

	mCost += Cost;

	return true;
}

// The largest ones in the picture come first. If they have about the same size, the ones that are close to another one of the same kind come last.
quint8 lcSceneLimiter::GetRank(const lcSceneInstance& Instance)
{
	if (IsSelected(Instance.State))
		return 0;

	const double Pixels = qMax(GetPixels(Instance), 1.0);
	const int SizeRank = qBound(0, LC_SCENE_SIZE_RANKS - 1 - static_cast<int>(log2(Pixels)), LC_SCENE_SIZE_RANKS - 1);
	int PlaceRank = 0;

	for (const float Distance : { 128.0f, 16.0f })
		if (!mPlaces.insert(lcInstanceKeyHash()(GetKey(Instance, Distance))).second)
			PlaceRank++;

	return static_cast<quint8>(SizeRank * LC_SCENE_PLACE_RANKS + PlaceRank);
}

size_t lcSceneLimiter::lcInstanceKeyHash::operator()(const lcInstanceKey& Key) const
{
	quint64 Hash = Q_UINT64_C(14695981039346656037);

	for (const quint32 Value : Key.Values)
	{
		Hash = (Hash ^ Value) * Q_UINT64_C(1099511628211);
		Hash ^= Hash >> 32;
	}

	return static_cast<size_t>(Hash);
}

// Returns false if there are so many of them in the same place already that another one can't be seen.
bool lcSceneLimiter::AddInstance(const lcSceneInstance& Instance, int MaxCount)
{
	if (mLevel == LC_SCENE_LAST_LEVEL)
	{
		if (++mVisitCount > LC_SCENE_MAX_VISITS)
		{
			mExceeded = true;

			return false;
		}
	}
	else if (!(Instance.Edited && mFreeEditedPieces) && !AddCost(LC_SCENE_COPY_COST))
		return false;

	if (++mInstances[GetKey(Instance, gLimitLevels[mLevel].CopyPixels)] <= MaxCount)
		return true;

	mSkippedCopies = true;

	return false;
}

// If two instances have the same key, none of the corners of their boxes are further apart in the picture than this, so this is also the case for everything inside of them.
// With 0 they are in exactly the same place.
lcSceneLimiter::lcInstanceKey lcSceneLimiter::GetKey(const lcSceneInstance& Instance, float MaxPixels)
{
	const quint64 ProblemsAddress = reinterpret_cast<quintptr>(Instance.Problems);
	const quint64 ObjectAddress = reinterpret_cast<quintptr>(Instance.Object);
	lcVector3 Vectors[4] = { lcVector3(Instance.WorldMatrix[0]), lcVector3(Instance.WorldMatrix[1]), lcVector3(Instance.WorldMatrix[2]), lcVector3(Instance.WorldMatrix[3]) };
	lcInstanceKey Key;
	int StepLevel = 0;
	size_t Index = 0;

	if (MaxPixels > 0.0f)
	{
		const lcVector3 HalfSize = (Instance.BoundingBox.Max - Instance.BoundingBox.Min) * 0.5f;

		// A corner is the center and half of the size in each direction. Each of these four can move by one step along three axes, which are 4 * sqrt(3) steps together.
		StepLevel = qBound(-60, static_cast<int>(floorf(log2f(MaxPixels / Instance.WorldPixels / 6.93f))), 60);
		const float Step = ldexpf(1.0f, StepLevel);

		Vectors[3] = lcMul31((Instance.BoundingBox.Min + Instance.BoundingBox.Max) * 0.5f, Instance.WorldMatrix);

		for (int Axis = 0; Axis < 3; Axis++)
			Vectors[Axis] = Vectors[Axis] * HalfSize[Axis];

		for (lcVector3& Vector : Vectors)
			for (int Axis = 0; Axis < 3; Axis++)
				Vector[Axis] = roundf(Vector[Axis] / Step);
	}

	for (const lcVector3& Vector : Vectors)
	{
		for (int Axis = 0; Axis < 3; Axis++)
		{
			const float Value = Vector[Axis] + 0.0f; // There is a negative zero.
			memcpy(&Key.Values[Index++], &Value, sizeof(Value));
		}
	}

	Key.Values[Index++] = static_cast<quint32>(ObjectAddress);
	Key.Values[Index++] = static_cast<quint32>(ObjectAddress >> 32);
	Key.Values[Index++] = static_cast<quint32>(ProblemsAddress);
	Key.Values[Index++] = static_cast<quint32>(ProblemsAddress >> 32);
	Key.Values[Index++] = static_cast<quint32>(Instance.ColorIndex);
	Key.Values[Index++] = static_cast<quint32>(StepLevel) << 8 | static_cast<quint32>(Instance.State);

	return Key;
}
