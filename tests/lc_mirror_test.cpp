#include "lc_global.h"
#include "lc_mirror_test.h"
#include "lc_context.h"
#include "lc_mcptestproject.h"
#include "lc_mesh.h"
#include "lc_partmirror.h"
#include "lc_piecedata.h"
#include "lc_testlibrary.h"
#include "group.h"
#include "piece.h"
#include <random>

// Four pieces with everything that a piece can have, in two steps.
static const char* const lcMirrorPieces =
	"0 FILE main.ldr\n"
	"1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 !LEOCAD PIECE STEP_HIDE 7\n"
	"1 2 100 0 0 0 0 1 0 1 0 -1 0 0 3005.dat\n"
	"0 STEP\n"
	"0 !LEOCAD PIECE HIDDEN\n"
	"0 !LEOCAD PIECE PIVOT  1 2 3 1 0 0 0 1 0 0 0 1\n"
	"1 3 200 -24 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"0 !LEOCAD PIECE POSITION_KEY 2 300 0 0\n"
	"0 !LEOCAD PIECE POSITION_KEY 3 320 0 0\n"
	"1 0x2FF8000 300 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

// The parts, colors, steps and groups of a model in the order of its pieces.
static QString lcGetMirrorPieces(const lcModel* Model)
{
	QStringList Pieces;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		QString Text = QString("%1 %2 %3").arg(Piece->GetID(), QString::number(Piece->GetColorCode(), 16), QString::number(Piece->GetStepShow()));

		for (const lcGroup* Group = Piece->GetGroup(); Group; Group = Group->mGroup)
			Text += '/' + Group->mName;

		Pieces.append(Text);
	}

	return Pieces.join(", ");
}

static std::vector<lcObject*> lcGetMirrorObjects(const lcModel* Model, const std::vector<size_t>& Indices)
{
	std::vector<lcObject*> Objects;

	for (size_t Index : Indices)
		Objects.push_back(Model->GetPieces()[Index].get());

	return Objects;
}

void lcMirrorTests::DuplicateKeepsOrderStepsAndProperties()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMirrorPieces));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1, 3005.dat 2 1, 3024.dat 3 2, 3001.dat 2ff8000 2"));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	Pieces[2]->SetHidden(false);
	Model->SetCurrentStep(2, true);
	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 1, 2, 3 }), nullptr, 0, lcSelectionMode::Single);
	Pieces[2]->SetHidden(true);
	Model->DuplicateSelectedPieces();

	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1, 3005.dat 2 1, 3005.dat 2 1, 3024.dat 3 2, 3024.dat 3 2, 3001.dat 2ff8000 2, 3001.dat 2ff8000 2"));
	QVERIFY(Model->GetPieceList().IsConsistent());

	for (size_t Index : { 1, 3, 5 })
	{
		lcPieceHistoryState Original = Pieces[Index]->GetHistoryState();
		const lcPieceHistoryState Copy = Pieces[Index + 1]->GetHistoryState();

		QVERIFY(Original.Id != Copy.Id);
		Original.Id = Copy.Id;
		Original.FileLine = Copy.FileLine;
		Original.OriginalFileLine = Copy.OriginalFileLine;
		QVERIFY(Original == Copy);
		QVERIFY(Pieces[Index]->mModelWorld == Pieces[Index + 1]->mModelWorld);
		QCOMPARE(Copy.FileLine, -1);
		QCOMPARE(Copy.OriginalFileLine, -1);
	}

	QCOMPARE(Pieces[2]->GetStepHide(), lcStep(7));
	QVERIFY(Pieces[4]->IsHidden());
	QVERIFY(Pieces[6]->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, 3));
	QVERIFY(Pieces[4]->GetHistoryState().PivotPointValid);
}

void lcMirrorTests::DuplicateCopiesNestedGroups()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"
		"0 !LEOCAD GROUP BEGIN Outer #1\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"0 !LEOCAD GROUP BEGIN Inner\n1 2 100 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 3 200 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 !LEOCAD GROUP END\n0 !LEOCAD GROUP END\n"
		"1 4 300 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1/Outer #1, 3001.dat 2 1/Inner/Outer #1, 3001.dat 3 1/Inner/Outer #1, 3001.dat 4 1"));

	// The whole group is selected with one of its pieces.
	Model->SetSelectionAndFocusAction({}, Model->GetPieces()[1].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();
	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1/Outer #1, 3001.dat 1 1/Outer #2, 3001.dat 2 1/Inner/Outer #1, 3001.dat 2 1/Inner1/Outer #2, "
		"3001.dat 3 1/Inner/Outer #1, 3001.dat 3 1/Inner1/Outer #2, 3001.dat 4 1"));
	QCOMPARE(Model->GetGroups().size(), size_t(4));
}

void lcMirrorTests::DuplicateIsOneUndoStep()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMirrorPieces));

	lcModel* Model = Test.GetModel();
	const QString Before = Test.GetLDraw();

	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 0, 1 }), nullptr, 0, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();

	const QString After = Test.GetLDraw();
	QVERIFY(Before != After);
	QCOMPARE(Model->GetUndoDescription(), QString("Duplicate"));

	Model->UndoAction();
	QCOMPARE(Test.GetLDraw(), Before);

	Model->RedoAction();
	QCOMPARE(Test.GetLDraw(), After);
}

void lcMirrorTests::DuplicateSelectsCopies()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMirrorPieces));

	lcModel* Model = Test.GetModel();
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();

	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 0, 1 }), Pieces[1].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();

	QCOMPARE(Pieces.size(), size_t(6));

	for (size_t Index = 0; Index < Pieces.size(); Index++)
		QCOMPARE(Pieces[Index]->IsSelected(), Index == 1 || Index == 3);

	QCOMPARE(Model->GetFocusObject(), Pieces[3].get());
}

// A part with walls between two polygons. It isn't its own mirror image from top to bottom if the lower one has another size.
static QByteArray lcMakeMirrorPart(const QByteArray& Description, const std::vector<QPointF>& Points, float BottomScale, const QByteArray& Lines)
{
	QByteArray Part = "0 " + Description + "\n0 BFC NOCERTIFY\n";
	const size_t Count = Points.size();

	const auto GetPoint = [&Points, BottomScale](size_t Index, bool Bottom)
	{
		const QPointF& Point = Points[Index];
		const double Scale = Bottom ? BottomScale : 1.0;

		return ' ' + QByteArray::number(Point.x() * Scale) + (Bottom ? " 24 " : " 0 ") + QByteArray::number(Point.y() * Scale);
	};

	for (size_t Index = 0; Index < Count; Index++)
	{
		const size_t Next = (Index + 1) % Count;

		Part += "4 16" + GetPoint(Index, false) + GetPoint(Next, false) + GetPoint(Next, true) + GetPoint(Index, true) + '\n';

		if (Index && Next)
			for (bool Bottom : { false, true })
				Part += "3 16" + GetPoint(0, Bottom) + GetPoint(Index, Bottom) + GetPoint(Next, Bottom) + '\n';
	}

	return Part + Lines;
}

static const std::vector<QPointF> gMirrorBox = { { -40.0, -20.0 }, { 40.0, -20.0 }, { 40.0, 20.0 }, { -40.0, 20.0 } };
static const std::vector<QPointF> gMirrorCorner = { { -20.0, -20.0 }, { 20.0, -20.0 }, { 20.0, 0.0 }, { 0.0, 0.0 }, { 0.0, 20.0 }, { -20.0, 20.0 } };
static const std::vector<QPointF> gMirrorLeft = { { -20.0, -40.0 }, { 20.0, -40.0 }, { -20.0, 40.0 } };
static const std::vector<QPointF> gMirrorRight = { { 20.0, -40.0 }, { -20.0, -40.0 }, { 20.0, 40.0 } };

static std::map<QByteArray, QByteArray> lcMakeMirrorLibrary()
{
	// Has many more vertices than what is printed on it.
	std::vector<QPointF> RoundPoints;

	for (int Index = 0; Index < 1024; Index++)
		RoundPoints.emplace_back(20.0 * cos(Index * 6.283185307 / 1024), 20.0 * sin(Index * 6.283185307 / 1024));

	const QByteArray NPrint = "4 0 -8 0 -10 -5 0 -10 -5 0 10 -8 0 10\n4 0 5 0 -10 8 0 -10 8 0 10 5 0 10\n4 0 -5 0 -10 -5 0 -5 5 0 10 5 0 5\n";
	const QByteArray MirroredNPrint = "4 0 8 0 -10 5 0 -10 5 0 10 8 0 10\n4 0 -5 0 -10 -8 0 -10 -8 0 10 -5 0 10\n4 0 5 0 -10 5 0 -5 -5 0 10 -5 0 5\n";
	const QByteArray TPrint = "4 0 -8 0 -10 8 0 -10 8 0 -7 -8 0 -7\n4 0 -1.5 0 -7 1.5 0 -7 1.5 0 10 -1.5 0 10\n";

	// Has many more vertices than the part, like letters.
	const auto GetWordPrint = [](double Left)
	{
		QByteArray Print = "3 0 " + QByteArray::number(Left) + " 0 5 " + QByteArray::number(Left + 20.0) + " 0 5 " + QByteArray::number(Left) + " 0 -10\n";

		for (int Index = 0; Index < 15; Index++)
		{
			const double X = Left + Index * Index * 0.08;

			Print += "3 0 " + QByteArray::number(X) + " 0 -8 " + QByteArray::number(X + 1.0) + " 0 -8 " + QByteArray::number(X) + " 0 " + QByteArray::number(-7.0 + Index * 0.3) + "\n";
		}

		return Print;
	};

	return {
		{ "parts/100.dat", lcMakeMirrorPart("Brick", gMirrorBox, 1.0f, QByteArray()) },
		{ "parts/101.dat", lcMakeMirrorPart("Corner", gMirrorCorner, 0.8f, QByteArray()) },
		{ "parts/200.dat", lcMakeMirrorPart("Wing  2 x  4 Left", gMirrorLeft, 0.8f, QByteArray()) },
		{ "parts/201.dat", lcMakeMirrorPart("Wing 2 x 4 Right", gMirrorRight, 0.8f, QByteArray()) },
		{ "parts/202.dat", "0 ~Moved to 200\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 200.dat\n" },
		{ "parts/203.dat", "0 ~Moved to 200\n1 16 30 -8 60 0 0 1 0 1 0 -1 0 0 200.dat\n" },
		{ "parts/300.dat", lcMakeMirrorPart("Panel #1", gMirrorLeft, 0.7f, QByteArray()) },
		{ "parts/301.dat", lcMakeMirrorPart("Panel #2", gMirrorRight, 0.7f, QByteArray()) },
		{ "parts/400.dat", lcMakeMirrorPart("Rail Left", gMirrorLeft, 0.6f, QByteArray()) },
		{ "parts/401.dat", lcMakeMirrorPart("Rail Right", gMirrorRight, 0.9f, QByteArray()) },
		{ "parts/500.dat", lcMakeMirrorPart("Hinge", gMirrorLeft, 1.0f, "4 16 -20 4 -30 -10 4 -30 -10 8 -30 -20 8 -30\n") },
		{ "parts/100p01.dat", lcMakeMirrorPart("Brick with \"F\" Pattern", gMirrorBox, 1.0f, "3 4 -30 0 -10 -10 0 -10 -30 0 5\n") },
		{ "parts/100p02.dat", lcMakeMirrorPart("Brick with Word Left Pattern", gMirrorBox, 1.0f, GetWordPrint(-30.0)) },
		{ "parts/100p03.dat", lcMakeMirrorPart("Brick with Word Right Pattern", gMirrorBox, 1.0f, GetWordPrint(10.0)) },
		{ "parts/102.dat", lcMakeMirrorPart("Tile Round", RoundPoints, 1.0f, QByteArray()) },
		{ "parts/102p01.dat", lcMakeMirrorPart("Tile Round with Black \"N\" Pattern", RoundPoints, 1.0f, NPrint) },
		{ "parts/102p02.dat", lcMakeMirrorPart("Tile Round with Black \"T\" Pattern", RoundPoints, 1.0f, TPrint) },
		{ "parts/102p03.dat", lcMakeMirrorPart("Tile Round with Red and Blue Pattern", RoundPoints, 1.0f, "4 4 -8 0 -4 -4 0 -4 -4 0 4 -8 0 4\n4 1 8 0 -4 4 0 -4 4 0 4 8 0 4\n") },
		{ "parts/102p04.dat", lcMakeMirrorPart("Tile Round with Black Arrow Left Pattern", RoundPoints, 1.0f, NPrint) },
		{ "parts/102p05.dat", lcMakeMirrorPart("Tile Round with Black Arrow Right Pattern", RoundPoints, 1.0f, MirroredNPrint) },
		{ "parts/102p06.dat", lcMakeMirrorPart("Tile Round with Black \"N\" Left Sticker", RoundPoints, 1.0f, NPrint) },
		{ "parts/102p07.dat", lcMakeMirrorPart("Tile Round with Black \"N\" Right Sticker", RoundPoints, 1.0f, NPrint) },
		{ "parts/200p01.dat", lcMakeMirrorPart("Wing  2 x  4 Left with Stripe Pattern", gMirrorLeft, 0.8f, "3 4 -10 0 -30 -5 0 -30 -10 0 5\n") },
		{ "parts/200p02.dat", lcMakeMirrorPart("Wing  2 x  4 Left with Star Pattern", gMirrorLeft, 0.8f, "3 4 -10 0 -30 -5 0 -30 -10 0 5\n") },
		{ "parts/201p02.dat", lcMakeMirrorPart("Wing  2 x  4 Right with Star Pattern", gMirrorRight, 0.8f, "3 4 10 0 -30 5 0 -30 10 0 5\n") }
	};
}

static lcPieceData* lcFindMirrorPart(const char* Name)
{
	return lcGetPiecesLibrary()->FindPieceData(Name, nullptr);
}

// Compares a part with a matrix with the mirror image of another part.
static bool lcIsMirrorImage(lcPieceData* Part, const lcMatrix44& World, lcPieceData* MirroredPart, const lcMatrix44& MirroredWorld, const lcMatrix44& Plane)
{
	const auto GetVertices = [](lcPieceData* PieceData, const lcMatrix44& Transform)
	{
		const lcPieceDataRef Ref(PieceData);
		std::vector<lcVector3> Vertices;

		if (lcGetPiecesLibrary()->WaitForPieceData(Ref))
			for (int Vertex = 0; Vertex < Ref->GetMesh()->mNumVertices; Vertex++)
				Vertices.push_back(lcMul31(Ref->GetMesh()->GetVertexData()[Vertex].Position, Transform));

		return Vertices;
	};

	const std::vector<lcVector3> Expected = GetVertices(Part, lcMul(World, Plane));
	const std::vector<lcVector3> Actual = GetVertices(MirroredPart, MirroredWorld);

	const auto Includes = [](const std::vector<lcVector3>& Points, const std::vector<lcVector3>& Others)
	{
		return std::all_of(Others.begin(), Others.end(), [&Points](const lcVector3& Other)
		{
			return std::any_of(Points.begin(), Points.end(), [&Other](const lcVector3& Point) { return lcLengthSquared(Point - Other) < 0.01f; });
		});
	};

	return !Expected.empty() && !Actual.empty() && MirroredWorld.Determinant() > 0.0f && Includes(Expected, Actual) && Includes(Actual, Expected);
}

void lcMirrorTests::PartMirrorSymmetry_data()
{
	QTest::addColumn<QByteArray>("Name");
	QTest::addColumn<QByteArray>("TwinName");

	QTest::newRow("brick") << QByteArray("100.dat") << QByteArray();
	QTest::newRow("corner") << QByteArray("101.dat") << QByteArray();
	QTest::newRow("left") << QByteArray("200.dat") << QByteArray("201.dat");
	QTest::newRow("right") << QByteArray("201.dat") << QByteArray("200.dat");
	QTest::newRow("redirect") << QByteArray("202.dat") << QByteArray("201.dat");
	QTest::newRow("table, first") << QByteArray("300.dat") << QByteArray("301.dat");
	QTest::newRow("table, second") << QByteArray("301.dat") << QByteArray("300.dat");
	QTest::newRow("printed twin") << QByteArray("200p02.dat") << QByteArray("201p02.dat");
}

void lcMirrorTests::PartMirrorSymmetry()
{
	QFETCH(QByteArray, Name);
	QFETCH(QByteArray, TwinName);

	lcTestLibrary Library;
	QVERIFY(Library.Load(lcMakeMirrorLibrary(), std::map<QByteArray, QByteArray>()));

	lcPartMirrorCache Cache({ { "300.DAT", "301.DAT" } });
	lcPieceData* const Part = lcFindMirrorPart(Name);
	QVERIFY(Part);

	const lcPartMirror& Mirror = Cache.GetMirror(Part);
	QVERIFY(Mirror.Type == (TwinName.isEmpty() ? lcPartMirrorType::Symmetric : lcPartMirrorType::Twin));
	QCOMPARE(Mirror.Twin, TwinName.isEmpty() ? nullptr : lcFindMirrorPart(TwinName));

	lcPieceData* const MirroredPart = Mirror.Twin ? Mirror.Twin : Part;
	std::mt19937 Random(1);
	std::uniform_real_distribution<float> Distribution(-1.0f, 1.0f);

	for (int Test = 0; Test < 200; Test++)
	{
		const lcVector3 Normal = Test < 3 ? lcVector3(Test == 0, Test == 1, Test == 2) : lcVector3(Distribution(Random), Distribution(Random), Distribution(Random) + 2.0f);
		const lcMatrix33 Rotation = Test < 3 ? lcMatrix33Identity() : lcMul(lcMatrix33RotationX(Distribution(Random) * 3.0f), lcMatrix33RotationZ(Distribution(Random) * 3.0f));
		const lcMatrix44 World(Rotation, lcVector3(Distribution(Random), Distribution(Random), Distribution(Random)) * 100.0f);
		const lcMatrix44 Plane = lcPartMirrorCache::GetPlaneMatrix(Normal, lcVector3(20.0f, 30.0f, 40.0f));
		const lcMatrix44 Mirrored = lcPartMirrorCache::GetMirroredTransform(Mirror, World, Plane);

		QVERIFY(lcIsMirrorImage(Part, World, MirroredPart, Mirrored, Plane));

		// The brick can be mirrored without rotating it.
		if (Test < 3 && Name == "100.dat")
			for (int Row = 0; Row < 3; Row++)
				QVERIFY(lcDot3(Mirrored[Row], World[Row]) > 0.999f);

		// It's back at its place after doing it twice, but can be rotated if it looks the same.
		const lcMatrix44 Restored = lcPartMirrorCache::GetMirroredTransform(Cache.GetMirror(MirroredPart), Mirrored, Plane);
		QVERIFY(lcIsMirrorImage(MirroredPart, Mirrored, Name == "202.dat" ? lcFindMirrorPart("200.dat") : Part, Restored, Plane));

		// A piece that was mirrored in a file becomes a normal one.
		const lcMatrix44 Flipped = lcMul(World, Plane);
		QVERIFY(lcIsMirrorImage(Part, Flipped, Part, lcPartMirrorCache::GetMirroredTransform(Mirror, Flipped, Plane), Plane));
	}
}

void lcMirrorTests::PartMirrorTwins()
{
	lcTestLibrary Library;
	QVERIFY(Library.Load(lcMakeMirrorLibrary(), std::map<QByteArray, QByteArray>()));

	lcPartMirrorCache Cache({ { "100.DAT", "101.DAT" } });

	// The names fit but the shapes don't.
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("400.dat")).Type == lcPartMirrorType::None);
	QVERIFY(!Cache.GetMirror(lcFindMirrorPart("400.dat")).Twin);
	QVERIFY(!Cache.GetMirror(lcFindMirrorPart("400.dat")).Symmetries.empty());

	// It would match better upside down.
	lcPieceData* const Hinge = lcFindMirrorPart("500.dat");
	QVERIFY(Cache.GetMirror(Hinge).Type == lcPartMirrorType::None);

	for (const lcMatrix44& Symmetry : Cache.GetMirror(Hinge).Symmetries)
		QCOMPARE(Symmetry[2].z, 1.0f);

	// It isn't in this table, and symmetric parts stay the same even if they are.
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("300.dat")).Type == lcPartMirrorType::None);
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("100.dat")).Type == lcPartMirrorType::Symmetric);
}

// Some old numbers have another origin than the part that replaced them.
void lcMirrorTests::PartMirrorMovedRedirect()
{
	lcTestLibrary Library;
	QVERIFY(Library.Load(lcMakeMirrorLibrary(), std::map<QByteArray, QByteArray>()));

	lcPartMirrorCache Cache(std::vector<std::pair<std::string, std::string>>{});
	lcPieceData* const Part = lcFindMirrorPart("203.dat");
	const lcPartMirror& Mirror = Cache.GetMirror(Part);

	QVERIFY(Mirror.Type == lcPartMirrorType::Twin);
	QCOMPARE(Mirror.Twin, lcFindMirrorPart("201.dat"));

	const lcMatrix44 World(lcMatrix33RotationZ(0.5f), lcVector3(10.0f, 20.0f, 30.0f));
	const lcMatrix44 Plane = lcPartMirrorCache::GetPlaneMatrix(lcVector3(1.0f, 0.0f, 0.0f), lcVector3(5.0f, 0.0f, 0.0f));

	QVERIFY(lcIsMirrorImage(Part, World, Mirror.Twin, lcPartMirrorCache::GetMirroredTransform(Mirror, World, Plane), Plane));
}

// If the shape is symmetric, but not the print, there can still be a part with the print for the other side.
void lcMirrorTests::PartMirrorPrintedTwins()
{
	lcTestLibrary Library;
	QVERIFY(Library.Load(lcMakeMirrorLibrary(), std::map<QByteArray, QByteArray>()));

	lcPartMirrorCache Cache(std::vector<std::pair<std::string, std::string>>{});
	const lcMatrix44 World = lcMatrix44Identity();
	const lcMatrix44 Plane = lcPartMirrorCache::GetPlaneMatrix(lcVector3(1.0f, 0.0f, 0.0f), lcVector3(5.0f, 0.0f, 0.0f));

	for (const std::pair<const char*, const char*>& Names : { std::make_pair("102p04.dat", "102p05.dat"), std::make_pair("102p05.dat", "102p04.dat") })
	{
		lcPieceData* const Part = lcFindMirrorPart(Names.first);
		const lcPartMirror& Mirror = Cache.GetMirror(Part);

		QCOMPARE(Mirror.Twin, lcFindMirrorPart(Names.second));
		QVERIFY(Mirror.Type == lcPartMirrorType::Twin);
		QVERIFY(lcIsMirrorImage(Part, World, Mirror.Twin, lcPartMirrorCache::GetMirroredTransform(Mirror, World, Plane), Plane));
	}

	// Letters are not mirrored, but it's still the sticker for the other side.
	const lcPartMirror& Letter = Cache.GetMirror(lcFindMirrorPart("102p06.dat"));

	QCOMPARE(Letter.Twin, lcFindMirrorPart("102p07.dat"));
	QVERIFY(Letter.Type == lcPartMirrorType::PrintDiffers);

	// Most vertices belong to the letters. The part isn't turned, because the print would be on another side.
	const lcPartMirror& Word = Cache.GetMirror(lcFindMirrorPart("100p02.dat"));

	QCOMPARE(Word.Twin, lcFindMirrorPart("100p03.dat"));
	QVERIFY(Word.Type == lcPartMirrorType::PrintDiffers);
	QVERIFY(!Word.Symmetries.empty());

	for (const lcMatrix44& Symmetry : Word.Symmetries)
	{
		QCOMPARE(Symmetry[0].x, -1.0f);
		QCOMPARE(Symmetry[1].y, 1.0f);
	}
}

void lcMirrorTests::PartMirrorPrints()
{
	lcTestLibrary Library;
	QVERIFY(Library.Load(lcMakeMirrorLibrary(), std::map<QByteArray, QByteArray>()));

	lcPartMirrorCache Cache(std::vector<std::pair<std::string, std::string>>{});

	const lcPartMirror& Brick = Cache.GetMirror(lcFindMirrorPart("100p01.dat"));
	QVERIFY(Brick.Type == lcPartMirrorType::PrintDiffers);
	QVERIFY(!Brick.Twin);

	// There is no right wing with this print, the shape is more important.
	const lcPartMirror& Wing = Cache.GetMirror(lcFindMirrorPart("200p01.dat"));
	QVERIFY(Wing.Type == lcPartMirrorType::PrintDiffers);
	QCOMPARE(Wing.Twin, lcFindMirrorPart("201.dat"));

	// Only a small part of the vertices of these belong to the print.
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("102.dat")).Type == lcPartMirrorType::Symmetric);
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("102p01.dat")).Type == lcPartMirrorType::PrintDiffers);
	QVERIFY(!Cache.GetMirror(lcFindMirrorPart("102p01.dat")).Twin);

	// The tile can be mirrored in any direction, but not the print.
	const lcPartMirror& Letter = Cache.GetMirror(lcFindMirrorPart("102p02.dat"));
	QVERIFY(Letter.Type == lcPartMirrorType::Symmetric);
	QVERIFY(Letter.Symmetries.size() < Cache.GetMirror(lcFindMirrorPart("102.dat")).Symmetries.size());

	for (const lcMatrix44& Symmetry : Letter.Symmetries)
		QCOMPARE(Symmetry[0].x, -1.0f);

	// The colors are not symmetric in one direction, but in the other one.
	for (const lcMatrix44& Symmetry : Cache.GetMirror(lcFindMirrorPart("102p03.dat")).Symmetries)
		QCOMPARE(Symmetry[0].x, 1.0f);
}

// The letters on the studs aren't symmetric, but aren't part of the shape.
void lcMirrorTests::PartMirrorStudStyle()
{
	lcTestLibrary Library;
	std::map<QByteArray, QByteArray> Files = lcMakeMirrorLibrary();
	QByteArray Logo = "0 Logo\n";

	for (int Index = 0; Index < 30; Index++)
		Logo += "3 16 " + QByteArray::number(Index * 0.1) + " -4.2 1 3 -4.2 " + QByteArray::number(Index * 0.1) + " 0 -4.2 3\n";

	Files["p/stud.dat"] = "0 Stud\n4 16 -6 0 0 0 0 6 0 -4 6 -6 -4 0\n4 16 6 0 0 0 0 -6 0 -4 -6 6 -4 0\n4 16 -6 -4 0 0 -4 6 6 -4 0 0 -4 -6\n";
	Files["p/stud-logo3.dat"] = Logo;
	Files["parts/102.dat"] = lcMakeMirrorPart("Brick with Stud", gMirrorBox, 1.0f, "1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\n");
	QVERIFY(Library.Load(Files, { { "p/stud.dat", "0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4] [slide=false]\n" } }));

	for (lcStudStyle Style : { lcStudStyle::Plain, lcStudStyle::SharpTopLogo })
	{
		Library.Library->UpdateStudStyleAndColors(Style, false);
		lcPartMirrorCache Cache(std::vector<std::pair<std::string, std::string>>{});
		const lcPieceDataRef Part(lcFindMirrorPart("102.dat"));

		QVERIFY(Library.Library->WaitForPieceData(Part));
		QCOMPARE(Part->GetMesh()->mNumVertices > 60, Style != lcStudStyle::Plain);
		QVERIFY(Cache.GetMirror(Part.Get()).Type == lcPartMirrorType::Symmetric);
	}
}

void lcMirrorTests::PartMirrorTwinDescription()
{
	QCOMPARE(lcPartMirrorCache::GetTwinDescription("Wing  2 x  4 Left"), QString("wing 2 x 4 right"));
	QCOMPARE(lcPartMirrorCache::GetTwinDescription("Door RIGHT with Glass on Left Side"), QString("door left with glass on right side"));
	QCOMPARE(lcPartMirrorCache::GetTwinDescription("Brick 2 x 4"), QString());
	QCOMPARE(lcPartMirrorCache::GetTwinDescription("Bright Leftover"), QString());
}

void lcMirrorTests::PartMirrorTwinTable()
{
	const std::vector<std::pair<std::string, std::string>> Twins = lcPartMirrorCache::LoadTwins(":/resources/mirror_twins.txt");
	std::set<std::string> Names;

	QVERIFY(std::find(Twins.begin(), Twins.end(), std::pair<std::string, std::string>("87080.DAT", "87086.DAT")) != Twins.end());

	for (const auto& [First, Second] : Twins)
		QVERIFY2(Names.insert(First).second && Names.insert(Second).second, First.c_str());
}

// Needs the path of a complete library in LEOCAD_TEST_LIBRARY. Writes the result for each part to a file if there is one in LEOCAD_TEST_MIRROR_RESULTS.
void lcMirrorTests::PartMirrorLibrary()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to test real parts.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(Path), false, false));

	lcPartMirrorCache Cache(lcPartMirrorCache::LoadTwins(":/resources/mirror_twins.txt"));

	const std::vector<std::tuple<const char*, lcPartMirrorType, const char*>> Parts =
	{
		{ "3001.dat", lcPartMirrorType::Symmetric, nullptr },
		{ "2420.dat", lcPartMirrorType::Symmetric, nullptr },
		{ "3040b.dat", lcPartMirrorType::Symmetric, nullptr },
		{ "41769.dat", lcPartMirrorType::Twin, "41770a.dat" },
		{ "41770.dat", lcPartMirrorType::Twin, "41769a.dat" },
		{ "87080.dat", lcPartMirrorType::Twin, "87086.dat" },
		{ "2891.dat", lcPartMirrorType::None, nullptr }
	};

	for (const auto& [Name, Type, Twin] : Parts)
	{
		const lcPartMirror& Mirror = Cache.GetMirror(lcFindMirrorPart(Name));

		QVERIFY2(Mirror.Type == Type, Name);
		QCOMPARE(Mirror.Twin, Twin ? lcFindMirrorPart(Twin) : nullptr);
	}

	QFile File(QFile::decodeName(qgetenv("LEOCAD_TEST_MIRROR_RESULTS")));

	if (!File.fileName().isEmpty())
	{
		QVERIFY(File.open(QIODevice::WriteOnly));
		QTextStream Stream(&File);

		for (lcPieceData* PieceData : Library.Library->GetParts())
		{
			QElapsedTimer Timer;
			Timer.start();

			const lcPartMirror& Mirror = Cache.GetMirror(PieceData);
			const char* const Types[] = { "symmetric", "twin", "nearly", "print", "none" };

			Stream << PieceData->mFileName << '\t' << Types[static_cast<int>(Mirror.Type)] << '\t' << (Mirror.Twin ? Mirror.Twin->mFileName : "-") << '\t' << static_cast<int>(Mirror.Symmetries.size()) << '\t' <<
				static_cast<qlonglong>(Timer.nsecsElapsed() / 1000) << '\t' << PieceData->m_strDescription << '\n';
		}
	}
}

// The window must be destroyed before the parts.
struct lcMirrorTestParts
{
	lcTestLibrary Parts;
};

// Uses the parts of lcMakeMirrorLibrary() instead of the built-in ones.
struct lcMirrorTestWindow : lcMirrorTestParts, lcMcpTestWindow
{
	bool LoadParts(const QByteArray& LDraw)
	{
		std::map<QByteArray, QByteArray> Files = lcMakeMirrorLibrary();

		// A hose is made of other parts by the program.
		Files["parts/76263.dat"] = lcMakeMirrorPart("Hose", gMirrorLeft, 0.8f, QByteArray());

		return Parts.Load(Files, std::map<QByteArray, QByteArray>()) && Test.Library->Load(Parts.Directory.path(), false, false) && Load(LDraw);
	}

	std::vector<lcPiece*> GetPiecePointers() const
	{
		std::vector<lcPiece*> Pieces;

		for (const std::unique_ptr<lcPiece>& Piece : GetModel()->GetPieces())
			Pieces.push_back(Piece.get());

		return Pieces;
	}

	std::vector<lcPiece*> Mirror(const std::vector<lcPiece*>& Pieces, const lcVector3& Normal, const lcVector3& Point, bool Copy)
	{
		lcPieceEdit Edit;

		Edit.Type = lcPieceEditType::Mirror;
		Edit.Pieces = Pieces;
		Edit.Normal = Normal;
		Edit.Position = Point;
		Edit.Copy = Copy;

		return GetModel()->EditPieces({ Edit }, "Mirror", &Result);
	}

	QString GetNotes() const
	{
		const char* const Types[] = { "swapped", "nearly", "print", "none", "flexible", "animated" };
		QStringList Notes;

		for (const lcMirrorNote& Note : Result.Notes)
			Notes.append((QStringList{ QString::fromLatin1(Types[static_cast<int>(Note.Type)]), Note.Part, Note.Twin, Note.Model }).join(' ').simplified());

		return Notes.join(", ");
	}

	lcMirrorResult Result;
};

// Adds the vertices of all parts of a model with their colors. Returns false if one of the parts is mirrored by its matrix.
static bool lcGetModelVertices(const lcModel* Model, const lcMatrix44& World, quint32 ColorCode, std::vector<std::pair<lcVector3, quint32>>& Vertices)
{
	bool Buildable = true;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		const quint32 PieceColor = Piece->GetColorCode() == 16 ? ColorCode : Piece->GetColorCode();
		const lcMatrix44 PieceWorld = lcMul(Piece->mModelWorld, World);

		if (Piece->mPieceData->IsModel())
		{
			Buildable &= lcGetModelVertices(Piece->mPieceData->GetModel(), PieceWorld, PieceColor, Vertices);
			continue;
		}

		Buildable &= PieceWorld.Determinant() > 0.0f;
		lcGetPiecesLibrary()->WaitForPieceData(Piece->mPieceData);

		for (int Vertex = 0; Vertex < Piece->mPieceData->GetMesh()->mNumVertices; Vertex++)
			Vertices.emplace_back(lcMul31(Piece->mPieceData->GetMesh()->GetVertexData()[Vertex].Position, PieceWorld), PieceColor);
	}

	return Buildable;
}

static bool lcHasSameVertices(const std::vector<std::pair<lcVector3, quint32>>& First, const std::vector<std::pair<lcVector3, quint32>>& Second, const lcMatrix44& Transform)
{
	std::vector<std::pair<lcVector3, quint32>> Transformed;

	for (const auto& [Position, Color] : First)
		Transformed.emplace_back(lcMul31(Position, Transform), Color);

	const auto Includes = [](const std::vector<std::pair<lcVector3, quint32>>& Points, const std::vector<std::pair<lcVector3, quint32>>& Others)
	{
		return std::all_of(Others.begin(), Others.end(), [&Points](const std::pair<lcVector3, quint32>& Other)
		{
			return std::any_of(Points.begin(), Points.end(), [&Other](const std::pair<lcVector3, quint32>& Point) { return Point.second == Other.second && lcLengthSquared(Point.first - Other.first) < 0.01f; });
		});
	};

	return !Second.empty() && Includes(Transformed, Second) && Includes(Second, Transformed);
}

static const char gMirrorModel[] =
	"0 FILE main.ldr\n"
	"1 1 0 0 0 1 0 0 0 1 0 0 0 1 100.dat\n"
	"1 2 100 0 20 1 0 0 0 1 0 0 0 1 200.dat\n"
	"1 3 100 -24 20 0 0 1 0 1 0 -1 0 0 101.dat\n"
	"0 STEP\n"
	"1 4 -50 0 60 0.8 0 0.6 0 1 0 -0.6 0 0.8 201.dat\n"
	"1 5 0 -48 0 0 1 0 -1 0 0 0 0 1 200.dat\n";

void lcMirrorTests::MirrorInPlaceAndUndo()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts(gMirrorModel));

	lcModel* Model = Test.GetModel();
	const lcMatrix44 Plane = lcPartMirrorCache::GetPlaneMatrix(lcVector3(1.0f, 0.0f, 0.0f), lcVector3(30.0f, 0.0f, 0.0f));
	const QString Before = Test.GetLDraw();
	std::vector<std::pair<lcVector3, quint32>> OldVertices, NewVertices;

	Model->SetCurrentStep(2, true);
	QVERIFY(lcGetModelVertices(Model, lcMatrix44Identity(), 16, OldVertices));
	QVERIFY(Test.Mirror(Test.GetPiecePointers(), lcVector3(2.0f, 0.0f, 0.0f), lcVector3(30.0f, 7.0f, 5.0f), false).empty());
	QCOMPARE(lcGetMirrorPieces(Model), QString("100.dat 1 1, 201.dat 2 1, 101.dat 3 1, 200.dat 4 2, 201.dat 5 2"));
	QCOMPARE(Test.GetNotes(), QString("swapped 200.dat 201.dat, swapped 201.dat 200.dat, swapped 200.dat 201.dat"));
	QVERIFY(Test.Result.NewModels.isEmpty());
	QVERIFY(lcGetModelVertices(Model, lcMatrix44Identity(), 16, NewVertices));
	QVERIFY(lcHasSameVertices(OldVertices, NewVertices, Plane));

	// Nothing is rotated without need.
	QVERIFY(Test.GetLDraw().contains("1 1 60 0 0 1 0 0 0 1 0 0 0 1 100.dat"));

	QCOMPARE(Model->GetUndoDescription(), QString("Mirror"));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(lcGetMirrorPieces(Model), QString("100.dat 1 1, 201.dat 2 1, 101.dat 3 1, 200.dat 4 2, 201.dat 5 2"));

	// The second time restores the shape, a symmetric part can have another orientation.
	Test.Mirror(Test.GetPiecePointers(), lcVector3(1.0f, 0.0f, 0.0f), lcVector3(30.0f, 0.0f, 0.0f), false);
	QCOMPARE(lcGetMirrorPieces(Model), QString("100.dat 1 1, 200.dat 2 1, 101.dat 3 1, 201.dat 4 2, 200.dat 5 2"));
	NewVertices.clear();
	QVERIFY(lcGetModelVertices(Model, lcMatrix44Identity(), 16, NewVertices));
	QVERIFY(lcHasSameVertices(OldVertices, NewVertices, lcMatrix44Identity()));
}

void lcMirrorTests::MirrorSelectionWithCopies()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n"
		"0 !LEOCAD GROUP BEGIN Side #1\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 100.dat\n1 2 80 0 0 1 0 0 0 1 0 0 0 1 200.dat\n1 7 90 0 0 1 0 0 0 1 0 0 0 1 76263.dat\n0 !LEOCAD GROUP END\n"
		"0 STEP\n1 3 160 0 0 1 0 0 0 1 0 0 0 1 201.dat\n"));

	lcModel* Model = Test.GetModel();
	const QString Before = Test.GetLDraw();
	Model->SetSelectionAndFocusAction({}, Model->GetPieces()[1].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	Test.Result = Model->MirrorSelectedPieces(lcVector3(1.0f, 0.0f, 0.0f), lcVector3(-40.0f, 0.0f, 0.0f), true);
	QCOMPARE(lcGetMirrorPieces(Model), QString("100.dat 1 1/Side #1, 100.dat 1 1/Side #2, 200.dat 2 1/Side #1, 201.dat 2 1/Side #2, 76263.dat 7 1/Side #1, 201.dat 3 2"));
	QCOMPARE(Test.GetNotes(), QString("flexible 76263.dat, swapped 200.dat 201.dat"));
	QCOMPARE(Model->GetPieces()[3]->mModelWorld.GetTranslation().x, -160.0f);

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	const std::vector<bool> Selected = { false, true, false, true, false, false };

	for (size_t Index = 0; Index < Pieces.size(); Index++)
		QCOMPARE(Pieces[Index]->IsSelected(), static_cast<bool>(Selected[Index]));

	QVERIFY(Pieces[3]->IsFocused());
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	QVERIFY(Pieces[1]->IsFocused());

	// The originals keep their selection when they are mirrored themselves.
	Model->MirrorSelectedPieces(lcVector3(1.0f, 0.0f, 0.0f), lcVector3(-40.0f, 0.0f, 0.0f), false);
	QCOMPARE(lcGetMirrorPieces(Model), QString("100.dat 1 1/Side #1, 201.dat 2 1/Side #1, 76263.dat 7 1/Side #1, 201.dat 3 2"));
	QVERIFY(Pieces[1]->IsFocused());
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
}

void lcMirrorTests::MirrorAnyDirection()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts(gMirrorModel));

	lcModel* Model = Test.GetModel();
	std::mt19937 Random(2);
	std::uniform_real_distribution<float> Distribution(-1.0f, 1.0f);

	Model->SetCurrentStep(2, true);

	for (int Iteration = 0; Iteration < 50; Iteration++)
	{
		const lcVector3 Normal(Distribution(Random), Distribution(Random), Distribution(Random) + 1.5f);
		const lcVector3 Point = lcVector3(Distribution(Random), Distribution(Random), Distribution(Random)) * 50.0f;
		std::vector<std::pair<lcVector3, quint32>> OldVertices, NewVertices;

		QVERIFY(lcGetModelVertices(Model, lcMatrix44Identity(), 16, OldVertices));
		Test.Mirror(Test.GetPiecePointers(), Normal, Point, false);
		QVERIFY(lcGetModelVertices(Model, lcMatrix44Identity(), 16, NewVertices));
		QVERIFY(lcHasSameVertices(OldVertices, NewVertices, lcPartMirrorCache::GetPlaneMatrix(Normal, Point)));
	}
}

void lcMirrorTests::MirrorPiecesWithoutMirrorImage()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n"
		"1 1 0 0 0 1 0 0 0 1 0 0 0 1 400.dat\n"
		"1 1 100 0 0 1 0 0 0 1 0 0 0 1 100p01.dat\n"
		"1 1 200 0 0 1 0 0 0 1 0 0 0 1 76263.dat\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 300 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 320 0 0\n"
		"1 1 300 0 0 1 0 0 0 1 0 0 0 1 100.dat\n"
		"1 1 400 0 0 -1 0 0 0 1 0 0 0 1 200.dat\n"));

	const std::vector<lcPiece*> Pieces = Test.GetPiecePointers();
	Test.Mirror(Pieces, lcVector3(1.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 0.0f), false);

	// The last one is mirrored by its matrix and becomes a normal piece.
	QCOMPARE(Test.GetNotes(), QString("flexible 76263.dat, animated 100.dat, none 400.dat, print 100p01.dat"));
	QCOMPARE(lcGetMirrorPieces(Test.GetModel()), QString("400.dat 1 1, 100p01.dat 1 1, 76263.dat 1 1, 100.dat 1 1, 200.dat 1 1"));
	QCOMPARE(Pieces[1]->mModelWorld.GetTranslation().x, -100.0f);
	QCOMPARE(Pieces[2]->mModelWorld.GetTranslation().x, 200.0f);
	QCOMPARE(Pieces[4]->mModelWorld.GetTranslation().x, -400.0f);

	for (const lcPiece* Piece : Pieces)
		QVERIFY(Piece->mModelWorld.Determinant() > 0.0f);
}

void lcMirrorTests::MirrorSubmodels()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 1 200 0 0 1 0 0 0 1 0 0 0 1 wing.ldr\n1 2 200 -100 0 0 0 1 0 1 0 -1 0 0 wing.ldr\n1 3 0 0 0 1 0 0 0 1 0 0 0 1 pair.ldr\n"
		"0 FILE wing.ldr\n0 Wing with tip\n0 !LEOCAD GROUP BEGIN Tip\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 200.dat\n1 4 100 0 50 1 0 0 0 1 0 0 0 1 tip.ldr\n0 !LEOCAD GROUP END\n0 STEP\n1 5 0 -24 0 1 0 0 0 1 0 0 0 1 400.dat\n"
		"0 FILE tip.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 100.dat\n1 6 40 -24 20 1 0 0 0 1 0 0 0 1 101.dat\n1 6 0 -72 20 1 0 0 0 1 0 0 0 1 100.dat\n"
		"0 FILE pair.ldr\n1 1 -50 0 0 1 0 0 0 1 0 0 0 1 200.dat\n1 1 50 0 0 1 0 0 0 1 0 0 0 1 201.dat\n"));

	const lcVector3 Normal(1.0f, 0.0f, 0.0f), Point(0.0f, 0.0f, 0.0f);
	const std::vector<std::unique_ptr<lcModel>>& Models = gApplication->mProject->GetModels();
	const QString Before = Test.GetLDraw();
	std::vector<std::pair<lcVector3, quint32>> OldVertices, NewVertices;

	lcGetModelVertices(Models[2].get(), lcMatrix44Identity(), 16, OldVertices);

	// A model with a left and a right part is symmetric, the other ones need a copy.
	Test.Mirror(Test.GetPiecePointers(), Normal, Point, false);
	QCOMPARE(lcGetMirrorPieces(Test.GetModel()), QString("wing mirrored.ldr 1 1, wing mirrored.ldr 2 1, pair.ldr 3 1"));
	QCOMPARE(Test.Result.NewModels, QStringList({ "wing mirrored.ldr", "tip mirrored.ldr" }));
	QCOMPARE(Test.GetNotes(), QString("swapped 200.dat 201.dat wing mirrored.ldr, swapped tip.ldr tip mirrored.ldr wing mirrored.ldr, none 400.dat wing mirrored.ldr, "
		"swapped wing.ldr wing mirrored.ldr, swapped wing.ldr wing mirrored.ldr"));
	QCOMPARE(static_cast<int>(Models.size()), 6);
	QCOMPARE(lcGetMirrorPieces(Models[4].get()), QString("201.dat 10 1/Tip, tip mirrored.ldr 4 1/Tip, 400.dat 5 2"));
	QCOMPARE(Models[4]->GetProperties().mDescription, QString("Wing with tip"));
	QVERIFY(lcGetModelVertices(Models[5].get(), lcMatrix44Identity(), 16, NewVertices));
	QVERIFY(lcHasSameVertices(OldVertices, NewVertices, lcPartMirrorCache::GetPlaneMatrix(Normal, Point)));

	for (const lcModel* Model : { Models[0].get(), Models[4].get(), Models[5].get() })
		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			QVERIFY(Piece->mModelWorld.Determinant() > 0.0f);

	// The new models stay in the project, and are found by their contents the next time.
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(static_cast<int>(Models.size()), 6);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(lcGetMirrorPieces(Test.GetModel()), QString("wing mirrored.ldr 1 1, wing mirrored.ldr 2 1, pair.ldr 3 1"));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "add" }, { "part", "tip mirrored.ldr" }, { "color", 1 }, { "position", QJsonArray{ 0, 0, 0 } } },
		QJsonObject{ { "op", "add" }, { "part", "tip.ldr" }, { "color", 1 }, { "position", QJsonArray{ 0, 0, 0 } } } }));
	std::vector<lcPiece*> Tips = Test.GetPiecePointers();
	Tips.erase(Tips.begin(), Tips.begin() + 3);
	Test.Mirror(Tips, Normal, Point, false);
	QCOMPARE(lcGetMirrorPieces(Test.GetModel()), QString("wing mirrored.ldr 1 1, wing mirrored.ldr 2 1, pair.ldr 3 1, tip.ldr 1 1, tip mirrored.ldr 1 1"));
	QVERIFY(Test.Result.NewModels.isEmpty());
}

void lcMirrorTests::MirrorNestedSubmodels_data()
{
	QTest::addColumn<int>("Levels");

	QTest::newRow("3") << 3;
	QTest::newRow("240") << 240;
}

// Models with the same number of pieces are compared with each other, also if one of them contains the other one.
void lcMirrorTests::MirrorNestedSubmodels()
{
	QFETCH(int, Levels);

	QByteArray LDraw = "0 FILE main.ldr\n1 1 100 0 0 1 0 0 0 1 0 0 0 1 n1.ldr\n";

	for (int Level = 1; Level < Levels; Level++)
		LDraw += "0 FILE n" + QByteArray::number(Level) + ".ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 n" + QByteArray::number(Level + 1) + ".ldr\n1 1 0 -24 0 1 0 0 0 1 0 0 0 1 101.dat\n";

	LDraw += "0 FILE n" + QByteArray::number(Levels) + ".ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 200.dat\n";

	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts(LDraw));

	const lcVector3 Normal(1.0f, 0.0f, 0.0f), Point(0.0f, 0.0f, 0.0f);
	const std::vector<std::unique_ptr<lcModel>>& Models = gApplication->mProject->GetModels();

	Test.Mirror(Test.GetPiecePointers(), Normal, Point, true);
	QCOMPARE(Test.Result.NewModels.size(), Levels);
	QCOMPARE(static_cast<int>(Models.size()), 2 * Levels + 1);
	QCOMPARE(lcGetMirrorPieces(Test.GetModel()), QString("n1.ldr 1 1, n1 mirrored.ldr 1 1"));
	QCOMPARE(lcGetMirrorPieces(Models.back().get()), QString("201.dat 1 1"));

	// The mirror images are found by their contents.
	Test.Mirror({ Test.GetModel()->GetPieces()[1].get() }, Normal, Point, true);
	QVERIFY(Test.Result.NewModels.isEmpty());
	QCOMPARE(static_cast<int>(Models.size()), 2 * Levels + 1);
	QCOMPARE(lcGetMirrorPieces(Test.GetModel()), QString("n1.ldr 1 1, n1 mirrored.ldr 1 1, n1.ldr 1 1"));
}

void lcMirrorTests::MirrorSubmodelCopies_data()
{
	QTest::addColumn<int>("Levels");

	QTest::newRow("3") << 3;
	QTest::newRow("10") << 10;
	QTest::newRow("100") << 100;
	QTest::newRow("240") << 240;
}

// The project has another model with the same pieces for some of the submodels, so there are two mirror images of each mirrored one.
void lcMirrorTests::MirrorSubmodelCopies()
{
	QFETCH(int, Levels);

	const auto GetChain = [](const QByteArray& Name, int Count)
	{
		QByteArray LDraw;

		for (int Level = 1; Level < Count; Level++)
			LDraw += "0 FILE " + Name + QByteArray::number(Level) + ".ldr\n1 1 10 0 0 1 0 0 0 1 0 0 0 1 " + Name + QByteArray::number(Level + 1) + ".ldr\n";

		return LDraw + "0 FILE " + Name + QByteArray::number(Count) + ".ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 200.dat\n";
	};

	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 1 100 0 0 1 0 0 0 1 0 0 0 1 a1.ldr\n1 1 100 0 0 1 0 0 0 1 0 0 0 1 b1.ldr\n" + GetChain("a", 3) + GetChain("b", Levels)));

	const std::vector<lcPiece*> Pieces = Test.GetPiecePointers();
	const lcVector3 Normal(1.0f, 0.0f, 0.0f), Point(0.0f, 0.0f, 0.0f);

	Test.Mirror({ Pieces[0] }, Normal, Point, true);
	QCOMPARE(static_cast<int>(Test.Result.NewModels.size()), 3);

	// The lowest levels are the same as in the first chain.
	const std::vector<lcPiece*> Copies = Test.Mirror({ Pieces[1] }, Normal, Point, true);
	QCOMPARE(static_cast<int>(Test.Result.NewModels.size()), Levels - 3);

	for (int Count = 0; Count < 2; Count++)
	{
		QCOMPARE(Test.Mirror({ Pieces[1] }, Normal, Point, true).front()->GetID(), Copies.front()->GetID());
		QCOMPARE(Test.Result.NewModels, QStringList());
	}

	std::vector<std::pair<lcVector3, quint32>> OldVertices, NewVertices;

	QVERIFY(lcGetModelVertices(Pieces[1]->mPieceData->GetModel(), Pieces[1]->mModelWorld, 16, OldVertices));
	QVERIFY(lcGetModelVertices(Copies.front()->mPieceData->GetModel(), Copies.front()->mModelWorld, 16, NewVertices));
	QVERIFY(lcHasSameVertices(OldVertices, NewVertices, lcPartMirrorCache::GetPlaneMatrix(Normal, Point)));

	// The way back leads to the first model with the same pieces.
	const std::vector<lcPiece*> Originals = Test.Mirror({ Copies.front() }, Normal, Point, true);
	QCOMPARE(Test.Result.NewModels, QStringList());
	QCOMPARE(Originals.front()->GetID(), Levels == 3 ? QString("a1.ldr") : QString("b1.ldr"));
}

// A mirrored submodel has the new number of a part that was used with the old one.
void lcMirrorTests::MirrorSubmodelWithRedirects()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 1 200 0 0 1 0 0 0 1 0 0 0 1 wing.ldr\n1 1 200 0 200 1 0 0 0 1 0 0 0 1 moved.ldr\n1 1 200 0 400 1 0 0 0 1 0 0 0 1 pair.ldr\n"
		"0 FILE wing.ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 202.dat\n1 1 0 -24 0 1 0 0 0 1 0 0 0 1 101.dat\n"
		"0 FILE moved.ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 203.dat\n"
		"0 FILE pair.ldr\n1 1 -50 0 0 1 0 0 0 1 0 0 0 1 202.dat\n1 1 50 0 0 1 0 0 0 1 0 0 0 1 201.dat\n"));

	const std::vector<lcPiece*> Pieces = Test.GetPiecePointers();
	const lcVector3 Normal(1.0f, 0.0f, 0.0f), Point(0.0f, 0.0f, 0.0f);

	Test.Mirror({ Pieces[0] }, Normal, Point, true);
	QCOMPARE(Test.Result.NewModels, QStringList("wing mirrored.ldr"));

	for (int Count = 0; Count < 2; Count++)
	{
		const std::vector<lcPiece*> Copies = Test.Mirror({ Pieces[0] }, Normal, Point, true);
		QCOMPARE(Test.Result.NewModels, QStringList());
		QCOMPARE(Copies.front()->GetID(), QString("wing mirrored.ldr"));
	}

	// The old number has another origin, so it can't be compared like the new one.
	Test.Mirror({ Pieces[1] }, Normal, Point, true);
	QCOMPARE(Test.Result.NewModels, QStringList("moved mirrored.ldr"));

	// Symmetric with either number.
	const std::vector<lcPiece*> Copies = Test.Mirror({ Pieces[2] }, Normal, Point, true);
	QCOMPARE(Test.Result.NewModels, QStringList());
	QCOMPARE(Copies.front()->GetID(), QString("pair.ldr"));
}

// Comparing the parts can take a long time, so do it only once.
void lcMirrorTests::MirrorRemembersParts()
{
	const lcVector3 Normal(1.0f, 0.0f, 0.0f), Point(0.0f, 0.0f, 0.0f);

	{
		lcMirrorTestWindow Test;
		QVERIFY(Test.LoadParts(gMirrorModel));

		Test.Mirror({ Test.GetPiecePointers()[0], Test.GetPiecePointers()[1] }, Normal, Point, false);
		QCOMPARE(static_cast<int>(lcGetPiecesLibrary()->GetPartMirrorCache().GetComparedCount()), 2);
		QCOMPARE(Test.GetNotes(), QString("swapped 200.dat 201.dat"));

		Test.Mirror({ Test.GetPiecePointers()[0] }, Normal, Point, false);
		QCOMPARE(static_cast<int>(lcGetPiecesLibrary()->GetPartMirrorCache().GetComparedCount()), 2);

		// The new part wasn't compared yet.
		Test.Mirror({ Test.GetPiecePointers()[1] }, Normal, Point, false);
		QCOMPARE(static_cast<int>(lcGetPiecesLibrary()->GetPartMirrorCache().GetComparedCount()), 3);
		QCOMPARE(Test.GetNotes(), QString("swapped 201.dat 200.dat"));
		Test.Mirror({ Test.GetPiecePointers()[1] }, Normal, Point, false);
		QCOMPARE(static_cast<int>(lcGetPiecesLibrary()->GetPartMirrorCache().GetComparedCount()), 3);
	}

	// The remembered parts must not keep the library from being replaced.
	std::map<QByteArray, QByteArray> Files = lcMakeMirrorLibrary();
	lcTestLibrary Library;
	QVERIFY(Library.Load(Files, std::map<QByteArray, QByteArray>()));
	QVERIFY(Library.Library->GetPartMirrorCache().GetMirror(lcFindMirrorPart("200.dat")).Type == lcPartMirrorType::Twin);
	QCoreApplication::processEvents();
	QVERIFY(Library.Library->Load(Library.Directory.path(), false, false));
	QCOMPARE(static_cast<int>(Library.Library->GetPartMirrorCache().GetComparedCount()), 0);
	QVERIFY(Library.Library->GetPartMirrorCache().GetMirror(lcFindMirrorPart("200.dat")).Type == lcPartMirrorType::Twin);
}

void lcMirrorTests::McpMirrorOp()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 1 40 0 0 1 0 0 0 1 0 0 0 1 100.dat\n1 2 100 0 0 1 0 0 0 1 0 0 0 1 200.dat\n1 2 200 0 0 1 0 0 0 1 0 0 0 1 400.dat\n"
		"1 2 300 0 0 1 0 0 0 1 0 0 0 1 side.ldr\n0 FILE side.ldr\n1 2 0 0 0 1 0 0 0 1 0 0 0 1 200.dat\n"));

	const QJsonArray Ids = Test.GetIds();
	const lcMcpToolResult Result = Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", QJsonArray{ 1, 0, 0 } }, { "center", QJsonArray{ 0, 0, 0 } }, { "copy", true } } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Data = Result.Data.toObject();
	const QJsonObject Mirrored = Data["mirrored"].toObject();
	const QJsonArray NewIds = Data["ids"].toArray();

	QCOMPARE(NewIds.size(), 4);
	QCOMPARE(Mirrored["swapped"].toArray().size(), 3);
	QCOMPARE(Mirrored["swapped"].toArray()[0].toObject(), (QJsonObject{ { "id", NewIds[1] }, { "part", "200.dat" }, { "new_part", "201.dat" } }));
	QCOMPARE(Mirrored["not_mirrored"].toArray(), QJsonArray{ (QJsonObject{ { "id", NewIds[2] }, { "part", "400.dat" } }) });
	QCOMPARE(Mirrored["new_models"].toArray(), QJsonArray{ "side mirrored.ldr" });
	QCOMPARE(Data["warnings"].toArray().size(), 1);
	QVERIFY2(Result.Text.contains("New models, which stay in the project after undo: side mirrored.ldr"), qPrintable(Result.Text));

	const QString LDraw = Test.GetLDraw();
	QVERIFY2(LDraw.contains("1 1 -40 0 0 1 0 0 0 1 0 0 0 1 100.dat"), qPrintable(LDraw));
	QVERIFY2(LDraw.contains("1 2 -100 0 0 1 0 0 0 1 0 0 0 1 201.dat"), qPrintable(LDraw));

	// Mirrored in place without a center, a later op uses the new position.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", QJsonArray{ Ids[0] } }, { "axis", QJsonArray{ 0, 0, 1 } } },
		QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Ids[0] } }, { "by", QJsonArray{ 0, -8, 0 } } } }));
	QVERIFY2(Test.GetLDraw().contains("1 1 40 -8 0 1 0 0 0 1 0 0 0 1 100.dat"), qPrintable(Test.GetLDraw()));
}

// Parts that were made with a picture in the project are like the printed parts of the library.
void lcMirrorTests::McpMirrorDecoratedParts()
{
	const std::map<QByteArray, QByteArray> Files = lcMakeMirrorLibrary();
	const QByteArray Texture = "0 !TEXMAP START PLANAR -10 0 10 10 0 10 -10 0 -10 sign.png\n0 !: 4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n0 !TEXMAP FALLBACK\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n0 !TEXMAP END\n";
	QByteArray LDraw = "0 FILE main.ldr\n1 1 40 0 0 1 0 0 0 1 0 0 0 1 box.dat\n1 2 140 0 0 1 0 0 0 1 0 0 0 1 wing.dat\n0 FILE box.dat\n" + Files.at("parts/100.dat") + "0 !LEOCAD PART BASE 100.dat\n" + Texture;
	LDraw += "0 FILE wing.dat\n" + Files.at("parts/200.dat") + "0 !LEOCAD PART BASE 200.dat\n" + Texture;

	QImage Image(16, 16, QImage::Format_ARGB32);
	Image.fill(Qt::red);
	QByteArray Picture;
	QBuffer Buffer(&Picture);
	QVERIFY(Buffer.open(QIODevice::WriteOnly) && Image.save(&Buffer, "PNG"));
	LDraw += "0 !DATA sign.png\n0 !: " + Picture.toBase64() + '\n';

	QVERIFY(!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE") || lcContext::InitializeRenderer(true));

	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts(LDraw));
	QVERIFY(Test.GetPiecePointers()[0]->mPieceData->GetBasePart() && Test.GetPiecePointers()[1]->mPieceData->GetBasePart());

	const lcMcpToolResult Result = Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Test.GetIds() }, { "axis", QJsonArray{ 1, 0, 0 } }, { "center", QJsonArray{ 0, 0, 0 } }, { "copy", true } } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Mirrored = Result.Data.toObject()["mirrored"].toObject();
	const QJsonArray NewIds = Result.Data.toObject()["ids"].toArray();

	QCOMPARE(NewIds.size(), 2);
	QVERIFY2(Mirrored["swapped"].toArray().isEmpty(), qPrintable(Result.Text));
	QCOMPARE(Mirrored["print_not_mirrored"].toArray(), QJsonArray{ (QJsonObject{ { "id", NewIds[0] }, { "part", "box.dat" } }) });
	QCOMPARE(Mirrored["not_mirrored"].toArray(), QJsonArray{ (QJsonObject{ { "id", NewIds[1] }, { "part", "wing.dat" } }) });

	// Still the right way up, at the mirrored places.
	for (const std::unique_ptr<lcPiece>& Piece : gApplication->mProject->GetMainModel()->GetPieces())
		QCOMPARE(Piece->mModelWorld[2].z, 1.0f);
}

void lcMirrorTests::McpMirrorErrors()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts(gMirrorModel));

	const QJsonArray Ids = Test.GetIds();
	const QString Before = Test.GetLDraw();
	const quint64 Revision = Test.GetModel()->GetCurrentHistoryHeadRevision();
	const QJsonArray Axis{ 1, 0, 0 };

	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids } } }), "ops[0] (mirror): axis is required. Nothing was changed.");
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", QJsonArray{ 0, 0, 0 } } } }), "axis must not be zero");
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", Axis }, { "copy", true } } }), "center is required with copy");
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", Axis }, { "angle", 90 } } }), "angle can't be used here");
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", Axis }, { "center", QJsonArray{ 9999999, 0, 0 } } } }), "would be out of range");
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "move" }, { "pieces", Ids }, { "by", Axis }, { "copy", true } } }), "copy can't be used here");

	// Nothing is mirrored if a later op is wrong.
	MCP_ERROR(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", Axis } }, QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ 999999 } } } }), "ops[1] (remove)");
	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(Test.GetModel()->GetCurrentHistoryHeadRevision(), Revision);
}

// Runs a menu command and calls a function for each dialog that it opens.
static void lcTriggerMirrorCommand(lcMainWindow* Window, const std::vector<std::function<void(QDialog*)>>& Functions, int& DialogCount)
{
	QTimer Timer;
	QPointer<QDialog> LastDialog;

	DialogCount = 0;
	QObject::connect(&Timer, &QTimer::timeout, [&Functions, &DialogCount, &LastDialog]()
	{
		QDialog* const Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());

		if (!Dialog || Dialog == LastDialog)
			return;

		LastDialog = Dialog;

		const std::function<void(QDialog*)> Function = DialogCount < static_cast<int>(Functions.size()) ? Functions[DialogCount] : [](QDialog* Unexpected) { Unexpected->reject(); };

		DialogCount++;

		// The timer has to run again if the function opens another dialog.
		QTimer::singleShot(0, Dialog, [Dialog, Function]() { Function(Dialog); });
	});

	Timer.start(20);
	Window->mActions[LC_PIECE_MIRROR]->trigger();
}

void lcMirrorTests::MirrorCommand()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts(gMirrorModel));

	lcModel* Model = Test.GetModel();
	const QString Before = Test.GetLDraw();
	int DialogCount = 0;

	Test.Window->UpdateSelectedObjects(true);
	QVERIFY(!Test.Window->mActions[LC_PIECE_MIRROR]->isEnabled());
	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 0, 1 }), nullptr, 0, lcSelectionMode::Single);
	QVERIFY(Test.Window->mActions[LC_PIECE_MIRROR]->isEnabled());

	const auto SetOptions = [](QDialog* Dialog, int Direction, const QString& Plane, bool Copy)
	{
		QComboBox* const PlaneBox = Dialog->findChild<QComboBox*>("plane");

		Dialog->findChild<QComboBox*>("direction")->setCurrentIndex(Direction);
		PlaneBox->setCurrentIndex(PlaneBox->findText(Plane));
		Dialog->findChild<QCheckBox*>("copy")->setChecked(Copy);
	};

	// The left side of the first piece is at -40.
	lcTriggerMirrorCommand(Test.Window.get(), { [&SetOptions](QDialog* Dialog)
	{
		SetOptions(Dialog, 0, "Left side of the selection", true);
		QCOMPARE(Dialog->findChild<QLineEdit*>("coordinate")->text(), QString("-40"));
		QVERIFY(!Dialog->findChild<QLineEdit*>("coordinate")->isEnabled());
		Dialog->accept();
	} }, DialogCount);

	// There is no message if everything is mirrored.
	QCOMPARE(DialogCount, 1);
	QCOMPARE(lcGetMirrorPieces(Model), QString("100.dat 1 1, 100.dat 1 1, 200.dat 2 1, 201.dat 2 1, 101.dat 3 1, 201.dat 4 2, 200.dat 5 2"));
	QCOMPARE(Model->GetPieces()[1]->mModelWorld.GetTranslation().x, -80.0f);
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);

	// The dialog remembers the options, but the place depends on the pieces. Copies can't be mirrored at the center.
	lcTriggerMirrorCommand(Test.Window.get(), { [&SetOptions](QDialog* Dialog)
	{
		QCOMPARE(Dialog->findChild<QComboBox*>("plane")->currentText(), QString("Left side of the selection"));
		QVERIFY(Dialog->findChild<QCheckBox*>("copy")->isChecked());
		SetOptions(Dialog, 1, "Center of the selection", true);
		Dialog->accept();
	}, [](QDialog* Dialog)
	{
		QVERIFY(qobject_cast<QMessageBox*>(Dialog));
		Dialog->accept();
	}, [&SetOptions](QDialog* Dialog)
	{
		SetOptions(Dialog, 1, "Coordinate", false);
		QVERIFY(Dialog->findChild<QLineEdit*>("coordinate")->isEnabled());
		Dialog->findChild<QLineEdit*>("coordinate")->setText("100");
		Dialog->accept();
	} }, DialogCount);

	QCOMPARE(DialogCount, 3);
	QCOMPARE(Model->GetPieces()[0]->mModelWorld.GetTranslation().y, 200.0f);

	lcTriggerMirrorCommand(Test.Window.get(), { [](QDialog* Dialog) { Dialog->reject(); } }, DialogCount);
	QCOMPARE(DialogCount, 1);
	QCOMPARE(Model->GetPieces()[0]->mModelWorld.GetTranslation().y, 200.0f);
}

void lcMirrorTests::MirrorCommandShowsProblems()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 400.dat\n1 1 100 0 0 1 0 0 0 1 0 0 0 1 200.dat\n1 1 200 0 0 1 0 0 0 1 0 0 0 1 100p01.dat\n"));

	lcModel* Model = Test.GetModel();
	QString Text;
	int DialogCount = 0;

	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 0, 1, 2 }), nullptr, 0, lcSelectionMode::Single);
	lcTriggerMirrorCommand(Test.Window.get(), { [](QDialog* Dialog)
	{
		Dialog->findChild<QComboBox*>("plane")->setCurrentIndex(0);
		Dialog->findChild<QCheckBox*>("copy")->setChecked(false);
		Dialog->accept();
	}, [&Text](QDialog* Dialog)
	{
		QMessageBox* const MessageBox = qobject_cast<QMessageBox*>(Dialog);
		QVERIFY(MessageBox);
		Text = MessageBox->text() + '\n' + MessageBox->informativeText();

		for (QAbstractButton* Button : MessageBox->buttons())
			if (MessageBox->buttonRole(Button) == QMessageBox::ActionRole)
				Button->click();
	} }, DialogCount);

	QCOMPARE(DialogCount, 2);
	QVERIFY2(Text.contains("Rail Left (400.dat)") && Text.contains("(100p01.dat)") && !Text.contains("200.dat"), qPrintable(Text));
	QVERIFY(Model->GetPieces()[0]->IsSelected());
	QVERIFY(!Model->GetPieces()[1]->IsSelected());
	QVERIFY(Model->GetPieces()[2]->IsSelected());
}

// The sizes of the parts are only known after they are loaded, which happens in the background.
void lcMirrorTests::MirrorWaitsForParts()
{
	lcMirrorTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 100.dat\n1 2 100 0 0 1 0 0 0 1 0 0 0 1 200.dat\n"));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Test.GetIds() }, { "axis", QJsonArray{ 1, 0, 0 } } } }));
	QVERIFY2(Test.GetLDraw().contains("1 1 80 0 0 "), qPrintable(Test.GetLDraw()));
	QVERIFY2(Test.GetLDraw().contains("1 2 -20 0 0 "), qPrintable(Test.GetLDraw()));
}
