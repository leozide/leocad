#include "lc_global.h"
#include "lc_partdecorator.h"
#include "lc_application.h"
#include "lc_file.h"
#include "lc_library.h"
#include "lc_piecedata.h"

#include <QImageWriter>
#include <QPainter>

// A line of the part, or of a file that is used in it. The lines of a file follow the line that uses it.
struct lcDecoratorLine
{
	int Type = 0;
	QByteArray Color;
	std::array<lcVector3, 4> Points;
	float Area = 0.0f;
	bool Stud = false;

	// For files.
	QByteArray Name;
	lcMatrix44 Transform;
	size_t End = 0;
	bool Primitive = false;
	bool Invert = false;

	int GetPointCount() const
	{
		return Type == 2 ? 2 : (Type == 3 ? 3 : 4);
	}

	bool IsPolygon() const
	{
		return Type == 3 || Type == 4;
	}
};

// In LDUs.
constexpr float LC_DECORATOR_DISTANCE = 0.1f;
constexpr float LC_DECORATOR_MIN_SIDE = 3.0f;
constexpr float LC_DECORATOR_MIN_AREA = 60.0f;
constexpr size_t LC_DECORATOR_MAX_PLANES = 60;

lcPartDecorator::lcPartDecorator() = default;
lcPartDecorator::~lcPartDecorator() = default;
lcPartDecorator::lcPartDecorator(lcPartDecorator&&) = default;
lcPartDecorator& lcPartDecorator::operator=(lcPartDecorator&&) = default;

lcResult<lcPartDecorator> lcPartDecorator::Open(lcPiecesLibrary* Library, const lcPieceData* PieceData)
{
	if (PieceData && PieceData->IsLibraryPiece())
		if (const lcPieceData* Moved = Library->FindMovedPart(PieceData))
			PieceData = Moved;

	if (!PieceData || !PieceData->IsLibraryPiece())
		return lcUnexpected(tr("Only parts of the parts library can be decorated."));

	lcPartDecorator Decorator;
	std::vector<QByteArray> ParentNames;

	Decorator.mBase = QString::fromLatin1(PieceData->mFileName);
	Decorator.mDescription = QString::fromLatin1(PieceData->m_strDescription);

	if (lcResult<void> Result = Decorator.ReadFile(Library, PieceData->mFileName, lcMatrix44Identity(), "16", false, false, ParentNames); !Result)
		return lcUnexpected(tr("Part '%1' can't be decorated: %2").arg(Decorator.mBase, Result.error()));

	Decorator.FindFaces();

	return Decorator;
}

static float lcReadFloat(const QByteArray& Text, bool& Valid)
{
	bool Parsed;
	const float Value = Text.toFloat(&Parsed);

	Valid &= Parsed && std::isfinite(Value);

	return Value;
}

lcResult<void> lcPartDecorator::ReadFile(lcPiecesLibrary* Library, const QByteArray& Name, const lcMatrix44& Transform, const QByteArray& Color, bool Invert, bool Stud, std::vector<QByteArray>& ParentNames)
{
	constexpr size_t MaxLines = 200000;
	constexpr size_t MaxDepth = 32;
	const QByteArray Key = Name.toUpper().replace('\\', '/');

	if (ParentNames.size() >= MaxDepth || std::find(ParentNames.begin(), ParentNames.end(), Key) != ParentNames.end())
		return lcUnexpected(tr("file '%1' uses itself.").arg(QString::fromLatin1(Name)));

	const lcLibraryPrimitive* Primitive = ParentNames.empty() ? nullptr : Library->FindPrimitive(Key.constData());
	const lcResult<lcOpenedLibraryFile> File = Primitive ? Library->OpenPrimitiveFile(Primitive) : Library->OpenPieceDataFile(Key.constData());

	if (!File)
		return lcUnexpected(tr("file '%1' is missing.").arg(QString::fromLatin1(Name)));

	Stud |= Primitive && Primitive->mStud;

	const bool Mirrored = Transform.Determinant() < 0.0f;
	bool Certified = false;
	bool Clockwise = false;
	bool InvertNext = false;
	char Buffer[1024];

	ParentNames.push_back(Key);

	while (File.value().File->ReadLine(Buffer, sizeof(Buffer)))
	{
		const QByteArray Text = QByteArray(Buffer).simplified();

		if (Text.isEmpty())
			continue;

		if (mLines.size() > MaxLines)
			return lcUnexpected(tr("it has too many lines."));

		const QList<QByteArray> Words = Text.split(' ');

		if (Words[0] == "0")
		{
			if (Words.size() < 2)
				continue;

			if (Words[1] == "!TEXMAP" || Words[1] == "!:")
				return lcUnexpected(tr("it already has a picture."));

			if (Words[1] == "BFC")
			{
				for (int WordIndex = 2; WordIndex < Words.size(); WordIndex++)
				{
					const QByteArray& Word = Words[WordIndex];

					if (Word == "INVERTNEXT")
						InvertNext = true;
					else if (Word == "CW" || Word == "CCW")
					{
						Clockwise = Word == "CW";
						Certified = true;
					}
					else if (Word == "CERTIFY")
						Certified = true;
					else if (Word == "NOCERTIFY" || Word == "NOCLIP")
						mCertified = false;
				}
			}
			else if (ParentNames.size() == 1 && Words[1] == "Author:")
				mAuthor = Text;
			else if (ParentNames.size() == 1 && Words[1] == "!LICENSE")
				mLicense = Text;

			continue;
		}

		const int Type = Words[0].size() == 1 ? Words[0][0] - '0' : 0;

		if (Type < 1 || Type > 5 || Words.size() < (Type == 1 ? 15 : (Type == 2 ? 8 : (Type == 3 ? 11 : 14))))
		{
			InvertNext = false;
			continue;
		}

		lcDecoratorLine Line;
		bool Valid = true;

		Line.Type = Type;
		Line.Stud = Stud;
		Line.Color = Words[1] == "16" ? Color : Words[1];

		if (Type == 1)
		{
			float Values[12];

			for (int ValueIndex = 0; ValueIndex < 12; ValueIndex++)
				Values[ValueIndex] = lcReadFloat(Words[2 + ValueIndex], Valid);

			if (!Valid)
				continue;

			// Names can have spaces.
			Line.Name = Words.mid(14).join(' ');
			Line.Transform = lcMul(lcMatrix44(lcVector4(Values[3], Values[6], Values[9], 0.0f), lcVector4(Values[4], Values[7], Values[10], 0.0f),
			                                  lcVector4(Values[5], Values[8], Values[11], 0.0f), lcVector4(Values[0], Values[1], Values[2], 1.0f)), Transform);
			Line.Primitive = Library->FindPrimitive(Line.Name.toUpper().replace('\\', '/').constData()) != nullptr;
			Line.Invert = Invert != InvertNext;
			InvertNext = false;

			const size_t LineIndex = mLines.size();
			mLines.push_back(Line);

			if (lcResult<void> Result = ReadFile(Library, Line.Name, Line.Transform, Line.Color, Line.Invert, Stud, ParentNames); !Result)
				return Result;

			mLines[LineIndex].End = mLines.size();
			continue;
		}

		InvertNext = false;

		for (int PointIndex = 0; PointIndex < Line.GetPointCount(); PointIndex++)
		{
			float Values[3];

			for (int ValueIndex = 0; ValueIndex < 3; ValueIndex++)
				Values[ValueIndex] = lcReadFloat(Words[2 + PointIndex * 3 + ValueIndex], Valid);

			Line.Points[PointIndex] = lcMul31(lcVector3(Values[0], Values[1], Values[2]), Transform);
		}

		if (!Valid)
			continue;

		if (Line.IsPolygon())
		{
			mCertified &= Certified;

			if ((Clockwise != Invert) != Mirrored)
				std::reverse(Line.Points.begin(), Line.Points.begin() + Line.GetPointCount());
		}

		mLines.push_back(Line);
	}

	ParentNames.pop_back();

	return lcResult<void>();
}

struct lcDecoratorTriangle
{
	lcVector3 Points[3];
};

struct lcDecoratorPlane
{
	lcVector3 Normal;
	float Distance = 0.0f;
	float Area = 0.0f;
	std::vector<size_t> Lines;

	bool Contains(const lcDecoratorLine& Line) const
	{
		for (int PointIndex = 0; PointIndex < Line.GetPointCount(); PointIndex++)
			if (fabsf(lcDot(Normal, Line.Points[PointIndex]) - Distance) > LC_DECORATOR_DISTANCE)
				return false;

		return true;
	}
};

static bool lcIsBlocked(const lcVector3& Start, const lcVector3& Direction, const std::vector<lcDecoratorTriangle>& Triangles)
{
	for (const lcDecoratorTriangle& Triangle : Triangles)
	{
		const lcVector3 Edge1 = Triangle.Points[1] - Triangle.Points[0];
		const lcVector3 Edge2 = Triangle.Points[2] - Triangle.Points[0];
		const lcVector3 P = lcCross(Direction, Edge2);
		const float Determinant = lcDot(Edge1, P);

		if (fabsf(Determinant) < 1.0e-6f)
			continue;

		const lcVector3 Offset = Start - Triangle.Points[0];
		const float U = lcDot(Offset, P) / Determinant;

		if (U < 0.0f || U > 1.0f)
			continue;

		const lcVector3 Q = lcCross(Offset, Edge1);
		const float V = lcDot(Direction, Q) / Determinant;

		if (V >= 0.0f && U + V <= 1.0f && lcDot(Edge2, Q) / Determinant > LC_DECORATOR_DISTANCE)
			return true;
	}

	return false;
}

// The part of a plane that belongs together, found on a grid because the polygons don't always share their corners.
class lcDecoratorGrid
{
public:
	lcDecoratorGrid(const std::vector<lcDecoratorLine>& Lines, const lcDecoratorPlane& Plane, const lcVector3& Right, const lcVector3& Up)
	    : mRight(Right), mUp(Up)
	{
		mMin = lcVector2(FLT_MAX, FLT_MAX);
		lcVector2 Max(-FLT_MAX, -FLT_MAX);

		for (size_t LineIndex : Plane.Lines)
		{
			for (int PointIndex = 0; PointIndex < Lines[LineIndex].GetPointCount(); PointIndex++)
			{
				const lcVector2 Point = Project(Lines[LineIndex].Points[PointIndex]);

				mMin = lcVector2(qMin(mMin.x, Point.x), qMin(mMin.y, Point.y));
				Max = lcVector2(qMax(Max.x, Point.x), qMax(Max.y, Point.y));
			}
		}

		mCell = qMax(0.5f, qMax(Max.x - mMin.x, Max.y - mMin.y) / 1000.0f);
		mColumns = static_cast<int>((Max.x - mMin.x) / mCell) + 1;
		mRows = static_cast<int>((Max.y - mMin.y) / mCell) + 1;
		mCells.resize(static_cast<size_t>(mColumns) * mRows, -1);

		for (size_t LineIndex : Plane.Lines)
			Fill(Lines[LineIndex]);

		FindRegions();
	}

	lcVector2 Project(const lcVector3& Point) const
	{
		return lcVector2(lcDot(Point, mRight), lcDot(Point, mUp));
	}

	int GetRegionCount() const
	{
		return static_cast<int>(mRegions.size());
	}

	const std::vector<int>& GetCells(int Region) const
	{
		return mRegions[Region];
	}

	float GetCellSize() const
	{
		return mCell;
	}

	lcVector2 GetCellCenter(int Cell) const
	{
		return lcVector2(mMin.x + (Cell % mColumns + 0.5f) * mCell, mMin.y + (Cell / mColumns + 0.5f) * mCell);
	}

	// Returns the region at a point or directly beside it.
	int GetRegion(const lcVector2& Point) const
	{
		const int Column = static_cast<int>(floorf((Point.x - mMin.x) / mCell));
		const int Row = static_cast<int>(floorf((Point.y - mMin.y) / mCell));
		int Nearest = -1;

		for (int Y = Row - 1; Y <= Row + 1; Y++)
		{
			for (int X = Column - 1; X <= Column + 1; X++)
			{
				const int Region = GetCell(X, Y);

				if (Region >= 0 && (Nearest < 0 || (X == Column && Y == Row)))
					Nearest = Region;
			}
		}

		return Nearest;
	}

	float GetPerimeter(int Region) const
	{
		int Sides = 0;

		for (int Cell : mRegions[Region])
		{
			const int X = Cell % mColumns;
			const int Y = Cell / mColumns;

			Sides += (GetCell(X - 1, Y) != Region) + (GetCell(X + 1, Y) != Region) + (GetCell(X, Y - 1) != Region) + (GetCell(X, Y + 1) != Region);
		}

		return Sides * mCell;
	}

protected:
	// -1 is empty, -2 is a covered cell without a region.
	int GetCell(int Column, int Row) const
	{
		return Column < 0 || Row < 0 || Column >= mColumns || Row >= mRows ? -1 : mCells[static_cast<size_t>(Row) * mColumns + Column];
	}

	void Fill(const lcDecoratorLine& Line)
	{
		for (int TriangleIndex = 0; TriangleIndex < Line.GetPointCount() - 2; TriangleIndex++)
		{
			const lcVector2 A = Project(Line.Points[0]), B = Project(Line.Points[TriangleIndex + 1]), C = Project(Line.Points[TriangleIndex + 2]);
			const auto Side = [](const lcVector2& From, const lcVector2& To, const lcVector2& Point) { return (To.x - From.x) * (Point.y - From.y) - (To.y - From.y) * (Point.x - From.x); };
			const int FirstColumn = static_cast<int>((qMin(A.x, qMin(B.x, C.x)) - mMin.x) / mCell);
			const int LastColumn = static_cast<int>((qMax(A.x, qMax(B.x, C.x)) - mMin.x) / mCell);
			const int FirstRow = static_cast<int>((qMin(A.y, qMin(B.y, C.y)) - mMin.y) / mCell);
			const int LastRow = static_cast<int>((qMax(A.y, qMax(B.y, C.y)) - mMin.y) / mCell);

			for (int Row = qMax(0, FirstRow); Row <= LastRow && Row < mRows; Row++)
			{
				for (int Column = qMax(0, FirstColumn); Column <= LastColumn && Column < mColumns; Column++)
				{
					const lcVector2 Center(mMin.x + (Column + 0.5f) * mCell, mMin.y + (Row + 0.5f) * mCell);
					const float Sides[3] = { Side(A, B, Center), Side(B, C, Center), Side(C, A, Center) };

					if ((Sides[0] >= 0.0f && Sides[1] >= 0.0f && Sides[2] >= 0.0f) || (Sides[0] <= 0.0f && Sides[1] <= 0.0f && Sides[2] <= 0.0f))
						mCells[static_cast<size_t>(Row) * mColumns + Column] = -2;
				}
			}
		}
	}

	void FindRegions()
	{
		for (int Start = 0; Start < static_cast<int>(mCells.size()); Start++)
		{
			if (mCells[Start] != -2)
				continue;

			const int Region = static_cast<int>(mRegions.size());
			std::vector<int> Cells{ Start };

			mCells[Start] = Region;

			for (size_t CellIndex = 0; CellIndex < Cells.size(); CellIndex++)
			{
				const int X = Cells[CellIndex] % mColumns;
				const int Y = Cells[CellIndex] / mColumns;

				for (const auto& [Column, Row] : { std::make_pair(X - 1, Y), std::make_pair(X + 1, Y), std::make_pair(X, Y - 1), std::make_pair(X, Y + 1) })
				{
					if (GetCell(Column, Row) != -2)
						continue;

					Cells.push_back(Row * mColumns + Column);
					mCells[Cells.back()] = Region;
				}
			}

			mRegions.push_back(std::move(Cells));
		}
	}

	lcVector3 mRight;
	lcVector3 mUp;
	lcVector2 mMin;
	float mCell;
	int mColumns;
	int mRows;
	std::vector<int> mCells;
	std::vector<std::vector<int>> mRegions;
};

// The names of the viewpoints that show the faces. LDraw has Y down and Z to the back, and left is the side towards +X in LeoCAD.
static QString lcGetFaceDirection(const lcVector3& Normal)
{
	const std::pair<const char*, lcVector3> Directions[] = { { "front", lcVector3(0, 0, -1) }, { "back", lcVector3(0, 0, 1) }, { "left", lcVector3(1, 0, 0) },
		{ "right", lcVector3(-1, 0, 0) }, { "top", lcVector3(0, -1, 0) }, { "bottom", lcVector3(0, 1, 0) } };
	const char* Name = nullptr;
	float Best = -1.0f;

	for (const auto& [Direction, Vector] : Directions)
	{
		const float Dot = lcDot(Normal, Vector);

		// Slopes with 45 degrees belong to their side.
		if (Dot > Best + 0.02f)
		{
			Best = Dot;
			Name = Direction;
		}
	}

	return QString::fromLatin1(Name);
}

void lcPartDecorator::FindFaces()
{
	constexpr float MinPolygonArea = 1.0f;
	std::vector<size_t> Polygons;
	std::vector<lcDecoratorPlane> Planes;

	for (size_t LineIndex = 0; LineIndex < mLines.size(); LineIndex++)
	{
		lcDecoratorLine& Line = mLines[LineIndex];

		if (!Line.IsPolygon())
			continue;

		for (int TriangleIndex = 0; TriangleIndex < Line.GetPointCount() - 2; TriangleIndex++)
			Line.Area += lcLength(lcCross(Line.Points[TriangleIndex + 1] - Line.Points[0], Line.Points[TriangleIndex + 2] - Line.Points[0])) / 2.0f;

		Polygons.push_back(LineIndex);
	}

	// The normals of the large polygons are more exact.
	std::stable_sort(Polygons.begin(), Polygons.end(), [this](size_t First, size_t Second) { return mLines[First].Area > mLines[Second].Area; });

	for (size_t LineIndex : Polygons)
	{
		const lcDecoratorLine& Line = mLines[LineIndex];
		auto Plane = std::find_if(Planes.begin(), Planes.end(), [&Line](const lcDecoratorPlane& Current) { return Current.Contains(Line); });

		if (Plane == Planes.end())
		{
			if (Line.Area < MinPolygonArea || Line.Stud)
				continue;

			lcDecoratorPlane NewPlane;
			const lcVector3 First = lcCross(Line.Points[1] - Line.Points[0], Line.Points[2] - Line.Points[0]);
			const lcVector3 Second = lcCross(Line.Points[2] - Line.Points[0], Line.Points[Line.GetPointCount() - 1] - Line.Points[0]);

			NewPlane.Normal = lcNormalize(lcLength(First) > lcLength(Second) ? First : Second);
			NewPlane.Distance = lcDot(NewPlane.Normal, Line.Points[0]);

			if (!NewPlane.Contains(Line))
				continue;

			Plane = Planes.insert(Planes.end(), NewPlane);
		}

		// Pictures aren't printed on studs.
		if (Line.Stud)
			continue;

		Plane->Lines.push_back(LineIndex);
		Plane->Area += Line.Area;
	}

	struct Candidate
	{
		lcPartFace Face;
		std::vector<size_t> Lines;
	};

	std::vector<Candidate> Candidates;

	// Parts such as rocks and large animals have hundreds of small planes.
	std::stable_sort(Planes.begin(), Planes.end(), [](const lcDecoratorPlane& First, const lcDecoratorPlane& Second) { return First.Area > Second.Area; });

	if (Planes.size() > LC_DECORATOR_MAX_PLANES)
		Planes.resize(LC_DECORATOR_MAX_PLANES);

	for (const lcDecoratorPlane& Plane : Planes)
	{
		if (Plane.Area < LC_DECORATOR_MIN_AREA)
			continue;

		for (const float Sign : { 1.0f, -1.0f })
		{
			Candidate Base;
			lcPartFace& Face = Base.Face;

			// The top of a picture is up on the sides and slopes, at the back on the top and at the front on the bottom, like in the viewpoints.
			Face.Normal = Plane.Normal * Sign;

			const lcVector3 UpAxis = fabsf(Face.Normal.y) < 0.999f ? lcVector3(0, -1, 0) : lcVector3(0, 0, Face.Normal.y < 0.0f ? 1 : -1);

			Face.Up = lcNormalize(UpAxis - Face.Normal * lcDot(UpAxis, Face.Normal));
			Face.Right = lcCross(Face.Up, Face.Normal);

			std::vector<lcDecoratorTriangle> Front;

			for (size_t LineIndex : Polygons)
			{
				const lcDecoratorLine& Line = mLines[LineIndex];
				float Height = -FLT_MAX;

				for (int PointIndex = 0; PointIndex < Line.GetPointCount(); PointIndex++)
					Height = qMax(Height, lcDot(Face.Normal, Line.Points[PointIndex]) - Plane.Distance * Sign);

				if (Height > LC_DECORATOR_DISTANCE)
					for (int TriangleIndex = 0; TriangleIndex < Line.GetPointCount() - 2; TriangleIndex++)
						Front.push_back({ { Line.Points[0], Line.Points[TriangleIndex + 1], Line.Points[TriangleIndex + 2] } });
			}

			const lcDecoratorGrid Grid(mLines, Plane, Face.Right, Face.Up);
			const float CellArea = Grid.GetCellSize() * Grid.GetCellSize();
			std::vector<float> CurveLengths(Grid.GetRegionCount(), 0.0f);

			for (const lcDecoratorLine& Line : mLines)
				if (Line.Type == 5 && fabsf(lcDot(Face.Normal, Line.Points[0]) - Plane.Distance * Sign) < LC_DECORATOR_DISTANCE && fabsf(lcDot(Face.Normal, Line.Points[1]) - Plane.Distance * Sign) < LC_DECORATOR_DISTANCE)
					if (const int Region = Grid.GetRegion(Grid.Project((Line.Points[0] + Line.Points[1]) * 0.5f)); Region >= 0)
						CurveLengths[Region] += lcLength(Line.Points[1] - Line.Points[0]);

			std::vector<std::vector<size_t>> RegionLines(Grid.GetRegionCount());

			for (size_t LineIndex : Plane.Lines)
			{
				const lcDecoratorLine& Line = mLines[LineIndex];

				if (const int Region = Grid.GetRegion(Grid.Project((Line.Points[0] + Line.Points[1] + Line.Points[2]) / 3.0f)); Region >= 0)
					RegionLines[Region].push_back(LineIndex);
			}

			for (int Region = 0; Region < Grid.GetRegionCount(); Region++)
			{
				const std::vector<int>& Cells = Grid.GetCells(Region);
				Candidate Current = Base;
				lcVector2 Min(FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX);

				Current.Face.Area = Cells.size() * CellArea;

				if (Current.Face.Area < LC_DECORATOR_MIN_AREA || RegionLines[Region].empty())
					continue;

				for (size_t LineIndex : RegionLines[Region])
				{
					for (int PointIndex = 0; PointIndex < mLines[LineIndex].GetPointCount(); PointIndex++)
					{
						const lcVector2 Point = Grid.Project(mLines[LineIndex].Points[PointIndex]);

						Min = lcVector2(qMin(Min.x, Point.x), qMin(Min.y, Point.y));
						Max = lcVector2(qMax(Max.x, Point.x), qMax(Max.y, Point.y));
					}
				}

				Current.Face.Width = Max.x - Min.x;
				Current.Face.Height = Max.y - Min.y;

				// Most of a picture would be beside the edges around the bottom of a part.
				if (qMin(Current.Face.Width, Current.Face.Height) < LC_DECORATOR_MIN_SIDE || Current.Face.Area < Current.Face.Width * Current.Face.Height * 0.45f || Grid.GetRegion(lcVector2((Min.x + Max.x) / 2.0f, (Min.y + Max.y) / 2.0f)) != Region)
					continue;

				// Some faces have holes below their studs, the picture would be around these.
				const bool HasStuds = std::any_of(mLines.begin(), mLines.end(), [&](const lcDecoratorLine& Line)
				{
					if (!Line.Stud || !Line.IsPolygon())
						return false;

					const float Height = lcDot(Face.Normal, Line.Points[0]) - Plane.Distance * Sign;
					const lcVector2 Point = Grid.Project(Line.Points[0]);

					return Height > 1.0f && Height < 6.0f && Point.x > Min.x + 1.0f && Point.x < Max.x - 1.0f && Point.y > Min.y + 1.0f && Point.y < Max.y - 1.0f;
				});

				if (HasStuds)
					continue;

				const bool Curved = CurveLengths[Region] > Grid.GetPerimeter(Region) * 0.35f;

				// One piece of a curve is enough to know that the part has some, and the test if it can be seen takes the most time.
				if (Curved && mFaces.Curved)
					continue;

				const lcVector3 PlaneOrigin = Face.Normal * (Plane.Distance * Sign);
				const auto CountFree = [&](size_t MaxSamples, const std::vector<lcVector3>& Directions)
				{
					const size_t Samples = qMin(MaxSamples, Cells.size());
					int Free = 0;

					for (size_t Sample = 0; Sample < Samples; Sample++)
					{
						const lcVector2 Point = Grid.GetCellCenter(Cells[Cells.size() * Sample / Samples]);
						const lcVector3 Start = PlaneOrigin + Face.Right * Point.x + Face.Up * Point.y;

						for (const lcVector3& Direction : Directions)
							Free += !lcIsBlocked(Start, Direction, Front);
					}

					return static_cast<float>(Free) / (Samples * Directions.size());
				};

				std::vector<lcVector3> Tilted;

				for (int Direction = 0; Direction < 8; Direction++)
					Tilted.push_back(lcNormalize(Face.Normal + Face.Right * cosf(Direction * LC_PI / 4.0f) + Face.Up * sinf(Direction * LC_PI / 4.0f)));

				// Studs cover more than a tenth of a face. A face deep inside of a part can only be seen from straight in front.
				if (CountFree(200, { Face.Normal }) < 0.95f || CountFree(30, Tilted) < 0.3f)
					continue;

				// The lines at smooth edges are around the parts of a curve.
				if (Curved)
				{
					mFaces.Curved = true;
					continue;
				}

				Current.Lines = RegionLines[Region];
				Current.Face.Center = PlaneOrigin + Face.Right * ((Min.x + Max.x) / 2.0f) + Face.Up * ((Min.y + Max.y) / 2.0f);
				Candidates.push_back(std::move(Current));
			}
		}
	}

	// The front is the best one of several faces with the same size.
	const auto GetKey = [](const Candidate& Current)
	{
		const QStringList Directions = { QStringLiteral("front"), QStringLiteral("back"), QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("top"), QStringLiteral("bottom") };

		return std::make_pair(-qRound(Current.Face.Area), Directions.indexOf(lcGetFaceDirection(Current.Face.Normal)));
	};

	std::stable_sort(Candidates.begin(), Candidates.end(), [&GetKey](const Candidate& First, const Candidate& Second) { return GetKey(First) < GetKey(Second); });

	std::map<QString, int> Counts;

	for (Candidate& Current : Candidates)
	{
		const QString Direction = lcGetFaceDirection(Current.Face.Normal);
		const int Count = ++Counts[Direction];

		Current.Face.Id = Count == 1 ? Direction : Direction + QString::number(Count);
		mFaces.Faces.push_back(Current.Face);
		mFaceLines.push_back(std::move(Current.Lines));
	}
}

QSize lcPartDecorator::GetPictureSize(const lcPartFace& Face, int MaxSize)
{
	constexpr float PixelsPerUnit = 8.0f;

	// Textures have powers of two.
	const auto GetSize = [MaxSize](float Length)
	{
		int Size = 16;

		while (Size < MaxSize && Size < Length * PixelsPerUnit)
			Size *= 2;

		return Size;
	};

	return QSize(GetSize(Face.Width), GetSize(Face.Height));
}

// The transparent pixels get the color of the ones next to them, because it's mixed into the edges of the print when it's drawn in another size.
static void lcFillTransparentPixels(QImage& Image)
{
	std::vector<QPoint> Pixels;
	QImage Filled(Image.size(), QImage::Format_Grayscale8);

	Filled.fill(0);

	for (int y = 0; y < Image.height(); y++)
	{
		for (int x = 0; x < Image.width(); x++)
		{
			if (qAlpha(reinterpret_cast<const QRgb*>(Image.constScanLine(y))[x]))
			{
				Filled.scanLine(y)[x] = 1;
				Pixels.emplace_back(x, y);
			}
		}
	}

	for (size_t PixelIndex = 0; PixelIndex < Pixels.size(); PixelIndex++)
	{
		const QPoint Pixel = Pixels[PixelIndex];
		const QRgb Color = reinterpret_cast<const QRgb*>(Image.constScanLine(Pixel.y()))[Pixel.x()] & 0x00ffffff;

		for (const QPoint& Offset : { QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1) })
		{
			const QPoint Next = Pixel + Offset;

			if (!Image.rect().contains(Next) || Filled.constScanLine(Next.y())[Next.x()])
				continue;

			Filled.scanLine(Next.y())[Next.x()] = 1;
			reinterpret_cast<QRgb*>(Image.scanLine(Next.y()))[Next.x()] = Color;
			Pixels.push_back(Next);
		}
	}
}

lcResult<QImage> lcPartDecorator::ComposePicture(const lcPartFace& Face, const lcDecoration& Decoration, int MaxSize)
{
	if (Decoration.Image.isNull())
		return lcUnexpected(tr("There is no picture."));

	const auto IsInRange = [](double Value, double Min, double Max) { return Value >= Min && Value <= Max; };

	if (!IsInRange(Decoration.Position.x(), 0.0, 1.0) || !IsInRange(Decoration.Position.y(), 0.0, 1.0))
		return lcUnexpected(tr("The position of the picture must be from 0 to 1."));

	if (!IsInRange(Decoration.Scale, 0.01, 100.0))
		return lcUnexpected(tr("The scale of the picture must be from 0.01 to 100."));

	if (!IsInRange(Decoration.Rotation, -360.0, 360.0))
		return lcUnexpected(tr("The rotation of the picture must be from -360 to 360 degrees."));

	const double Angle = qDegreesToRadians(Decoration.Rotation);
	const double Cosine = fabs(cos(Angle));
	const double Sine = fabs(sin(Angle));
	const double ImageWidth = Decoration.Image.width();
	const double ImageHeight = Decoration.Image.height();
	double ScaleX, ScaleY;

	if (Decoration.Fit == lcDecorationFit::Contain)
		ScaleX = ScaleY = qMin(Face.Width / (ImageWidth * Cosine + ImageHeight * Sine), Face.Height / (ImageWidth * Sine + ImageHeight * Cosine));
	else
	{
		ScaleX = (Face.Width * Cosine + Face.Height * Sine) / ImageWidth;
		ScaleY = (Face.Width * Sine + Face.Height * Cosine) / ImageHeight;

		if (Decoration.Fit == lcDecorationFit::Cover)
			ScaleX = ScaleY = qMax(ScaleX, ScaleY);
	}

	ScaleX *= Decoration.Scale;
	ScaleY *= Decoration.Scale;

	const QSize Size = GetPictureSize(Face, MaxSize);
	const double PixelsX = Size.width() / static_cast<double>(Face.Width);
	const double PixelsY = Size.height() / static_cast<double>(Face.Height);
	const double Pixels = qMax(PixelsX, PixelsY);
	QImage Source = Decoration.Image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	QImage Picture(Size, QImage::Format_ARGB32_Premultiplied);

	// The painter only looks at the nearest pixels, which isn't enough if the picture gets much smaller.
	const QSize SmallSize(qMax(1, qCeil(ImageWidth * ScaleX * Pixels)), qMax(1, qCeil(ImageHeight * ScaleY * Pixels)));

	if (SmallSize.width() < Source.width() || SmallSize.height() < Source.height())
		Source = Source.scaled(SmallSize.boundedTo(Source.size()), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	Picture.fill(Qt::transparent);

	{
		QPainter Painter(&Picture);

		Painter.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);
		Painter.scale(PixelsX, PixelsY);
		Painter.translate(Decoration.Position.x() * Face.Width, Decoration.Position.y() * Face.Height);
		Painter.rotate(Decoration.Rotation);
		Painter.drawImage(QRectF(-ImageWidth * ScaleX / 2.0, -ImageHeight * ScaleY / 2.0, ImageWidth * ScaleX, ImageHeight * ScaleY), Source);
	}

	Picture = Picture.convertToFormat(QImage::Format_ARGB32);
	lcFillTransparentPixels(Picture);

	return Picture;
}

static bool lcIsVisible(const QImage& Image)
{
	for (int y = 0; y < Image.height(); y++)
		for (int x = 0; x < Image.width(); x++)
			if (qAlpha(reinterpret_cast<const QRgb*>(Image.constScanLine(y))[x]))
				return true;

	return false;
}

static QString lcFormatNumber(float Value, int Decimals)
{
	QString Text = QString::number(Value, 'f', Decimals);

	while (Text.endsWith(QLatin1Char('0')))
		Text.chop(1);

	if (Text.endsWith(QLatin1Char('.')))
		Text.chop(1);

	return Text == QLatin1String("-0") ? QStringLiteral("0") : Text;
}

static QString lcFormatPoint(const lcVector3& Point)
{
	return lcFormatNumber(Point.x, 4) + QLatin1Char(' ') + lcFormatNumber(Point.y, 4) + QLatin1Char(' ') + lcFormatNumber(Point.z, 4);
}

void lcPartDecorator::WriteLines(QTextStream& Stream, const std::set<size_t>& FaceLines, bool Printed, QLatin1String Prefix) const
{
	const QLatin1String LineEnding("\r\n");

	for (size_t LineIndex = 0; LineIndex < mLines.size(); LineIndex++)
	{
		const lcDecoratorLine& Line = mLines[LineIndex];

		if (Line.Type != 1)
		{
			if ((FaceLines.count(LineIndex) != 0) != Printed)
				continue;

			Stream << Prefix << Line.Type << QLatin1Char(' ') << QLatin1String(Line.Color);

			for (int PointIndex = 0; PointIndex < Line.GetPointCount(); PointIndex++)
				Stream << QLatin1Char(' ') << lcFormatPoint(Line.Points[PointIndex]);

			Stream << LineEnding;
			continue;
		}

		// Files are used as they are if nothing in them is printed. Whole parts are opened, because they would be separate pieces in the project.
		const auto FaceLine = FaceLines.lower_bound(LineIndex);

		if (!Line.Primitive || (FaceLine != FaceLines.end() && *FaceLine < Line.End))
			continue;

		if (!Printed)
		{
			if (Line.Invert)
				Stream << QLatin1String("0 BFC INVERTNEXT") << LineEnding;

			const float* Values = Line.Transform.GetFloats();

			Stream << QLatin1String("1 ") << QLatin1String(Line.Color) << QLatin1Char(' ') << lcFormatPoint(lcVector3(Values[12], Values[13], Values[14]));

			for (int Row = 0; Row < 3; Row++)
				for (int Column = 0; Column < 3; Column++)
					Stream << QLatin1Char(' ') << lcFormatNumber(Values[Column * 4 + Row], 6);

			Stream << QLatin1Char(' ') << QString::fromLatin1(Line.Name) << LineEnding;
		}

		LineIndex = Line.End - 1;
	}
}

static bool lcIsInvalidCharacter(QChar Character)
{
	const QChar::Category Category = Character.category();

	return Category == QChar::Other_Control || Category == QChar::Separator_Line || Category == QChar::Separator_Paragraph;
}

lcResult<void> lcPartDecorator::CheckTitle(const QString& Title)
{
	const QString Text = Title.simplified();

	if (Text.isEmpty())
		return lcUnexpected(tr("The description of the part is empty."));

	if (Text.size() > LC_DECORATOR_MAX_TITLE_LENGTH)
		return lcUnexpected(tr("The description of the part can't have more than %1 characters.").arg(LC_DECORATOR_MAX_TITLE_LENGTH));

	if (std::any_of(Text.begin(), Text.end(), lcIsInvalidCharacter))
		return lcUnexpected(tr("The description of the part can't have control characters."));

	if (Text.startsWith(QLatin1Char('!')) || Text.startsWith(QLatin1String("~Moved to"), Qt::CaseInsensitive))
		return lcUnexpected(tr("The description of the part can't start with '%1', because that is a command in LDraw files.").arg(Text.startsWith(QLatin1Char('!')) ? QStringLiteral("!") : QStringLiteral("~Moved to")));

	const QString Word = Text.section(QLatin1Char(' '), 0, 0);

	// Some programs read these in any case, and the file would have other models or steps then.
	static const QStringList Commands = { QStringLiteral("FILE"), QStringLiteral("NOFILE"), QStringLiteral("STEP"), QStringLiteral("ROTSTEP"), QStringLiteral("BFC"), QStringLiteral("NAME:"), QStringLiteral("AUTHOR:") };
	// The other ones are also words that a description can start with.
	static const QStringList UpperCaseCommands = { QStringLiteral("CLEAR"), QStringLiteral("PAUSE"), QStringLiteral("SAVE"), QStringLiteral("WRITE"), QStringLiteral("PRINT"), QStringLiteral("GHOST"), QStringLiteral("GROUP"), QStringLiteral("BACKGROUND"),
		QStringLiteral("BUFEXCHG"), QStringLiteral("COLOR"), QStringLiteral("COLOUR"), QStringLiteral("MLCAD"), QStringLiteral("LPUB"), QStringLiteral("LSYNTH"), QStringLiteral("SYNTH"), QStringLiteral("PLIST"), QStringLiteral("LEOCAD") };

	if (Commands.contains(Word, Qt::CaseInsensitive) || UpperCaseCommands.contains(Word))
		return lcUnexpected(tr("The description of the part can't start with the word '%1', because that is a command in LDraw files.").arg(Word));

	return lcResult<void>();
}

lcResult<void> lcPartDecorator::CheckName(const QString& Name)
{
	const auto IsInvalid = [](QChar Character) { return Character.unicode() > 255 || lcIsInvalidCharacter(Character); };

	if (Name.trimmed() != Name || Name.length() >= LC_PIECE_NAME_LEN || !Name.endsWith(QLatin1String(".dat"), Qt::CaseInsensitive) || !lcPiecesLibrary::IsPlainFileName(Name) || std::any_of(Name.begin(), Name.end(), IsInvalid))
		return lcUnexpected(tr("'%1' can't be the name of a part.").arg(Name));

	// Files that use a primitive have its lines, and not a part.
	if (lcGetPiecesLibrary()->FindPrimitive(Name.toLatin1().toUpper().constData()))
		return lcUnexpected(tr("'%1' is the name of a file in the parts library.").arg(Name));

	return lcResult<void>();
}

lcResult<lcDecoratedPart> lcPartDecorator::Create(const QString& FaceId, const lcDecoration& Decoration) const
{
	const auto Face = std::find_if(mFaces.Faces.begin(), mFaces.Faces.end(), [&FaceId](const lcPartFace& Current) { return Current.Id == FaceId; });

	if (mFaces.Faces.empty())
		return lcUnexpected(tr("Part '%1' has no flat face for a picture. Curved faces and faces with studs can't be decorated.").arg(mBase));

	if (Face == mFaces.Faces.end())
	{
		QStringList Ids;

		for (const lcPartFace& Current : mFaces.Faces)
			Ids += Current.Id;

		return lcUnexpected(tr("Part '%1' has no face '%2', only: %3. Curved faces and faces with studs can't be decorated.").arg(mBase, FaceId, Ids.join(QLatin1String(", "))));
	}

	QString Title = Decoration.Title.simplified();

	if (!Decoration.Title.isEmpty())
	{
		if (const lcResult<void> Result = CheckTitle(Title); !Result)
			return lcUnexpected(Result.error());
	}
	else
	{
		Title = tr("%1 with Decoration").arg(mDescription).simplified();

		if (!CheckTitle(Title))
			Title = tr("Part %1 with Decoration").arg(mBase);
	}

	if (!Decoration.Name.isEmpty())
		if (const lcResult<void> Result = CheckName(Decoration.Name); !Result)
			return lcUnexpected(Result.error());

	lcDecoratedPart Part;

	// Textures of LDraw files are always PNG, which is much larger than the original file for a photo.
	for (int MaxSize : { MaxPictureSize, MaxPhotoSize })
	{
		const lcResult<QImage> Picture = ComposePicture(*Face, Decoration, MaxSize);

		if (!Picture)
			return lcUnexpected(Picture.error());

		if (!lcIsVisible(Picture.value()))
			return lcUnexpected(tr("Nothing of the picture is on the face, or all of it is transparent."));

		QBuffer Buffer;

		// A new file never has the comments or the place of the original one.
		if (!Buffer.open(QIODevice::WriteOnly) || !QImageWriter(&Buffer, "png").write(Picture.value()))
			return lcUnexpected(tr("The picture can't be saved."));

		Part.Picture = Buffer.data();

		if (Part.Picture.size() <= MaxPictureFileSize)
			break;
	}

	Part.Base = mBase;
	Part.Face = *Face;
	Part.Title = Title;

	// The same picture on the same face is the same part.
	QCryptographicHash Hash(QCryptographicHash::Sha256);

	Hash.addData(Part.Picture);
	Hash.addData((mBase + QLatin1Char('\n') + Face->Id + QLatin1Char('\n') + Part.Title + QLatin1Char('\n') + Decoration.Name).toUtf8());

	const QString Id = QString::fromLatin1(Hash.result().toHex().left(8));

	Part.PictureName = Id + QLatin1String(".png");
	Part.Name = !Decoration.Name.isEmpty() ? Decoration.Name : QStringLiteral("%1-deco-%2.dat").arg(QFileInfo(mBase).completeBaseName().toLower(), Id);

	const QLatin1String LineEnding("\r\n");
	QString Text;
	QTextStream Stream(&Text);
	const std::set<size_t> FaceLines(mFaceLines[Face - mFaces.Faces.begin()].begin(), mFaceLines[Face - mFaces.Faces.begin()].end());
	const lcVector3 Right = Face->Right * (Face->Width / 2.0f);
	const lcVector3 Up = Face->Up * (Face->Height / 2.0f);

	Stream << QLatin1String("0 ") << Part.Title << LineEnding;
	Stream << QLatin1String("0 Name: ") << Part.Name << LineEnding;

	if (!mAuthor.isEmpty())
		Stream << QString::fromLatin1(mAuthor) << LineEnding;

	Stream << QLatin1String("0 !LDRAW_ORG Unofficial_Part") << LineEnding;

	if (!mLicense.isEmpty())
		Stream << QString::fromLatin1(mLicense) << LineEnding;

	Stream << (mCertified ? QLatin1String("0 BFC CERTIFY CCW") : QLatin1String("0 BFC NOCERTIFY")) << LineEnding;
	Stream << QLatin1String("0 !LEOCAD PART BASE ") << mBase << LineEnding;

	WriteLines(Stream, FaceLines, false, QLatin1String(""));

	Stream << QLatin1String("0 !TEXMAP START PLANAR ") << lcFormatPoint(Face->Center - Right + Up) << QLatin1Char(' ') << lcFormatPoint(Face->Center + Right + Up) << QLatin1Char(' ')
	       << lcFormatPoint(Face->Center - Right - Up) << QLatin1Char(' ') << Part.PictureName << LineEnding;

	// Without the picture, or in programs that don't know textures, the face is drawn without the print.
	WriteLines(Stream, FaceLines, true, QLatin1String("0 !: "));
	Stream << QLatin1String("0 !TEXMAP FALLBACK") << LineEnding;
	WriteLines(Stream, FaceLines, true, QLatin1String(""));
	Stream << QLatin1String("0 !TEXMAP END") << LineEnding;
	Stream.flush();

	Part.LDraw = Text.toUtf8();

	return Part;
}
