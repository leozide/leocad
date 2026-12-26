#pragma once

#include "lc_boxgrid.h"
#include "lc_connection.h"

class lcConnectionGraph;

// Looks for mistakes in a model that make it impossible to build: pieces that are in the same place, and pieces that nothing holds.
// Submodels are checked as if all of their parts were in the model.
//
// Overlaps: the body of a part is the box around its geometry without the studs on it, so a stud in a receiver isn't an overlap.
// Two parts overlap if their bodies share more than about one LDraw unit in each direction. If a part doesn't fill its box, like a slope,
// its polygons are used instead. Parts that are inside of the hollow side of another part, and studs that are blocked by a wall, are not found.
//
// Hold: a part is held if connections lead from it to the ground, which is the lowest point of the model if no other level is given.
// Parts without data for the places that studs connect to could be held by anything that they touch, this is counted separately and never guessed.
class lcModelCheck
{
public:
	enum class lcHold : quint8
	{
		Held,            // By connections.
		UncheckedStud,   // A stud is inside of a part, but there is no data for one of them.
		UncheckedTouch,  // Only touches another part, and there is no data for one of them.
		Loose
	};

	struct lcOverlap
	{
		uint32_t First;
		uint32_t Second;
	};

	// Parts that hold each other but nothing else does.
	struct lcLooseGroup
	{
		uint32_t FirstPart;
		size_t PartCount;
		bool TouchesOthers;
		float Bottom; // The lowest point of these parts.
	};

	// The check needs about 300 MB for a million parts.
	static constexpr double MaxParts = 15000000.0;

	// Counts everything, but only keeps the first results of each type. The model can't have more parts than the limit.
	// Stops after a time in milliseconds, the results are not complete then.
	lcModelCheck(const lcModel* Model, size_t MaxResults, std::optional<float> Ground, qint64 MaxTime);
	~lcModelCheck();

	// Number of parts that a check of the model would look at, without adding them. Submodels can be used so often that this is a very large number.
	static double CountParts(const lcModel* Model);

	// True if there was no time to look at everything. Only the overlaps that were found until then are known, but not what holds the parts.
	bool IsStopped() const
	{
		return mStopped;
	}

	// Number of parts that overlap so many others that not all of them were counted. What holds these parts can also be wrong.
	size_t GetCrowdedCount() const
	{
		return mCrowdedCount;
	}

	// One of these parts.
	uint32_t GetCrowdedPart() const
	{
		return mCrowdedPart;
	}

	size_t GetPartCount() const
	{
		return mParts.size();
	}

	// Number of parts that have no geometry to check, because they are missing or flexible.
	size_t GetSkippedCount() const
	{
		return mSkippedCount;
	}

	size_t GetOverlapCount() const
	{
		return mOverlapCount;
	}

	size_t GetHoldCount(lcHold Hold) const
	{
		return mHoldCounts[static_cast<size_t>(Hold)];
	}

	// Everything that reaches down to this level stands on it.
	float GetGround() const
	{
		return mGround;
	}

	size_t GetLooseGroupCount() const
	{
		return mLooseGroupCount;
	}

	// False if there is no connection data for any of the parts.
	bool HasConnectionData() const
	{
		return mHasConnectionData;
	}

	const std::vector<lcOverlap>& GetOverlaps() const
	{
		return mOverlaps;
	}

	const std::vector<lcLooseGroup>& GetLooseGroups() const
	{
		return mLooseGroups;
	}

	const std::vector<uint32_t>& GetUncheckedParts(lcHold Hold) const
	{
		return Hold == lcHold::UncheckedStud ? mUncheckedStuds : mUncheckedTouches;
	}

	// Names of the parts that have no data for the places that studs connect to.
	const std::set<QString>& GetPartsWithoutData() const
	{
		return mPartsWithoutData;
	}

	// The pieces that lead to a part: a piece of the model, then one in its submodel and so on. The last one is the part itself.
	std::vector<const lcPiece*> GetPath(uint32_t Part) const;

	const lcMatrix44& GetWorldMatrix(uint32_t Part) const
	{
		return mParts[Part].World;
	}

protected:
	struct lcTriangle
	{
		lcVector3 Points[3];
	};

	struct lcStud
	{
		lcVector3 Position;
		lcVector3 Direction;
	};

	struct lcPartShape
	{
		lcBoundingBox Body;
		bool HasGeometry = false;
		bool FillsBox = false;
		bool HasReceivers = false;
		const lcConnections* Connections = nullptr;
		std::vector<lcStud> Studs;
		std::vector<lcTriangle> Triangles; // Moved into the part by the tolerance. Empty if the part fills its box.
	};

	struct lcPart
	{
		const lcPiece* Piece;
		uint32_t Parent; // Index of the submodel that it's in.
		lcMatrix44 World;
		const lcPartShape* Shape;
		bool AxisAligned;
	};

	struct lcSubmodel
	{
		const lcPiece* Piece;
		uint32_t Parent;
	};

	// A box with any rotation.
	struct lcOrientedBox
	{
		lcOrientedBox(const lcBoundingBox& Box, const lcMatrix44& World, float Grow);
		bool Intersects(const lcOrientedBox& Other) const;
		bool Contains(const lcVector3& Point) const;

		lcVector3 Center;
		lcVector3 Axes[3];
		float Extents[3];
	};

	class lcSets
	{
	public:
		explicit lcSets(size_t Count);
		uint32_t Find(uint32_t Item);
		bool Join(uint32_t First, uint32_t Second);

	protected:
		std::vector<uint32_t> mParents;
	};

	// Thrown when the time is over.
	struct lcTimeout
	{
	};

	static const lcModel* GetSubmodel(const lcPiece* Piece);
	void CheckTime();
	void Check(const lcModel* Model, std::optional<float> Ground);
	void AddModel(const lcModel* Model, const lcMatrix44& Transform, uint32_t Parent);
	const lcPartShape* GetShape(const lcPiece* Piece);
	static void AddStuds(lcPartShape& Shape, const lcPieceData* PieceData);
	static void AddGeometry(lcPartShape& Shape, const lcMesh* Mesh);

	bool AreTouching(uint32_t First, uint32_t Second) const;
	bool AreOverlapping(uint32_t First, uint32_t Second, const lcConnectionGraph& Graph) const;
	std::vector<lcTriangle> GetTrianglesInBox(uint32_t Part, uint32_t BoxPart) const;
	bool HasStudInside(uint32_t StudPart, uint32_t BodyPart) const;
	void FindOverlaps(const lcBoxGrid& Grid, const lcConnectionGraph& Graph, lcSets& StudSets, lcSets& TouchSets);
	void FindLooseParts(const lcBoxGrid& Grid, std::optional<float> Ground, lcSets& HeldSets, lcSets& StudSets, lcSets& TouchSets);

	size_t mMaxResults;
	qint64 mMaxTime;
	QElapsedTimer mTimer;
	uint32_t mTimeCounter = 0;
	bool mStopped = false;
	size_t mCrowdedCount = 0;
	uint32_t mCrowdedPart = 0;
	std::vector<lcPart> mParts;
	std::vector<lcSubmodel> mSubmodels;
	std::map<const lcPieceData*, std::unique_ptr<lcPartShape>> mShapes;

	float mGround = 0.0f;
	size_t mSkippedCount = 0;
	size_t mOverlapCount = 0;
	size_t mLooseGroupCount = 0;
	std::array<size_t, 4> mHoldCounts = {};
	bool mHasConnectionData = false;
	std::vector<lcOverlap> mOverlaps;
	std::vector<lcLooseGroup> mLooseGroups;
	std::vector<uint32_t> mUncheckedStuds;
	std::vector<uint32_t> mUncheckedTouches;
	std::set<QString> mPartsWithoutData;
};
