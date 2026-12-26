#pragma once

#include "lc_math.h"

// Finds the boxes that are near each other in a list with any number of them.
// Each box is in all cells of a uniform grid that it covers. The cells are chosen for the average box, and
// boxes that are much larger are in another grid with larger cells.
class lcBoxGrid
{
public:
	// Boxes that are empty or not finite are never found.
	explicit lcBoxGrid(std::vector<lcBoundingBox> Boxes);

	// Calls a function once with the index of each box that intersects or touches a box, in no particular order.
	template<typename Function>
	void ForEachBox(const lcBoundingBox& Box, Function Callback) const
	{
		for (const lcLevel& Level : mLevels)
			ForEachBox(Level, Box, Callback);
	}

	// Calls a function once for each pair of boxes that intersect or touch, the first index is the smaller one.
	template<typename Function>
	void ForEachPair(Function Callback) const
	{
		for (size_t LevelIndex = 0; LevelIndex < mLevels.size(); LevelIndex++)
		{
			for (uint32_t Index : mLevels[LevelIndex].Boxes)
			{
				ForEachBox(mLevels[LevelIndex], mBoxes[Index], [Index, &Callback](size_t Other)
				{
					if (Other > Index)
						Callback(static_cast<size_t>(Index), Other);
				});

				for (size_t LargerIndex = LevelIndex + 1; LargerIndex < mLevels.size(); LargerIndex++)
					ForEachBox(mLevels[LargerIndex], mBoxes[Index], [Index, &Callback](size_t Other)
					{
						Callback(std::min<size_t>(Index, Other), std::max<size_t>(Index, Other));
					});
			}
		}
	}

	const lcBoundingBox& GetBox(size_t Index) const
	{
		return mBoxes[Index];
	}

	static bool Intersect(const lcBoundingBox& First, const lcBoundingBox& Second)
	{
		return First.Min.x <= Second.Max.x && Second.Min.x <= First.Max.x &&
		       First.Min.y <= Second.Max.y && Second.Min.y <= First.Max.y &&
		       First.Min.z <= Second.Max.z && Second.Min.z <= First.Max.z;
	}

protected:
	using lcCell = std::array<int32_t, 3>;

	struct lcCellRange
	{
		lcCell Min;
		lcCell Max;

		uint64_t GetCount() const
		{
			return static_cast<uint64_t>(Max[0] - Min[0] + 1) * static_cast<uint64_t>(Max[1] - Min[1] + 1) * static_cast<uint64_t>(Max[2] - Min[2] + 1);
		}
	};

	struct lcLevel
	{
		lcVector3 Origin;
		lcVector3 CellSize;
		lcCellRange Cells; // All cells that are used.
		size_t BucketMask;
		std::vector<uint32_t> Boxes;
		std::vector<uint32_t> BucketStarts;
		std::vector<uint32_t> BucketBoxes;

		lcCellRange GetCells(const lcBoundingBox& Box) const;
		size_t GetBucket(const lcCell& Cell) const;
	};

	template<typename Function>
	void ForEachBox(const lcLevel& Level, const lcBoundingBox& Box, Function Callback) const
	{
		lcCellRange Range = Level.GetCells(Box);

		for (int Axis = 0; Axis < 3; Axis++)
		{
			Range.Min[Axis] = std::max(Range.Min[Axis], Level.Cells.Min[Axis]);
			Range.Max[Axis] = std::min(Range.Max[Axis], Level.Cells.Max[Axis]);

			if (Range.Min[Axis] > Range.Max[Axis])
				return;
		}

		if (Range.GetCount() > Level.Boxes.size())
		{
			for (uint32_t Index : Level.Boxes)
				if (Intersect(mBoxes[Index], Box))
					Callback(static_cast<size_t>(Index));

			return;
		}

		for (int32_t x = Range.Min[0]; x <= Range.Max[0]; x++)
		{
			for (int32_t y = Range.Min[1]; y <= Range.Max[1]; y++)
			{
				for (int32_t z = Range.Min[2]; z <= Range.Max[2]; z++)
				{
					const lcCell Cell = { x, y, z };
					const size_t Bucket = Level.GetBucket(Cell);

					for (uint32_t Entry = Level.BucketStarts[Bucket]; Entry < Level.BucketStarts[Bucket + 1]; Entry++)
					{
						const uint32_t Index = Level.BucketBoxes[Entry];

						if (!Intersect(mBoxes[Index], Box))
							continue;

						// Both boxes can cover several cells, and other cells can use the same bucket. Only use the first cell that they share.
						const lcCell First = Level.GetCells(mBoxes[Index]).Min;

						if (std::max(First[0], Range.Min[0]) == x && std::max(First[1], Range.Min[1]) == y && std::max(First[2], Range.Min[2]) == z)
							Callback(static_cast<size_t>(Index));
					}
				}
			}
		}
	}

	void AddLevels(std::vector<uint32_t> Boxes);

	std::vector<lcBoundingBox> mBoxes;
	std::vector<lcLevel> mLevels; // From small to large cells.
};
