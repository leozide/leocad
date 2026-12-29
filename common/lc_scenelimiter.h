#pragma once

#include "lc_math.h"

enum class lcRenderMeshState : int;
struct lcRenderOptions;

// What to do if the submodels of a model have more pieces than can be drawn in a few seconds.
enum class lcSceneLimit
{
	Simplify, // Leaves out copies, then details, and at last pieces.
	Exact     // Only leaves out copies in exactly the same place, which can't be seen.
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

	// Returns true if there is too much to draw. What was added before is kept if there is no other level.
	bool IsExceeded() const
	{
		return mExceeded;
	}

	bool HasLeftOutPieces() const
	{
		return mLeftOut;
	}

	// About the number of small pieces that could be drawn in the same time.
	double GetCost() const
	{
		return mCost;
	}

	// Returns the size of the largest cells of simplified geometry in pixels, or 0 for the normal one.
	float GetMaxCellPixels() const;

	// These return false if it isn't needed.
	bool AddSubmodel(const void* Model, const void* Problems, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit);
	bool AddMesh(const void* Mesh, const void* Problems, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit, bool Translucent, int VertexCount, double Pixels);
	bool AddProxy(double Pixels);

private:
	// A mesh or a submodel in a place, or everything that is so close to it that it can't be told apart at this level.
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
	double GetPixelCost(double Pixels) const;
	bool AddInstance(const void* Object, const void* Problems, const lcMatrix44& WorldMatrix, int ColorIndex, lcRenderMeshState State, float PixelsPerUnit, int MaxCount);

	lcSceneLimit mLimit = lcSceneLimit::Simplify;
	int mLevel = 0;
	double mCost = 0.0;
	double mMaxCost = 0.0;
	double mMaxExactCost = 0.0;
	double mImagePixels = 0.0;
	bool mExceeded = false;
	bool mLeftOut = false;
	std::unordered_map<lcInstanceKey, int, lcInstanceKeyHash> mInstances;
};
