#include "lc_global.h"
#include "lc_boxgrid.h"

// Boxes that cover more cells than this are in the next level.
constexpr uint64_t lcBoxGridMaxCells = 64;
constexpr float lcBoxGridMaxCell = 1000000000.0f;

lcBoxGrid::lcBoxGrid(std::vector<lcBoundingBox> Boxes)
	: mBoxes(std::move(Boxes))
{
	std::vector<uint32_t> Valid;

	Valid.reserve(mBoxes.size());

	for (size_t Index = 0; Index < mBoxes.size(); Index++)
	{
		const lcBoundingBox& Box = mBoxes[Index];
		bool IsValid = true;

		for (int Axis = 0; Axis < 3; Axis++)
			IsValid &= std::isfinite(Box.Min[Axis]) && std::isfinite(Box.Max[Axis]) && Box.Min[Axis] <= Box.Max[Axis];

		if (IsValid)
			Valid.push_back(static_cast<uint32_t>(Index));
	}

	AddLevels(std::move(Valid));
}

lcBoxGrid::lcCellRange lcBoxGrid::lcLevel::GetCells(const lcBoundingBox& Box) const
{
	lcCellRange Range;

	for (int Axis = 0; Axis < 3; Axis++)
	{
		Range.Min[Axis] = static_cast<int32_t>(lcClamp(floorf((Box.Min[Axis] - Origin[Axis]) / CellSize[Axis]), -lcBoxGridMaxCell, lcBoxGridMaxCell));
		Range.Max[Axis] = static_cast<int32_t>(lcClamp(floorf((Box.Max[Axis] - Origin[Axis]) / CellSize[Axis]), -lcBoxGridMaxCell, lcBoxGridMaxCell));
	}

	return Range;
}

size_t lcBoxGrid::lcLevel::GetBucket(const lcCell& Cell) const
{
	uint64_t Hash = static_cast<uint32_t>(Cell[0]) * 0x9e3779b97f4a7c15ull;

	Hash = (Hash ^ (Hash >> 32) ^ static_cast<uint32_t>(Cell[1])) * 0xbf58476d1ce4e5b9ull;
	Hash = (Hash ^ (Hash >> 32) ^ static_cast<uint32_t>(Cell[2])) * 0x94d049bb133111ebull;

	return static_cast<size_t>(Hash ^ (Hash >> 32)) & BucketMask;
}

void lcBoxGrid::AddLevels(std::vector<uint32_t> Boxes)
{
	while (!Boxes.empty())
	{
		lcLevel Level;
		double Extent[3] = {};

		Level.Origin = mBoxes[Boxes.front()].Min;

		for (uint32_t Index : Boxes)
		{
			const lcBoundingBox& Box = mBoxes[Index];

			Level.Origin = lcMin(Level.Origin, Box.Min);

			for (int Axis = 0; Axis < 3; Axis++)
				Extent[Axis] += static_cast<double>(Box.Max[Axis]) - Box.Min[Axis];
		}

		for (int Axis = 0; Axis < 3; Axis++)
			Level.CellSize[Axis] = lcMax(static_cast<float>(Extent[Axis] / Boxes.size() * 1.5), 1.0f);

		std::vector<uint32_t> LargeBoxes;
		size_t EntryCount = 0;

		Level.Cells.Min = { INT32_MAX, INT32_MAX, INT32_MAX };
		Level.Cells.Max = { INT32_MIN, INT32_MIN, INT32_MIN };

		for (uint32_t Index : Boxes)
		{
			const lcCellRange Range = Level.GetCells(mBoxes[Index]);
			const uint64_t Count = Range.GetCount();

			if (Count > lcBoxGridMaxCells)
			{
				LargeBoxes.push_back(Index);
				continue;
			}

			Level.Boxes.push_back(Index);
			EntryCount += Count;

			for (int Axis = 0; Axis < 3; Axis++)
			{
				Level.Cells.Min[Axis] = std::min(Level.Cells.Min[Axis], Range.Min[Axis]);
				Level.Cells.Max[Axis] = std::max(Level.Cells.Max[Axis], Range.Max[Axis]);
			}
		}

		size_t BucketCount = 1;

		while (BucketCount < EntryCount)
			BucketCount *= 2;

		Level.BucketMask = BucketCount - 1;
		Level.BucketStarts.assign(BucketCount + 1, 0);

		// Count the boxes in each bucket, then add them. A box is only added once to a bucket that several of its cells use.
		std::vector<uint32_t> LastBoxes(BucketCount, UINT32_MAX);
		const auto ForEachBucket = [this, &Level, &LastBoxes](const auto& Callback)
		{
			std::fill(LastBoxes.begin(), LastBoxes.end(), UINT32_MAX);

			for (uint32_t Index : Level.Boxes)
			{
				const lcCellRange Range = Level.GetCells(mBoxes[Index]);

				for (int32_t x = Range.Min[0]; x <= Range.Max[0]; x++)
				{
					for (int32_t y = Range.Min[1]; y <= Range.Max[1]; y++)
					{
						for (int32_t z = Range.Min[2]; z <= Range.Max[2]; z++)
						{
							const size_t Bucket = Level.GetBucket({ x, y, z });

							if (LastBoxes[Bucket] == Index)
								continue;

							LastBoxes[Bucket] = Index;
							Callback(Bucket, Index);
						}
					}
				}
			}
		};

		ForEachBucket([&Level](size_t Bucket, uint32_t) { Level.BucketStarts[Bucket + 1]++; });

		for (size_t Bucket = 0; Bucket < BucketCount; Bucket++)
			Level.BucketStarts[Bucket + 1] += Level.BucketStarts[Bucket];

		std::vector<uint32_t> NextEntries(Level.BucketStarts.begin(), Level.BucketStarts.end() - 1);

		Level.BucketBoxes.resize(Level.BucketStarts.back());
		ForEachBucket([&Level, &NextEntries](size_t Bucket, uint32_t Index) { Level.BucketBoxes[NextEntries[Bucket]++] = Index; });

		mLevels.push_back(std::move(Level));
		Boxes = std::move(LargeBoxes);
	}
}
