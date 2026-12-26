#pragma once

#include "lc_assettypes.h"
#include "lc_math.h"

enum class lcPartMirrorType
{
	Symmetric,    // The part is its own mirror image.
	Twin,         // Another part is the mirror image.
	Nearly,       // The part only has small differences to its mirror image.
	PrintDiffers, // The part can be mirrored, but not what is printed on it.
	None          // There is no part that looks like the mirror image.
};

struct lcPartMirror
{
	lcPartMirrorType Type = lcPartMirrorType::None;
	lcPieceData* Twin = nullptr;        // The part to use instead, or null for the same one. Without a reference, because that would keep the library from being replaced.
	std::vector<lcMatrix44> Symmetries; // Mirror the shape of the new part into the one of the old part, all have a negative determinant. Never empty.
};

// Finds out how parts look in a mirror by comparing the vertices of their meshes, and remembers the results.
class lcPartMirrorCache
{
public:
	explicit lcPartMirrorCache(const std::vector<std::pair<std::string, std::string>>& Twins);

	// Waits until the part is loaded, and the ones that could be its mirror image. Submodels are not compared here.
	// The result is valid until the next call.
	const lcPartMirror& GetMirror(lcPieceData* PieceData);

	// The number of parts that had to be compared so far.
	size_t GetComparedCount() const
	{
		return mComparedCount;
	}

	// Returns the part that replaced one with an old number if both look the same at the same place, or the part itself.
	lcPieceData* GetCurrentPart(lcPieceData* PieceData);

	// The matrix of a piece in a mirror. Never mirrors the part itself, so it can be built.
	static lcMatrix44 GetMirroredTransform(const lcPartMirror& Mirror, const lcMatrix44& World, const lcMatrix44& Plane);

	// Returns the one that changes the orientation of a piece the least.
	static const lcMatrix44& GetBestSymmetry(const std::vector<lcMatrix44>& Symmetries, const lcMatrix44& World, const lcMatrix44& Plane);

	// All matrices that swap or flip axes and mirror something, the first three only flip one axis.
	static const std::vector<lcMatrix33>& GetRotations();

	static lcMatrix44 GetPlaneMatrix(const lcVector3& Normal, const lcVector3& Point);

	// Pairs of parts with names that don't say that they are the mirror image of each other.
	static std::vector<std::pair<std::string, std::string>> LoadTwins(const QString& FileName);

	// Returns the description of the mirror image, or an empty string if it has no side.
	static QString GetTwinDescription(const QString& Description);

protected:
	// Points that can be found by their place, relative to the center of a shape.
	struct PointSet
	{
		std::vector<lcVector3> Points;
		std::unordered_set<quint64> Cells;
	};

	// The shape of a part without the details on top of its studs, which depend on the preferences.
	struct Shape : PointSet
	{
		std::map<int, PointSet> Prints; // The points of each color of what is printed on the part.
		bool HasTextures = false;
		lcVector3 Center = lcVector3(0.0f, 0.0f, 0.0f);
		lcVector3 HalfSize = lcVector3(0.0f, 0.0f, 0.0f);
	};

	const lcPartMirror& GetCachedMirror(lcPieceData* PieceData);
	void RemoveUnusedShapes();
	const Shape& GetShape(lcPieceData* PieceData);
	const std::map<QString, std::vector<lcPieceData*>>& GetSideParts();
	lcPieceData* FollowRedirect(lcPieceData* PieceData) const;
	std::vector<lcPieceData*> GetPossibleTwins(const lcPieceData* PieceData);
	lcPartMirror FindTwin(lcPieceData* PieceData, const Shape& PartShape, bool UseTable);
	lcPartMirror FindMirror(lcPieceData* PieceData);

	static void SetPoints(PointSet& Set, std::vector<lcVector3>&& Points, const lcVector3& Center);
	static float GetMatch(const PointSet& From, const PointSet& To, const lcMatrix33& Rotation, float MinMatch);
	static std::vector<lcMatrix44> FindSymmetries(const Shape& From, const Shape& To, bool KeepUpright, float& BestMatch);
	static bool IsSamePrint(const Shape& From, const Shape& To, const lcMatrix33& Rotation);
	static bool KeepPrintSymmetries(const Shape& From, const Shape& To, std::vector<lcMatrix44>& Symmetries);
	static void KeepPrintPlaces(const Shape& From, const Shape& To, std::vector<lcMatrix44>& Symmetries);

	const std::vector<std::pair<std::string, std::string>> mTwins;
	std::unordered_map<const lcPieceData*, lcPartMirror> mMirrors;
	std::unordered_map<const lcPieceData*, Shape> mShapes;
	std::vector<const lcPieceData*> mMissingParts; // Could not be loaded.
	size_t mPointCount = 0;
	size_t mComparedCount = 0;
	std::map<QString, std::vector<lcPieceData*>> mSideParts;
	bool mSidePartsValid = false;
};
