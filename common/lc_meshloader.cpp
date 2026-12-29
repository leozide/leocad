#include "lc_global.h"
#include "lc_meshloader.h"
#include "lc_file.h"
#include "lc_colors.h"
#include "lc_library.h"
#include "lc_application.h"
#include "lc_texture.h"
#include "lc_string.h"

static void lcCheckTexCoordsWrap(const lcVector4& Plane2, const lcVector3 (&Positions)[3], lcVector2 (&TexCoords)[3])
{
	lcVector2& TexCoords1 = TexCoords[0];
	lcVector2& TexCoords2 = TexCoords[1];
	lcVector2& TexCoords3 = TexCoords[2];

	const float u12 = fabsf(TexCoords1.x - TexCoords2.x);
	const float u13 = fabsf(TexCoords1.x - TexCoords3.x);
	const float u23 = fabsf(TexCoords2.x - TexCoords3.x);

	if (u12 < 0.5f && u13 < 0.5f && u23 < 0.5f)
		return;

	const float Dot1 = fabsf(lcDot(Plane2, lcVector4(Positions[0], 1.0f)));
	const float Dot2 = fabsf(lcDot(Plane2, lcVector4(Positions[1], 1.0f)));
	const float Dot3 = fabsf(lcDot(Plane2, lcVector4(Positions[2], 1.0f)));

	if (Dot1 > Dot2)
	{
		if (Dot1 > Dot3)
		{
			if (u12 > 0.5f)
				TexCoords2.x += TexCoords2.x < 0.5f ? 1.0f : -1.0f;

			if (u13 > 0.5f)
				TexCoords3.x += TexCoords3.x < 0.5f ? 1.0f : -1.0f;
		}
		else
		{
			if (u13 > 0.5f)
				TexCoords1.x += TexCoords1.x < 0.5f ? 1.0f : -1.0f;

			if (u23 > 0.5f)
				TexCoords2.x += TexCoords2.x < 0.5f ? 1.0f : -1.0f;
		}
	}
	else
	{
		if (Dot2 > Dot3)
		{
			if (u12 > 0.5f)
				TexCoords1.x += TexCoords1.x < 0.5f ? 1.0f : -1.0f;

			if (u23 > 0.5f)
				TexCoords3.x += TexCoords3.x < 0.5f ? 1.0f : -1.0f;
		}
		else
		{
			if (u13 > 0.5f)
				TexCoords1.x += TexCoords1.x < 0.5f ? 1.0f : -1.0f;

			if (u23 > 0.5f)
				TexCoords2.x += TexCoords2.x < 0.5f ? 1.0f : -1.0f;
		}
	}
}

static void lcCheckTexCoordsPole(const lcVector4& FrontPlane, const lcVector4& Plane2, const lcVector3(&Positions)[3], lcVector2(&TexCoords)[3])
{
	int PoleIndex;
	int EdgeIndex1, EdgeIndex2;

	if (fabsf(lcDot(lcVector4(Positions[0], 1.0f), FrontPlane)) < 0.01f && fabsf(lcDot(lcVector4(Positions[0], 1.0f), Plane2)) < 0.01f)
	{
		PoleIndex = 0;
		EdgeIndex1 = 1;
		EdgeIndex2 = 2;
	}
	else if (fabsf(lcDot(lcVector4(Positions[1], 1.0f), FrontPlane)) < 0.01f && fabsf(lcDot(lcVector4(Positions[1], 1.0f), Plane2)) < 0.01f)
	{
		PoleIndex = 1;
		EdgeIndex1 = 0;
		EdgeIndex2 = 2;
	}
	else if (fabsf(lcDot(lcVector4(Positions[2], 1.0f), FrontPlane)) < 0.01f && fabsf(lcDot(lcVector4(Positions[2], 1.0f), Plane2)) < 0.01f)
	{
		PoleIndex = 2;
		EdgeIndex1 = 0;
		EdgeIndex2 = 1;
	}
	else
		return;

	const lcVector3 OppositeEdge = Positions[EdgeIndex2] - Positions[EdgeIndex1];
	const lcVector3 SideEdge = Positions[PoleIndex] - Positions[EdgeIndex1];

	const float OppositeLength = lcLength(OppositeEdge);
	const float Projection = lcDot(OppositeEdge, SideEdge) / (OppositeLength * OppositeLength);

	TexCoords[PoleIndex].x = TexCoords[EdgeIndex1].x + (TexCoords[EdgeIndex2].x - TexCoords[EdgeIndex1].x) * Projection;
}

static bool lcIsValidTextureMap(const lcMeshLoaderTextureMap& Map)
{
	for (const lcVector3& Point : Map.Points)
		if (!Point.IsFinite())
			return false;

	switch (Map.Type)
	{
	case lcMeshLoaderMaterialType::Planar:
	{
		const lcVector3 Edge1 = Map.Points[1] - Map.Points[0];
		const lcVector3 Edge2 = Map.Points[2] - Map.Points[0];

		return Edge1.IsFinite() && Edge2.IsFinite() && !lcIsZero(Edge1) && !lcIsZero(Edge2);
	}

	case lcMeshLoaderMaterialType::Cylindrical:
	{
		const lcVector3 Up = Map.Points[0] - Map.Points[1];
		const lcVector3 Front = Map.Points[2] - Map.Points[1];
		const lcVector3 Normal = lcCross(Front, Up);

		return std::isfinite(Map.Angles[0]) && fabsf(Map.Angles[0]) > LC_EPSILON && Up.IsFinite() && Front.IsFinite() &&
			Normal.IsFinite() && !lcIsZero(Up) && !lcIsZero(Front) && !lcIsZero(Normal);
	}

	case lcMeshLoaderMaterialType::Spherical:
	{
		const lcVector3 Front = Map.Points[1] - Map.Points[0];
		const lcVector3 Up = Map.Points[2] - Map.Points[0];
		const lcVector3 Normal = lcCross(Front, Up);

		return std::isfinite(Map.Angles[0]) && fabsf(Map.Angles[0]) > LC_EPSILON && std::isfinite(Map.Angles[1]) &&
			fabsf(Map.Angles[1]) > LC_EPSILON && Front.IsFinite() && Up.IsFinite() && Normal.IsFinite() &&
			!lcIsZero(Front) && !lcIsZero(Up) && !lcIsZero(Normal);
	}

	case lcMeshLoaderMaterialType::Solid:
		return false;
	}

	return false;
}

static void lcResequenceQuad(int* Indices, int a, int b, int c, int d)
{
	Indices[0] = a;
	Indices[1] = b;
	Indices[2] = c;
	Indices[3] = d;
}

static void lcTestQuad(int (&TriangleIndices)[2][3], const lcVector3 (&Vertices)[4])
{
	const lcVector3 v01 = Vertices[1] - Vertices[0];
	const lcVector3 v02 = Vertices[2] - Vertices[0];
	const lcVector3 v03 = Vertices[3] - Vertices[0];
	const lcVector3 cp1 = lcCross(v01, v02);
	const lcVector3 cp2 = lcCross(v02, v03);

	if (lcDot(cp1, cp2) > 0.0f)
		return;

	const lcVector3 v12 = Vertices[2] - Vertices[1];
	const lcVector3 v13 = Vertices[3] - Vertices[1];
	const lcVector3 v23 = Vertices[3] - Vertices[2];
	int QuadIndices[4] = { 0, 1, 2, 3 };

	if (lcDot(lcCross(v12, v01), lcCross(v01, v13)) > 0.0f)
	{
		if (-lcDot(lcCross(v02, v12), lcCross(v12, v23)) > 0.0f)
			lcResequenceQuad(QuadIndices, 1, 2, 3, 0);
		else
			lcResequenceQuad(QuadIndices, 0, 3, 1, 2);
	}
	else
	{
		if (-lcDot(lcCross(v02, v12), lcCross(v12, v23)) > 0.0f)
			lcResequenceQuad(QuadIndices, 0, 1, 3, 2);
		else
			lcResequenceQuad(QuadIndices, 1, 2, 3, 0);
	}

	TriangleIndices[0][0] = QuadIndices[0];
	TriangleIndices[0][1] = QuadIndices[1];
	TriangleIndices[0][2] = QuadIndices[2];

	TriangleIndices[1][0] = QuadIndices[2];
	TriangleIndices[1][1] = QuadIndices[3];
	TriangleIndices[1][2] = QuadIndices[0];
}

constexpr float lcDistanceEpsilon = 0.01f; // Maximum value for 50591.dat

static bool lcCompareVertices(const lcVector3& Position1, const lcVector3& Position2)
{
	return fabsf(Position1.x - Position2.x) < lcDistanceEpsilon && fabsf(Position1.y - Position2.y) < lcDistanceEpsilon && fabsf(Position1.z - Position2.z) < lcDistanceEpsilon;
}

lcMeshLoaderSection* lcMeshLoaderTypeData::AddSection(lcMeshPrimitiveType PrimitiveType, lcMeshLoaderMaterial* Material)
{
	for (const std::unique_ptr<lcMeshLoaderSection>& Section : mSections)
		if (Section->mMaterial == Material && Section->mPrimitiveType == PrimitiveType)
			return Section.get();

	mSections.emplace_back(new lcMeshLoaderSection(PrimitiveType, Material));

	return mSections.back().get();
}

quint32 lcMeshLoaderTypeData::AddVertex(const lcVector3& Position, bool Optimize)
{
	if (Optimize)
	{
		for (int VertexIdx = static_cast<int>(mVertices.size()) - 1; VertexIdx >= 0; VertexIdx--)
		{
			const lcMeshLoaderVertex& Vertex = mVertices[VertexIdx];

			if (lcCompareVertices(Position, Vertex.Position))
				return VertexIdx;
		}
	}

	lcMeshLoaderVertex& Vertex = mVertices.emplace_back();

	Vertex.Position = Position;
	Vertex.Normal = lcVector3(0.0f, 0.0f, 0.0f);
	Vertex.NormalWeight = 0.0f;

	return static_cast<quint32>(mVertices.size()) - 1;
}

quint32 lcMeshLoaderTypeData::AddVertex(const lcVector3& Position, const lcVector3& Normal, float NormalWeight, bool Optimize)
{
	if (Optimize)
	{
		for (int VertexIdx = static_cast<int>(mVertices.size()) - 1; VertexIdx >= 0; VertexIdx--)
		{
			lcMeshLoaderVertex& Vertex = mVertices[VertexIdx];

			if (lcCompareVertices(Position, Vertex.Position))
			{
				if (Vertex.NormalWeight == 0.0f)
				{
					Vertex.Normal = Normal;
					Vertex.NormalWeight = NormalWeight;
					return VertexIdx;
				}
				else if (lcDot(Normal, Vertex.Normal) > 0.71f)
				{
					Vertex.Normal = lcNormalize(Vertex.Normal * Vertex.NormalWeight + Normal * NormalWeight);
					Vertex.NormalWeight += NormalWeight;
					return VertexIdx;
				}
			}
		}
	}

	lcMeshLoaderVertex& Vertex = mVertices.emplace_back();

	Vertex.Position = Position;
	Vertex.Normal = Normal;
	Vertex.NormalWeight = 1.0f;

	return static_cast<quint32>(mVertices.size()) - 1;
}

quint32 lcMeshLoaderTypeData::AddConditionalVertex(const lcVector3(&Position)[4])
{
	lcMeshLoaderConditionalVertex& Vertex = mConditionalVertices.emplace_back();

	Vertex.Position[0] = Position[0];
	Vertex.Position[1] = Position[1];
	Vertex.Position[2] = Position[2];
	Vertex.Position[3] = Position[3];

	return static_cast<quint32>(mConditionalVertices.size()) - 1;
}

void lcMeshLoaderTypeData::ProcessLine(int LineType, lcMeshLoaderMaterial* Material, bool WindingCCW, lcVector3 (&Vertices)[4], bool Optimize)
{
	constexpr lcMeshPrimitiveType PrimitiveTypes[4] = { LC_MESH_LINES, LC_MESH_TRIANGLES, LC_MESH_TRIANGLES, LC_MESH_CONDITIONAL_LINES };
	lcMeshPrimitiveType PrimitiveType = PrimitiveTypes[LineType - 2];

	if (Material->Type != lcMeshLoaderMaterialType::Solid && PrimitiveType == LC_MESH_TRIANGLES)
		PrimitiveType = LC_MESH_TEXTURED_TRIANGLES;

	lcMeshLoaderSection* Section = AddSection(PrimitiveType, Material);

	if (LineType == 3 || LineType == 4)
	{
		int TriangleIndices[2][3] = { { 0, 1, 2 }, { 2, 3, 0 } };

		if (LineType == 4)
			lcTestQuad(TriangleIndices, Vertices);

		lcVector3 Normal;
		bool NormalSet = false;

		for (int TriangleIndex = 0; TriangleIndex < LineType - 2; TriangleIndex++)
		{
			const lcVector3& Vertex1 = Vertices[TriangleIndices[TriangleIndex][0]];
			const lcVector3& Vertex2 = Vertices[TriangleIndices[TriangleIndex][1]];
			const lcVector3& Vertex3 = Vertices[TriangleIndices[TriangleIndex][2]];
			const lcVector3 Cross = lcCross(Vertex2 - Vertex1, Vertex3 - Vertex1);

			if (!Cross.IsFinite() || lcIsZero(Cross))
				continue;

			if (!NormalSet)
			{
				Normal = lcNormalize(Cross);

				if (!WindingCCW)
					Normal = -Normal;

				NormalSet = true;
			}

			const lcVector3 Edge1 = lcNormalize(Vertex2 - Vertex1);
			const lcVector3 Edge2 = lcNormalize(Vertex3 - Vertex1);
			const lcVector3 Edge3 = lcNormalize(Vertex3 - Vertex2);
			const float Angle1 = acosf(lcClamp(lcDot(Edge1, Edge2), -1.0f, 1.0f));
			const float Angle2 = acosf(lcClamp(lcDot(-Edge1, Edge3), -1.0f, 1.0f));
			const float Angle3 = LC_PI - Angle1 - Angle2;

			int Indices[3];

			Indices[0] = AddVertex(Vertex1, Normal, Angle1, Optimize);
			Indices[1] = AddVertex(Vertex2, Normal, Angle2, Optimize);
			Indices[2] = AddVertex(Vertex3, Normal, Angle3, Optimize);

			if (Indices[0] != Indices[1] && Indices[0] != Indices[2] && Indices[1] != Indices[2])
			{
				if (WindingCCW)
				{
					Section->mIndices.emplace_back(Indices[0]);
					Section->mIndices.emplace_back(Indices[1]);
					Section->mIndices.emplace_back(Indices[2]);
				}
				else
				{
					Section->mIndices.emplace_back(Indices[2]);
					Section->mIndices.emplace_back(Indices[1]);
					Section->mIndices.emplace_back(Indices[0]);
				}
			}
		}
	}
	else if (LineType == 2)
	{
		int Indices[2];

		Indices[0] = AddVertex(Vertices[0], Optimize);
		Indices[1] = AddVertex(Vertices[1], Optimize);

		if (Indices[0] != Indices[1])
		{
			Section->mIndices.emplace_back(Indices[0]);
			Section->mIndices.emplace_back(Indices[1]);
		}
	}
	else if (LineType == 5)
	{
		int Indices[2];

		Indices[0] = AddConditionalVertex(Vertices);
		Section->mIndices.emplace_back(Indices[0]);

		std::swap(Vertices[0], Vertices[1]);

		Indices[1] = AddConditionalVertex(Vertices);
		Section->mIndices.emplace_back(Indices[1]);
	}
}

void lcMeshLoaderTypeData::AddMeshData(const lcMeshLoaderTypeData& Data, const lcMatrix44& Transform, quint32 CurrentColorCode, bool InvertWinding, bool InvertNormals, lcMeshLoaderTextureMap* TextureMap)
{
	const std::vector<lcMeshLoaderVertex>& DataVertices = Data.mVertices;
	std::vector<quint32> IndexRemap;
	const lcMatrix33 NormalTransform = lcMatrix33Transpose(lcMatrix33(lcMatrix44Inverse(Transform)));

	IndexRemap.reserve(DataVertices.size());
	mVertices.reserve(mVertices.size() + DataVertices.size());

	for (const lcMeshLoaderVertex& DataVertex : DataVertices)
	{
		const lcVector3 Position = lcMul31(DataVertex.Position, Transform);
		int Index;

		if (DataVertex.NormalWeight == 0.0f)
			Index = AddVertex(Position, true);
		else
		{
			lcVector3 Normal = lcNormalize(lcMul(DataVertex.Normal, NormalTransform));
			if (InvertNormals)
				Normal = -Normal;
			Index = AddVertex(Position, Normal, DataVertex.NormalWeight, true);
		}

		IndexRemap.emplace_back(Index);
	}

	mConditionalVertices.reserve(mConditionalVertices.size() + Data.mConditionalVertices.size());
	std::vector<quint32> ConditionalRemap;
	ConditionalRemap.reserve(Data.mConditionalVertices.size());

	for (const lcMeshLoaderConditionalVertex& DataVertex : Data.mConditionalVertices)
	{
		lcVector3 Position[4];

		Position[0] = lcMul31(DataVertex.Position[0], Transform);
		Position[1] = lcMul31(DataVertex.Position[1], Transform);
		Position[2] = lcMul31(DataVertex.Position[2], Transform);
		Position[3] = lcMul31(DataVertex.Position[3], Transform);

		const int Index = AddConditionalVertex(Position);
		ConditionalRemap.emplace_back(Index);
	}

	for (const std::unique_ptr<lcMeshLoaderSection>& SrcSection : Data.mSections)
	{
		const quint32 ColorCode = SrcSection->mMaterial->Color == 16 ? CurrentColorCode : SrcSection->mMaterial->Color;
		lcMeshPrimitiveType PrimitiveType = SrcSection->mPrimitiveType;
		lcMeshLoaderSection* DstSection;

		if (SrcSection->mMaterial->Type != lcMeshLoaderMaterialType::Solid)
		{
			lcMeshLoaderTextureParams DstTextureMap;

			if (TextureMap)
				DstTextureMap = *TextureMap;
			else
				DstTextureMap = *SrcSection->mMaterial;

			for (lcVector3& Point : DstTextureMap.Points)
				Point = lcMul31(Point, Transform);

			DstSection = AddSection(PrimitiveType, mMeshData->GetTexturedMaterial(ColorCode, DstTextureMap));
		}
		else if (TextureMap && SrcSection->mPrimitiveType == LC_MESH_TRIANGLES)
		{
			PrimitiveType = LC_MESH_TEXTURED_TRIANGLES;

			DstSection = AddSection(PrimitiveType, mMeshData->GetTexturedMaterial(ColorCode, *TextureMap));
		}
		else
		{
			DstSection = AddSection(PrimitiveType, mMeshData->GetMaterial(ColorCode));
		}

		DstSection->mIndices.reserve(DstSection->mIndices.size() + SrcSection->mIndices.size());

		if (PrimitiveType == LC_MESH_CONDITIONAL_LINES)
		{
			for (const quint32 Index : SrcSection->mIndices)
				DstSection->mIndices.emplace_back(ConditionalRemap[Index]);
		}
		else if (!InvertWinding || (PrimitiveType == LC_MESH_LINES))
		{
			for (const quint32 Index : SrcSection->mIndices)
				DstSection->mIndices.emplace_back(IndexRemap[Index]);
		}
		else
		{
			for (size_t IndexIdx = 0; IndexIdx < SrcSection->mIndices.size(); IndexIdx += 3)
			{
				DstSection->mIndices.emplace_back(IndexRemap[SrcSection->mIndices[IndexIdx + 2]]);
				DstSection->mIndices.emplace_back(IndexRemap[SrcSection->mIndices[IndexIdx + 1]]);
				DstSection->mIndices.emplace_back(IndexRemap[SrcSection->mIndices[IndexIdx + 0]]);
			}
		}
	}
}

void lcMeshLoaderTypeData::AddMeshDataNoDuplicateCheck(const lcMeshLoaderTypeData& Data, const lcMatrix44& Transform, quint32 CurrentColorCode, bool InvertWinding, bool InvertNormals, lcMeshLoaderTextureMap* TextureMap)
{
	const std::vector<lcMeshLoaderVertex>& DataVertices = Data.mVertices;
	quint32 BaseIndex;
	const lcMatrix33 NormalTransform = lcMatrix33Transpose(lcMatrix33(lcMatrix44Inverse(Transform)));

	BaseIndex = static_cast<quint32>(mVertices.size());

	mVertices.reserve(mVertices.size() + DataVertices.size());

	for (const lcMeshLoaderVertex& SrcVertex : DataVertices)
	{
		lcMeshLoaderVertex& DstVertex = mVertices.emplace_back();
		DstVertex.Position = lcMul31(SrcVertex.Position, Transform);
		DstVertex.Normal = lcNormalize(lcMul(SrcVertex.Normal, NormalTransform));
		if (InvertNormals)
			DstVertex.Normal = -DstVertex.Normal;
		DstVertex.NormalWeight = SrcVertex.NormalWeight;
	}

	mConditionalVertices.reserve(mConditionalVertices.size() + Data.mConditionalVertices.size());
	const quint32 BaseConditional = static_cast<quint32>(mConditionalVertices.size());

	for (const lcMeshLoaderConditionalVertex& DataVertex : Data.mConditionalVertices)
	{
		lcMeshLoaderConditionalVertex& Vertex = mConditionalVertices.emplace_back();

		Vertex.Position[0] = lcMul31(DataVertex.Position[0], Transform);
		Vertex.Position[1] = lcMul31(DataVertex.Position[1], Transform);
		Vertex.Position[2] = lcMul31(DataVertex.Position[2], Transform);
		Vertex.Position[3] = lcMul31(DataVertex.Position[3], Transform);
	}

	for (const std::unique_ptr<lcMeshLoaderSection>& SrcSection : Data.mSections)
	{
		const quint32 ColorCode = SrcSection->mMaterial->Color == 16 ? CurrentColorCode : SrcSection->mMaterial->Color;
		lcMeshPrimitiveType PrimitiveType = SrcSection->mPrimitiveType;
		lcMeshLoaderSection* DstSection;

		if (SrcSection->mMaterial->Type != lcMeshLoaderMaterialType::Solid)
		{
			lcMeshLoaderTextureParams DstTextureMap;

			if (TextureMap)
				DstTextureMap = *TextureMap;
			else
				DstTextureMap = *SrcSection->mMaterial;

			for (lcVector3& Point : DstTextureMap.Points)
				Point = lcMul31(Point, Transform);

			DstSection = AddSection(PrimitiveType, mMeshData->GetTexturedMaterial(ColorCode, DstTextureMap));
		}
		else if (TextureMap && SrcSection->mPrimitiveType == LC_MESH_TRIANGLES)
		{
			PrimitiveType = LC_MESH_TEXTURED_TRIANGLES;

			DstSection = AddSection(PrimitiveType, mMeshData->GetTexturedMaterial(ColorCode, *TextureMap));
		}
		else
		{
			DstSection = AddSection(PrimitiveType, mMeshData->GetMaterial(ColorCode));
		}

		DstSection->mIndices.reserve(DstSection->mIndices.size() + SrcSection->mIndices.size());

		if (PrimitiveType == LC_MESH_CONDITIONAL_LINES)
		{
			for (const quint32 Index : SrcSection->mIndices)
				DstSection->mIndices.emplace_back(BaseConditional + Index);
		}
		else if (!InvertWinding || (PrimitiveType == LC_MESH_LINES))
		{
			for (const quint32 Index : SrcSection->mIndices)
				DstSection->mIndices.emplace_back(BaseIndex + Index);
		}
		else
		{
			for (size_t IndexIdx = 0; IndexIdx < SrcSection->mIndices.size(); IndexIdx += 3)
			{
				DstSection->mIndices.emplace_back(BaseIndex + SrcSection->mIndices[IndexIdx + 2]);
				DstSection->mIndices.emplace_back(BaseIndex + SrcSection->mIndices[IndexIdx + 1]);
				DstSection->mIndices.emplace_back(BaseIndex + SrcSection->mIndices[IndexIdx + 0]);
			}
		}
	}
}

void lcLibraryMeshData::AddVertices(lcMeshDataType MeshDataType, size_t VertexCount, int* BaseVertex, lcMeshLoaderVertex** VertexBuffer)
{
	std::vector<lcMeshLoaderVertex>& Vertices = mData[MeshDataType].mVertices;
	int CurrentSize = static_cast<int>(Vertices.size());

	Vertices.resize(CurrentSize + VertexCount);

	*BaseVertex = CurrentSize;
	*VertexBuffer = &Vertices[CurrentSize];
}

void lcLibraryMeshData::AddIndices(lcMeshDataType MeshDataType, lcMeshPrimitiveType PrimitiveType, quint32 ColorCode, size_t IndexCount, quint32** IndexBuffer)
{
	lcMeshLoaderSection* Section = mData[MeshDataType].AddSection(PrimitiveType, GetMaterial(ColorCode));
	std::vector<quint32>& Indices = Section->mIndices;
	const size_t CurrentSize = Indices.size();

	Indices.resize(CurrentSize + IndexCount);

	*IndexBuffer = &Indices[CurrentSize];
}

void lcLibraryMeshData::AddMeshData(const lcLibraryMeshData& Data, const lcMatrix44& Transform, quint32 CurrentColorCode, bool InvertWinding, bool InvertNormals, lcMeshLoaderTextureMap* TextureMap, lcMeshDataType OverrideDestIndex)
{
	for (int MeshDataIdx = 0; MeshDataIdx < LC_NUM_MESHDATA_TYPES; MeshDataIdx++)
	{
		const int DestIndex = OverrideDestIndex == LC_MESHDATA_SHARED ? MeshDataIdx : OverrideDestIndex;
		mData[DestIndex].AddMeshData(Data.mData[MeshDataIdx], Transform, CurrentColorCode, InvertWinding, InvertNormals, TextureMap);
	}

	mHasTexturedGeometry |= (Data.mHasTexturedGeometry || TextureMap);
	mHasTexmapDirectives |= Data.mHasTexmapDirectives;
}

void lcLibraryMeshData::AddMeshDataNoDuplicateCheck(const lcLibraryMeshData& Data, const lcMatrix44& Transform, quint32 CurrentColorCode, bool InvertWinding, bool InvertNormals, lcMeshLoaderTextureMap* TextureMap, lcMeshDataType OverrideDestIndex)
{
	for (int MeshDataIdx = 0; MeshDataIdx < LC_NUM_MESHDATA_TYPES; MeshDataIdx++)
	{
		const int DestIndex = OverrideDestIndex == LC_MESHDATA_SHARED ? MeshDataIdx : OverrideDestIndex;
		mData[DestIndex].AddMeshDataNoDuplicateCheck(Data.mData[MeshDataIdx], Transform, CurrentColorCode, InvertWinding, InvertNormals, TextureMap);
	}

	mHasTexturedGeometry |= (Data.mHasTexturedGeometry || TextureMap);
	mHasTexmapDirectives |= Data.mHasTexmapDirectives;
}

lcMeshLoaderMaterial* lcLibraryMeshData::GetMaterial(quint32 ColorCode)
{
	for (const std::unique_ptr<lcMeshLoaderMaterial>& Material : mMaterials)
		if (Material->Type == lcMeshLoaderMaterialType::Solid && Material->Color == ColorCode)
			return Material.get();

	lcMeshLoaderMaterial* Material = new lcMeshLoaderMaterial();
	mMaterials.emplace_back(Material);

	Material->Type = lcMeshLoaderMaterialType::Solid;
	Material->Color = ColorCode;

	return Material;
}

lcMeshLoaderMaterial* lcLibraryMeshData::GetTexturedMaterial(quint32 ColorCode, const lcMeshLoaderTextureParams& TextureMap)
{
	for (const std::unique_ptr<lcMeshLoaderMaterial>& Material : mMaterials)
	{
		if (Material->Type != TextureMap.Type || Material->Color != ColorCode)
			continue;

		if (strcmp(Material->Name, TextureMap.Name))
			continue;

		if (Material->Points[0] != TextureMap.Points[0] || Material->Points[1] != TextureMap.Points[1] || Material->Points[2] != TextureMap.Points[2])
			continue;

		if (Material->Type == lcMeshLoaderMaterialType::Cylindrical)
		{
			if (Material->Angles[0] != TextureMap.Angles[0])
				continue;
		}
		else if (Material->Type == lcMeshLoaderMaterialType::Spherical)
		{
			if (Material->Angles[0] != TextureMap.Angles[0] || Material->Angles[1] != TextureMap.Angles[1])
				continue;
		}

		return Material.get();
	}

	lcMeshLoaderMaterial* Material = new lcMeshLoaderMaterial();
	mMaterials.emplace_back(Material);

	Material->Type = TextureMap.Type;
	Material->Color = ColorCode;
	Material->Points[0] = TextureMap.Points[0];
	Material->Points[1] = TextureMap.Points[1];
	Material->Points[2] = TextureMap.Points[2];
	Material->Angles[0] = TextureMap.Angles[0];
	Material->Angles[1] = TextureMap.Angles[1];
	lcstrcpy(Material->Name, TextureMap.Name);

	return Material;
}

quint32 lcLibraryMeshData::AddTexturedVertex(const lcVector3& Position, const lcVector3& Normal, const lcVector2& TexCoords)
{
	for (int VertexIndex = static_cast<int>(mTexturedVertices.size()) - 1; VertexIndex >= 0; VertexIndex--)
	{
		const lcMeshLoaderTexturedVertex& Vertex = mTexturedVertices[VertexIndex];

		if (Vertex.Position == Position && Vertex.Normal == Normal && Vertex.TexCoords == TexCoords)
			return VertexIndex;
	}

	lcMeshLoaderTexturedVertex& Vertex = mTexturedVertices.emplace_back();

	Vertex.Position = Position;
	Vertex.Normal = Normal;
	Vertex.TexCoords = TexCoords;

	return static_cast<quint32>(mTexturedVertices.size()) - 1;
}

void lcLibraryMeshData::GeneratePlanarTexcoords(lcMeshLoaderSection* Section, const lcMeshLoaderTypeData& Data)
{
	const lcMeshLoaderMaterial* Material = Section->mMaterial;
	lcVector4 Planes[2];

	for (int EdgeIdx = 0; EdgeIdx < 2; EdgeIdx++)
	{
		lcVector3 Normal = Material->Points[EdgeIdx + 1] - Material->Points[0];
		const float Length = lcLength(Normal);
		Normal /= Length;

		Planes[EdgeIdx].x = Normal.x / Length;
		Planes[EdgeIdx].y = Normal.y / Length;
		Planes[EdgeIdx].z = Normal.z / Length;
		Planes[EdgeIdx].w = -lcDot(Normal, Material->Points[0]) / Length;
	}

	for (quint32& Index : Section->mIndices)
	{
		const lcMeshLoaderVertex& SrcVertex = Data.mVertices[Index];

		const lcVector2 TexCoords(lcDot3(SrcVertex.Position, Planes[0]) + Planes[0].w, lcDot3(SrcVertex.Position, Planes[1]) + Planes[1].w);

		Index = AddTexturedVertex(SrcVertex.Position, SrcVertex.Normal, TexCoords);
	}
}

void lcLibraryMeshData::GenerateCylindricalTexcoords(lcMeshLoaderSection* Section, const lcMeshLoaderTypeData& Data)
{
	const lcMeshLoaderMaterial* Material = Section->mMaterial;
	const lcVector3 Up = Material->Points[0] - Material->Points[1];
	const float UpLength = lcLength(Up);
	const lcVector3 Front = lcNormalize(Material->Points[2] - Material->Points[1]);
	const lcVector3 Plane1Normal = Up / UpLength;
	const lcVector3 Plane2Normal = lcNormalize(lcCross(Front, Up));
	const lcVector4 FrontPlane = lcVector4(Front, -lcDot(Front, Material->Points[1]));
	const lcVector4 Plane1 = lcVector4(Plane1Normal, -lcDot(Plane1Normal, Material->Points[1]));
	const lcVector4 Plane2 = lcVector4(Plane2Normal, -lcDot(Plane2Normal, Material->Points[1]));
	const float Angle = 360.0f / Material->Angles[0];

	for (size_t TriangleIndex = 0; TriangleIndex < Section->mIndices.size(); TriangleIndex += 3)
	{
		const lcVector3 Positions[3] =
		{
			Data.mVertices[Section->mIndices[TriangleIndex + 0]].Position,
			Data.mVertices[Section->mIndices[TriangleIndex + 1]].Position,
			Data.mVertices[Section->mIndices[TriangleIndex + 2]].Position
		};

		lcVector2 TexCoords[3];

		for (int CornerIndex = 0; CornerIndex < 3; CornerIndex++)
		{
			const float DotPlane1 = lcDot(lcVector4(Positions[CornerIndex], 1.0f), Plane1);
			const lcVector3 PointInPlane1 = Positions[CornerIndex] - lcVector3(Plane1) * DotPlane1;
			const float DotFrontPlane = lcDot(lcVector4(PointInPlane1, 1.0f), FrontPlane);
			const float DotPlane2 = lcDot(lcVector4(PointInPlane1, 1.0f), Plane2);
			const float Angle1 = atan2f(DotPlane2, DotFrontPlane) / LC_PI * Angle;

			TexCoords[CornerIndex].x = lcClamp(0.5f + 0.5f * Angle1, 0.0f, 1.0f);
			TexCoords[CornerIndex].y = DotPlane1 / UpLength;
		}

		lcCheckTexCoordsWrap(Plane2, Positions, TexCoords);

		for (int CornerIndex = 0; CornerIndex < 3; CornerIndex++)
			Section->mIndices[TriangleIndex + CornerIndex] = AddTexturedVertex(Positions[CornerIndex], Data.mVertices[Section->mIndices[TriangleIndex + CornerIndex]].Normal, TexCoords[CornerIndex]);
	}
}

void lcLibraryMeshData::GenerateSphericalTexcoords(lcMeshLoaderSection* Section, const lcMeshLoaderTypeData& Data)
{
	const lcMeshLoaderMaterial* Material = Section->mMaterial;
	const lcVector3 Front = lcNormalize(Material->Points[1] - Material->Points[0]);
	const lcVector3 Plane1Normal = lcNormalize(lcCross(Front, Material->Points[2] - Material->Points[0]));
	const lcVector3 Plane2Normal = lcNormalize(lcCross(Plane1Normal, Front));
	const lcVector4 FrontPlane = lcVector4(Front, -lcDot(Front, Material->Points[0]));
	const lcVector3 Center = Material->Points[0];
	const lcVector4 Plane1 = lcVector4(Plane1Normal, -lcDot(Plane1Normal, Material->Points[0]));
	const lcVector4 Plane2 = lcVector4(Plane2Normal, -lcDot(Plane2Normal, Material->Points[0]));
	const float Angle1 = 360.0f / Material->Angles[0];
	const float Angle2 = 180.0f / Material->Angles[1];

	for (size_t TriangleIndex = 0; TriangleIndex < Section->mIndices.size(); TriangleIndex += 3)
	{
		const lcVector3 Positions[3] =
		{
			Data.mVertices[Section->mIndices[TriangleIndex + 0]].Position,
			Data.mVertices[Section->mIndices[TriangleIndex + 1]].Position,
			Data.mVertices[Section->mIndices[TriangleIndex + 2]].Position
		};

		lcVector2 TexCoords[3];

		for (int CornerIndex = 0; CornerIndex < 3; CornerIndex++)
		{
			const lcVector3 VertexDir = Positions[CornerIndex] - Center;

			const float DotPlane1 = lcDot(lcVector4(Positions[CornerIndex], 1.0f), Plane1);
			const lcVector3 PointInPlane1 = Positions[CornerIndex] - lcVector3(Plane1) * DotPlane1;
			const float DotFrontPlane = lcDot(lcVector4(PointInPlane1, 1.0f), FrontPlane);
			const float DotPlane2 = lcDot(lcVector4(PointInPlane1, 1.0f), Plane2);

			const float AngleX = atan2f(DotPlane2, DotFrontPlane) / LC_PI * Angle1;
			TexCoords[CornerIndex].x = 0.5f + 0.5f * AngleX;

			const float VertexDirLength = lcLength(VertexDir);
			const float Dot = VertexDirLength > LC_EPSILON ? lcClamp(DotPlane1 / VertexDirLength, -1.0f, 1.0f) : 0.0f;
			const float AngleY = asinf(Dot) / LC_PI * Angle2;
			TexCoords[CornerIndex].y = 0.5f - AngleY;
		}

		lcCheckTexCoordsWrap(Plane2, Positions, TexCoords);
		lcCheckTexCoordsPole(FrontPlane, Plane2, Positions, TexCoords);

		for (int CornerIndex = 0; CornerIndex < 3; CornerIndex++)
			Section->mIndices[TriangleIndex + CornerIndex] = AddTexturedVertex(Positions[CornerIndex], Data.mVertices[Section->mIndices[TriangleIndex + CornerIndex]].Normal, TexCoords[CornerIndex]);
	}
}

void lcLibraryMeshData::GenerateTexturedVertices()
{
	for (lcMeshLoaderTypeData& Data : mData)
	{
		for (const std::unique_ptr<lcMeshLoaderSection>& Section : Data.mSections)
		{
			switch (Section->mMaterial->Type)
			{
				case lcMeshLoaderMaterialType::Solid:
					break;

				case lcMeshLoaderMaterialType::Planar:
					GeneratePlanarTexcoords(Section.get(), Data);
					break;

				case lcMeshLoaderMaterialType::Cylindrical:
					GenerateCylindricalTexcoords(Section.get(), Data);
					break;

				case lcMeshLoaderMaterialType::Spherical:
					GenerateSphericalTexcoords(Section.get(), Data);
					break;
			}
		}
	}
}

lcMesh* lcLibraryMeshData::CreateMesh(const std::atomic_bool* Cancelled)
{
	if (Cancelled && Cancelled->load(std::memory_order_relaxed))
		return nullptr;

	lcMesh* Mesh = new lcMesh();

	int BaseVertices[LC_NUM_MESHDATA_TYPES];
	int NumVertices = 0;
	int ConditionalVertexCount = 0;

	for (int MeshDataIdx = 0; MeshDataIdx < LC_NUM_MESHDATA_TYPES; MeshDataIdx++)
	{
		BaseVertices[MeshDataIdx] = NumVertices;
		NumVertices += static_cast<int>(mData[MeshDataIdx].mVertices.size());

		for (const std::unique_ptr<lcMeshLoaderSection>& Section : mData[MeshDataIdx].mSections)
			if (Section->mPrimitiveType == LC_MESH_CONDITIONAL_LINES)
				ConditionalVertexCount += static_cast<int>(Section->mIndices.size());
	}

	if (mHasTexturedGeometry)
		GenerateTexturedVertices();

	quint16 NumSections[LC_NUM_MESH_LODS];
	int NumIndices = 0;

	std::vector<lcMeshLoaderFinalSection> FinalSections[LC_NUM_MESH_LODS];

	for (int LodIdx = 0; LodIdx < LC_NUM_MESH_LODS; LodIdx++)
	{
		auto AddFinalSection = [](lcMeshLoaderSection* Section, std::vector<lcMeshLoaderFinalSection>& Sections)
		{
			for (const lcMeshLoaderFinalSection& FinalSection : Sections)
				if (FinalSection.PrimitiveType == Section->mPrimitiveType && FinalSection.Color == Section->mMaterial->Color && !strcmp(FinalSection.Name, Section->mMaterial->Name))
					return;

			lcMeshLoaderFinalSection& FinalSection = Sections.emplace_back();

			FinalSection.PrimitiveType = Section->mPrimitiveType;
			FinalSection.Color = Section->mMaterial->Color;
			lcstrcpy(FinalSection.Name, Section->mMaterial->Name);
		};

		for (const std::unique_ptr<lcMeshLoaderSection>& Section : mData[LC_MESHDATA_SHARED].mSections)
		{
			if (Section->mPrimitiveType != LC_MESH_CONDITIONAL_LINES)
				NumIndices += static_cast<int>(Section->mIndices.size());

			AddFinalSection(Section.get(), FinalSections[LodIdx]);
		}

		for (const std::unique_ptr<lcMeshLoaderSection>& Section : mData[LodIdx].mSections)
		{
			if (Section->mPrimitiveType != LC_MESH_CONDITIONAL_LINES)
				NumIndices += static_cast<int>(Section->mIndices.size());

			AddFinalSection(Section.get(), FinalSections[LodIdx]);
		}

		if (FinalSections[LodIdx].size() > std::numeric_limits<quint16>::max())
		{
			delete Mesh;
			return nullptr;
		}

		NumSections[LodIdx] = static_cast<quint16>(FinalSections[LodIdx].size());
	}

	if (Cancelled && Cancelled->load(std::memory_order_relaxed))
	{
		delete Mesh;
		return nullptr;
	}

	Mesh->Create(NumSections, NumVertices, static_cast<int>(mTexturedVertices.size()), ConditionalVertexCount, NumIndices);

	if ((Mesh->mVertexDataSize && !Mesh->mVertexData) || (Mesh->mIndexDataSize && !Mesh->mIndexData))
	{
		delete Mesh;
		return nullptr;
	}

	lcVertex* DstVerts = (lcVertex*)Mesh->mVertexData;

	for (const lcMeshLoaderTypeData& Data : mData)
	{
		if (Cancelled && Cancelled->load(std::memory_order_relaxed))
		{
			delete Mesh;
			return nullptr;
		}

		size_t VertexIndex = 0;

		for (const lcMeshLoaderVertex& SrcVertex : Data.mVertices)
		{
			if ((VertexIndex++ & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
			{
				delete Mesh;
				return nullptr;
			}

			lcVertex& DstVertex = *DstVerts++;

			DstVertex.Position = lcVector3LDrawToLeoCAD(SrcVertex.Position);
			DstVertex.Normal = lcPackNormal(lcVector3LDrawToLeoCAD(SrcVertex.Normal));
		}
	}

	lcVertexTextured* DstTexturedVerts = (lcVertexTextured*)DstVerts;

	if (mHasTexturedGeometry)
	{
		size_t VertexIndex = 0;

		for (const lcMeshLoaderTexturedVertex& SrcVertex : mTexturedVertices)
		{
			if ((VertexIndex++ & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
			{
				delete Mesh;
				return nullptr;
			}

			lcVertexTextured& DstVertex = *DstTexturedVerts++;

			DstVertex.Position = lcVector3LDrawToLeoCAD(SrcVertex.Position);
			DstVertex.Normal = lcPackNormal(lcVector3LDrawToLeoCAD(SrcVertex.Normal));
			DstVertex.TexCoord = SrcVertex.TexCoords;
		}
	}

	bool SectionsWritten;

	if (Mesh->mIndexType == GL_UNSIGNED_SHORT)
		SectionsWritten = WriteSections<quint16>(Mesh, FinalSections, BaseVertices, Cancelled);
	else
		SectionsWritten = WriteSections<quint32>(Mesh, FinalSections, BaseVertices, Cancelled);

	if (!SectionsWritten)
	{
		delete Mesh;
		return nullptr;
	}

	if (Cancelled && Cancelled->load(std::memory_order_relaxed))
	{
		delete Mesh;
		return nullptr;
	}

	// Pack each color/material group as high, shared, low. Either LOD then
	// occupies one contiguous range without duplicating the shared vertices.
	std::vector<lcMeshLoaderFinalSection> ConditionalSections;
	for (int LodIdx = 0; LodIdx < LC_NUM_MESH_LODS; LodIdx++)
		for (const lcMeshLoaderFinalSection& Section : FinalSections[LodIdx])
		{
			if (Section.PrimitiveType != LC_MESH_CONDITIONAL_LINES)
				continue;

			const auto SameSection = [&Section](const lcMeshLoaderFinalSection& Other)
			{
				return Section.Color == Other.Color && !strcmp(Section.Name, Other.Name);
			};
			if (std::find_if(ConditionalSections.begin(), ConditionalSections.end(), SameSection) == ConditionalSections.end())
				ConditionalSections.push_back(Section);
		}

	lcVertexConditional* const ConditionalVertices = (lcVertexConditional*)DstTexturedVerts;
	int ConditionalOffset = 0;
	for (const lcMeshLoaderFinalSection& FinalSection : ConditionalSections)
	{
		if (Cancelled && Cancelled->load(std::memory_order_relaxed))
		{
			delete Mesh;
			return nullptr;
		}
		const auto AppendVertices = [this, &FinalSection, &ConditionalOffset, ConditionalVertices](lcMeshDataType DataType)
		{
			const lcMeshLoaderTypeData& Data = mData[DataType];
			for (const std::unique_ptr<lcMeshLoaderSection>& Section : Data.mSections)
			{
				if (Section->mPrimitiveType != LC_MESH_CONDITIONAL_LINES || Section->mMaterial->Color != FinalSection.Color || strcmp(Section->mMaterial->Name, FinalSection.Name))
					continue;

				for (const quint32 Index : Section->mIndices)
				{
					const lcMeshLoaderConditionalVertex& SrcVertex = Data.mConditionalVertices[Index];
					lcVertexConditional& DstVertex = ConditionalVertices[ConditionalOffset++];
					DstVertex.Position1 = lcVector3LDrawToLeoCAD(SrcVertex.Position[0]);
					DstVertex.Position2 = lcVector3LDrawToLeoCAD(SrcVertex.Position[1]);
					DstVertex.Position3 = lcVector3LDrawToLeoCAD(SrcVertex.Position[2]);
					DstVertex.Position4 = lcVector3LDrawToLeoCAD(SrcVertex.Position[3]);
				}
			}
		};

		const int HighStart = ConditionalOffset;
		AppendVertices(LC_MESHDATA_HIGH);
		const int SharedStart = ConditionalOffset;
		AppendVertices(LC_MESHDATA_SHARED);
		const int LowStart = ConditionalOffset;
		AppendVertices(LC_MESHDATA_LOW);

		for (int LodIdx = 0; LodIdx < LC_NUM_MESH_LODS; LodIdx++)
			for (size_t SectionIdx = 0; SectionIdx < FinalSections[LodIdx].size(); SectionIdx++)
			{
				const lcMeshLoaderFinalSection& Section = FinalSections[LodIdx][SectionIdx];
				if (Section.PrimitiveType != LC_MESH_CONDITIONAL_LINES || Section.Color != FinalSection.Color || strcmp(Section.Name, FinalSection.Name))
					continue;

				lcMeshSection& DstSection = Mesh->mLods[LodIdx].Sections[SectionIdx];
				DstSection.DrawOffset = LodIdx == LC_MESH_LOD_HIGH ? HighStart : SharedStart;
				DstSection.DrawCount = LodIdx == LC_MESH_LOD_HIGH ? LowStart - HighStart : ConditionalOffset - SharedStart;
			}
	}

	if (mHasStyleStud)
		Mesh->mFlags |= lcMeshFlag::HasStyleStud;

	if (Cancelled && Cancelled->load(std::memory_order_relaxed))
	{
		delete Mesh;
		return nullptr;
	}

	if (!UpdateMeshBoundingBox(Mesh, Cancelled))
	{
		delete Mesh;
		return nullptr;
	}

	return Mesh;
}

template<typename IndexType>
bool lcLibraryMeshData::WriteSections(lcMesh* Mesh, const std::vector<lcMeshLoaderFinalSection> (&FinalSections)[LC_NUM_MESH_LODS], int(&BaseVertices)[LC_NUM_MESHDATA_TYPES], const std::atomic_bool* Cancelled)
{
	int NumIndices = 0;

	for (int LodIdx = 0; LodIdx < LC_NUM_MESH_LODS; LodIdx++)
	{
		for (size_t SectionIndex = 0; SectionIndex < FinalSections[LodIdx].size(); SectionIndex++)
		{
			if (Cancelled && Cancelled->load(std::memory_order_relaxed))
				return false;

			const lcMeshLoaderFinalSection& FinalSection = FinalSections[LodIdx][SectionIndex];
			lcMeshSection& DstSection = Mesh->mLods[LodIdx].Sections[SectionIndex];

			DstSection.ColorIndex = static_cast<int>(FinalSection.Color);
			DstSection.PrimitiveType = FinalSection.PrimitiveType;
			DstSection.DrawCount = 0;
			DstSection.TextureName = QString::fromLatin1(FinalSection.Name);

			DstSection.DrawOffset = NumIndices * sizeof(IndexType);

			IndexType* Index = Mesh->mIndexDataSize ? (IndexType*)Mesh->mIndexData + NumIndices : nullptr;

			const auto AddSection = [&DstSection, &Index, &BaseVertices, Cancelled](lcMeshLoaderSection* SrcSection, lcMeshDataType SrcDataType)
			{
				if (!Index && DstSection.PrimitiveType != LC_MESH_CONDITIONAL_LINES)
					return SrcSection->mIndices.empty();

				switch (DstSection.PrimitiveType)
				{
					case LC_MESH_LINES:
					case LC_MESH_TRIANGLES:
					{
						const IndexType BaseVertex = BaseVertices[SrcDataType];

						for (size_t IndexIdx = 0; IndexIdx < SrcSection->mIndices.size(); IndexIdx++)
						{
							if ((IndexIdx & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
								return false;

							*Index++ = BaseVertex + SrcSection->mIndices[IndexIdx];
						}
					}
					break;

					case LC_MESH_CONDITIONAL_LINES:
						return true;

					case LC_MESH_TEXTURED_TRIANGLES:
					{
						for (size_t IndexIdx = 0; IndexIdx < SrcSection->mIndices.size(); IndexIdx++)
						{
							if ((IndexIdx & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
								return false;

							*Index++ = SrcSection->mIndices[IndexIdx];
						}
					}
					break;

					case LC_MESH_NUM_PRIMITIVE_TYPES:
						break;
				}

				DstSection.DrawCount += static_cast<int>(SrcSection->mIndices.size());

				return true;
			};

			for (const std::unique_ptr<lcMeshLoaderSection>& Section : mData[LC_MESHDATA_SHARED].mSections)
				if (FinalSection.PrimitiveType == Section->mPrimitiveType && FinalSection.Color == Section->mMaterial->Color && !strcmp(FinalSection.Name, Section->mMaterial->Name))
					if (!AddSection(Section.get(), LC_MESHDATA_SHARED))
						return false;

			const lcMeshDataType MeshDataType = (LodIdx == LC_MESH_LOD_LOW) ? LC_MESHDATA_LOW : LC_MESHDATA_HIGH;

			for (const std::unique_ptr<lcMeshLoaderSection>& Section : mData[MeshDataType].mSections)
				if (FinalSection.PrimitiveType == Section->mPrimitiveType && FinalSection.Color == Section->mMaterial->Color && !strcmp(FinalSection.Name, Section->mMaterial->Name))
					if (!AddSection(Section.get(), MeshDataType))
						return false;

			if (DstSection.PrimitiveType != LC_MESH_TRIANGLES && DstSection.PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
				Mesh->mFlags |= lcMeshFlag::HasLines;

			if (DstSection.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES)
				Mesh->mFlags |= lcMeshFlag::HasTexture;

			NumIndices += DstSection.DrawCount;
		}
	}

	return true;
}

bool lcLibraryMeshData::UpdateMeshBoundingBox(lcMesh* Mesh, const std::atomic_bool* Cancelled)
{
	lcVector3 MeshMin(FLT_MAX, FLT_MAX, FLT_MAX), MeshMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	bool UpdatedBoundingBox = false;

	for (int LodIdx = 0; LodIdx < LC_NUM_MESH_LODS; LodIdx++)
	{
		lcMeshLod& Lod = Mesh->mLods[LodIdx];

		for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
		{
			if (Cancelled && Cancelled->load(std::memory_order_relaxed))
				return false;

			lcMeshSection& Section = Lod.Sections[SectionIdx];
			lcVector3 SectionMin(FLT_MAX, FLT_MAX, FLT_MAX), SectionMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);

			if (Mesh->mIndexType == GL_UNSIGNED_SHORT)
			{
				if (!UpdateMeshSectionBoundingBox<quint16>(Mesh, Section, SectionMin, SectionMax, Cancelled))
					return false;
			}
			else
			{
				if (!UpdateMeshSectionBoundingBox<quint32>(Mesh, Section, SectionMin, SectionMax, Cancelled))
					return false;
			}

			Section.BoundingBox.Max = SectionMax;
			Section.BoundingBox.Min = SectionMin;
			Section.Radius = lcLength((SectionMax - SectionMin) / 2.0f);

			if (Section.PrimitiveType == LC_MESH_TRIANGLES || Section.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES)
			{
				UpdatedBoundingBox = true;
				MeshMin = lcMin(SectionMin, MeshMin);
				MeshMax = lcMax(SectionMax, MeshMax);
			}
		}
	}

	if (!UpdatedBoundingBox)
		MeshMin = MeshMax = lcVector3(0.0f, 0.0f, 0.0f);

	Mesh->mBoundingBox.Max = MeshMax;
	Mesh->mBoundingBox.Min = MeshMin;
	Mesh->mRadius = lcLength((MeshMax - MeshMin) / 2.0f);

	return true;
}

template<typename IndexType>
bool lcLibraryMeshData::UpdateMeshSectionBoundingBox(const lcMesh* Mesh, const lcMeshSection& Section, lcVector3& SectionMin, lcVector3& SectionMax, const std::atomic_bool* Cancelled)
{
	switch (Section.PrimitiveType)
	{
		case LC_MESH_LINES:
		case LC_MESH_TRIANGLES:
		{
			const IndexType* IndexBuffer = reinterpret_cast<IndexType*>(static_cast<char*>(Mesh->mIndexData) + Section.DrawOffset);
			const lcVertex* VertexBuffer = Mesh->GetVertexData();

			for (int Index = 0; Index < Section.DrawCount; Index++)
			{
				if ((Index & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
					return false;

				const lcVector3& Position = VertexBuffer[IndexBuffer[Index]].Position;
				SectionMin = lcMin(SectionMin, Position);
				SectionMax = lcMax(SectionMax, Position);
			}
		}
		break;

		case LC_MESH_CONDITIONAL_LINES:
		{
			const lcVertexConditional* VertexBuffer = Mesh->GetConditionalVertexData();

			for (int Index = 0; Index < Section.DrawCount; Index++)
			{
				if ((Index & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
					return false;

				const lcVector3& Position = VertexBuffer[Section.DrawOffset + Index].Position1;
				SectionMin = lcMin(SectionMin, Position);
				SectionMax = lcMax(SectionMax, Position);
			}
		}
		break;

		case LC_MESH_TEXTURED_TRIANGLES:
		{
			const IndexType* IndexBuffer = reinterpret_cast<IndexType*>(static_cast<char*>(Mesh->mIndexData) + Section.DrawOffset);
			const lcVertexTextured* VertexBuffer = Mesh->GetTexturedVertexData();

			for (int Index = 0; Index < Section.DrawCount; Index++)
			{
				if ((Index & 1023) == 0 && Cancelled && Cancelled->load(std::memory_order_relaxed))
					return false;

				const lcVector3& Position = VertexBuffer[IndexBuffer[Index]].Position;
				SectionMin = lcMin(SectionMin, Position);
				SectionMax = lcMax(SectionMax, Position);
			}
		}
		break;

		case LC_MESH_NUM_PRIMITIVE_TYPES:
			break;
	}

	return true;
}

lcMeshLoader::lcMeshLoader(lcLibraryMeshData& MeshData, Project* CurrentProject, lcMeshLoaderFlags Flags)
	: mCurrentProject(CurrentProject), mMeshData(MeshData), mFlags(Flags)
{
	MeshData.SetMeshLoader(this);
}

bool lcMeshLoader::LoadMesh(lcFile& File, lcMeshDataType MeshDataType)
{
	mTextureStack.clear();
	mError.clear();

	return ReadMeshData(File, lcMatrix44Identity(), 16, false, MeshDataType);
}

std::vector<std::string> lcMeshLoader::GetTextureReferences(const QByteArray& FileData)
{
	std::vector<std::string> LongNames;

	return GetTextureReferences(FileData, LongNames);
}

std::vector<std::string> lcMeshLoader::GetTextureReferences(const QByteArray& FileData, std::vector<std::string>& LongNames)
{
	std::vector<std::string> Names;
	const QList<QByteArray> Lines = FileData.split('\n');

	for (int Index = 0; Index < Lines.size(); Index++)
	{
		QString Line = QString::fromUtf8(Lines[Index]).trimmed();
		QTextStream Stream(&Line, QIODevice::ReadOnly);
		QString LineType, Meta, Action, Projection;
		Stream >> LineType >> Meta >> Action >> Projection;

		if (LineType != QLatin1String("0") || Meta != QLatin1String("!TEXMAP") ||
			(Action != QLatin1String("START") && Action != QLatin1String("NEXT")))
			continue;

		if (Action == QLatin1String("NEXT"))
		{
			int Next = Index + 1;

			while (Next < Lines.size() && Lines[Next].trimmed().isEmpty())
				Next++;

			if (Next == Lines.size())
				continue;

			QString NextLine = QString::fromUtf8(Lines[Next]);
			QTextStream NextStream(&NextLine, QIODevice::ReadOnly);
			QString NextType;
			NextStream >> NextType;

			if (NextType == QLatin1String("0"))
				continue;
		}

		int Parameters = 0;

		if (Projection == QLatin1String("PLANAR"))
			Parameters = 9;
		else if (Projection == QLatin1String("CYLINDRICAL"))
			Parameters = 10;
		else if (Projection == QLatin1String("SPHERICAL"))
			Parameters = 11;
		else
			continue;

		bool Valid = true;

		for (int Parameter = 0; Parameter < Parameters; Parameter++)
		{
			QString Token;
			Stream >> Token;
			bool Parsed;
			Token.toFloat(&Parsed);
			Valid &= Parsed;
		}

		if (!Valid)
			continue;

		const QByteArray Text = Stream.readAll().toLatin1();
		char Name[LC_TEXTURE_NAME_LEN];

		const char* End = nullptr;

		if (!ParseTextureName(Text.constData(), Name, sizeof(Name), &End))
		{
			const std::string LongName = Text.trimmed().toStdString();

			if (LongName.size() >= sizeof(Name) && std::find(LongNames.begin(), LongNames.end(), LongName) == LongNames.end())
				LongNames.push_back(LongName);

			continue;
		}

		if (std::find(Names.begin(), Names.end(), Name) == Names.end())
			Names.emplace_back(Name);

		while (*End && *End <= 32)
			End++;

		if (!strncmp(End, "GLOSSMAP", 8) && (!End[8] || End[8] <= 32) &&
			ParseTextureName(End + 8, Name, sizeof(Name), nullptr) && std::find(Names.begin(), Names.end(), Name) == Names.end())
			Names.emplace_back(Name);
	}

	return Names;
}

bool lcMeshLoader::ParseTextureName(const char* Text, char* Name, size_t NameSize, const char** EndOfName)
{
	while (*Text && *Text <= 32)
		Text++;

	const bool Quoted = *Text == '"';

	if (Quoted)
		Text++;

	size_t Length = 0;

	while (*Text && (Quoted ? *Text != '"' : *Text > 32))
	{
		char Character = *Text++;

		if (Character == '\\' && (*Text == '"' || *Text == '\\'))
			Character = *Text++;

		if (Length + 1 >= NameSize || Length + 1 >= LC_TEXTURE_NAME_LEN)
			return false;

		if (Character >= 'a' && Character <= 'z')
			Character += 'A' - 'a';
		else if (Character == '\\')
			Character = '/';

		Name[Length++] = Character;
	}

	if (!Length || (Quoted && *Text != '"'))
		return false;

	Name[Length] = 0;

	if (Length > 4 && !memcmp(Name + Length - 4, ".PNG", 4))
		Name[Length - 4] = 0;

	if (EndOfName)
		*EndOfName = Text + (Quoted ? 1 : 0);

	return true;
}

bool lcMeshLoader::IsTextureBranchActive(const std::vector<lcMeshLoaderTextureMap>& TextureStack, const std::set<std::string>& UnavailableTextures)
{
	for (const lcMeshLoaderTextureMap& Map : TextureStack)
		if (!Map.Active || Map.InFallback != (UnavailableTextures.count(Map.Name) != 0))
			return false;

	return true;
}

bool lcMeshLoader::ApplyTextureMapCommand(const char* Text, const lcMatrix44& Transform, std::vector<lcMeshLoaderTextureMap>& TextureStack,
	size_t StackStart, const std::set<std::string>& UnavailableTextures, QString& Error)
{
	auto Fail = [&Error]()
	{
		Error = QStringLiteral("Malformed TEXMAP declaration.");
		return false;
	};

	char Action[16];
	int Offset = 0;
	if (sscanf(Text, "%15s%n", Action, &Offset) != 1)
		return Fail();

	if (!strcmp(Action, "FALLBACK"))
	{
		if (TextureStack.size() <= StackStart)
			return Fail();

		TextureStack.back().InFallback = true;
		TextureStack.back().HasFallback = true;
		return true;
	}

	if (!strcmp(Action, "END"))
	{
		if (TextureStack.size() <= StackStart)
			return true;

		if (!FinishTextureMap(TextureStack.back(), UnavailableTextures, Error))
			return false;

		TextureStack.pop_back();
		return true;
	}

	const bool Next = !strcmp(Action, "NEXT");
	if (!Next && strcmp(Action, "START"))
		return true;

	Text += Offset;
	char Projection[16];
	if (sscanf(Text, "%15s%n", Projection, &Offset) != 1)
		return Fail();

	Text += Offset;
	lcMeshLoaderTextureMap Map;
	Map.Next = Next;
	Map.Active = IsTextureBranchActive(TextureStack, UnavailableTextures);

	lcVector3 (&Points)[3] = Map.Points;
	if (sscanf(Text, "%f %f %f %f %f %f %f %f %f%n", &Points[0].x, &Points[0].y, &Points[0].z,
		&Points[1].x, &Points[1].y, &Points[1].z, &Points[2].x, &Points[2].y, &Points[2].z, &Offset) != 9)
		return Fail();

	Text += Offset;
	if (!strcmp(Projection, "PLANAR"))
		Map.Type = lcMeshLoaderMaterialType::Planar;
	else if (!strcmp(Projection, "CYLINDRICAL"))
	{
		if (sscanf(Text, "%f%n", &Map.Angles[0], &Offset) != 1)
			return Fail();

		Text += Offset;
		Map.Type = lcMeshLoaderMaterialType::Cylindrical;
	}
	else if (!strcmp(Projection, "SPHERICAL"))
	{
		if (sscanf(Text, "%f %f%n", &Map.Angles[0], &Map.Angles[1], &Offset) != 2)
			return Fail();

		Text += Offset;
		Map.Type = lcMeshLoaderMaterialType::Spherical;
	}
	else
		return Fail();

	if (!ParseTextureName(Text, Map.Name, sizeof(Map.Name), nullptr))
		return Fail();

	for (lcVector3& Point : Points)
		Point = lcMul31(Point, Transform);

	if (!lcIsValidTextureMap(Map))
	{
		Error = QStringLiteral("Invalid TEXMAP projection parameters.");
		return false;
	}

	TextureStack.push_back(Map);
	return true;
}

bool lcMeshLoader::FinishTextureMap(const lcMeshLoaderTextureMap& Map, const std::set<std::string>& UnavailableTextures, QString& Error)
{
	if (Map.Active && UnavailableTextures.count(Map.Name) && !Map.HasFallback)
	{
		Error = tr("Texture '%1' is unavailable and has no fallback geometry.").arg(QString::fromLatin1(Map.Name));

		return false;
	}

	return true;
}

// Reads the rest of a line that didn't fit in the buffer, so that it's not used as another line.
void lcMeshLoader::SkipLongLine(lcFile& File, const char* Buffer, size_t BufferSize)
{
	const size_t Length = strlen(Buffer);

	if (Length + 1 < BufferSize || Buffer[Length - 1] == '\n')
		return;

	char Rest[1024];

	while (File.ReadLine(Rest, sizeof(Rest)))
		if (strchr(Rest, '\n'))
			break;
}

bool lcMeshLoader::ReadMeshData(lcFile& File, const lcMatrix44& CurrentTransform, quint32 CurrentColorCode, bool InvertWinding, lcMeshDataType MeshDataType)
{
	char Buffer[1024];
	char* Line;
	const size_t TextureStackStart = mTextureStack.size();
	bool InvertNext = false;
	bool WindingCCW = !InvertWinding;
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	const bool Optimize = mFlags.testFlag(lcMeshLoaderFlag::Optimize);

	while (File.ReadLine(Buffer, sizeof(Buffer)))
	{
		SkipLongLine(File, Buffer, sizeof(Buffer));

		if (Library->ShouldCancelLoading() || (mCancelled && mCancelled->load(std::memory_order_relaxed)))
			return false;

		bool LastToken = false;
		int LineType;

		Line = Buffer;

		if (sscanf(Line, "%d", &LineType) != 1)
			continue;

		// TEXMAP NEXT is ignored if the next non-blank line is type 0.
		if (LineType == 0 && mTextureStack.size() > TextureStackStart && mTextureStack.back().Next)
			mTextureStack.pop_back();

		if (LineType == 0)
		{
			char* Token = Line;

			while (*Token && *Token <= 32)
				Token++;

			Token++;

			while (*Token && *Token <= 32)
				Token++;

			char* End = Token;
			while (*End && *End > 32)
				End++;

			LastToken = (*End == 0);
			*End = 0;

			if (!strcmp(Token, "!TEXMAP"))
			{
				if (LastToken)
				{
					mError = QStringLiteral("Malformed TEXMAP declaration.");
					return false;
				}

				const size_t PreviousSize = mTextureStack.size();
				if (!ApplyTextureMapCommand(End + 1, CurrentTransform, mTextureStack, TextureStackStart, mUnavailableTextures, mError))
					return false;

				mMeshData.mHasTexmapDirectives |= mTextureStack.size() > PreviousSize;
				continue;
			}
			else if (!strcmp(Token, "BFC"))
			{
				if (!IsTextureBranchActive(mTextureStack, mUnavailableTextures))
					continue;

				while (!LastToken)
				{
					Token = End + 1;

					while (*Token && *Token <= 32)
						Token++;

					End = Token;
					while (*End && *End > 32)
						End++;

					LastToken = (*End == 0);
					*End = 0;

					if (!strcmp(Token, "INVERTNEXT"))
						InvertNext = true;
					else if (!strcmp(Token, "CCW"))
						WindingCCW = !InvertWinding;
					else if (!strcmp(Token, "CW"))
						WindingCCW = InvertWinding;
				}
			}
			else if (!strcmp(Token, "!:"))
			{
				Token += 3;

				Line = Token;

				if (mTextureStack.empty())
					continue;
			}
			else
				continue;
		}

		int ParsedColorCode;
		if (sscanf(Line, "%d %d", &LineType, &ParsedColorCode) != 2)
			continue;

		if (LineType < 1 || LineType > 5)
			continue;

		quint32 ColorCode = static_cast<quint32>(ParsedColorCode);

		if (ColorCode == 0)
		{
			int ParsedHexColorCode;

			if (sscanf(Line, "%d %i", &LineType, &ParsedHexColorCode) != 2)
				continue;

			const quint32 ColorCodeHex = static_cast<quint32>(ParsedHexColorCode);

			if (ColorCode != ColorCodeHex)
				ColorCode = ColorCodeHex | LC_COLOR_DIRECT;
		}

		if (ColorCode == 16)
			ColorCode = CurrentColorCode;

		const bool ConsumeNext = mTextureStack.size() > TextureStackStart && mTextureStack.back().Next;

		if (!IsTextureBranchActive(mTextureStack, mUnavailableTextures))
		{
			if (ConsumeNext)
			{
				if (!FinishTextureMap(mTextureStack.back(), mUnavailableTextures, mError))
					return false;

				mTextureStack.pop_back();
			}

			InvertNext = false;
			continue;
		}

		lcMeshLoaderTextureMap* TextureMap = nullptr;

		if (!mTextureStack.empty() && !mTextureStack.back().InFallback)
			TextureMap = &mTextureStack.back();

		int Dummy;
		lcVector3 Points[4];

		switch (LineType)
		{
		case 1:
		{
			char OriginalFileName[LC_MAXPATH];
			float fm[12];

			if (sscanf(Line, "%d %i %f %f %f %f %f %f %f %f %f %f %f %f %1023s", &LineType, &Dummy, &fm[0], &fm[1], &fm[2], &fm[3], &fm[4], &fm[5], &fm[6], &fm[7], &fm[8], &fm[9], &fm[10], &fm[11], OriginalFileName) != 15)
				break;

			char FileName[LC_MAXPATH];
			lcstrcpy(FileName, OriginalFileName);

			char* Ch;
			for (Ch = FileName; *Ch; Ch++)
			{
				if (*Ch >= 'a' && *Ch <= 'z')
					*Ch = *Ch + 'A' - 'a';
				else if (*Ch == '\\')
					*Ch = '/';
			}

			lcLibraryPrimitive* Primitive = !TextureMap ? Library->FindPrimitive(FileName) : nullptr;
			lcFileSource IncludeSource;
			std::optional<lcResult<lcOpenedLibraryFile>> IncludeFile;

			if (Primitive)
				IncludeSource = Primitive->mSource;
			else
			{
				IncludeFile.emplace(Library->OpenPieceDataFile(FileName));

				if (!*IncludeFile)
				{
					if (!mFlags.testFlag(lcMeshLoaderFlag::RequireAllIncludes))
						break;

					mError = IncludeFile->error();
					return false;
				}

				IncludeSource = IncludeFile->value().Source;
			}

			if (std::find(mActiveSources.begin(), mActiveSources.end(), IncludeSource) != mActiveSources.end())
			{
				mError = tr("Circular include '%1'.").arg(QString::fromLatin1(OriginalFileName));

				return false;
			}

			mActiveSources.push_back(IncludeSource);

			struct IncludeGuard
			{
				std::vector<lcFileSource>& Sources;

				~IncludeGuard()
				{
					Sources.pop_back();
				}
			} RemoveInclude{ mActiveSources };

			lcMatrix44 IncludeTransform(lcVector4(fm[3], fm[6], fm[9], 0.0f), lcVector4(fm[4], fm[7], fm[10], 0.0f), lcVector4(fm[5], fm[8], fm[11], 0.0f), lcVector4(fm[0], fm[1], fm[2], 1.0f));
			IncludeTransform = lcMul(IncludeTransform, CurrentTransform);
			bool Mirror = IncludeTransform.Determinant() < 0.0f;
			bool IncludeLoaded = true;

			if (Primitive)
			{
				// Read shared loading state under the library's primitive lock.
				const lcResult<void> Result = Library->LoadPrimitive(Primitive);

				if (!Result)
				{
					mError = Result.error();
					return false;
				}

				lcLibraryMeshData FallbackData;
				const lcLibraryMeshData* PrimitiveData = &Primitive->mMeshData;

				if (!mUnavailableTextures.empty() && (PrimitiveData->mHasTexturedGeometry || PrimitiveData->mHasTexmapDirectives) && !Primitive->mSubFile)
				{
					// Shared primitive data contains only the preferred branch. Reparse
					// privately so this request cannot change other consumers' geometry.
					lcMeshLoader Loader(FallbackData, mCurrentProject, mFlags);

					Loader.mActiveSources = mActiveSources;
					Loader.SetUnavailableTextures(mUnavailableTextures);
					Loader.SetCancellationFlag(mCancelled);

					lcLibraryPrimitive* LowPrimitive = nullptr;

					if (!PrimitiveData->mData[LC_MESHDATA_LOW].IsEmpty())
					{
						const std::string LowName = std::string("8/") + Primitive->mName;

						LowPrimitive = Library->FindPrimitive(LowName.c_str());
					}

					const lcResult<lcOpenedLibraryFile> PrimitiveFile = Library->OpenPrimitiveFile(Primitive);

					if (!PrimitiveFile || !Loader.LoadMesh(*PrimitiveFile.value().File, LowPrimitive ? LC_MESHDATA_HIGH : LC_MESHDATA_SHARED))
					{
						mError = PrimitiveFile ? Loader.GetError() : PrimitiveFile.error();

						return false;
					}

					if (LowPrimitive)
					{
						const lcResult<lcOpenedLibraryFile> LowFile = Library->OpenPrimitiveFile(LowPrimitive);

						if (!LowFile || !Loader.LoadMesh(*LowFile.value().File, LC_MESHDATA_LOW))
						{
							mError = LowFile ? Loader.GetError() : LowFile.error();

							return false;
						}
					}

					PrimitiveData = &FallbackData;
				}

				if (Primitive->mStud)
					mMeshData.AddMeshDataNoDuplicateCheck(*PrimitiveData, IncludeTransform, ColorCode, Mirror ^ InvertNext, InvertNext, TextureMap, MeshDataType);
				else if (!Primitive->mSubFile)
				{
					if (Optimize)
						mMeshData.AddMeshData(*PrimitiveData, IncludeTransform, ColorCode, Mirror ^ InvertNext, InvertNext, TextureMap, MeshDataType);
					else
						mMeshData.AddMeshDataNoDuplicateCheck(*PrimitiveData, IncludeTransform, ColorCode, Mirror ^ InvertNext, InvertNext, TextureMap, MeshDataType);
				}
				else
				{
					const lcResult<lcOpenedLibraryFile> PrimitiveFile = Library->OpenPrimitiveFile(Primitive);

					if (PrimitiveFile)
						IncludeLoaded = ReadMeshData(*PrimitiveFile.value().File, IncludeTransform, ColorCode, Mirror ^ InvertNext, MeshDataType);
					else
						IncludeLoaded = !mFlags.testFlag(lcMeshLoaderFlag::RequireAllIncludes);
				}

				mMeshData.mHasStyleStud |= Primitive->mStudStyle | PrimitiveData->mHasStyleStud;
			}
			else
			{
				IncludeLoaded = ReadMeshData(*IncludeFile->value().File, IncludeTransform, ColorCode, Mirror ^ InvertNext, MeshDataType);
			}

			if (!IncludeLoaded)
			{
				if (mError.isEmpty())
					mError = tr("Could not load included file '%1'.").arg(QString::fromLatin1(OriginalFileName));

				return false;
			}
		} break;

		case 2:
			if (sscanf(Line, "%d %i %f %f %f %f %f %f", &LineType, &Dummy, &Points[0].x, &Points[0].y, &Points[0].z, &Points[1].x, &Points[1].y, &Points[1].z) != 8)
				break;

			Points[0] = lcMul31(Points[0], CurrentTransform);
			Points[1] = lcMul31(Points[1], CurrentTransform);

			mMeshData.mData[MeshDataType].ProcessLine(LineType, mMeshData.GetMaterial(ColorCode), WindingCCW, Points, Optimize);
			break;

		case 3:
			if (sscanf(Line, "%d %i %f %f %f %f %f %f %f %f %f", &LineType, &Dummy, &Points[0].x, &Points[0].y, &Points[0].z,
				   &Points[1].x, &Points[1].y, &Points[1].z, &Points[2].x, &Points[2].y, &Points[2].z) != 11)
				break;

			Points[0] = lcMul31(Points[0], CurrentTransform);
			Points[1] = lcMul31(Points[1], CurrentTransform);
			Points[2] = lcMul31(Points[2], CurrentTransform);

			if (!TextureMap)
				mMeshData.mData[MeshDataType].ProcessLine(LineType, mMeshData.GetMaterial(ColorCode), WindingCCW, Points, Optimize);
			else
			{
				mMeshData.mHasTexturedGeometry = true;
				mMeshData.mData[MeshDataType].ProcessLine(LineType, mMeshData.GetTexturedMaterial(ColorCode, *TextureMap), WindingCCW, Points, Optimize);

			}
			break;

		case 4:
			if (sscanf(Line, "%d %i %f %f %f %f %f %f %f %f %f %f %f %f", &LineType, &Dummy, &Points[0].x, &Points[0].y, &Points[0].z,
				   &Points[1].x, &Points[1].y, &Points[1].z, &Points[2].x, &Points[2].y, &Points[2].z, &Points[3].x, &Points[3].y, &Points[3].z) != 14)
				break;

			Points[0] = lcMul31(Points[0], CurrentTransform);
			Points[1] = lcMul31(Points[1], CurrentTransform);
			Points[2] = lcMul31(Points[2], CurrentTransform);
			Points[3] = lcMul31(Points[3], CurrentTransform);

			if (!TextureMap)
				mMeshData.mData[MeshDataType].ProcessLine(LineType, mMeshData.GetMaterial(ColorCode), WindingCCW, Points, Optimize);
			else
			{
				mMeshData.mHasTexturedGeometry = true;
				mMeshData.mData[MeshDataType].ProcessLine(LineType, mMeshData.GetTexturedMaterial(ColorCode, *TextureMap), WindingCCW, Points, Optimize);

			}
			break;

		case 5:
			if (sscanf(Line, "%d %i %f %f %f %f %f %f %f %f %f %f %f %f", &LineType, &Dummy, &Points[0].x, &Points[0].y, &Points[0].z,
				   &Points[1].x, &Points[1].y, &Points[1].z, &Points[2].x, &Points[2].y, &Points[2].z, &Points[3].x, &Points[3].y, &Points[3].z) != 14)
				break;

			Points[0] = lcMul31(Points[0], CurrentTransform);
			Points[1] = lcMul31(Points[1], CurrentTransform);
			Points[2] = lcMul31(Points[2], CurrentTransform);
			Points[3] = lcMul31(Points[3], CurrentTransform);

			mMeshData.mData[MeshDataType].ProcessLine(LineType, mMeshData.GetMaterial(ColorCode), WindingCCW, Points, Optimize);
			break;
		}

		if (ConsumeNext)
		{
			if (!FinishTextureMap(mTextureStack.back(), mUnavailableTextures, mError))
				return false;

			mTextureStack.pop_back();
		}

		InvertNext = false;
	}

	for (size_t Index = TextureStackStart; Index < mTextureStack.size(); Index++)
		if (!FinishTextureMap(mTextureStack[Index], mUnavailableTextures, mError))
			return false;

	mTextureStack.resize(TextureStackStart);

	return true;
}
