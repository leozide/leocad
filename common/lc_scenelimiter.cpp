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
constexpr double LC_SCENE_COST_PIXELS = 5000.0;
constexpr double LC_SCENE_COST_VERTICES = 700.0;
constexpr int LC_SCENE_FREE_VERTICES = 1000;             // Most parts have less.
constexpr double LC_SCENE_PROXY_COST = 0.1;
constexpr double LC_SCENE_COPY_COST = 0.1;               // To find out that something is a copy.
constexpr int LC_SCENE_MAX_TRANSLUCENT_COPIES = 16;      // More of them behind each other look the same.

struct lcSceneLimitLevel
{
	float InstancePixels; // The same submodels and meshes aren't drawn again if they are closer to each other than this.
	float ProxyPixels;    // Largest cells of the simplified geometry, 0 for the normal size.
};

static constexpr lcSceneLimitLevel gLimitLevels[] = { { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 1.0f, 6.0f }, { 4.0f, 24.0f }, { 16.0f, 1000000.0f } };

void lcSceneLimiter::Reset()
{
	mLevel = 0;
	mCost = 0.0;
	mMaxCost = 0.0;
	mExceeded = false;
	mLeftOut = false;
	mInstances.clear();
}

void lcSceneLimiter::Begin(lcSceneLimit Limit, const lcRenderOptions& RenderOptions, double ImagePixels)
{
	Reset();

	mLimit = Limit;
	mImagePixels = ImagePixels;
	mMaxCost = LC_SCENE_MAX_COST + ImagePixels / LC_SCENE_MAX_COST_PIXELS;
	mMaxExactCost = RenderOptions.LimitCost ? LC_SCENE_MAX_SNAPSHOT_COST : LC_SCENE_MAX_EXACT_COST;
}

bool lcSceneLimiter::BeginNextLevel()
{
	const int LastLevel = mLimit == lcSceneLimit::Exact ? 1 : static_cast<int>(std::size(gLimitLevels)) - 1;

	mInstances.clear();

	if (!mExceeded || mLevel == LastLevel)
	{
		mLeftOut = mExceeded;

		return false;
	}

	mLevel++;
	mCost = 0.0;
	mExceeded = false;

	if (mLimit == lcSceneLimit::Exact)
		mMaxCost = mMaxExactCost;

	return true;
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

double lcSceneLimiter::GetPixelCost(double Pixels) const
{
	return qMin(Pixels, mImagePixels) / LC_SCENE_COST_PIXELS;
}

bool lcSceneLimiter::AddSubmodel(const void* Model, const void* Problems, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit)
{
	const int MaxCount = gLimitLevels[mLevel].InstancePixels > 0.0f ? 1 : LC_SCENE_MAX_TRANSLUCENT_COPIES;

	return AddCost(LC_SCENE_COPY_COST) && AddInstance(Model, Problems, WorldMatrix, ColorIndex, State, PixelsPerUnit, MaxCount);
}

bool lcSceneLimiter::AddMesh(const void* Mesh, const void* Problems, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit, bool Translucent, int VertexCount, double Pixels)
{
	if (mLevel)
	{
		const int MaxCount = Translucent && gLimitLevels[mLevel].InstancePixels == 0.0f ? LC_SCENE_MAX_TRANSLUCENT_COPIES : 1;

		if (!AddCost(LC_SCENE_COPY_COST) || !AddInstance(Mesh, Problems, WorldMatrix, ColorIndex, State, PixelsPerUnit, MaxCount))
			return false;
	}

	return AddCost(1.0 + qMax(0, VertexCount - LC_SCENE_FREE_VERTICES) / LC_SCENE_COST_VERTICES + GetPixelCost(Pixels));
}

bool lcSceneLimiter::AddProxy(double Pixels)
{
	return AddCost(LC_SCENE_PROXY_COST + GetPixelCost(Pixels));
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

// Returns false if there is something in the same place already that looks the same.
bool lcSceneLimiter::AddInstance(const void* Object, const void* Problems, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit, int MaxCount)
{
	const quint64 ProblemsAddress = reinterpret_cast<quintptr>(Problems);
	const quint64 ObjectAddress = reinterpret_cast<quintptr>(Object);
	const float InstancePixels = gLimitLevels[mLevel].InstancePixels;
	lcInstanceKey Key;
	int StepLevel = 0;
	size_t Index = 0;

	// Distances in the model are rounded to powers of two, so that everything that is about as far away from the camera has the same ones.
	if (InstancePixels > 0.0f)
		StepLevel = qBound(-20, static_cast<int>(ceilf(log2f(InstancePixels / PixelsPerUnit))), 40);

	const float Step = ldexpf(1.0f, StepLevel);

	for (int Row = 0; Row < 4; Row++)
	{
		for (int Column = 0; Column < 3; Column++)
		{
			float Value = WorldMatrix[Row][Column];

			if (InstancePixels > 0.0f)
				Value = roundf(Row == 3 ? Value / Step : Value * 16.0f);

			Value += 0.0f; // There is a negative zero.
			memcpy(&Key.Values[Index++], &Value, sizeof(Value));
		}
	}

	Key.Values[Index++] = static_cast<quint32>(ObjectAddress);
	Key.Values[Index++] = static_cast<quint32>(ObjectAddress >> 32);
	Key.Values[Index++] = static_cast<quint32>(ProblemsAddress);
	Key.Values[Index++] = static_cast<quint32>(ProblemsAddress >> 32);
	Key.Values[Index++] = static_cast<quint32>(ColorIndex);
	Key.Values[Index++] = static_cast<quint32>(StepLevel) << 8 | static_cast<quint32>(State);

	return ++mInstances[Key] <= MaxCount;
}
