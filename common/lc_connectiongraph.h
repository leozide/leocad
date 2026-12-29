#pragma once

#include "lc_boxgrid.h"
#include "lc_connection.h"

enum class lcConnectionMateType : quint8
{
	None,
	Stud,
	Other
};

// The place where two pieces are connected by something else than studs, such as a hinge. One of them can be inside of the other one here.
struct lcConnectionJoint
{
	lcVector3 Position;
	lcVector3 Axis;
	float Radius; // Of the connection.
	bool IsBall;
};

// Finds which pieces are connected to each other. A piece is a node that has the connections of one or more parts at their place.
class lcConnectionGraph
{
public:
	struct lcShape
	{
		const lcConnections* Connections;
		const lcMatrix44* Transform;
		uint32_t Node;
	};

	// The connections and the transforms are not copied. The shapes must be sorted by node.
	explicit lcConnectionGraph(std::vector<lcShape> Shapes);

	// Returns the nodes that are connected to a node in ascending order, without the node itself.
	std::vector<uint32_t> GetNeighbours(uint32_t Node) const;

	// Calls a function for each pair of nodes that are connected, and more than once if several of their shapes are connected.
	// The filter is called first and returns false if it doesn't matter whether two nodes are connected.
	// All shapes can be in one place, which is too much work for a large number of them. A shape is only compared with others until this number of them is in its place.
	template<typename Filter, typename Function>
	void ForEachConnection(size_t MaxShapesInPlace, Filter FilterCallback, Function Callback) const
	{
		mGrid->ForEachPair([this, &FilterCallback, &Callback](size_t First, size_t Second)
		{
			if (mShapes[First].Node != mShapes[Second].Node && FilterCallback(mShapes[First].Node, mShapes[Second].Node) && GetMateType(mShapes[First], mShapes[Second]) != lcConnectionMateType::None)
				Callback(mShapes[First].Node, mShapes[Second].Node);

			return IsSamePlace(mShapes[First], mShapes[Second]);
		}, MaxShapesInPlace, [](size_t) {});
	}

	// Returns where two nodes are connected by something else than studs.
	std::vector<lcConnectionJoint> GetJoints(uint32_t First, uint32_t Second) const;

protected:
	static bool IsSamePlace(const lcShape& First, const lcShape& Second)
	{
		return lcLengthSquared(First.Transform->GetTranslation() - Second.Transform->GetTranslation()) < 1.0f;
	}

	// The parts of a list of connections that are needed to find candidates.
	struct lcConnectionSet
	{
		struct lcPoint
		{
			lcVector3 Position;
			const lcConnection* Connection;
			float Reach;
			bool IsStud; // Or a receiver of a stud.
		};

		std::vector<lcPoint> Studs;
		std::vector<lcPoint> Receivers;
		std::vector<lcPoint> Others;
		lcBoundingBox StudBox; // Around the studs and receivers.
	};

	const lcConnectionSet& GetConnectionSet(const lcConnections* Connections) const
	{
		return mConnectionSets.at(Connections);
	}

	std::pair<const lcShape*, const lcShape*> GetShapes(uint32_t Node) const;
	lcConnectionMateType GetMateType(const lcShape& First, const lcShape& Second) const;
	static bool HasMate(const std::vector<lcConnectionSet::lcPoint>& First, const lcMatrix44& FirstTransform,
		const std::vector<lcConnectionSet::lcPoint>& Second, const lcMatrix44& SecondTransform);
	static float GetRadius(const lcConnection& Connection);

	// Calls a function for each pair of connected points until it returns false.
	template<typename Function>
	static void ForEachMate(const std::vector<lcConnectionSet::lcPoint>& First, const lcMatrix44& FirstTransform, const std::vector<lcConnectionSet::lcPoint>& Second, const lcMatrix44& SecondTransform,
		Function Callback);

	std::vector<lcShape> mShapes;
	std::unordered_map<const lcConnections*, lcConnectionSet> mConnectionSets;
	std::unique_ptr<lcBoxGrid> mGrid;
};
