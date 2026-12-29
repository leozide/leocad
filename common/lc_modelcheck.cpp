#include "lc_global.h"
#include "lc_modelcheck.h"
#include "lc_connectiongraph.h"
#include "lc_mesh.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "project.h"

constexpr float lcModelCheckOverlapTolerance = 0.5f; // Each part is made smaller by this distance, so parts have to share twice as much.
constexpr float lcModelCheckMinShared = 0.25f;       // Boxes that share less than this don't overlap.
constexpr float lcModelCheckTouchTolerance = 0.25f;  // The same, but larger, to find parts that touch.
constexpr float lcModelCheckGridMargin = 0.5f;       // More than the tolerance, because of the precision of positions in large models.
constexpr float lcModelCheckGroundTolerance = 1.0f;
constexpr float lcModelCheckFaceTolerance = 1.25f;   // Tiles have a groove on their lower edge.
constexpr float lcModelCheckMinCoverage = 0.85f;     // Part of the sides that has to be closed to treat a part as a box.
constexpr float lcModelCheckStudRadius = 6.1f;
constexpr float lcModelCheckJointMargin = 5.0f;      // Around a joint, where two parts are allowed to be inside of each other.
constexpr float lcModelCheckMinJointRadius = 10.5f;
constexpr float lcModelCheckStudHeight = 4.5f;
constexpr uint32_t lcModelCheckNoParent = UINT32_MAX;
constexpr size_t lcModelCheckMaxPartOverlaps = 100;  // Of a single part with the ones after it, only parts that are in the same place have more.

lcModelCheck::lcSets::lcSets(size_t Count)
	: mParents(Count)
{
	for (size_t Index = 0; Index < Count; Index++)
		mParents[Index] = static_cast<uint32_t>(Index);
}

uint32_t lcModelCheck::lcSets::Find(uint32_t Item)
{
	while (mParents[Item] != Item)
	{
		mParents[Item] = mParents[mParents[Item]];
		Item = mParents[Item];
	}

	return Item;
}

// The smallest item always represents a set, so that the results don't depend on the order of the calls.
bool lcModelCheck::lcSets::Join(uint32_t First, uint32_t Second)
{
	First = Find(First);
	Second = Find(Second);

	if (First == Second)
		return false;

	mParents[std::max(First, Second)] = std::min(First, Second);

	return true;
}

lcModelCheck::lcOrientedBox::lcOrientedBox(const lcBoundingBox& Box, const lcMatrix44& World, float Grow)
	: Center(lcMul31((Box.Min + Box.Max) * 0.5f, World))
{
	for (int Axis = 0; Axis < 3; Axis++)
	{
		const lcVector3 Direction(World[Axis]);
		const float Scale = Direction.Length();
		const float Extent = (Box.Max[Axis] - Box.Min[Axis]) * 0.5f * Scale;

		Axes[Axis] = Scale > 0.0f ? Direction / Scale : lcVector3(0.0f, 0.0f, 0.0f);
		Extents[Axis] = Extent + std::max(Grow, -0.5f * Extent); // Thin parts must not disappear.
	}
}

bool lcModelCheck::lcOrientedBox::Intersects(const lcOrientedBox& Other) const
{
	const lcVector3 Offset = Other.Center - Center;
	const auto IsSeparated = [this, &Other, &Offset](const lcVector3& Axis)
	{
		float Radius = 0.0f;

		for (int Index = 0; Index < 3; Index++)
			Radius += fabsf(lcDot(Axes[Index], Axis)) * Extents[Index] + fabsf(lcDot(Other.Axes[Index], Axis)) * Other.Extents[Index];

		return fabsf(lcDot(Offset, Axis)) > Radius;
	};

	for (int Index = 0; Index < 3; Index++)
		if (IsSeparated(Axes[Index]) || IsSeparated(Other.Axes[Index]))
			return false;

	for (int First = 0; First < 3; First++)
	{
		for (int Second = 0; Second < 3; Second++)
		{
			const lcVector3 Axis = lcCross(Axes[First], Other.Axes[Second]);

			// Parallel edges don't have an axis.
			if (lcLengthSquared(Axis) > 0.0001f && IsSeparated(lcNormalize(Axis)))
				return false;
		}
	}

	return true;
}

bool lcModelCheck::lcOrientedBox::Contains(const lcVector3& Point) const
{
	const lcVector3 Offset = Point - Center;

	for (int Axis = 0; Axis < 3; Axis++)
		if (fabsf(lcDot(Offset, Axes[Axis])) > Extents[Axis])
			return false;

	return true;
}

static bool lcModelCheckIsAxisAligned(const lcMatrix44& Matrix)
{
	for (int Row = 0; Row < 3; Row++)
	{
		int Count = 0;

		for (int Column = 0; Column < 3; Column++)
			Count += fabsf(Matrix[Row][Column]) > 0.00001f;

		if (Count != 1)
			return false;
	}

	return true;
}

// Returns where the edges of the first triangle go through the area of the second one. Triangles that only touch each other at their edges don't count.
static std::vector<lcVector3> lcModelCheckGetIntersections(const lcVector3 (&First)[3], const lcVector3 (&Second)[3])
{
	constexpr float MinDistance = 0.25f;
	const lcVector3 Cross = lcCross(Second[1] - Second[0], Second[2] - Second[0]);
	const float Length = Cross.Length();
	std::vector<lcVector3> Points;

	if (Length < 0.0001f)
		return Points;

	const lcVector3 Normal = Cross / Length;

	for (int Index = 0; Index < 3; Index++)
	{
		const lcVector3& Start = First[Index];
		const lcVector3 Edge = First[(Index + 1) % 3] - Start;
		const float StartDistance = lcDot(Start - Second[0], Normal);
		const float EndDistance = StartDistance + lcDot(Edge, Normal);

		if (StartDistance * EndDistance >= 0.0f)
			continue;

		const float Along = StartDistance / (StartDistance - EndDistance);
		const float EdgeLength = Edge.Length();

		if (Along * EdgeLength < MinDistance || (1.0f - Along) * EdgeLength < MinDistance)
			continue;

		const lcVector3 Point = Start + Along * Edge;
		bool Inside = true;

		for (int SecondIndex = 0; SecondIndex < 3; SecondIndex++)
		{
			const lcVector3 SecondEdge = Second[(SecondIndex + 1) % 3] - Second[SecondIndex];

			Inside &= lcDot(lcCross(Normal, SecondEdge), Point - Second[SecondIndex]) > MinDistance * SecondEdge.Length();
		}

		if (Inside)
			Points.push_back(Point);
	}

	return Points;
}

static bool lcModelCheckTriangleIntersectsBox(const lcVector3 (&Points)[3], const lcVector3& Extents)
{
	const lcVector3 Edges[3] = { Points[1] - Points[0], Points[2] - Points[1], Points[0] - Points[2] };
	const auto IsSeparated = [&Points, &Extents](const lcVector3& Axis)
	{
		const float Projections[3] = { lcDot(Points[0], Axis), lcDot(Points[1], Axis), lcDot(Points[2], Axis) };
		const float Radius = fabsf(Axis.x) * Extents.x + fabsf(Axis.y) * Extents.y + fabsf(Axis.z) * Extents.z;

		return std::min({ Projections[0], Projections[1], Projections[2] }) > Radius || std::max({ Projections[0], Projections[1], Projections[2] }) < -Radius;
	};

	for (int Axis = 0; Axis < 3; Axis++)
	{
		lcVector3 BoxAxis(0.0f, 0.0f, 0.0f);
		BoxAxis[Axis] = 1.0f;

		if (IsSeparated(BoxAxis))
			return false;

		for (const lcVector3& Edge : Edges)
			if (IsSeparated(lcCross(BoxAxis, Edge)))
				return false;
	}

	return !IsSeparated(lcCross(Edges[0], Edges[1]));
}

lcModelCheckSnapshot::lcModelCheckSnapshot(const lcModel* Model, lcShapeCache* ShapeCache, qint64 MaxTime)
	: mShapeCache(ShapeCache), mMaxTime(MaxTime)
{
	mTimer.start();

	const double PartCount = CountParts(Model);

	if (!Model->IsInlinePart() && PartCount <= lcModelCheck::MaxParts)
	{
		mParts.reserve(static_cast<size_t>(PartCount));
		mStopped = !AddModel(Model, lcMatrix44Identity(), lcModelCheckNoParent);
	}

	mShapeCache = nullptr;
	mTime = mTimer.elapsed();
}

lcModelCheckSnapshot::lcModelCheckSnapshot(const lcPieceData* PieceData, const std::vector<const lcPiece*>& OtherPieces, const lcMatrix44& OtherTransform)
	: mShapeCache(nullptr), mMaxTime(std::numeric_limits<qint64>::max())
{
	if (const lcModel* SubModel = GetSubmodel(PieceData))
		AddModel(SubModel, lcMatrix44Identity(), lcModelCheckNoParent);
	else
	{
		const lcPartShape* Shape = GetShape(PieceData);

		if (Shape->HasGeometry)
			mParts.push_back({ Shape, static_cast<lcObjectId>(0), lcModelCheckNoParent, lcMatrix44Identity(), true });
	}

	for (const lcPiece* Piece : OtherPieces)
		AddPiece(Piece, OtherTransform, lcModelCheckNoParent);
}

lcModelCheckSnapshot::lcModelCheckSnapshot(const lcModel* Model, const std::set<const lcPiece*>& IgnoredPieces, const lcBoundingBox& Region)
	: mShapeCache(nullptr), mMaxTime(std::numeric_limits<qint64>::max()), mIgnoredPieces(IgnoredPieces), mRegion(Region)
{
	AddModel(Model, lcMatrix44Identity(), lcModelCheckNoParent);
}

bool lcModelCheckSnapshot::IsInRegion(const lcBoundingBox& Box, const lcBoundingBox& Region)
{
	return Box.Min.x <= Region.Max.x && Box.Min.y <= Region.Max.y && Box.Min.z <= Region.Max.z &&
		Box.Max.x >= Region.Min.x && Box.Max.y >= Region.Min.y && Box.Max.z >= Region.Min.z;
}

// Returns the model with the parts of a piece, or null if the piece is a part.
const lcModel* lcModelCheckSnapshot::GetSubmodel(const lcPieceData* PieceData)
{
	const lcModel* SubModel = nullptr;

	if (PieceData->IsModel())
		SubModel = PieceData->GetModel();
	else if (PieceData->IsProject())
		SubModel = PieceData->GetProject()->GetMainModel();

	return SubModel && !SubModel->IsInlinePart() ? SubModel : nullptr;
}

double lcModelCheckSnapshot::CountParts(const lcModel* Model)
{
	std::unordered_map<const lcModel*, double> Counts;
	const std::function<double(const lcModel*)> Count = [&Counts, &Count](const lcModel* Current)
	{
		const auto Existing = Counts.find(Current);

		if (Existing != Counts.end())
			return Existing->second;

		double PartCount = 0.0;

		for (const std::unique_ptr<lcPiece>& Piece : Current->GetPieces())
		{
			if (Piece->GetStepHide() != LC_STEP_MAX)
				continue;

			const lcModel* SubModel = GetSubmodel(Piece->mPieceData.Get());

			PartCount += SubModel ? Count(SubModel) : 1.0;
		}

		Counts.emplace(Current, PartCount);

		return PartCount;
	};

	return Model->IsInlinePart() ? 0.0 : Count(Model);
}

// Returns false if there wasn't enough time.
bool lcModelCheckSnapshot::AddModel(const lcModel* Model, const lcMatrix44& Transform, uint32_t Parent)
{
	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		if (!mIgnoredPieces.empty() && mIgnoredPieces.count(Piece.get()))
			continue;

		if (!AddPiece(Piece.get(), Transform, Parent))
			return false;
	}

	return true;
}

bool lcModelCheckSnapshot::AddPiece(const lcPiece* Piece, const lcMatrix44& Transform, uint32_t Parent)
{
	// Pieces that are removed again are only there to help with building.
	if (Piece->GetStepHide() != LC_STEP_MAX)
		return true;

	// Reading the time takes longer than most of the work between two calls.
	if (++mTimeCounter % 1024 == 0 && mTimer.elapsed() > mMaxTime)
		return false;

	const lcMatrix44 World = lcMul(Piece->GetWorldMatrixAtStep(LC_STEP_MAX), Transform);

	if (mRegion && !IsInRegion(lcTransformBox(Piece->GetBoundingBox(), World), *mRegion))
		return true;

	if (const lcModel* SubModel = GetSubmodel(Piece->mPieceData.Get()))
	{
		mSubmodels.push_back({ Piece->GetId(), Parent });

		return AddModel(SubModel, World, static_cast<uint32_t>(mSubmodels.size() - 1));
	}

	const lcPartShape* Shape = GetShape(Piece->mPieceData.Get());

	if (!Shape->HasGeometry)
	{
		mSkippedCount++;
		return true;
	}

	mParts.push_back({ Shape, Piece->GetId(), Parent, World, lcModelCheckIsAxisAligned(World) });
	mHasConnectionData |= Shape->HasReceivers;

	return true;
}

std::vector<lcObjectId> lcModelCheckSnapshot::GetPath(uint32_t Part) const
{
	std::vector<lcObjectId> Path = { mParts[Part].Piece };

	for (uint32_t Parent = mParts[Part].Parent; Parent != lcModelCheckNoParent; Parent = mSubmodels[Parent].Parent)
		Path.push_back(mSubmodels[Parent].Piece);

	std::reverse(Path.begin(), Path.end());

	return Path;
}

std::vector<const lcPiece*> lcModelCheckSnapshot::FindPieces(const lcModel* Model, const std::vector<lcObjectId>& Path)
{
	std::vector<const lcPiece*> Pieces;

	for (lcObjectId Id : Path)
	{
		const lcPiece* const Piece = Model ? Model->GetPieceList().Find(static_cast<uint32_t>(Id)) : nullptr;

		if (!Piece)
			return std::vector<const lcPiece*>();

		Pieces.push_back(Piece);
		Model = GetSubmodel(Piece->mPieceData.Get());
	}

	return Pieces;
}

const lcModelCheckSnapshot::lcPartShape* lcModelCheckSnapshot::GetShape(const lcPieceData* PieceData)
{
	std::shared_ptr<const lcPartShape>& Shape = mShapes[PieceData];

	if (Shape)
		return Shape.get();

	// The box of a part that uses other parts can change without a new mesh.
	const lcMesh* const Mesh = PieceData->GetMesh();
	const bool UseCache = mShapeCache && Mesh && PieceData->GetAssetState() == lcAssetState::Loaded && !PieceData->IsModel();

	if (UseCache)
	{
		std::shared_ptr<const lcPartShape>& CachedShape = mShapeCache->mShapes[Mesh->GetId()];

		if (!CachedShape)
			CachedShape = CreateShape(PieceData);

		Shape = CachedShape;
	}
	else
		Shape = CreateShape(PieceData);

	if (Shape->HasGeometry && !Shape->HasReceivers)
		mPartsWithoutData.insert(QString::fromLatin1(PieceData->mFileName));

	return Shape.get();
}

std::shared_ptr<const lcModelCheckSnapshot::lcPartShape> lcModelCheckSnapshot::CreateShape(const lcPieceData* PieceData)
{
	std::shared_ptr<lcPartShape> Shape = std::make_shared<lcPartShape>();

	// The shape of flexible parts is different for each piece.
	if (PieceData->GetAssetState() != lcAssetState::Loaded || !PieceData->GetMesh() || PieceData->GetSynthInfo())
		return Shape;

	AddStuds(*Shape, PieceData);
	AddGeometry(*Shape, PieceData->GetMesh());

	if (PieceData->IsModel() && !PieceData->GetModel()->GetPieces().empty())
	{
		// The other parts that this one uses are not in its mesh.
		Shape->Body = PieceData->GetBoundingBox();
		Shape->HasGeometry = true;
		Shape->FillsBox = true;
	}

	return Shape;
}

void lcModelCheckSnapshot::AddStuds(lcPartShape& Shape, const lcPieceData* PieceData)
{
	const lcConnections& Connections = PieceData->GetConnections();

	for (const lcConnection& Connection : Connections)
	{
		const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);

		if (Cylinder && Cylinder->StudType == lcStudType::Male)
			Shape.Studs.push_back({ Connection.Frame.GetTranslation(), lcNormalize(lcVector3(Connection.Frame[2])) });
		else
			Shape.HasReceivers = true;
	}

	Shape.Connections = Connections;

	if (!PieceData->IsModel() || !Connections.empty())
		return;

	// Parts that are drawn in the project only have connections if they are a decorated part of the library, but use the same primitives for the studs.
	for (const QString& Line : PieceData->GetModel()->GetFileLines())
	{
		const QStringList Tokens = Line.simplified().split(QLatin1Char(' '));

		if (Tokens.size() != 15 || Tokens[0] != QLatin1String("1"))
			continue;

		const QString Name = Tokens[14].toLower();

		if (Name != QLatin1String("stud.dat") && Name != QLatin1String("stud2.dat") && Name != QLatin1String("stud2a.dat") && Name != QLatin1String("stud10.dat") && Name != QLatin1String("stud26.dat"))
			continue;

		float Values[12];

		for (int Index = 0; Index < 12; Index++)
			Values[Index] = Tokens[Index + 2].toFloat();

		const lcVector3 Direction(-Values[4], -Values[7], -Values[10]);

		if (Direction.Length() > 0.0f)
			Shape.Studs.push_back({ lcVector3LDrawToLeoCAD(lcVector3(Values[0], Values[1], Values[2])), lcNormalize(lcVector3LDrawToLeoCAD(Direction)) });
	}
}

void lcModelCheckSnapshot::AddGeometry(lcPartShape& Shape, const lcMesh* Mesh)
{
	std::vector<lcTriangle> Triangles;
	const auto AddSection = [Mesh, &Triangles](const lcMeshSection& Section, const auto* Vertices, const auto* Indices)
	{
		Indices += Section.DrawOffset / sizeof(*Indices);

		for (int Index = 0; Index + 2 < Section.DrawCount; Index += 3)
			Triangles.push_back({ { Vertices[Indices[Index]].Position, Vertices[Indices[Index + 1]].Position, Vertices[Indices[Index + 2]].Position } });
	};

	const lcMeshLod& Lod = Mesh->mLods[LC_MESH_LOD_HIGH];

	for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
	{
		const lcMeshSection& Section = Lod.Sections[SectionIndex];
		const auto AddIndices = [Mesh, &Section, &AddSection](const auto* Vertices)
		{
			if (Mesh->mIndexType == GL_UNSIGNED_SHORT)
				AddSection(Section, Vertices, static_cast<const GLushort*>(Mesh->mIndexData));
			else
				AddSection(Section, Vertices, static_cast<const GLuint*>(Mesh->mIndexData));
		};

		if (Section.PrimitiveType == LC_MESH_TRIANGLES)
			AddIndices(Mesh->GetVertexData());
		else if (Section.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES)
			AddIndices(Mesh->GetTexturedVertexData());
	}

	// Remove the studs.
	std::vector<lcBoundingBox> StudBoxes;

	for (const lcStud& Stud : Shape.Studs)
	{
		const lcVector3 Center = Stud.Position + Stud.Direction * 2.0f;
		const lcVector3 Extent(10.0f, 10.0f, 10.0f);

		StudBoxes.push_back({ Center - Extent, Center + Extent });
	}

	const lcBoxGrid StudGrid(std::move(StudBoxes));
	const auto IsStud = [&Shape, &StudGrid](const lcTriangle& Triangle)
	{
		bool Found = false;

		StudGrid.ForEachBox({ Triangle.Points[0], Triangle.Points[0] }, [&Shape, &Triangle, &Found](size_t StudIndex)
		{
			const lcStud& Stud = Shape.Studs[StudIndex];

			Found = Found || std::all_of(std::begin(Triangle.Points), std::end(Triangle.Points), [&Stud](const lcVector3& Point)
			{
				const lcVector3 Offset = Point - Stud.Position;
				const float Height = lcDot(Offset, Stud.Direction);

				return Height > -0.05f && Height < lcModelCheckStudHeight && lcLengthSquared(Offset) - Height * Height < lcModelCheckStudRadius * lcModelCheckStudRadius;
			});
		});

		return Found;
	};

	Triangles.erase(std::remove_if(Triangles.begin(), Triangles.end(), IsStud), Triangles.end());

	if (Triangles.empty())
		return;

	lcBoundingBox& Body = Shape.Body;
	double Volume = 0.0;

	Body = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

	for (const lcTriangle& Triangle : Triangles)
	{
		for (const lcVector3& Point : Triangle.Points)
		{
			Body.Min = lcMin(Body.Min, Point);
			Body.Max = lcMax(Body.Max, Point);
		}

		Volume += lcDot(Triangle.Points[0], lcCross(Triangle.Points[1], Triangle.Points[2]));
	}

	Shape.HasGeometry = true;

	// A part fills its box if all sides are closed. The lower side usually isn't, and it doesn't matter because other parts only connect to it.
	const lcVector3 Size = Body.Max - Body.Min;
	float Areas[3][2] = {};

	for (const lcTriangle& Triangle : Triangles)
	{
		const lcVector3 Normal = lcCross(Triangle.Points[1] - Triangle.Points[0], Triangle.Points[2] - Triangle.Points[0]) * 0.5f;

		for (int Axis = 0; Axis < 3; Axis++)
		{
			for (int Side = 0; Side < 2; Side++)
			{
				const float Plane = Side ? Body.Max[Axis] : Body.Min[Axis];
				const bool OnSide = std::all_of(std::begin(Triangle.Points), std::end(Triangle.Points), [Axis, Plane](const lcVector3& Point) { return fabsf(Point[Axis] - Plane) < lcModelCheckFaceTolerance; });

				if (OnSide)
					Areas[Axis][Side] += fabsf(Normal[Axis]);
			}
		}
	}

	Shape.FillsBox = true;

	for (int Axis = 0; Axis < 3; Axis++)
	{
		const float Area = Size[(Axis + 1) % 3] * Size[(Axis + 2) % 3] * lcModelCheckMinCoverage;

		Shape.FillsBox &= Areas[Axis][1] >= Area && (Axis == 2 || Areas[Axis][0] >= Area);
	}

	// The studs also cover a part of the top.
	const bool HasJoints = std::any_of(Shape.Connections.begin(), Shape.Connections.end(), [](const lcConnection& Connection) { return Connection.GetStudType() == lcStudType::None; });

	if (Shape.FillsBox && !HasJoints)
		return;

	// Move the polygons into the part, so that they don't intersect the ones of a part that only touches it.
	for (lcTriangle& Triangle : Triangles)
	{
		const lcVector3 Normal = lcCross(Triangle.Points[1] - Triangle.Points[0], Triangle.Points[2] - Triangle.Points[0]);
		const float Length = Normal.Length();

		if (Length < 0.0001f)
			continue;

		const lcVector3 Offset = Normal * ((Volume < 0.0 ? lcModelCheckOverlapTolerance : -lcModelCheckOverlapTolerance) / Length);

		Shape.Triangles.push_back({ { Triangle.Points[0] + Offset, Triangle.Points[1] + Offset, Triangle.Points[2] + Offset } });
	}
}

lcModelCheck::lcModelCheck(std::shared_ptr<const lcModelCheckSnapshot> Snapshot, const lcModelCheckOptions& Options)
	: mSnapshot(std::move(Snapshot)), mParts(mSnapshot->GetParts()), mOptions(Options)
{
	mTimer.start();

	try
	{
		if (mSnapshot->IsStopped())
			throw lcTimeout();

		Check();
	}
	catch (const lcTimeout&)
	{
		mStopped = true;
		mGround = 0.0f;
		mHoldCounts = {};
		mLooseGroupCount = 0;
		mLooseGroups.clear();
		mUncheckedStuds.clear();
		mUncheckedTouches.clear();
	}
}

lcModelCheck::~lcModelCheck()
{
}

// Reading the time takes longer than most of the work between two calls.
void lcModelCheck::CheckTime()
{
	if (++mTimeCounter % 1024 == 0 && (mSnapshot->GetTime() + mTimer.elapsed() > mOptions.MaxTime || (mOptions.Cancel && *mOptions.Cancel)))
		throw lcTimeout();
}

void lcModelCheck::CheckCancel() const
{
	if (mOptions.Cancel && *mOptions.Cancel)
		throw lcTimeout();
}

void lcModelCheck::AddProblem(uint32_t Part, lcPartProblem Problem)
{
	if (mOptions.KeepPartProblems)
		mPartProblems[Part] |= static_cast<quint8>(Problem);
}

void lcModelCheck::Check()
{
	if (mOptions.KeepPartProblems)
		mPartProblems.resize(mParts.size());

	std::vector<lcConnectionGraph::lcShape> Shapes;
	std::vector<lcBoundingBox> Boxes;

	Boxes.reserve(mParts.size());

	for (size_t Index = 0; Index < mParts.size(); Index++)
	{
		const lcPart& Part = mParts[Index];

		CheckTime();
		Boxes.push_back(GetGridBox(Part.Shape->Body, Part.World));

		if (!Part.Shape->Connections.empty())
			Shapes.push_back({ &Part.Shape->Connections, &Part.World, static_cast<uint32_t>(Index) });
	}

	// These take the most time for a large model until the first connection.
	CheckCancel();
	const lcConnectionGraph Graph(std::move(Shapes));
	CheckCancel();
	const lcBoxGrid Grid(std::move(Boxes));
	CheckCancel();
	lcSets HeldSets(mParts.size());

	Graph.ForEachConnection(lcModelCheckMaxPartOverlaps, [this, &HeldSets](uint32_t First, uint32_t Second) { CheckTime(); return HeldSets.Find(First) != HeldSets.Find(Second); },
		[&HeldSets](uint32_t First, uint32_t Second) { HeldSets.Join(First, Second); });

	lcSets StudSets = HeldSets;
	lcSets TouchSets = HeldSets;

	FindOverlaps(Grid, Graph, StudSets, TouchSets);
	FindLooseParts(Grid, HeldSets, StudSets, TouchSets);
}

lcBoundingBox lcModelCheck::GetGridBox(const lcBoundingBox& Body, const lcMatrix44& World)
{
	const lcVector3 Margin(lcModelCheckGridMargin, lcModelCheckGridMargin, lcModelCheckGridMargin);
	const lcBoundingBox Box = lcTransformBox(Body, World);

	return { Box.Min - Margin, Box.Max + Margin };
}

bool lcModelCheck::AreTouching(uint32_t First, uint32_t Second) const
{
	const lcPart& FirstPart = mParts[First];
	const lcPart& SecondPart = mParts[Second];

	return lcOrientedBox(FirstPart.Shape->Body, FirstPart.World, lcModelCheckTouchTolerance).Intersects(lcOrientedBox(SecondPart.Shape->Body, SecondPart.World, lcModelCheckTouchTolerance));
}

// Returns the polygons of a part that are inside of the box of another part, in the model.
std::vector<lcModelCheck::lcTriangle> lcModelCheck::GetTrianglesInBox(const lcPart& Part, const lcPart& BoxPart)
{
	const lcOrientedBox Box(BoxPart.Shape->Body, BoxPart.World, -lcModelCheckOverlapTolerance);
	const lcVector3 Extents(Box.Extents[0], Box.Extents[1], Box.Extents[2]);
	const lcMatrix44& World = Part.World;
	std::vector<lcTriangle> Triangles;

	for (const lcTriangle& Triangle : Part.Shape->Triangles)
	{
		lcTriangle Moved;
		lcVector3 Points[3];

		for (int Index = 0; Index < 3; Index++)
		{
			// Relative to the box, which is more precise in large models.
			Moved.Points[Index] = lcMul30(Triangle.Points[Index], World) + (World.GetTranslation() - Box.Center);
			Points[Index] = lcVector3(lcDot(Moved.Points[Index], Box.Axes[0]), lcDot(Moved.Points[Index], Box.Axes[1]), lcDot(Moved.Points[Index], Box.Axes[2]));
		}

		if (!lcModelCheckTriangleIntersectsBox(Points, Extents))
			continue;

		for (lcVector3& Point : Moved.Points)
			Point += Box.Center;

		Triangles.push_back(Moved);
	}

	return Triangles;
}

// Returns the size of the smallest side of the box that two boxes with a margin share, which is negative if they don't share anything.
float lcModelCheck::GetSharedSize(const lcBoundingBox& First, const lcBoundingBox& Second)
{
	float Shared = FLT_MAX;

	for (int Axis = 0; Axis < 3; Axis++)
		Shared = std::min(Shared, std::min(First.Max[Axis], Second.Max[Axis]) - std::max(First.Min[Axis], Second.Min[Axis]) - 2.0f * lcModelCheckGridMargin);

	return Shared;
}

// Returns true if the bodies of two parts that are connected by a joint are inside of each other. The connection and what is around it doesn't matter,
// because the fingers of a hinge are between each other, and a ball and a pin are larger than their holes.
bool lcModelCheck::HasBodyOverlap(const lcPart& First, const lcPart& Second, const std::vector<lcConnectionJoint>& Joints)
{
	// This is the smallest distance where the hinges, clips, pins and balls of the library can be turned as far as the real parts, and don't fit into each other if they are folded.
	const auto IsInJoint = [&Joints](const lcVector3& Point)
	{
		return std::any_of(Joints.begin(), Joints.end(), [&Point](const lcConnectionJoint& Joint)
		{
			const float Radius = std::max(Joint.Radius + lcModelCheckJointMargin, lcModelCheckMinJointRadius);
			const lcVector3 Offset = Point - Joint.Position;
			const float Along = Joint.IsBall ? 0.0f : lcDot(Offset, Joint.Axis);

			return lcLengthSquared(Offset) - Along * Along < Radius * Radius;
		});
	};

	const auto GetBodyTriangles = [&IsInJoint](const lcPart& Part, const lcPart& Other)
	{
		std::vector<std::pair<lcTriangle, lcBoundingBox>> Triangles;

		for (const lcTriangle& Triangle : GetTrianglesInBox(Part, Other))
			if (!std::all_of(std::begin(Triangle.Points), std::end(Triangle.Points), IsInJoint))
				Triangles.emplace_back(Triangle, lcBoundingBox{ lcMin(lcMin(Triangle.Points[0], Triangle.Points[1]), Triangle.Points[2]), lcMax(lcMax(Triangle.Points[0], Triangle.Points[1]), Triangle.Points[2]) });

		return Triangles;
	};

	const std::vector<std::pair<lcTriangle, lcBoundingBox>> FirstTriangles = GetBodyTriangles(First, Second);

	if (FirstTriangles.empty())
		return false;

	for (const auto& [SecondTriangle, SecondBox] : GetBodyTriangles(Second, First))
	{
		for (const auto& [FirstTriangle, FirstBox] : FirstTriangles)
		{
			if (FirstBox.Min.x > SecondBox.Max.x || FirstBox.Min.y > SecondBox.Max.y || FirstBox.Min.z > SecondBox.Max.z ||
				FirstBox.Max.x < SecondBox.Min.x || FirstBox.Max.y < SecondBox.Min.y || FirstBox.Max.z < SecondBox.Min.z)
				continue;

			for (const lcVector3& Point : lcModelCheckGetIntersections(FirstTriangle.Points, SecondTriangle.Points))
				if (!IsInJoint(Point))
					return true;

			for (const lcVector3& Point : lcModelCheckGetIntersections(SecondTriangle.Points, FirstTriangle.Points))
				if (!IsInJoint(Point))
					return true;
		}
	}

	return false;
}

// The function returns where the parts are connected by something else than studs, and is only called if it matters.
bool lcModelCheck::AreOverlapping(const lcPart& FirstPart, const lcPart& SecondPart, const std::function<std::vector<lcConnectionJoint>()>& GetJoints)
{
	if (!lcOrientedBox(FirstPart.Shape->Body, FirstPart.World, -lcModelCheckOverlapTolerance).Intersects(lcOrientedBox(SecondPart.Shape->Body, SecondPart.World, -lcModelCheckOverlapTolerance)))
		return false;

	// An axle, a pin or a bar is inside of the other part.
	const std::vector<lcConnectionJoint> Joints = GetJoints();

	if (!Joints.empty())
		return HasBodyOverlap(FirstPart, SecondPart, Joints);

	if (FirstPart.Shape->FillsBox && SecondPart.Shape->FillsBox)
		return true;

	// The polygons of the same part in the same place don't intersect.
	if (FirstPart.Shape == SecondPart.Shape)
	{
		float Distance = 0.0f;

		for (int Row = 0; Row < 4; Row++)
			for (int Column = 0; Column < 3; Column++)
				Distance = std::max(Distance, fabsf(FirstPart.World[Row][Column] - SecondPart.World[Row][Column]) * (Row < 3 ? 20.0f : 1.0f));

		if (Distance < 2.0f * lcModelCheckOverlapTolerance)
			return true;
	}

	if (FirstPart.Shape->FillsBox)
		return !GetTrianglesInBox(SecondPart, FirstPart).empty();

	const std::vector<lcTriangle> FirstTriangles = GetTrianglesInBox(FirstPart, SecondPart);

	if (SecondPart.Shape->FillsBox || FirstTriangles.empty())
		return !FirstTriangles.empty();

	for (const lcTriangle& SecondTriangle : GetTrianglesInBox(SecondPart, FirstPart))
		for (const lcTriangle& FirstTriangle : FirstTriangles)
			if (!lcModelCheckGetIntersections(FirstTriangle.Points, SecondTriangle.Points).empty() || !lcModelCheckGetIntersections(SecondTriangle.Points, FirstTriangle.Points).empty())
				return true;

	return false;
}

bool lcModelCheck::HasStudInside(uint32_t StudPart, uint32_t BodyPart) const
{
	const std::vector<lcStud>& Studs = mParts[StudPart].Shape->Studs;

	if (Studs.empty())
		return false;

	const lcOrientedBox Box(mParts[BodyPart].Shape->Body, mParts[BodyPart].World, 0.0f);

	return std::any_of(Studs.begin(), Studs.end(), [this, StudPart, &Box](const lcStud& Stud)
	{
		return Box.Contains(lcMul31(Stud.Position + Stud.Direction * 2.0f, mParts[StudPart].World));
	});
}

void lcModelCheck::FindOverlaps(const lcBoxGrid& Grid, const lcConnectionGraph& Graph, lcSets& StudSets, lcSets& TouchSets)
{
	Grid.ForEachPair([this, &Grid, &Graph, &StudSets, &TouchSets](size_t FirstIndex, size_t SecondIndex)
	{
		CheckTime();

		const uint32_t First = static_cast<uint32_t>(FirstIndex);
		const uint32_t Second = static_cast<uint32_t>(SecondIndex);
		const float Shared = GetSharedSize(Grid.GetBox(First), Grid.GetBox(Second));

		// Most parts are next to each other. Boxes around the rotated ones are larger than the parts, so this is also right for them.
		const bool Overlapping = Shared > lcModelCheckMinShared && AreOverlapping(mParts[First], mParts[Second], [&Graph, First, Second]() { return Graph.GetJoints(First, Second); });

		if (Overlapping)
		{
			mOverlapCount++;
			AddProblem(First, lcPartProblem::Overlap);
			AddProblem(Second, lcPartProblem::Overlap);

			if (mOverlaps.size() < mOptions.MaxResults)
				mOverlaps.push_back({ First, Second });
		}

		if (mParts[First].Shape->HasReceivers && mParts[Second].Shape->HasReceivers)
			return Overlapping;

		if (StudSets.Find(First) != StudSets.Find(Second) && (HasStudInside(First, Second) || HasStudInside(Second, First)))
		{
			StudSets.Join(First, Second);
			TouchSets.Join(First, Second);
		}

		if (TouchSets.Find(First) == TouchSets.Find(Second) || Shared < -2.0f * lcModelCheckTouchTolerance)
			return Overlapping;

		if ((mParts[First].AxisAligned && mParts[Second].AxisAligned) || AreTouching(First, Second))
			TouchSets.Join(First, Second);

		return Overlapping;
	}, lcModelCheckMaxPartOverlaps, [this](size_t Part)
	{
		if (!mCrowdedCount++)
			mCrowdedPart = static_cast<uint32_t>(Part);
	});
}

void lcModelCheck::FindLooseParts(const lcBoxGrid& Grid, lcSets& HeldSets, lcSets& StudSets, lcSets& TouchSets)
{
	const uint32_t PartCount = static_cast<uint32_t>(mParts.size());

	if (!PartCount)
		return;

	const auto GetBottom = [&Grid](uint32_t Part) { return Grid.GetBox(Part).Min.z + lcModelCheckGridMargin; };
	std::vector<uint32_t> Counts(PartCount, 0);
	std::vector<float> Bottoms(PartCount, FLT_MAX);

	for (uint32_t Part = 0; Part < PartCount; Part++)
	{
		const uint32_t Set = TouchSets.Find(Part);

		Counts[Set]++;
		Bottoms[Set] = std::min(Bottoms[Set], GetBottom(Part));
	}

	mGround = mOptions.Ground.value_or(*std::min_element(Bottoms.begin(), Bottoms.end()));

	const float MaxBottom = mGround + lcModelCheckGroundTolerance;
	std::vector<quint8> OnGround(PartCount, 0);

	for (uint32_t Part = 0; Part < PartCount; Part++)
	{
		if (GetBottom(Part) > MaxBottom)
			continue;

		OnGround[HeldSets.Find(Part)] |= 1;
		OnGround[StudSets.Find(Part)] |= 2;
		OnGround[TouchSets.Find(Part)] |= 4;
	}

	std::unordered_map<uint32_t, size_t> LooseGroups;

	for (uint32_t Part = 0; Part < PartCount; Part++)
	{
		lcHold Hold = lcHold::Loose;

		if (OnGround[HeldSets.Find(Part)] & 1)
			Hold = lcHold::Held;
		else if (OnGround[StudSets.Find(Part)] & 2)
			Hold = lcHold::UncheckedStud;
		else if (OnGround[TouchSets.Find(Part)] & 4)
			Hold = lcHold::UncheckedTouch;

		mHoldCounts[static_cast<size_t>(Hold)]++;

		if (Hold == lcHold::Loose)
			AddProblem(Part, lcPartProblem::Loose);
		else if (Hold != lcHold::Held)
			AddProblem(Part, lcPartProblem::HoldUnchecked);

		if (Hold == lcHold::UncheckedStud && mUncheckedStuds.size() < mOptions.MaxResults)
			mUncheckedStuds.push_back(Part);

		if (Hold == lcHold::UncheckedTouch && mUncheckedTouches.size() < mOptions.MaxResults)
			mUncheckedTouches.push_back(Part);

		if (Hold != lcHold::Loose)
			continue;

		const uint32_t Set = TouchSets.Find(Part);

		if (Set == Part)
		{
			mLooseGroupCount++;

			if (mLooseGroups.size() < mOptions.MaxResults)
			{
				LooseGroups.emplace(Part, mLooseGroups.size());
				mLooseGroups.push_back({ Part, Counts[Set], false, Bottoms[Set], {} });
			}
		}

		const auto Group = LooseGroups.find(Set);

		if (Group == LooseGroups.end())
			continue;

		if (std::vector<uint32_t>& GroupParts = mLooseGroups[Group->second].Parts; mOptions.KeepPartProblems && GroupParts.size() < MaxGroupParts)
			GroupParts.push_back(Part);

		if (mLooseGroups[Group->second].TouchesOthers)
			continue;

		Grid.ForEachBox(Grid.GetBox(Part), [this, Part, Set, &Group, &TouchSets](size_t Other)
		{
			CheckTime();

			if (TouchSets.Find(static_cast<uint32_t>(Other)) == Set || !AreTouching(Part, static_cast<uint32_t>(Other)))
				return true;

			mLooseGroups[Group->second].TouchesOthers = true;

			return false;
		});
	}
}

lcOverlapSearch::lcOverlapSearch(const lcModelCheckSnapshot& Moving, const lcModelCheckSnapshot& Others)
	: mMoving(Moving), mOthers(Others), mGrid(GetBoxes(Others))
{
}

std::vector<lcBoundingBox> lcOverlapSearch::GetBoxes(const lcModelCheckSnapshot& Snapshot)
{
	std::vector<lcBoundingBox> Boxes;

	Boxes.reserve(Snapshot.GetParts().size());

	for (const lcModelCheckSnapshot::lcPart& Part : Snapshot.GetParts())
		Boxes.push_back(lcModelCheck::GetGridBox(Part.Shape->Body, Part.World));

	return Boxes;
}

std::vector<lcObjectId> lcOverlapSearch::FindPieces(const lcMatrix44& Transform, size_t MaxPieces) const
{
	std::set<lcObjectId> Pieces;

	for (const lcModelCheckSnapshot::lcPart& MovingPart : mMoving.GetParts())
	{
		if (Pieces.size() >= MaxPieces)
			break;

		lcModelCheckSnapshot::lcPart Part = MovingPart;

		Part.World = lcMul(MovingPart.World, Transform);

		const lcBoundingBox Box = lcModelCheck::GetGridBox(Part.Shape->Body, Part.World);

		mGrid.ForEachBox(Box, [this, MaxPieces, &Part, &Box, &Pieces](size_t Index)
		{
			const lcModelCheckSnapshot::lcPart& Other = mOthers.GetParts()[Index];

			if (lcModelCheck::GetSharedSize(Box, mGrid.GetBox(Index)) <= lcModelCheckMinShared)
				return true;

			const auto GetJoints = [&Part, &Other]()
			{
				return lcConnectionGraph({ { &Part.Shape->Connections, &Part.World, 0 }, { &Other.Shape->Connections, &Other.World, 1 } }).GetJoints(0, 1);
			};

			if (lcModelCheck::AreOverlapping(Part, Other, GetJoints))
				Pieces.insert(mOthers.GetPath(static_cast<uint32_t>(Index)).front());

			return Pieces.size() < MaxPieces;
		});
	}

	return std::vector<lcObjectId>(Pieces.begin(), Pieces.end());
}
