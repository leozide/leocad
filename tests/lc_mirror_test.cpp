#include "lc_global.h"
#include "lc_mirror_test.h"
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
	Model->SetCurrentStep(2);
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
		QVERIFY(Original == Copy);
		QVERIFY(Pieces[Index]->mModelWorld == Pieces[Index + 1]->mModelWorld);
		QCOMPARE(Copy.FileLine, -1);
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
	return {
		{ "parts/100.dat", lcMakeMirrorPart("Brick", gMirrorBox, 1.0f, QByteArray()) },
		{ "parts/101.dat", lcMakeMirrorPart("Corner", gMirrorCorner, 0.8f, QByteArray()) },
		{ "parts/200.dat", lcMakeMirrorPart("Wing  2 x  4 Left", gMirrorLeft, 0.8f, QByteArray()) },
		{ "parts/201.dat", lcMakeMirrorPart("Wing 2 x 4 Right", gMirrorRight, 0.8f, QByteArray()) },
		{ "parts/202.dat", "0 ~Moved to 200\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 200.dat\n" },
		{ "parts/300.dat", lcMakeMirrorPart("Panel #1", gMirrorLeft, 0.7f, QByteArray()) },
		{ "parts/301.dat", lcMakeMirrorPart("Panel #2", gMirrorRight, 0.7f, QByteArray()) },
		{ "parts/400.dat", lcMakeMirrorPart("Rail Left", gMirrorLeft, 0.6f, QByteArray()) },
		{ "parts/401.dat", lcMakeMirrorPart("Rail Right", gMirrorRight, 0.9f, QByteArray()) },
		{ "parts/100p01.dat", lcMakeMirrorPart("Brick with \"F\" Pattern", gMirrorBox, 1.0f, "3 4 -30 0 -10 -10 0 -10 -30 0 5\n") },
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
	QCOMPARE(Mirror.Twin.Get(), TwinName.isEmpty() ? nullptr : lcFindMirrorPart(TwinName));

	lcPieceData* const MirroredPart = Mirror.Twin ? Mirror.Twin.Get() : Part;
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

	// It isn't in this table, and symmetric parts stay the same even if they are.
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("300.dat")).Type == lcPartMirrorType::None);
	QVERIFY(Cache.GetMirror(lcFindMirrorPart("100.dat")).Type == lcPartMirrorType::Symmetric);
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
	QCOMPARE(Wing.Twin.Get(), lcFindMirrorPart("201.dat"));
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
		QCOMPARE(Mirror.Twin.Get(), Twin ? lcFindMirrorPart(Twin) : nullptr);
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
