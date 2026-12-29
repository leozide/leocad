#pragma once

#include "lc_boxgrid.h"
#include "lc_connectiongraph.h"

class lcConnectionGraph;
enum class lcObjectId : uint32_t;

// The shapes of the parts of a model, and their places. Reads the model on the thread of the library, and doesn't use the model or the library afterwards.
class lcModelCheckSnapshot
{
public:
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
		lcConnections Connections;
		std::vector<lcStud> Studs;
		std::vector<lcTriangle> Triangles; // Moved into the part by the tolerance. Empty if the part fills its box and only has studs.
	};

	struct lcPart
	{
		const lcPartShape* Shape;
		lcObjectId Piece;
		uint32_t Parent; // Index of the submodel that it's in.
		lcMatrix44 World;
		bool AxisAligned;
	};

	// Keeps the shapes for later snapshots, because it takes some time to make them.
	class lcShapeCache
	{
	public:
		void Clear()
		{
			mShapes.clear();
		}

	protected:
		friend class lcModelCheckSnapshot;

		// A part gets a new mesh when it's loaded again, all of them have different ids.
		std::unordered_map<quint64, std::shared_ptr<const lcPartShape>> mShapes;
	};

	// The model can't have more parts than the limit of the check, and all of them must be loaded. Parts that are not are skipped.
	// Stops after a time in milliseconds. The cache can be null.
	lcModelCheckSnapshot(const lcModel* Model, lcShapeCache* ShapeCache, qint64 MaxTime);

	// The parts of a single piece at the origin, and of other pieces that are moved by a transform.
	lcModelCheckSnapshot(const lcPieceData* PieceData, const std::vector<const lcPiece*>& OtherPieces, const lcMatrix44& OtherTransform);

	// The parts of a model that are in a region, without some of its pieces.
	lcModelCheckSnapshot(const lcModel* Model, const std::set<const lcPiece*>& IgnoredPieces, const lcBoundingBox& Region);

	// Number of parts that a check of the model would look at, without adding them. Submodels can be used so often that this is a very large number.
	static double CountParts(const lcModel* Model);

	bool IsStopped() const
	{
		return mStopped;
	}

	// Milliseconds that it took to read the model.
	qint64 GetTime() const
	{
		return mTime;
	}

	const std::vector<lcPart>& GetParts() const
	{
		return mParts;
	}

	size_t GetSkippedCount() const
	{
		return mSkippedCount;
	}

	bool HasConnectionData() const
	{
		return mHasConnectionData;
	}

	const std::set<QString>& GetPartsWithoutData() const
	{
		return mPartsWithoutData;
	}

	// The pieces that lead to a part: a piece of the model, then one in its submodel and so on. The last one is the part itself.
	std::vector<lcObjectId> GetPath(uint32_t Part) const;

	// Returns the pieces of a path, or nothing if one of them was deleted.
	static std::vector<const lcPiece*> FindPieces(const lcModel* Model, const std::vector<lcObjectId>& Path);

protected:
	struct lcSubmodel
	{
		lcObjectId Piece;
		uint32_t Parent;
	};

	static const lcModel* GetSubmodel(const lcPieceData* PieceData);
	static bool IsInRegion(const lcBoundingBox& Box, const lcBoundingBox& Region);
	bool AddModel(const lcModel* Model, const lcMatrix44& Transform, uint32_t Parent);
	bool AddPiece(const lcPiece* Piece, const lcMatrix44& Transform, uint32_t Parent);
	const lcPartShape* GetShape(const lcPieceData* PieceData);
	static std::shared_ptr<const lcPartShape> CreateShape(const lcPieceData* PieceData);
	static void AddStuds(lcPartShape& Shape, const lcPieceData* PieceData);
	static void AddGeometry(lcPartShape& Shape, const lcMesh* Mesh);

	lcShapeCache* mShapeCache;
	qint64 mMaxTime;
	qint64 mTime = 0;
	QElapsedTimer mTimer;
	uint32_t mTimeCounter = 0;
	bool mStopped = false;
	std::vector<lcPart> mParts;
	std::vector<lcSubmodel> mSubmodels;
	std::unordered_map<const lcPieceData*, std::shared_ptr<const lcPartShape>> mShapes;
	size_t mSkippedCount = 0;
	bool mHasConnectionData = false;
	std::set<QString> mPartsWithoutData;
	std::set<const lcPiece*> mIgnoredPieces;
	std::optional<lcBoundingBox> mRegion;
};

struct lcModelCheckOptions
{
	size_t MaxResults; // Everything is counted, but only the first results of each type are kept.
	std::optional<float> Ground;
	qint64 MaxTime; // Milliseconds, with the time for the snapshot. The results are not complete if there was not enough.
	std::shared_ptr<const std::atomic<bool>> Cancel; // Another thread can stop the check with this, can be null.
	bool KeepPartProblems; // Remember the problems of each part.
};

enum class lcPartProblem : quint8
{
	Overlap = 0x01,
	Loose = 0x02,
	HoldUnchecked = 0x04
};

Q_DECLARE_FLAGS(lcPartProblems, lcPartProblem)
Q_DECLARE_OPERATORS_FOR_FLAGS(lcPartProblems)

// Looks for mistakes in a model that make it impossible to build: pieces that are in the same place, and pieces that nothing holds.
// Submodels are checked as if all of their parts were in the model.
//
// Overlaps: the body of a part is the box around its geometry without the studs on it, so a stud in a receiver isn't an overlap.
// Two parts overlap if their bodies share more than about one LDraw unit in each direction. If a part doesn't fill its box, like a slope,
// its polygons are used instead. Two parts that are connected by a hinge, a pin or a ball only overlap if their polygons meet away from this joint. Parts that are inside of the hollow side of another part, and studs that are blocked by a wall, are not found.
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
		std::vector<uint32_t> Parts; // Only if the options say to remember the problems of each part, and not more than MaxGroupParts.
	};

	// The check needs about 300 MB for a million parts.
	static constexpr double MaxParts = 15000000.0;
	static constexpr size_t MaxGroupParts = 500;

	// Can run on any thread.
	lcModelCheck(std::shared_ptr<const lcModelCheckSnapshot> Snapshot, const lcModelCheckOptions& Options);
	~lcModelCheck();

	const lcModelCheckSnapshot& GetSnapshot() const
	{
		return *mSnapshot;
	}

	// True if there was no time to look at everything, or the check was canceled. Only the overlaps that were found until then are known, but not what holds the parts.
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
		return mSnapshot->GetParts().size();
	}

	// Number of parts that have no geometry to check, because they are missing or flexible.
	size_t GetSkippedCount() const
	{
		return mSnapshot->GetSkippedCount();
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
		return mSnapshot->HasConnectionData();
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
		return mSnapshot->GetPartsWithoutData();
	}

	// Only known if the options say so.
	lcPartProblems GetProblems(uint32_t Part) const
	{
		return Part < mPartProblems.size() ? lcPartProblems(static_cast<lcPartProblem>(mPartProblems[Part])) : lcPartProblems();
	}

	std::vector<lcObjectId> GetPath(uint32_t Part) const
	{
		return mSnapshot->GetPath(Part);
	}

	const lcMatrix44& GetWorldMatrix(uint32_t Part) const
	{
		return mSnapshot->GetParts()[Part].World;
	}

protected:
	friend class lcOverlapSearch;

	using lcPart = lcModelCheckSnapshot::lcPart;
	using lcStud = lcModelCheckSnapshot::lcStud;
	using lcTriangle = lcModelCheckSnapshot::lcTriangle;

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

	// Thrown when the time is over, or the check was canceled.
	struct lcTimeout
	{
	};

	void CheckTime();
	void CheckCancel() const;
	void Check();
	void AddProblem(uint32_t Part, lcPartProblem Problem);

	bool AreTouching(uint32_t First, uint32_t Second) const;
	static lcBoundingBox GetGridBox(const lcBoundingBox& Body, const lcMatrix44& World);
	static float GetSharedSize(const lcBoundingBox& First, const lcBoundingBox& Second);
	static bool AreOverlapping(const lcPart& First, const lcPart& Second, const std::function<std::vector<lcConnectionJoint>()>& GetJoints);
	static bool HasBodyOverlap(const lcPart& First, const lcPart& Second, const std::vector<lcConnectionJoint>& Joints);
	static std::vector<lcTriangle> GetTrianglesInBox(const lcPart& Part, const lcPart& BoxPart);
	bool HasStudInside(uint32_t StudPart, uint32_t BodyPart) const;
	void FindOverlaps(const lcBoxGrid& Grid, const lcConnectionGraph& Graph, lcSets& StudSets, lcSets& TouchSets);
	void FindLooseParts(const lcBoxGrid& Grid, lcSets& HeldSets, lcSets& StudSets, lcSets& TouchSets);

	const std::shared_ptr<const lcModelCheckSnapshot> mSnapshot;
	const std::vector<lcPart>& mParts;
	const lcModelCheckOptions mOptions;
	QElapsedTimer mTimer;
	uint32_t mTimeCounter = 0;
	bool mStopped = false;
	size_t mCrowdedCount = 0;
	uint32_t mCrowdedPart = 0;
	std::vector<quint8> mPartProblems;

	float mGround = 0.0f;
	size_t mOverlapCount = 0;
	size_t mLooseGroupCount = 0;
	std::array<size_t, 4> mHoldCounts = {};
	std::vector<lcOverlap> mOverlaps;
	std::vector<lcLooseGroup> mLooseGroups;
	std::vector<uint32_t> mUncheckedStuds;
	std::vector<uint32_t> mUncheckedTouches;
};

// Finds the pieces that a piece would overlap at different places, by the rules of the check. Both snapshots must exist as long as this.
class lcOverlapSearch
{
public:
	// The other parts are the ones of a model, and the parts in submodels belong to the piece of this model.
	lcOverlapSearch(const lcModelCheckSnapshot& Moving, const lcModelCheckSnapshot& Others);

	// Returns the pieces without duplicates in ascending order. Stops after the maximum number of them.
	std::vector<lcObjectId> FindPieces(const lcMatrix44& Transform, size_t MaxPieces) const;

protected:
	static std::vector<lcBoundingBox> GetBoxes(const lcModelCheckSnapshot& Snapshot);

	const lcModelCheckSnapshot& mMoving;
	const lcModelCheckSnapshot& mOthers;
	const lcBoxGrid mGrid;
};
