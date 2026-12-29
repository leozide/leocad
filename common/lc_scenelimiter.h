#pragma once

#include "lc_math.h"

enum class lcRenderMeshState : int;
struct lcRenderOptions;

// What to do if the submodels of a model have more pieces than can be drawn in a few seconds.
enum class lcSceneLimit
{
	Simplify, // Leaves out copies, then details, and at last pieces.
	Exact,    // Only leaves out copies in exactly the same place, which can't be seen.
	Count     // Only finds out what Exact would need, without adding anything.
};

// A mesh or a submodel that is added to a scene.
struct lcSceneInstance
{
	const void* Object;
	const void* Problems;
	const lcBoundingBox& BoundingBox;
	const lcMatrix44& WorldMatrix;
	int ColorIndex;
	lcRenderMeshState State;
	bool Translucent;
	bool Edited;       // A piece of the model in the view, or of the submodel that is edited there, and not one of another submodel.
	float WorldPixels; // Pixels for each unit of the world, where the box is closest to the camera.
};

// Counts what the pieces of a scene cost, and finds the ones that aren't needed if it's too much. The scene is made again at the next level then.
class lcSceneLimiter
{
public:
	// For a new scene. There is no limit until Begin() is called.
	void Reset();

	void Begin(lcSceneLimit Limit, const lcRenderOptions& RenderOptions, double ImagePixels);

	// Returns false if the scene doesn't have to be made again.
	bool BeginNextLevel();

	// Returns 0 if everything was added. This is the case for nearly all models.
	int GetLevel() const
	{
		return mLevel;
	}

	// Only what is added after Begin() and until BeginNextLevel() returns false has a limit.
	bool IsActive() const
	{
		return mActive;
	}

	// Returns true for the pieces that the user is working with. They are always added.
	static bool IsSelected(lcRenderMeshState State);

	// Returns true if a part with so many vertices takes more time than most other ones.
	static bool IsExpensive(int VertexCount);

	// Returns true if parts with many faces must have less of them.
	bool UsesLowDetails() const
	{
		return mActive && mLevel > 1;
	}

	// Returns true if there is no other way than to leave something out.
	bool IsLastLevel() const;

	// Returns true if there is too much to draw. What was added before is kept if there is no other level.
	bool IsExceeded() const
	{
		return mExceeded;
	}

	// Returns true if anything is missing in the picture. Copies that look the same aren't counted.
	bool HasLeftOutPieces() const
	{
		return mLeftOutCount != 0;
	}

	qint64 GetLeftOutCount() const
	{
		return mLeftOutCount;
	}

	// Returns true if something wasn't added because there is a copy that looks the same.
	bool HasSkippedCopies() const
	{
		return mSkippedCopies;
	}

	// For pieces that weren't added because it's exceeded.
	void AddLeftOutPieces(qint64 Count)
	{
		mLeftOutCount += Count;
	}

	// About the number of small pieces that could be drawn in the same time.
	double GetCost() const
	{
		return mCost;
	}

	// With software OpenGL.
	double GetSeconds() const;

	// Returns the size of the largest cells of simplified geometry in pixels, or 0 for the normal one.
	float GetMaxCellPixels() const;

	// These return false if it isn't needed.
	bool AddSubmodel(const lcSceneInstance& Instance);
	bool AddMesh(const lcSceneInstance& Instance, int VertexCount);
	bool AddProxy(const lcSceneInstance& Instance, qint64 PieceCount);

	// Lower limits for tests, the normal ones are used if these are 0.
	static void SetMaxCosts(double MaxCost, double MaxExactCost)
	{
		mTestMaxCost = MaxCost;
		mTestMaxExactCost = MaxExactCost;
	}

private:
	// A mesh or a submodel in a place, or everything that is so close to it that it can't be told apart.
	struct lcInstanceKey
	{
		std::array<quint32, 18> Values;

		bool operator==(const lcInstanceKey& Other) const
		{
			return Values == Other.Values;
		}
	};

	struct lcInstanceKeyHash
	{
		size_t operator()(const lcInstanceKey& Key) const;
	};

	bool AddCost(double Cost);
	bool AddItem(const lcSceneInstance& Instance, double Cost, qint64 PieceCount);
	bool AddInstance(const lcSceneInstance& Instance, int MaxCount);
	void FindLastRank();
	quint8 GetRank(const lcSceneInstance& Instance);
	double GetPixels(const lcSceneInstance& Instance) const;
	static lcInstanceKey GetKey(const lcSceneInstance& Instance, float MaxPixels);

	static double mTestMaxCost;
	static double mTestMaxExactCost;

	lcSceneLimit mLimit = lcSceneLimit::Simplify;
	int mLevel = 0;
	double mCost = 0.0;
	double mMaxCost = 0.0;
	double mMaxExactCost = 0.0;
	double mImagePixels = 0.0;
	bool mActive = false;
	bool mFreeEditedPieces = false;
	double mSelectedCost = 0.0;
	bool mExceeded = false;
	bool mSkippedCopies = false;
	std::unordered_map<lcInstanceKey, int, lcInstanceKeyHash> mInstances;

	// The last level looks at everything twice: first to find out what matters most in the picture, and then to add it.
	bool mRanking = false;
	std::vector<quint8> mRanks; // Of everything that can be drawn, in the order in which it's added. The lowest ones are added first.
	std::array<double, 256> mRankCosts;
	size_t mNextRank = 0;
	int mVisitCount = 0;
	int mLastRank = 0;
	double mLastRankCost = 0.0;
	qint64 mLeftOutCount = 0;
	std::unordered_set<quint64> mPlaces;
};
