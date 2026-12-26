#include "lc_global.h"
#include "lc_modelproxy.h"
#include "lc_colors.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_piecelist.h"
#include "piece.h"
#include "project.h"

namespace
{

// Half the distance between studs, and the height of a plate.
constexpr float gCellSize = 10.0f;
constexpr float gCellHeight = 8.0f;
constexpr int gMaxLevel = 16;

// The largest cells in pixels. Pieces that don't fill their cells need smaller ones.
constexpr float gMaxCellPixels = 1.5f;
constexpr float gMaxExactCellPixels = 2.5f;

// Views, the preview and thumbnails are drawn in turns, and each of them is a frame.
constexpr quint32 gMinUnusedFrames = 30;

quint32 gCurrentFrame = 1;
quint64 gChangeCount = 1;
quint64 gLastRevision = 0;
size_t gBuffersSize = 0;
std::set<lcModelProxy*> gProxies;
std::vector<std::pair<lcVertexBuffer, lcIndexBuffer>> gDeletedBuffers;

enum
{
	LC_FACE_X_MIN,
	LC_FACE_X_MAX,
	LC_FACE_Y_MIN,
	LC_FACE_Y_MAX,
	LC_FACE_Z_MIN,
	LC_FACE_Z_MAX,
	LC_FACE_COUNT
};

void lcResetBox(lcBoundingBox& Box)
{
	Box.Min = lcVector3(FLT_MAX, FLT_MAX, FLT_MAX);
	Box.Max = lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
}

bool lcIsBoxEmpty(const lcBoundingBox& Box)
{
	return Box.Min.x > Box.Max.x;
}

void lcAddToBox(lcBoundingBox& Box, const lcBoundingBox& Other, const lcMatrix44& WorldMatrix)
{
	if (lcIsBoxEmpty(Other))
		return;

	const lcVector3 Center = lcMul31((Other.Min + Other.Max) * 0.5f, WorldMatrix);
	const lcVector3 HalfSize = (Other.Max - Other.Min) * 0.5f;

	for (int Axis = 0; Axis < 3; Axis++)
	{
		const float Extent = fabsf(WorldMatrix[0][Axis]) * HalfSize.x + fabsf(WorldMatrix[1][Axis]) * HalfSize.y + fabsf(WorldMatrix[2][Axis]) * HalfSize.z;

		Box.Min[Axis] = qMin(Box.Min[Axis], Center[Axis] - Extent);
		Box.Max[Axis] = qMax(Box.Max[Axis], Center[Axis] + Extent);
	}
}

// The cells of one level. Most models have large empty parts, so it only has the blocks of 8x8x8 cells that aren't empty.
class lcProxyGrid
{
public:
	static constexpr int BlockSize = 8;
	static constexpr int BlockCells = BlockSize * BlockSize * BlockSize;

	struct Block
	{
		int X, Y, Z;
		std::array<bool, BlockCells> Used = {};
		std::array<bool, BlockCells> Opaque = {};
		std::array<std::array<quint32, BlockCells>, LC_FACE_COUNT> Colors;
	};

	static int GetCellIndex(int X, int Y, int Z)
	{
		return X + Y * BlockSize + Z * BlockSize * BlockSize;
	}

	Block& GetBlock(int X, int Y, int Z)
	{
		if (mLastBlock && mLastBlock->X == X && mLastBlock->Y == Y && mLastBlock->Z == Z)
			return *mLastBlock;

		std::unique_ptr<Block>& Entry = mBlocks[GetKey(X, Y, Z)];

		if (!Entry)
		{
			Entry = std::make_unique<Block>();
			Entry->X = X;
			Entry->Y = Y;
			Entry->Z = Z;
		}

		mLastBlock = Entry.get();

		return *mLastBlock;
	}

	const Block* FindBlock(int X, int Y, int Z) const
	{
		const auto Entry = mBlocks.find(GetKey(X, Y, Z));

		return Entry != mBlocks.end() ? Entry->second.get() : nullptr;
	}

	const std::unordered_map<quint64, std::unique_ptr<Block>>& GetBlocks() const
	{
		return mBlocks;
	}

	// The end isn't part of the box.
	void FillBox(const int (&Start)[3], const int (&End)[3], quint32 Color, bool Opaque)
	{
		for (int BlockZ = Start[2] >> 3; BlockZ <= (End[2] - 1) >> 3; BlockZ++)
			for (int BlockY = Start[1] >> 3; BlockY <= (End[1] - 1) >> 3; BlockY++)
				for (int BlockX = Start[0] >> 3; BlockX <= (End[0] - 1) >> 3; BlockX++)
				{
					Block& Target = GetBlock(BlockX, BlockY, BlockZ);

					for (int Z = qMax(Start[2], BlockZ * 8); Z < qMin(End[2], BlockZ * 8 + 8); Z++)
						for (int Y = qMax(Start[1], BlockY * 8); Y < qMin(End[1], BlockY * 8 + 8); Y++)
							for (int X = qMax(Start[0], BlockX * 8); X < qMin(End[0], BlockX * 8 + 8); X++)
								SetCell(Target, GetCellIndex(X & 7, Y & 7, Z & 7), Color, Opaque);
				}
	}

	void FillCell(int X, int Y, int Z, quint32 Color, bool Opaque)
	{
		SetCell(GetBlock(X >> 3, Y >> 3, Z >> 3), GetCellIndex(X & 7, Y & 7, Z & 7), Color, Opaque);
	}

	bool IsFilled(const int (&Start)[3], const int (&End)[3]) const
	{
		for (int Z = Start[2]; Z < End[2]; Z++)
		{
			for (int Y = Start[1]; Y < End[1]; Y++)
			{
				for (int X = Start[0]; X < End[0]; X++)
				{
					const Block* const Current = FindBlock(X >> 3, Y >> 3, Z >> 3);

					if (!Current || !Current->Used[GetCellIndex(X & 7, Y & 7, Z & 7)])
						return false;
				}
			}
		}

		return true;
	}

	// Calls a function for each face that can be seen from outside, with the cell in its block.
	template<typename FunctionType>
	void ForEachBlockFaces(FunctionType Function) const
	{
		static constexpr int Offsets[LC_FACE_COUNT][3] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };

		for (const auto& [Key, BlockEntry] : mBlocks)
		{
			const Block& Current = *BlockEntry;

			for (int Face = 0; Face < LC_FACE_COUNT; Face++)
			{
				const Block* const Neighbor = FindBlock(Current.X + Offsets[Face][0], Current.Y + Offsets[Face][1], Current.Z + Offsets[Face][2]);
				std::array<bool, BlockCells> Visible;

				for (int Z = 0; Z < BlockSize; Z++)
				{
					for (int Y = 0; Y < BlockSize; Y++)
					{
						for (int X = 0; X < BlockSize; X++)
						{
							const int Cell = GetCellIndex(X, Y, Z);

							Visible[Cell] = false;

							if (!Current.Used[Cell])
								continue;

							const int OtherX = X + Offsets[Face][0], OtherY = Y + Offsets[Face][1], OtherZ = Z + Offsets[Face][2];
							const bool Inside = ((OtherX | OtherY | OtherZ) & ~7) == 0;
							const Block* const Other = Inside ? &Current : Neighbor;
							const int OtherCell = GetCellIndex(OtherX & 7, OtherY & 7, OtherZ & 7);

							Visible[Cell] = !Other || !Other->Used[OtherCell] || (Current.Opaque[Cell] && !Other->Opaque[OtherCell]);
						}
					}
				}

				Function(Current, Face, Visible);
			}
		}
	}

protected:
	static quint64 GetKey(int X, int Y, int Z)
	{
		constexpr quint64 Mask = (1 << 21) - 1;

		return (X & Mask) | ((Y & Mask) << 21) | ((Z & Mask) << 42);
	}

	static void SetCell(Block& Target, int Cell, quint32 Color, bool Opaque)
	{
		if (Target.Used[Cell] && Target.Opaque[Cell] && !Opaque)
			return;

		Target.Used[Cell] = true;
		Target.Opaque[Cell] = Opaque;

		for (int Face = 0; Face < LC_FACE_COUNT; Face++)
			Target.Colors[Face][Cell] = Color;
	}

	std::unordered_map<quint64, std::unique_ptr<Block>> mBlocks;
	Block* mLastBlock = nullptr;
};

struct lcColorSum
{
	void Add(quint32 Color)
	{
		Red += LC_RGBA_RED(Color);
		Green += LC_RGBA_GREEN(Color);
		Blue += LC_RGBA_BLUE(Color);
		Alpha += LC_RGBA_ALPHA(Color);
		Count++;
	}

	quint32 GetAverage() const
	{
		return LC_RGBA(Red / Count, Green / Count, Blue / Count, Alpha / Count);
	}

	quint32 Red = 0, Green = 0, Blue = 0, Alpha = 0, Count = 0;
};

// Each face gets the average color of the visible ones that it replaces, like in the smaller versions of a texture.
std::unique_ptr<lcProxyGrid> lcCreateNextLevel(const lcProxyGrid& Grid)
{
	struct Sums
	{
		std::array<std::array<lcColorSum, LC_FACE_COUNT>, 2> Faces; // Translucent and opaque.
	};

	using lcBlockSums = std::array<Sums, lcProxyGrid::BlockCells>;
	std::unordered_map<lcProxyGrid::Block*, std::unique_ptr<lcBlockSums>> BlockSums;
	std::unique_ptr<lcProxyGrid> NextGrid = std::make_unique<lcProxyGrid>();

	Grid.ForEachBlockFaces([&NextGrid, &BlockSums](const lcProxyGrid::Block& Current, int Face, const std::array<bool, lcProxyGrid::BlockCells>& Visible)
	{
		lcProxyGrid::Block* NextBlock = nullptr;
		lcBlockSums* NextSums = nullptr;

		for (int Cell = 0; Cell < lcProxyGrid::BlockCells; Cell++)
		{
			if (!Visible[Cell])
				continue;

			if (!NextBlock)
			{
				NextBlock = &NextGrid->GetBlock(Current.X >> 1, Current.Y >> 1, Current.Z >> 1);
				std::unique_ptr<lcBlockSums>& Entry = BlockSums[NextBlock];

				if (!Entry)
					Entry = std::make_unique<lcBlockSums>();

				NextSums = Entry.get();
			}

			const int X = ((Current.X & 1) * 8 + (Cell & 7)) / 2;
			const int Y = ((Current.Y & 1) * 8 + ((Cell >> 3) & 7)) / 2;
			const int Z = ((Current.Z & 1) * 8 + (Cell >> 6)) / 2;

			(*NextSums)[lcProxyGrid::GetCellIndex(X, Y, Z)].Faces[Current.Opaque[Cell]][Face].Add(Current.Colors[Face][Cell]);
		}
	});

	for (const auto& [NextBlock, NextSums] : BlockSums)
	{
		for (int Cell = 0; Cell < lcProxyGrid::BlockCells; Cell++)
		{
			for (int Opaque = 1; Opaque >= 0; Opaque--)
			{
				const std::array<lcColorSum, LC_FACE_COUNT>& Faces = (*NextSums)[Cell].Faces[Opaque];
				lcColorSum Total;

				for (const lcColorSum& Face : Faces)
				{
					Total.Red += Face.Red;
					Total.Green += Face.Green;
					Total.Blue += Face.Blue;
					Total.Alpha += Face.Alpha;
					Total.Count += Face.Count;
				}

				if (!Total.Count)
					continue;

				NextBlock->Used[Cell] = true;
				NextBlock->Opaque[Cell] = Opaque;

				for (int Face = 0; Face < LC_FACE_COUNT; Face++)
					NextBlock->Colors[Face][Cell] = Faces[Face].Count ? Faces[Face].GetAverage() : Total.GetAverage();

				break;
			}
		}
	}

	return NextGrid;
}

void lcAddQuad(lcModelProxyLevel& Level, std::vector<quint32>& Indices, const lcVector3 (&Corners)[4], quint32 Normal, quint32 Color)
{
	const quint32 First = static_cast<quint32>(Level.Vertices.size());

	for (const lcVector3& Corner : Corners)
		Level.Vertices.push_back(lcModelProxyLevel::Vertex{ Corner, Normal, Color });

	for (const quint32 Index : { 0, 1, 2, 0, 2, 3 })
		Indices.push_back(First + Index);
}

void lcCreateGeometry(const lcProxyGrid& Grid, int LevelIndex, lcModelProxyLevel& Level)
{
	const lcVector3 CellSize(gCellSize * (1 << LevelIndex), gCellSize * (1 << LevelIndex), gCellHeight * (1 << LevelIndex));
	std::vector<quint32> TranslucentIndices;

	Grid.ForEachBlockFaces([&](const lcProxyGrid::Block& Current, int Face, const std::array<bool, lcProxyGrid::BlockCells>& Visible)
	{
		static constexpr int Steps[3] = { 1, 8, 64 };
		const int Axis = Face / 2, AxisU = (Axis + 1) % 3, AxisV = (Axis + 2) % 3;
		const int BlockPosition[3] = { Current.X * 8, Current.Y * 8, Current.Z * 8 };
		std::array<bool, lcProxyGrid::BlockCells> Remaining = Visible;
		lcVector3 Normal(0.0f, 0.0f, 0.0f);

		Normal[Axis] = (Face & 1) ? 1.0f : -1.0f;
		const quint32 PackedNormal = lcPackNormal(Normal);

		for (int Layer = 0; Layer < 8; Layer++)
		{
			for (int V = 0; V < 8; V++)
			{
				for (int U = 0; U < 8; U++)
				{
					const auto GetCell = [&](int CellU, int CellV)
					{
						return Layer * Steps[Axis] + CellU * Steps[AxisU] + CellV * Steps[AxisV];
					};

					const int Cell = GetCell(U, V);

					if (!Remaining[Cell])
						continue;

					const quint32 Color = Current.Colors[Face][Cell];
					const bool Opaque = Current.Opaque[Cell];

					const auto IsSame = [&](int CellU, int CellV)
					{
						const int Other = GetCell(CellU, CellV);
						return Remaining[Other] && Current.Colors[Face][Other] == Color && Current.Opaque[Other] == Opaque;
					};

					int EndU = U + 1, EndV = V + 1;

					while (EndU < 8 && IsSame(EndU, V))
						EndU++;

					while (EndV < 8)
					{
						int NextU = U;

						while (NextU < EndU && IsSame(NextU, EndV))
							NextU++;

						if (NextU != EndU)
							break;

						EndV++;
					}

					for (int CellV = V; CellV < EndV; CellV++)
						for (int CellU = U; CellU < EndU; CellU++)
							Remaining[GetCell(CellU, CellV)] = false;

					lcVector3 Corners[4];

					for (int CornerIndex = 0; CornerIndex < 4; CornerIndex++)
					{
						const int CornerU = (CornerIndex == 1 || CornerIndex == 2) ? EndU : U;
						const int CornerV = CornerIndex >= 2 ? EndV : V;

						Corners[CornerIndex][Axis] = (BlockPosition[Axis] + Layer + (Face & 1)) * CellSize[Axis];
						Corners[CornerIndex][AxisU] = (BlockPosition[AxisU] + CornerU) * CellSize[AxisU];
						Corners[CornerIndex][AxisV] = (BlockPosition[AxisV] + CornerV) * CellSize[AxisV];
					}

					lcAddQuad(Level, Opaque ? Level.Indices : TranslucentIndices, Corners, PackedNormal, Color);
				}
			}
		}
	});

	Level.OpaqueIndexCount = static_cast<int>(Level.Indices.size());
	Level.TranslucentIndexCount = static_cast<int>(TranslucentIndices.size());
	Level.Indices.insert(Level.Indices.end(), TranslucentIndices.begin(), TranslucentIndices.end());
	Level.Indices.shrink_to_fit();
	Level.Vertices.shrink_to_fit();
	Level.BufferSize = Level.Vertices.size() * sizeof(lcModelProxyLevel::Vertex) + Level.Indices.size() * sizeof(quint32);
	Level.Valid = true;
}

bool lcIsAxisAligned(const lcMatrix44& WorldMatrix)
{
	for (int Row = 0; Row < 3; Row++)
	{
		int Count = 0;

		for (int Column = 0; Column < 3; Column++)
			if (fabsf(WorldMatrix[Row][Column]) > 0.001f)
				Count++;

		if (Count != 1)
			return false;
	}

	return true;
}

void lcFillBox(lcProxyGrid& Grid, const lcBoundingBox& Box, const lcMatrix44& WorldMatrix, quint32 Color, bool Opaque)
{
	const float CellSizes[3] = { gCellSize, gCellSize, gCellHeight };

	if (lcIsAxisAligned(WorldMatrix))
	{
		lcBoundingBox WorldBox;
		int Start[3], End[3];

		lcResetBox(WorldBox);
		lcAddToBox(WorldBox, Box, WorldMatrix);

		for (int Axis = 0; Axis < 3; Axis++)
		{
			// Thin parts must not disappear.
			Start[Axis] = qRound(WorldBox.Min[Axis] / CellSizes[Axis]);
			End[Axis] = qRound(WorldBox.Max[Axis] / CellSizes[Axis]);

			if (Start[Axis] >= End[Axis])
			{
				Start[Axis] = static_cast<int>(floorf((WorldBox.Min[Axis] + WorldBox.Max[Axis]) * 0.5f / CellSizes[Axis]));
				End[Axis] = Start[Axis] + 1;
			}
		}

		Grid.FillBox(Start, End, Color, Opaque);

		return;
	}

	int Steps[3];

	for (int Axis = 0; Axis < 3; Axis++)
		Steps[Axis] = qMax(1, static_cast<int>(ceilf((Box.Max[Axis] - Box.Min[Axis]) / (gCellHeight * 0.625f))));

	for (int X = 0; X <= Steps[0]; X++)
	{
		for (int Y = 0; Y <= Steps[1]; Y++)
		{
			const bool Side = X == 0 || X == Steps[0] || Y == 0 || Y == Steps[1];

			for (int Z = 0; Z <= Steps[2]; Z += Side ? 1 : Steps[2])
			{
				const lcVector3 Factor((X * 0.98f + 0.01f * Steps[0]) / Steps[0], (Y * 0.98f + 0.01f * Steps[1]) / Steps[1], (Z * 0.98f + 0.01f * Steps[2]) / Steps[2]);
				const lcVector3 Position = lcMul31(Box.Min + (Box.Max - Box.Min) * Factor, WorldMatrix);

				Grid.FillCell(static_cast<int>(floorf(Position.x / CellSizes[0])), static_cast<int>(floorf(Position.y / CellSizes[1])), static_cast<int>(floorf(Position.z / CellSizes[2])), Color, Opaque);
			}
		}
	}
}

std::unique_ptr<lcMeshShape> lcCreateMeshShape(const lcMesh& Mesh)
{
	constexpr float PointDistance = 5.0f;
	constexpr float MaxStudHeight = 5.0f;

	struct Triangle
	{
		lcVector3 Corners[3];
		int ColorIndex;
		float Area;
	};

	std::unique_ptr<lcMeshShape> Shape = std::make_unique<lcMeshShape>();
	const lcMeshLod& Lod = Mesh.mLods[Mesh.mLods[LC_MESH_LOD_LOW].NumSections ? LC_MESH_LOD_LOW : LC_MESH_LOD_HIGH];
	std::vector<Triangle> Triangles;
	std::map<int, float> ColorAreas;

	Shape->Box = Mesh.mBoundingBox;
	Shape->ColorIndex = gDefaultColor;

	for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
	{
		const lcMeshSection& Section = Lod.Sections[SectionIndex];

		if (!(Section.PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES)))
			continue;

		const bool Textured = Section.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES;
		const char* const IndexData = static_cast<const char*>(Mesh.mIndexData) + Section.DrawOffset;

		const auto GetPosition = [&Mesh, Textured, IndexData](int Index) -> const lcVector3&
		{
			const quint32 Vertex = Mesh.mIndexType == GL_UNSIGNED_SHORT ? reinterpret_cast<const quint16*>(IndexData)[Index] : reinterpret_cast<const quint32*>(IndexData)[Index];

			return Textured ? Mesh.GetTexturedVertexData()[Vertex].Position : Mesh.GetVertexData()[Vertex].Position;
		};

		for (int Index = 0; Index + 2 < Section.DrawCount; Index += 3)
		{
			Triangle Current = { { GetPosition(Index), GetPosition(Index + 1), GetPosition(Index + 2) }, Section.ColorIndex, 0.0f };

			Current.Area = lcLength(lcCross(Current.Corners[1] - Current.Corners[0], Current.Corners[2] - Current.Corners[0])) * 0.5f;
			ColorAreas[Section.ColorIndex] += Current.Area;
			Triangles.push_back(Current);
		}
	}

	if (Triangles.empty())
		return Shape;

	Shape->ColorIndex = std::max_element(ColorAreas.begin(), ColorAreas.end(), [](const std::pair<const int, float>& First, const std::pair<const int, float>& Second)
	{
		return First.second < Second.second;
	})->first;

	// Studs don't belong to the box, so its top is the highest area with at least half of its size.
	const lcVector3 Size = Shape->Box.Max - Shape->Box.Min;
	std::map<int, float> TopAreas;

	const auto IsFlat = [](const Triangle& Current, int Axis, float Position)
	{
		return fabsf(Current.Corners[0][Axis] - Position) < 0.1f && fabsf(Current.Corners[1][Axis] - Position) < 0.1f && fabsf(Current.Corners[2][Axis] - Position) < 0.1f;
	};

	for (const Triangle& Current : Triangles)
		if (IsFlat(Current, 2, Current.Corners[0].z) && Current.Corners[0].z >= Shape->Box.Max.z - MaxStudHeight)
			TopAreas[qRound(Current.Corners[0].z * 2.0f)] += Current.Area;

	const auto Top = std::find_if(TopAreas.rbegin(), TopAreas.rend(), [&Size](const std::pair<const int, float>& Entry)
	{
		return Entry.second >= Size.x * Size.y * 0.5f;
	});

	const bool HasTop = Top != TopAreas.rend();

	if (HasTop)
	{
		Shape->Box.Max.z = qMax(Top->first * 0.5f, Shape->Box.Min.z);

		const lcVector3 BodySize = Shape->Box.Max - Shape->Box.Min;

		Shape->IsBox = true;
		Shape->IsClosed = Top->second >= Size.x * Size.y * 0.98f;

		for (int Axis = 0; Axis < 2 && Shape->IsBox; Axis++)
		{
			for (const float Side : { Shape->Box.Min[Axis], Shape->Box.Max[Axis] })
			{
				float Area = 0.0f;

				for (const Triangle& Current : Triangles)
					if (IsFlat(Current, Axis, Side))
						Area += Current.Area;

				if (Area < BodySize[1 - Axis] * BodySize.z * 0.6f)
					Shape->IsBox = false;

				if (Area < BodySize[1 - Axis] * BodySize.z * 0.98f)
					Shape->IsClosed = false;
			}
		}
	}

	if (Shape->IsBox)
		return Shape;

	const lcVector3 Center = (Shape->Box.Min + Shape->Box.Max) * 0.5f;
	std::unordered_set<quint64> UsedPoints;

	for (const Triangle& Current : Triangles)
	{
		if (HasTop && Current.Corners[0].z > Shape->Box.Max.z + 0.5f)
			continue;

		const lcVector3 Edge1 = Current.Corners[1] - Current.Corners[0];
		const lcVector3 Edge2 = Current.Corners[2] - Current.Corners[0];
		const float Longest = qMax(qMax(lcLength(Edge1), lcLength(Edge2)), lcLength(Edge2 - Edge1));
		const int Steps = qBound(1, static_cast<int>(ceilf(Longest / PointDistance)), 1000);

		for (int Step1 = 0; Step1 <= Steps; Step1++)
		{
			for (int Step2 = 0; Step1 + Step2 <= Steps; Step2++)
			{
				lcVector3 Position = Current.Corners[0] + Edge1 * (static_cast<float>(Step1) / Steps) + Edge2 * (static_cast<float>(Step2) / Steps);
				quint64 Key = 0;

				for (int Axis = 0; Axis < 3; Axis++)
				{
					// Faces are often exactly between two cells, and belong to the one inside of the part.
					Position[Axis] += qBound(-0.5f, Center[Axis] - Position[Axis], 0.5f);
					Key = (Key << 21) | (static_cast<quint64>(static_cast<qint64>(floorf(Position[Axis] / PointDistance))) & 0x1fffff);
				}

				if (UsedPoints.insert(Key).second)
					Shape->Points.push_back(lcMeshShape::Point{ Position, Current.ColorIndex });
			}
		}
	}

	return Shape;
}

}

int lcModelProxy::mLargeModelSize = 50000;
size_t lcModelProxy::mMaxBuffersSize = size_t(512) * 1024 * 1024;

const lcMeshShape& lcMesh::GetShape() const
{
	if (!mShape)
		mShape = lcCreateMeshShape(*this);

	return *mShape;
}

lcModelProxy::lcModelProxy(const lcPieceList& Pieces)
	: mPieces(Pieces)
{
	lcResetBox(mBoundingBox);
	lcResetBox(mPiecesBoundingBox);
	gProxies.insert(this);
}

lcModelProxy::~lcModelProxy()
{
	ClearGeometry();
	gProxies.erase(this);
}

void lcModelProxy::BeginFrame()
{
	gCurrentFrame++;
}

size_t lcModelProxy::GetBuffersSize()
{
	return gBuffersSize;
}

bool lcModelProxy::HaveMeshesChanged() const
{
	return std::any_of(mUsedPieceData.begin(), mUsedPieceData.end(), [](const UsedPieceData& Used)
	{
		const lcMesh* const Mesh = Used.PieceData->GetDisplayMesh();

		return Used.PieceData->mState != Used.State || (Mesh ? Mesh->GetId() : 0) != Used.MeshId || lcPiece::GetSubmodel(Used.PieceData) != Used.Model;
	});
}

void lcModelProxy::SetChanged()
{
	gChangeCount++;
}

void lcModelProxy::Update()
{
	if (mLastChange == gChangeCount)
		return;

	mLastChange = gChangeCount;

	bool Changed = !mUpdated || mPiecesRevision != mPieces.GetRevision() || mColorsRevision != lcGetColorsRevision() || HaveMeshesChanged();

	if (Changed)
		UpdatePieces();

	for (Submodel& Child : mSubmodels)
	{
		lcModelProxy& Proxy = Child.Model->GetProxy();

		Proxy.Update();

		if (Child.Revision != Proxy.mRevision)
		{
			Child.Revision = Proxy.mRevision;
			Changed = true;
		}
	}

	if (!Changed)
		return;

	mRevision = ++gLastRevision;
	mBoundingBox = mPiecesBoundingBox;
	mTotalPieceCount = mPieceCount;

	for (const Submodel& Child : mSubmodels)
	{
		const lcModelProxy& Proxy = Child.Model->GetProxy();

		lcAddToBox(mBoundingBox, Proxy.mBoundingBox, Child.WorldMatrix);
		mTotalPieceCount += Proxy.mTotalPieceCount;
	}
}

void lcModelProxy::AddPieceData(std::vector<lcPieceDataRef>& PieceData) const
{
	for (const UsedPieceData& Used : mUsedPieceData)
		PieceData.emplace_back(Used.PieceData);
}

void lcModelProxy::AddBoundingBoxPoints(const lcMatrix44& WorldMatrix, std::vector<lcVector3>& Points) const
{
	if (!lcIsBoxEmpty(mPiecesBoundingBox))
	{
		lcVector3 Corners[8];

		lcGetBoxCorners(mPiecesBoundingBox, Corners);

		for (const lcVector3& Corner : Corners)
			Points.push_back(lcMul31(Corner, WorldMatrix));
	}

	for (const Submodel& Child : mSubmodels)
		Child.Model->GetProxy().AddBoundingBoxPoints(lcMul(Child.WorldMatrix, WorldMatrix), Points);
}

void lcModelProxy::UpdatePieces()
{
	std::unordered_set<const lcPieceData*> UsedPieces;
	std::unordered_set<const lcMesh*> Meshes;

	ClearGeometry();
	mUpdated = true;
	mPiecesRevision = mPieces.GetRevision();
	mColorsRevision = lcGetColorsRevision();
	mUsedPieceData.clear();
	mSubmodels.clear();
	mSynthPieces.clear();
	lcResetBox(mPiecesBoundingBox);
	mPieceCount = 0;
	mIncomplete = false;
	mUsesDefaultColor = false;
	mExact = false;
	mShapesUpdated = false;
	mVisiblePiecesUpdated = false;
	mVisiblePieces = std::vector<const lcPiece*>();

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		lcPieceData* const PieceData = Piece->mPieceData.Get();
		const lcModel* const Model = lcPiece::GetSubmodel(PieceData);

		if (UsedPieces.insert(PieceData).second)
		{
			const lcMesh* const Mesh = PieceData->GetDisplayMesh();
			mUsedPieceData.push_back(UsedPieceData{ PieceData, Model, Mesh ? Mesh->GetId() : 0, PieceData->mState });
		}

		if (PieceData->GetSynthInfo())
			mSynthPieces.push_back(Piece.get());

		if (!Piece->IsVisibleInSubModel())
			continue;

		if (PieceData->mState != lcAssetState::Loaded || (PieceData->GetSynthInfo() && !Piece->HasGeneratedMesh()))
			mIncomplete = true;

		const lcMatrix44 WorldMatrix = Piece->GetWorldMatrix(LC_STEP_MAX);
		const lcMesh* const Mesh = Piece->GetRenderMesh();

		if (Mesh)
			lcAddToBox(mPiecesBoundingBox, Mesh->mBoundingBox, WorldMatrix);

		if (Model)
		{
			mSubmodels.push_back(Submodel{ Piece.get(), Model, WorldMatrix, 0 });
			continue;
		}

		mPieceCount++;

		if (Mesh)
		{
			Meshes.insert(Mesh);

			if (Piece->GetColorIndex() == gDefaultColor && (Mesh->mFlags & lcMeshFlag::HasDefault))
				mUsesDefaultColor = true;
		}
	}

	mMeshes.assign(Meshes.begin(), Meshes.end());
}

void lcModelProxy::ClearGeometry()
{
	for (const std::unique_ptr<Geometry>& Entry : mGeometry)
	{
		for (const auto& [LevelIndex, Level] : Entry->Levels)
		{
			gBuffersSize -= Level.BufferSize;

			if (Level.VertexBuffer.IsValid())
				gDeletedBuffers.emplace_back(Level.VertexBuffer, Level.IndexBuffer);
		}
	}

	mGeometry.clear();
}

int lcModelProxy::GetLevel(float PixelsPerUnit)
{
	const float CellPixels = gCellSize * PixelsPerUnit;

	if (CellPixels > gMaxCellPixels)
	{
		if (CellPixels > gMaxExactCellPixels)
			return -1;

		UpdateShapes();

		return mExact ? 0 : -1;
	}

	return qMin(static_cast<int>(log2f(gMaxCellPixels / CellPixels)), gMaxLevel);
}

// The shapes of meshes can't be calculated in the threads that need them, because models use the same ones.
void lcModelProxy::UpdateShapes()
{
	if (mShapesUpdated)
		return;

	mShapesUpdated = true;

	for (const lcMesh* const Mesh : mMeshes)
		Mesh->GetShape();

	const auto IsInGrid = [](const lcVector3& Position)
	{
		const lcVector3 Cell(Position.x / gCellSize, Position.y / gCellSize, Position.z / gCellHeight);

		return fabsf(Cell.x - roundf(Cell.x)) < 0.02f && fabsf(Cell.y - roundf(Cell.y)) < 0.02f && fabsf(Cell.z - roundf(Cell.z)) < 0.02f;
	};

	mExact = std::all_of(mPieces.begin(), mPieces.end(), [&IsInGrid](const std::unique_ptr<lcPiece>& Piece)
	{
		if (!Piece->IsVisibleInSubModel() || lcPiece::GetSubmodel(Piece->mPieceData.Get()))
			return true;

		const lcMesh* const Mesh = Piece->GetRenderMesh();

		if (!Mesh)
			return true;

		const lcMatrix44 WorldMatrix = Piece->GetWorldMatrix(LC_STEP_MAX);
		const lcMeshShape& Shape = Mesh->GetShape();

		return Shape.IsBox && lcIsAxisAligned(WorldMatrix) && IsInGrid(lcMul31(Shape.Box.Min, WorldMatrix)) && IsInGrid(lcMul31(Shape.Box.Max, WorldMatrix));
	});
}

const std::vector<const lcPiece*>& lcModelProxy::GetVisiblePieces()
{
	if (mVisiblePiecesUpdated)
		return mVisiblePieces;

	mVisiblePiecesUpdated = true;
	mVisiblePieces.clear();
	UpdateShapes();

	struct PieceCells
	{
		const lcPiece* Piece;
		int Start[3], End[3];
	};

	const float CellSizes[3] = { gCellSize, gCellSize, gCellHeight };
	std::vector<PieceCells> Pieces;
	lcProxyGrid Grid;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsVisibleInSubModel() || lcPiece::GetSubmodel(Piece->mPieceData.Get()))
			continue;

		const lcMesh* const Mesh = Piece->GetRenderMesh();

		if (!Mesh)
		{
			mVisiblePieces.push_back(Piece.get());
			continue;
		}

		const lcMatrix44 WorldMatrix = Piece->GetWorldMatrix(LC_STEP_MAX);
		const lcMeshShape& Shape = Mesh->GetShape();
		const int ColorIndex = Shape.ColorIndex == gDefaultColor ? Piece->GetColorIndex() : Shape.ColorIndex;
		const bool Opaque = Shape.IsClosed && Shape.IsBox && ColorIndex != gDefaultColor && !lcIsColorTranslucent(ColorIndex) && lcIsAxisAligned(WorldMatrix);
		PieceCells Cells = { Piece.get(), {}, {} };
		lcBoundingBox WorldBox;
		int FullStart[3], FullEnd[3];

		lcResetBox(WorldBox);
		lcAddToBox(WorldBox, Shape.IsBox ? Shape.Box : Mesh->mBoundingBox, WorldMatrix);

		// The piece can be in all cells that it touches, but only hides others with the ones that it fills.
		for (int Axis = 0; Axis < 3; Axis++)
		{
			const float Tolerance = 0.02f;

			Cells.Start[Axis] = static_cast<int>(floorf(WorldBox.Min[Axis] / CellSizes[Axis] + Tolerance));
			Cells.End[Axis] = qMax(static_cast<int>(ceilf(WorldBox.Max[Axis] / CellSizes[Axis] - Tolerance)), Cells.Start[Axis] + 1);
			FullStart[Axis] = static_cast<int>(ceilf(WorldBox.Min[Axis] / CellSizes[Axis] - Tolerance));
			FullEnd[Axis] = static_cast<int>(floorf(WorldBox.Max[Axis] / CellSizes[Axis] + Tolerance));
		}

		Pieces.push_back(Cells);

		if (Opaque && FullStart[0] < FullEnd[0] && FullStart[1] < FullEnd[1] && FullStart[2] < FullEnd[2])
			Grid.FillBox(FullStart, FullEnd, 0, true);
	}

	for (const PieceCells& Cells : Pieces)
	{
		bool Hidden = true;

		for (int Face = 0; Face < LC_FACE_COUNT && Hidden; Face++)
		{
			int Start[3], End[3];

			std::copy(std::begin(Cells.Start), std::end(Cells.Start), Start);
			std::copy(std::begin(Cells.End), std::end(Cells.End), End);

			Start[Face / 2] = (Face & 1) ? Cells.End[Face / 2] : Cells.Start[Face / 2] - 1;
			End[Face / 2] = Start[Face / 2] + 1;
			Hidden = Grid.IsFilled(Start, End);
		}

		if (!Hidden)
			mVisiblePieces.push_back(Cells.Piece);
	}

	return mVisiblePieces;
}

int lcModelProxy::GetGeometryColor(int ColorIndex) const
{
	return mUsesDefaultColor ? ColorIndex : gDefaultColor;
}

void lcModelProxy::Build(std::vector<Request>& Requests)
{
	struct Task
	{
		const lcModelProxy* Proxy;
		Geometry* Target;
		int Level;
		size_t PreviousSize;
	};

	std::vector<Task> Tasks;
	std::unordered_map<Geometry*, size_t> TaskIndices;

	for (const Request& Current : Requests)
	{
		lcModelProxy* const Proxy = Current.Proxy;
		const int ColorIndex = Proxy->GetGeometryColor(Current.ColorIndex);

		auto Entry = std::find_if(Proxy->mGeometry.begin(), Proxy->mGeometry.end(), [ColorIndex](const std::unique_ptr<Geometry>& Existing)
		{
			return Existing->ColorIndex == ColorIndex;
		});

		if (Entry == Proxy->mGeometry.end())
		{
			Proxy->mGeometry.push_back(std::make_unique<Geometry>());
			Entry = Proxy->mGeometry.end() - 1;
			(*Entry)->ColorIndex = ColorIndex;
		}

		lcModelProxyLevel& Level = (*Entry)->Levels[Current.Level];

		if (Level.Valid)
			continue;

		const auto [TaskIndex, Inserted] = TaskIndices.emplace(Entry->get(), Tasks.size());

		Proxy->UpdateShapes();

		if (Inserted)
			Tasks.push_back(Task{ Proxy, Entry->get(), Current.Level, 0 });
		else
			Tasks[TaskIndex->second].Level = qMin(Tasks[TaskIndex->second].Level, Current.Level);
	}

	if (Tasks.empty())
		return;

	const auto GetSize = [](const Geometry& Target)
	{
		size_t Size = 0;

		for (const auto& [LevelIndex, Level] : Target.Levels)
			Size += Level.BufferSize;

		return Size;
	};

	for (Task& Current : Tasks)
		Current.PreviousSize = GetSize(*Current.Target);

	QtConcurrent::blockingMap(Tasks, [](const Task& Current)
	{
		Current.Proxy->BuildGeometry(*Current.Target, Current.Level);
	});

	for (const Task& Current : Tasks)
		gBuffersSize += GetSize(*Current.Target) - Current.PreviousSize;
}

void lcModelProxy::BuildGeometry(Geometry& Target, int Level) const
{
	std::unique_ptr<lcProxyGrid> Grid = std::make_unique<lcProxyGrid>();
	const float CellSizes[3] = { gCellSize, gCellSize, gCellHeight };

	const auto GetColor = [](int ColorIndex)
	{
		const lcVector4& Color = gColorList[ColorIndex].Value;

		return LC_RGBA(qRound(Color.x * 255.0f), qRound(Color.y * 255.0f), qRound(Color.z * 255.0f), qRound(Color.w * 255.0f));
	};

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsVisibleInSubModel() || lcPiece::GetSubmodel(Piece->mPieceData.Get()))
			continue;

		const lcMesh* const Mesh = Piece->GetRenderMesh();

		if (!Mesh)
			continue;

		const lcMeshShape& Shape = Mesh->GetShape();
		const lcMatrix44 WorldMatrix = Piece->GetWorldMatrix(LC_STEP_MAX);
		const int PieceColorIndex = Piece->GetColorIndex() == gDefaultColor ? Target.ColorIndex : Piece->GetColorIndex();

		if (Shape.IsBox)
		{
			const int ColorIndex = Shape.ColorIndex == gDefaultColor ? PieceColorIndex : Shape.ColorIndex;
			lcFillBox(*Grid, Shape.Box, WorldMatrix, GetColor(ColorIndex), !lcIsColorTranslucent(ColorIndex));
			continue;
		}

		for (const lcMeshShape::Point& Point : Shape.Points)
		{
			const int ColorIndex = Point.ColorIndex == gDefaultColor ? PieceColorIndex : Point.ColorIndex;
			const lcVector3 Position = lcMul31(Point.Position, WorldMatrix);

			Grid->FillCell(static_cast<int>(floorf(Position.x / CellSizes[0])), static_cast<int>(floorf(Position.y / CellSizes[1])), static_cast<int>(floorf(Position.z / CellSizes[2])),
				GetColor(ColorIndex), !lcIsColorTranslucent(ColorIndex));
		}
	}

	for (int LevelIndex = 0; ; LevelIndex++)
	{
		if (LevelIndex >= Level)
		{
			const auto Entry = Target.Levels.find(LevelIndex);

			if (LevelIndex == Level || (Entry != Target.Levels.end() && !Entry->second.Valid))
				lcCreateGeometry(*Grid, LevelIndex, Target.Levels[LevelIndex]);

			if (Target.Levels.empty() || Target.Levels.rbegin()->first <= LevelIndex)
				break;
		}

		Grid = lcCreateNextLevel(*Grid);
	}
}

const lcModelProxyLevel* lcModelProxy::GetGeometry(int Level, int ColorIndex) const
{
	const int GeometryColor = GetGeometryColor(ColorIndex);

	for (const std::unique_ptr<Geometry>& Entry : mGeometry)
	{
		if (Entry->ColorIndex != GeometryColor)
			continue;

		const auto LevelEntry = Entry->Levels.find(Level);

		if (LevelEntry != Entry->Levels.end() && LevelEntry->second.Valid)
		{
			LevelEntry->second.LastFrame = gCurrentFrame;
			return &LevelEntry->second;
		}
	}

	return nullptr;
}

void lcModelProxy::Bind(lcContext* Context, const lcModelProxyLevel* Level)
{
	if (!Level->VertexBuffer.IsValid())
	{
		lcModelProxyLevel* const NewLevel = const_cast<lcModelProxyLevel*>(Level);

		NewLevel->VertexBuffer = Context->CreateVertexBuffer(static_cast<int>(Level->Vertices.size() * sizeof(lcModelProxyLevel::Vertex)), Level->Vertices.data());
		NewLevel->IndexBuffer = Context->CreateIndexBuffer(static_cast<int>(Level->Indices.size() * sizeof(quint32)), Level->Indices.data());
		NewLevel->Vertices = std::vector<lcModelProxyLevel::Vertex>();
		NewLevel->Indices = std::vector<quint32>();
	}

	Context->SetVertexBuffer(Level->VertexBuffer);
	Context->SetIndexBuffer(Level->IndexBuffer);
}

void lcModelProxy::ReleaseUnusedBuffers(lcContext* Context)
{
	if (gBuffersSize > mMaxBuffersSize)
	{
		std::vector<std::pair<quint32, std::pair<Geometry*, int>>> Levels;

		for (const lcModelProxy* const Proxy : gProxies)
			for (const std::unique_ptr<Geometry>& Entry : Proxy->mGeometry)
				for (const auto& [LevelIndex, Level] : Entry->Levels)
					if (gCurrentFrame - Level.LastFrame >= gMinUnusedFrames)
						Levels.emplace_back(Level.LastFrame, std::make_pair(Entry.get(), LevelIndex));

		std::sort(Levels.begin(), Levels.end());

		for (const auto& [LastFrame, Entry] : Levels)
		{
			const auto Level = Entry.first->Levels.find(Entry.second);

			gBuffersSize -= Level->second.BufferSize;

			if (Level->second.VertexBuffer.IsValid())
				gDeletedBuffers.emplace_back(Level->second.VertexBuffer, Level->second.IndexBuffer);

			Entry.first->Levels.erase(Level);

			if (gBuffersSize <= mMaxBuffersSize / 4 * 3)
				break;
		}
	}

	for (auto& [VertexBuffer, IndexBuffer] : gDeletedBuffers)
	{
		Context->DestroyVertexBuffer(VertexBuffer);
		Context->DestroyIndexBuffer(IndexBuffer);
	}

	gDeletedBuffers.clear();
}

void lcModelProxy::ReleaseAllBuffers(lcContext* Context)
{
	for (lcModelProxy* const Proxy : gProxies)
		Proxy->ClearGeometry();

	ReleaseUnusedBuffers(Context);
}
