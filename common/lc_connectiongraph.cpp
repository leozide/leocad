#include "lc_global.h"
#include "lc_connectiongraph.h"
#include "lc_connectionplacement.h"

constexpr float lcConnectionGraphMargin = 0.5f; // Larger than the distance between seated connections that the placement code accepts.

lcConnectionGraph::lcConnectionGraph(std::vector<lcShape> Shapes)
	: mShapes(std::move(Shapes))
{
	float MaxReach = 0.0f;

	for (const lcShape& Shape : mShapes)
	{
		const auto [Entry, New] = mConnectionSets.try_emplace(Shape.Connections);

		if (!New)
			continue;

		lcConnectionSet& Set = Entry->second;

		Set.StudBox = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

		for (const lcConnection& Connection : *Shape.Connections)
		{
			const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);
			const lcStudType StudType = Cylinder ? Cylinder->StudType : lcStudType::None;
			const lcConnectionSet::lcPoint Point = { Connection.Frame.GetTranslation(), &Connection, Connection.GetAxialReach(), StudType != lcStudType::None };

			MaxReach = std::max(MaxReach, Point.Reach);

			if (StudType == lcStudType::None)
			{
				Set.Others.push_back(Point);
				continue;
			}

			(StudType == lcStudType::Male ? Set.Studs : Set.Receivers).push_back(Point);
			Set.StudBox.Min = lcMin(Set.StudBox.Min, Point.Position);
			Set.StudBox.Max = lcMax(Set.StudBox.Max, Point.Position);
		}
	}

	std::vector<lcBoundingBox> Boxes;

	Boxes.reserve(mShapes.size());

	for (const lcShape& Shape : mShapes)
	{
		const lcConnectionSet& Set = GetConnectionSet(Shape.Connections);
		lcBoundingBox Box = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };
		const auto AddPoint = [&Box](const lcVector3& Position, float Margin)
		{
			const lcVector3 Extent(Margin, Margin, Margin);

			Box.Min = lcMin(Box.Min, Position - Extent);
			Box.Max = lcMax(Box.Max, Position + Extent);
		};

		if (!Set.Studs.empty() || !Set.Receivers.empty())
		{
			lcVector3 Corners[8];
			lcGetBoxCorners(Set.StudBox, Corners);

			for (const lcVector3& Corner : Corners)
				AddPoint(lcMul31(Corner, *Shape.Transform), lcConnectionGraphMargin);
		}

		// A stud can only be this far away if the other connection isn't one, so only the box of the other one has to be larger.
		for (const lcConnectionSet::lcPoint& Point : Set.Others)
			AddPoint(lcMul31(Point.Position, *Shape.Transform), Point.Reach + MaxReach + lcConnectionGraphMargin);

		Boxes.push_back(Box);
	}

	mGrid = std::make_unique<lcBoxGrid>(std::move(Boxes));
}

std::pair<const lcConnectionGraph::lcShape*, const lcConnectionGraph::lcShape*> lcConnectionGraph::GetShapes(uint32_t Node) const
{
	const auto Compare = [](const lcShape& First, const lcShape& Second)
	{
		return First.Node < Second.Node;
	};

	const auto Range = std::equal_range(mShapes.begin(), mShapes.end(), lcShape{ nullptr, nullptr, Node }, Compare);

	return { mShapes.data() + (Range.first - mShapes.begin()), mShapes.data() + (Range.second - mShapes.begin()) };
}

bool lcConnectionGraph::HasMate(const std::vector<lcConnectionSet::lcPoint>& First, const lcMatrix44& FirstTransform,
	const std::vector<lcConnectionSet::lcPoint>& Second, const lcMatrix44& SecondTransform)
{
	if (First.empty() || Second.empty())
		return false;

	std::vector<lcVector3> SecondPositions;

	SecondPositions.reserve(Second.size());

	for (const lcConnectionSet::lcPoint& Point : Second)
		SecondPositions.push_back(lcMul31(Point.Position, SecondTransform));

	for (const lcConnectionSet::lcPoint& FirstPoint : First)
	{
		const lcVector3 Position = lcMul31(FirstPoint.Position, FirstTransform);

		for (size_t Index = 0; Index < Second.size(); Index++)
		{
			const bool Studs = FirstPoint.IsStud && Second[Index].IsStud;
			const float Distance = lcConnectionGraphMargin + (Studs ? 0.0f : FirstPoint.Reach + Second[Index].Reach);

			if (lcLengthSquared(SecondPositions[Index] - Position) > Distance * Distance)
				continue;

			if (lcConnectionSeating::AreMated(*FirstPoint.Connection, FirstTransform, *Second[Index].Connection, SecondTransform))
				return true;
		}
	}

	return false;
}

lcConnectionMateType lcConnectionGraph::GetMateType(const lcShape& First, const lcShape& Second, bool OnlyOther) const
{
	const lcConnectionSet& FirstSet = GetConnectionSet(First.Connections);
	const lcConnectionSet& SecondSet = GetConnectionSet(Second.Connections);
	const lcMatrix44& FirstTransform = *First.Transform;
	const lcMatrix44& SecondTransform = *Second.Transform;

	if (!OnlyOther && (HasMate(FirstSet.Studs, FirstTransform, SecondSet.Receivers, SecondTransform) || HasMate(FirstSet.Receivers, FirstTransform, SecondSet.Studs, SecondTransform)))
		return lcConnectionMateType::Stud;

	if (HasMate(FirstSet.Others, FirstTransform, SecondSet.Others, SecondTransform) ||
	    HasMate(FirstSet.Others, FirstTransform, SecondSet.Studs, SecondTransform) || HasMate(FirstSet.Others, FirstTransform, SecondSet.Receivers, SecondTransform) ||
	    HasMate(FirstSet.Studs, FirstTransform, SecondSet.Others, SecondTransform) || HasMate(FirstSet.Receivers, FirstTransform, SecondSet.Others, SecondTransform))
		return lcConnectionMateType::Other;

	return lcConnectionMateType::None;
}

std::vector<uint32_t> lcConnectionGraph::GetNeighbours(uint32_t Node) const
{
	std::vector<uint32_t> Neighbours;
	const auto [Begin, End] = GetShapes(Node);

	for (const lcShape* Shape = Begin; Shape != End; Shape++)
		mGrid->ForEachBox(mGrid->GetBox(Shape - mShapes.data()), [this, Shape, &Neighbours](size_t Other)
		{
			if (mShapes[Other].Node != Shape->Node && GetMateType(*Shape, mShapes[Other]) != lcConnectionMateType::None)
				Neighbours.push_back(mShapes[Other].Node);
		});

	std::sort(Neighbours.begin(), Neighbours.end());
	Neighbours.erase(std::unique(Neighbours.begin(), Neighbours.end()), Neighbours.end());

	return Neighbours;
}

bool lcConnectionGraph::HasOtherMate(uint32_t First, uint32_t Second) const
{
	const auto [FirstBegin, FirstEnd] = GetShapes(First);
	const auto [SecondBegin, SecondEnd] = GetShapes(Second);

	for (const lcShape* FirstShape = FirstBegin; FirstShape != FirstEnd; FirstShape++)
		for (const lcShape* SecondShape = SecondBegin; SecondShape != SecondEnd; SecondShape++)
			if (GetMateType(*FirstShape, *SecondShape, true) != lcConnectionMateType::None)
				return true;

	return false;
}
