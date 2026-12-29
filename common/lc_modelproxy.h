#pragma once

#include "lc_context.h"
#include "lc_assettypes.h"
#include "lc_math.h"

class lcPieceList;

// The volume of a mesh without details that can't be seen from far away, like studs.
struct lcMeshShape
{
	struct Point
	{
		lcVector3 Position;
		int ColorIndex;
	};

	lcBoundingBox Box;
	int ColorIndex;            // Can be gDefaultColor.
	std::vector<Point> Points; // Close together on the surface, only for meshes that don't fill their box.
	bool IsBox = false;
	bool IsClosed = false;     // True for boxes that nothing can be seen through.
};

// The simplified geometry with cells of one size, which are twice as large as the ones of the previous level.
struct lcModelProxyLevel
{
	struct Vertex
	{
		lcVector3 Position;
		quint32 Normal;
		quint32 Color;
	};

	std::vector<Vertex> Vertices;
	std::vector<quint32> Indices;
	int IndexCount = 0;
	bool Valid = false;

	lcVertexBuffer VertexBuffer;
	lcIndexBuffer IndexBuffer;
	size_t BufferSize = 0;
	quint32 LastFrame = 0;
};

// What lcScene needs to draw all instances of a model in large projects without looking at each piece. It's empty for models that were never drawn in one.
//
// The simplified geometry has the pieces of the model in a grid, without the ones of its submodels, and replaces them when the cells of the grid aren't larger than
// the pixels. Its faces are the ones that can be seen from outside, so the number of them depends on the size of the model on the screen and not on the number of pieces.
class lcModelProxy
{
public:
	struct Submodel
	{
		const lcPiece* Piece;
		const lcModel* Model;
		lcMatrix44 WorldMatrix;
		quint64 Revision;
	};

	explicit lcModelProxy(const lcPieceList& Pieces);
	~lcModelProxy();

	lcModelProxy(const lcModelProxy&) = delete;
	lcModelProxy& operator=(const lcModelProxy&) = delete;

	// Must be called for each change of a piece or a mesh. Nothing is checked until then, so that it doesn't take time for models with millions of pieces.
	static void SetChanged();

	// Changes with each call of SetChanged().
	static quint64 GetChangeCount();

	void Update();

	// For the time that buffers weren't used.
	static void BeginFrame();

	// Models with less pieces, including the ones in submodels, are always drawn with all details.
	static int GetLargeModelSize()
	{
		return mLargeModelSize;
	}

	static void SetLargeModelSize(int PieceCount)
	{
		mLargeModelSize = PieceCount;
	}

	// Includes the submodels.
	const lcBoundingBox& GetBoundingBox() const
	{
		return mBoundingBox;
	}

	// The pieces that aren't submodels.
	const lcBoundingBox& GetPiecesBoundingBox() const
	{
		return mPiecesBoundingBox;
	}

	bool HasPieces() const
	{
		return mPieceCount != 0;
	}

	qint64 GetTotalPieceCount() const
	{
		return mTotalPieceCount;
	}

	// The ones that the simplified geometry replaces.
	qint64 GetOpaquePieceCount() const
	{
		return static_cast<qint64>(mPieceCount) - static_cast<qint64>(mTranslucentPieces.size());
	}

	bool IsLarge() const
	{
		return mTotalPieceCount >= mLargeModelSize;
	}

	// Changes whenever anything is different in the model or its submodels.
	quint64 GetRevision() const
	{
		return mRevision;
	}

	// Data of all pieces, including hidden ones and submodels, without duplicates.
	void AddPieceData(std::vector<lcPieceDataRef>& PieceData) const;

	// Pieces with their own mesh, also including hidden ones.
	const std::vector<lcPiece*>& GetSynthPieces() const
	{
		return mSynthPieces;
	}

	// Adds the corners of the boxes of the model and its submodels.
	void AddBoundingBoxPoints(const lcMatrix44& WorldMatrix, std::vector<lcVector3>& Points) const;

	const std::vector<Submodel>& GetSubmodels() const
	{
		return mSubmodels;
	}

	// Returns true if the finest level only misses the studs of the pieces.
	bool IsExact() const
	{
		return mExact;
	}

	// Pieces without the ones of submodels that are inside of other opaque ones, so that they can't be seen from any side.
	const std::vector<const lcPiece*>& GetVisiblePieces();

	// Returns true if parts are still loading.
	bool IsIncomplete() const
	{
		return mIncomplete;
	}

	// Pieces that can be seen through aren't in the simplified geometry: how much of the light goes through them depends on the number of pieces behind each other.
	const std::vector<const lcPiece*>& GetTranslucentPieces() const
	{
		return mTranslucentPieces;
	}

	// Returns false if pieces that aren't in GetTranslucentPieces() become translucent with this color.
	bool HasGeometry(int ColorIndex) const;

	// Returns the level with cells that aren't larger than the pixels, or -1 if the simplified geometry isn't detailed enough.
	// Larger cells than normal ones are only used if MaxCellPixels isn't 0.
	int GetLevel(float PixelsPerUnit, float MaxCellPixels);

	struct Request
	{
		lcModelProxy* Proxy;
		int Level;
		int ColorIndex;
	};

	// Makes the geometry of all requests available, using all processors.
	static void Build(std::vector<Request>& Requests);
	const lcModelProxyLevel* GetGeometry(int Level, int ColorIndex) const;

	// These need a current context.
	static void Bind(lcContext* Context, const lcModelProxyLevel* Level);
	static void ReleaseUnusedBuffers(lcContext* Context);
	static void ReleaseAllBuffers(lcContext* Context);
	static size_t GetBuffersSize();

	static size_t GetMaxBuffersSize()
	{
		return mMaxBuffersSize;
	}

	// Geometry that isn't used any more is released if there is more of it than this.
	static void SetMaxBuffersSize(size_t MaxBuffersSize)
	{
		mMaxBuffersSize = MaxBuffersSize;
	}

protected:
	struct UsedPieceData
	{
		lcPieceData* PieceData;
		const lcModel* Model;
		quint64 MeshId;
		lcAssetState State;
	};

	struct Geometry
	{
		int ColorIndex;
		std::map<int, lcModelProxyLevel> Levels;
	};

	bool HaveMeshesChanged() const;
	static bool IsTranslucent(const lcPiece* Piece, const lcMesh* Mesh);
	void UpdatePieces();
	void ClearGeometry();
	void UpdateShapes();
	void BuildGeometry(Geometry& Target, int Level) const;
	int GetGeometryColor(int ColorIndex) const;

	const lcPieceList& mPieces;
	quint64 mPiecesRevision = 0;
	quint32 mColorsRevision = 0;
	quint64 mLastChange = 0;
	quint64 mRevision = 0;
	bool mUpdated = false;

	std::vector<UsedPieceData> mUsedPieceData;
	std::vector<const lcMesh*> mMeshes;
	std::vector<Submodel> mSubmodels;
	std::vector<lcPiece*> mSynthPieces;
	lcBoundingBox mBoundingBox;
	lcBoundingBox mPiecesBoundingBox;
	size_t mPieceCount = 0;
	qint64 mTotalPieceCount = 0;
	bool mIncomplete = false;
	bool mUsesDefaultColor = false;
	bool mExact = false;
	bool mShapesUpdated = false;
	bool mVisiblePiecesUpdated = false;
	std::vector<const lcPiece*> mVisiblePieces;
	std::vector<const lcPiece*> mTranslucentPieces;

	std::vector<std::unique_ptr<Geometry>> mGeometry; // One for each color that replaces the default one.

	static int mLargeModelSize;
	static size_t mMaxBuffersSize;
};
