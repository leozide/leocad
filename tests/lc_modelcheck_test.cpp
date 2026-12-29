#include "lc_global.h"
#include "lc_modelcheck_test.h"
#include "lc_mcptestproject.h"
#include "lc_boxgrid.h"
#include "lc_connectiongraph.h"
#include "lc_connectionplacement.h"
#include "lc_piecedata.h"
#include "lc_testlibrary.h"
#include "piece.h"
#include <random>

// Text of a piece that is turned around the vertical axis by a number of right angles.
static QByteArray lcCheckLine(const char* Part, double x, double y, double z, int Turns = 0)
{
	static const char* const Matrices[4] = { "1 0 0 0 1 0 0 0 1", "0 0 1 0 1 0 -1 0 0", "-1 0 0 0 1 0 0 0 -1", "0 0 -1 0 1 0 1 0 0" };

	return "1 4 " + QByteArray::number(x, 'g', 10) + ' ' + QByteArray::number(y, 'g', 10) + ' ' + QByteArray::number(z, 'g', 10) + ' ' + Matrices[Turns] + ' ' + Part + '\n';
}

using lcCheckShapes = std::vector<std::pair<const lcConnections*, lcMatrix44>>;

// Compares each connection with each other one, without looking for the ones that are near.
static bool lcCheckIsConnected(const lcCheckShapes& First, const lcCheckShapes& Second)
{
	for (const auto& [FirstConnections, FirstTransform] : First)
		for (const auto& [SecondConnections, SecondTransform] : Second)
			for (const lcConnection& FirstConnection : *FirstConnections)
				for (const lcConnection& SecondConnection : *SecondConnections)
					if (lcConnectionSeating::AreMated(FirstConnection, FirstTransform, SecondConnection, SecondTransform))
						return true;

	return false;
}

static std::vector<size_t> lcCheckSelect(lcModel* Model, size_t Seed, lcSelectionMode Mode)
{
	std::vector<size_t> Selected;

	Model->SetSelectionAndFocusAction({}, Model->GetPieces()[Seed].get(), LC_PIECE_SECTION_POSITION, Mode);

	for (size_t Index = 0; Index < Model->GetPieces().size(); Index++)
		if (Model->GetPieces()[Index]->IsSelected())
			Selected.push_back(Index);

	return Selected;
}

void lcModelCheckTests::BoxGrid()
{
	std::mt19937 Generator(1);
	const auto Random = [&Generator](float Range) { return Range * static_cast<float>(Generator() % 1000) / 1000.0f; };
	const lcVector3 Origin(-1000.0f, 50000.0f, 0.0f);

	for (int Count : { 0, 1, 2, 50, 1500 })
	{
		std::vector<lcBoundingBox> Boxes;

		for (int Index = 0; Index < Count; Index++)
		{
			// Mostly flat ones, some very large ones, some without a size, and some that are not valid.
			const float Scale = Index % 100 == 3 ? 20.0f : Index % 10 == 4 ? 0.0f : 1.0f;
			const lcVector3 Min = Origin + lcVector3(static_cast<float>(Generator() % 40) * 10.0f, Random(400.0f), static_cast<float>(Generator() % 20) * 8.0f);
			lcBoundingBox Box = { Min, Min + lcVector3(static_cast<float>(Generator() % 5) * 10.0f, Random(40.0f), 8.0f) * Scale };

			if (Index % 50 == 7)
				Box = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

			if (Index % 50 == 8)
				Box.Max.x = std::numeric_limits<float>::infinity();

			Boxes.push_back(Box);
		}

		std::vector<std::pair<size_t, size_t>> Expected;

		for (size_t First = 0; First < Boxes.size(); First++)
			for (size_t Second = First + 1; Second < Boxes.size(); Second++)
				if (First % 50 != 7 && First % 50 != 8 && Second % 50 != 7 && Second % 50 != 8 && lcBoxGrid::Intersect(Boxes[First], Boxes[Second]))
					Expected.emplace_back(First, Second);

		const lcBoxGrid Grid(Boxes);
		std::vector<std::pair<size_t, size_t>> Pairs;

		Grid.ForEachPair([&Pairs](size_t First, size_t Second) { Pairs.emplace_back(First, Second); });
		std::sort(Pairs.begin(), Pairs.end());
		QVERIFY(Pairs == Expected);
		QVERIFY(Count < 1000 || Expected.size() > 1000);

		// A box that isn't one of them.
		for (float Size : { 1.0f, 60.0f, 5000.0f })
		{
			const lcVector3 Min = Origin + lcVector3(100.0f, 100.0f, 50.0f);
			const lcBoundingBox Box = { Min, Min + lcVector3(Size, Size, Size) };
			std::vector<size_t> ExpectedBoxes;
			std::vector<size_t> Found;

			for (size_t Index = 0; Index < Boxes.size(); Index++)
				if (Index % 50 != 7 && Index % 50 != 8 && lcBoxGrid::Intersect(Boxes[Index], Box))
					ExpectedBoxes.push_back(Index);

			Grid.ForEachBox(Box, [&Found](size_t Index) { Found.push_back(Index); });
			std::sort(Found.begin(), Found.end());
			QCOMPARE(Found, ExpectedBoxes);
		}
	}
}

void lcModelCheckTests::ConnectedPiecesRandom_data()
{
	QTest::addColumn<int>("Seed");
	QTest::addColumn<double>("Offset");

	QTest::newRow("near the origin") << 1 << 0.0;
	QTest::newRow("near the origin 2") << 2 << 0.0;
	QTest::newRow("far away") << 3 << 20000.0;
	QTest::newRow("negative") << 4 << -500.0;
}

void lcModelCheckTests::ConnectedPiecesRandom()
{
	QFETCH(int, Seed);
	QFETCH(double, Offset);

	const char* const Parts[] = { "3005.dat", "3001.dat", "3024.dat", "3068b.dat", "3020.dat", "3039.dat", "child.ldr", "3031.dat", "4186.dat" };
	std::mt19937 Generator(static_cast<unsigned>(Seed));
	const auto Random = [&Generator](unsigned Count) { return static_cast<int>(Generator() % Count); };
	QByteArray LDraw = "0 FILE main.ldr\n";

	for (int Index = 0; Index < 150; Index++)
	{
		// The last part is a large baseplate, and there are some pieces that are only almost in the right place.
		const char* Part = Parts[Index ? Random(8) : 8];
		const double Error = Random(12) ? 0.0 : Random(2) ? 0.05 : 0.3;

		LDraw += lcCheckLine(Part, Offset + Random(14) * 10 + Error, -8 * Random(10), Offset + Random(14) * 10, Random(4));
	}

	LDraw += "0 FILE child.ldr\n" + lcCheckLine("3024.dat", 0, 0, 0) + lcCheckLine("3005.dat", 0, -24, 0) + lcCheckLine("3068b.dat", 50, 0, 0, 1);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(LDraw));
	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	QVERIFY(Model->EnsureAssetsReady());

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	std::vector<lcCheckShapes> Shapes;

	for (const std::unique_ptr<lcPiece>& Piece : Pieces)
	{
		lcCheckShapes PieceShapes;

		if (Piece->mPieceData->IsModel())
			for (const std::unique_ptr<lcPiece>& Child : Piece->mPieceData->GetModel()->GetPieces())
				PieceShapes.emplace_back(&Child->mPieceData->GetConnections(), lcMul(Child->GetWorldMatrixAtStep(1), Piece->GetWorldMatrixAtStep(1)));
		else
			PieceShapes.emplace_back(&Piece->mPieceData->GetConnections(), Piece->GetWorldMatrixAtStep(1));

		Shapes.push_back(std::move(PieceShapes));
	}

	std::vector<std::vector<size_t>> Neighbours(Pieces.size());
	size_t ConnectionCount = 0;

	for (size_t First = 0; First < Pieces.size(); First++)
	{
		for (size_t Second = 0; Second < Pieces.size(); Second++)
		{
			if (First != Second && lcCheckIsConnected(Shapes[First], Shapes[Second]))
			{
				Neighbours[First].push_back(Second);
				ConnectionCount++;
			}
		}
	}

	QVERIFY(ConnectionCount > 50);

	for (size_t Start = 0; Start < Pieces.size(); Start++)
	{
		std::vector<size_t> Adjacent = Neighbours[Start];
		Adjacent.push_back(Start);
		std::sort(Adjacent.begin(), Adjacent.end());
		QCOMPARE(lcCheckSelect(Model, Start, lcSelectionMode::Adjacent), Adjacent);

		std::vector<size_t> Connected = { Start };

		for (size_t Index = 0; Index < Connected.size(); Index++)
			for (size_t Neighbour : Neighbours[Connected[Index]])
				if (std::find(Connected.begin(), Connected.end(), Neighbour) == Connected.end())
					Connected.push_back(Neighbour);

		std::sort(Connected.begin(), Connected.end());
		QCOMPARE(lcCheckSelect(Model, Start, lcSelectionMode::Connected), Connected);
	}
}

void lcModelCheckTests::ConnectedPiecesVisibility()
{
	// A tower with a piece that isn't there yet, and a submodel with one that is hidden.
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcCheckLine("3005.dat", 0, 0, 0) + lcCheckLine("child.ldr", 0, -24, 0) + lcCheckLine("3005.dat", 0, -48, 0) + "0 STEP\n" +
		lcCheckLine("3005.dat", 0, -72, 0) + "0 STEP\n" + lcCheckLine("3005.dat", 0, -96, 0) + lcCheckLine("empty.ldr", 0, -120, 0) +
		"0 FILE child.ldr\n" + lcCheckLine("3005.dat", 0, 0, 0) + "0 FILE empty.ldr\n"));

	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	QVERIFY(Model->EnsureAssetsReady());
	QCOMPARE(Model->GetPieces().size(), size_t(6));

	Model->SetCurrentStep(3, true);
	QCOMPARE(lcCheckSelect(Model, 0, lcSelectionMode::Connected), (std::vector<size_t>{ 0, 1, 2, 3, 4 }));
	QCOMPARE(lcCheckSelect(Model, 1, lcSelectionMode::Adjacent), (std::vector<size_t>{ 0, 1, 2 }));

	// A submodel without parts isn't connected to anything.
	QCOMPARE(lcCheckSelect(Model, 5, lcSelectionMode::Connected), (std::vector<size_t>{ 5 }));

	Model->SetCurrentStep(2, true);
	QCOMPARE(lcCheckSelect(Model, 0, lcSelectionMode::Connected), (std::vector<size_t>{ 0, 1, 2, 3 }));

	Model->GetPieces()[2]->SetHidden(true);
	QCOMPARE(lcCheckSelect(Model, 0, lcSelectionMode::Connected), (std::vector<size_t>{ 0, 1 }));
	Model->GetPieces()[2]->SetHidden(false);

	lcModel* Child = Model->GetPieces()[1]->mPieceData->GetModel();
	Child->GetPieces()[0]->SetHidden(true);
	QCOMPARE(lcCheckSelect(Model, 0, lcSelectionMode::Connected), (std::vector<size_t>{ 0 }));
	QCOMPARE(lcCheckSelect(Model, 1, lcSelectionMode::Connected), (std::vector<size_t>{ 1 }));
	QCOMPARE(lcCheckSelect(Model, 2, lcSelectionMode::Connected), (std::vector<size_t>{ 2, 3 }));
}

// check_model leaves out connections if there are too many parts in one place, but the selection has all of them.
void lcModelCheckTests::ConnectedPiecesInOnePlace()
{
	constexpr size_t Count = 250;

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcCheckLine("3001.dat", 0, 0, 0).repeated(static_cast<int>(Count)) + lcCheckLine("3001.dat", 0, -24, 0).repeated(static_cast<int>(Count))));

	lcModel* Model = lcGetActiveProject()->GetActiveModel();
	QVERIFY(Model->EnsureAssetsReady());

	const std::vector<size_t> Adjacent = lcCheckSelect(Model, 0, lcSelectionMode::Adjacent);
	QCOMPARE(Adjacent.size(), Count + 1);
	QCOMPARE(Adjacent.back(), 2 * Count - 1);
	QCOMPARE(lcCheckSelect(Model, 0, lcSelectionMode::Connected).size(), 2 * Count);
	QCOMPARE(lcCheckSelect(Model, 2 * Count - 1, lcSelectionMode::Connected).size(), 2 * Count);
}

// The built-in library has no pins, axles, clips or bars, so this makes their connections. They are connected at any place along them.
void lcModelCheckTests::ConnectionReach()
{
	using Profile = lcCylinderConnection::SectionProfile;
	using Caps = lcCylinderConnection::CylinderCaps;

	const auto MakeCylinder = [](Profile SectionProfile, float Radius, float Length, lcConnectionGender Gender, bool Centered)
	{
		lcCylinderConnection Cylinder;
		Cylinder.Sections = { { SectionProfile, Radius, Length } };
		Cylinder.Gender = Gender;
		Cylinder.Caps = Caps::None;
		Cylinder.Centered = Centered;
		Cylinder.Sliding = true;

		lcConnection Connection;
		Connection.Shape = Cylinder;
		return Connection;
	};

	lcConnection Clip;
	Clip.Shape = lcClipConnection{ 4.0f, 8.0f, false, true };

	const std::vector<std::pair<QByteArray, lcConnections>> Types = {
		{ "axle", { MakeCylinder(Profile::Axle, 6.0f, 240.0f, lcConnectionGender::Male, true) } },
		{ "axle from its end", { MakeCylinder(Profile::Axle, 6.0f, 120.0f, lcConnectionGender::Male, false) } },
		{ "pin", { MakeCylinder(Profile::Round, 6.0f, 40.0f, lcConnectionGender::Male, true) } },
		{ "bar", { MakeCylinder(Profile::Round, 4.0f, 80.0f, lcConnectionGender::Male, false) } },
		{ "pin hole", { MakeCylinder(Profile::Round, 6.0f, 20.0f, lcConnectionGender::Female, true) } },
		{ "axle hole", { MakeCylinder(Profile::Axle, 6.0f, 20.0f, lcConnectionGender::Female, false) } },
		{ "clip", { Clip } }
	};

	std::mt19937 Generator(5);
	const auto Random = [&Generator](unsigned Count) { return static_cast<int>(Generator() % Count); };
	std::vector<size_t> ShapeTypes;
	std::vector<lcMatrix44> Transforms;

	// On a few lines, in both directions, and some of them turned away from it.
	for (int Index = 0; Index < 400; Index++)
	{
		lcMatrix44 Transform = Random(2) ? lcMatrix44Identity() : lcMatrix44RotationX(LC_PI);

		if (!Random(10))
			Transform = lcMatrix44RotationX(LC_PI / 2.0f);

		Transform.SetTranslation(lcVector3(100.0f * Random(3), 40.0f * Random(3), 5.0f * Random(200)));
		ShapeTypes.push_back(static_cast<size_t>(Random(static_cast<unsigned>(Types.size()))));
		Transforms.push_back(Transform);
	}

	std::vector<lcConnectionGraph::lcShape> Shapes;

	for (size_t Index = 0; Index < Transforms.size(); Index++)
		Shapes.push_back({ &Types[ShapeTypes[Index]].second, &Transforms[Index], static_cast<uint32_t>(Index) });

	std::set<std::pair<uint32_t, uint32_t>> Expected;
	std::map<std::set<QByteArray>, float> Distances;

	for (uint32_t First = 0; First < Shapes.size(); First++)
	{
		for (uint32_t Second = First + 1; Second < Shapes.size(); Second++)
		{
			if (!lcConnectionSeating::AreMated(Shapes[First].Connections->front(), Transforms[First], Shapes[Second].Connections->front(), Transforms[Second]))
				continue;

			float& Distance = Distances[{ Types[ShapeTypes[First]].first, Types[ShapeTypes[Second]].first }];

			Distance = std::max(Distance, (Transforms[First].GetTranslation() - Transforms[Second].GetTranslation()).Length());
			Expected.emplace(First, Second);
		}
	}

	// The origins of these are far away from each other.
	QVERIFY((Distances[{ "axle", "pin hole" }] > 90.0f));
	QVERIFY((Distances[{ "axle", "axle hole" }] > 90.0f));
	QVERIFY((Distances[{ "axle from its end", "axle hole" }] > 80.0f));
	QVERIFY((Distances[{ "pin", "pin hole" }] >= 10.0f));
	QVERIFY((Distances[{ "bar", "clip" }] > 60.0f));

	const lcConnectionGraph Graph(Shapes);
	std::set<std::pair<uint32_t, uint32_t>> Found;

	Graph.ForEachConnection(100, [](uint32_t, uint32_t) { return true; }, [&Found](uint32_t First, uint32_t Second) { Found.emplace(std::min(First, Second), std::max(First, Second)); });
	QCOMPARE(Found.size(), Expected.size());
	QVERIFY(Found == Expected);

	for (uint32_t Node = 0; Node < Shapes.size(); Node++)
		for (uint32_t Neighbour : Graph.GetNeighbours(Node))
			QVERIFY(Expected.erase({ std::min(Node, Neighbour), std::max(Node, Neighbour) }) || Neighbour < Node);

	QVERIFY(Expected.empty());
}

// Text of a piece that is turned by any angle around the x or y axis.
static QByteArray lcCheckAngleLine(const char* Part, const lcVector3& Position, char Axis, float Degrees)
{
	const double Sin = sin(Degrees * LC_DTOR);
	const double Cos = cos(Degrees * LC_DTOR);
	const std::array<double, 12> Values = Axis == 'x' ?
		std::array<double, 12>{ Position.x, Position.y, Position.z, 1.0, 0.0, 0.0, 0.0, Cos, -Sin, 0.0, Sin, Cos } :
		std::array<double, 12>{ Position.x, Position.y, Position.z, Cos, 0.0, Sin, 0.0, 1.0, 0.0, -Sin, 0.0, Cos };
	QByteArray Line = "1 4 ";

	for (double Value : Values)
		Line += QByteArray::number(Value, 'f', 6) + ' ';

	return Line + Part + '\n';
}

void lcModelCheckTests::CheckModel_data()
{
	QTest::addColumn<QByteArray>("LDraw");
	QTest::addColumn<int>("Overlaps");
	QTest::addColumn<int>("Loose");
	QTest::addColumn<int>("NotChecked");
	QTest::addColumn<int>("NotCheckedStuds");
	QTest::addColumn<bool>("HoldChecked");

	const QByteArray Ground = lcCheckLine("3001.dat", 0, -24, 0);
	const QByteArray Hide = "0 !LEOCAD PIECE STEP_HIDE 2\n";

	QTest::newRow("empty") << QByteArray() << 0 << 0 << 0 << 0 << false;
	QTest::newRow("one brick") << Ground << 0 << 0 << 0 << 0 << true;
	QTest::newRow("bricks side by side") << Ground + lcCheckLine("3001.dat", 80, -24, 0) + lcCheckLine("3001.dat", 0, -24, 40) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("bricks that share a stud") << Ground + lcCheckLine("3001.dat", 60, -24, 0) << 1 << 0 << 0 << 0 << true;
	QTest::newRow("bricks in the same place") << Ground + Ground << 1 << 0 << 0 << 0 << true;
	QTest::newRow("small brick inside") << Ground + lcCheckLine("3005.dat", 10, -24, 10) << 1 << 0 << 0 << 0 << true;
	QTest::newRow("small error of the position") << Ground + lcCheckLine("3001.dat", 79.5, -24, 0) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("brick on brick") << Ground + lcCheckLine("3001.dat", 0, -48, 0) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("brick on corner stud, turned") << Ground + lcCheckLine("3001.dat", 40, -48, 40, 1) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("brick on brick, too low") << Ground + lcCheckLine("3001.dat", 0, -44, 0) << 1 << 1 << 0 << 0 << true;
	QTest::newRow("brick on brick, not on the studs") << Ground + lcCheckLine("3001.dat", 5, -48, 0) << 0 << 1 << 0 << 0 << true;
	QTest::newRow("brick on brick, too high") << Ground + lcCheckLine("3001.dat", 0, -52, 0) << 0 << 1 << 0 << 0 << true;
	QTest::newRow("tile on brick") << Ground + lcCheckLine("3068b.dat", 0, -32, 0) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("brick on tile") << Ground + lcCheckLine("3068b.dat", 0, -32, 0) + lcCheckLine("3001.dat", 0, -56, 0) << 0 << 1 << 0 << 0 << true;
	QTest::newRow("tile on tile") << lcCheckLine("3068b.dat", 0, -8, 0) + lcCheckLine("3068b.dat", 0, -16, 0) << 0 << 1 << 0 << 0 << true;
	QTest::newRow("floating brick") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3001.dat", 200, -48, 0) << 0 << 1 << 0 << 0 << true;
	QTest::newRow("floating group") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3001.dat", 0, -72, 0) + lcCheckLine("3001.dat", 200, -96, 0) + lcCheckLine("3001.dat", 200, -120, 0) << 0 << 2 << 0 << 0 << true;
	QTest::newRow("two buildings") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3001.dat", 200, -24, 0) << 0 << 0 << 0 << 0 << true;

	// The last brick hangs below the end of the bridge.
	QTest::newRow("bridge") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3001.dat", 60, -72, 0) + lcCheckLine("3001.dat", 120, -48, 0) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("bridge that is too short") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3001.dat", 60, -72, 0) + lcCheckLine("3001.dat", 140, -48, 0) << 0 << 1 << 0 << 0 << true;

	QTest::newRow("turned by 45 degrees") << Ground + lcCheckAngleLine("3005.dat", lcVector3(-30, -48, -10), 'y', 45) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("turned by 45 degrees next to a brick") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckAngleLine("3005.dat", lcVector3(0, -24, 34.5), 'y', 45) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("turned by 45 degrees in a brick") << Ground + lcCheckAngleLine("3005.dat", lcVector3(0, -24, 31), 'y', 45) << 1 << 0 << 0 << 0 << true;
	QTest::newRow("boxes meet but turned bricks don't") << Ground + lcCheckAngleLine("3005.dat", lcVector3(51, -24, 31), 'y', 45) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("on its side, next to a brick") << Ground + lcCheckAngleLine("3001.dat", lcVector3(0, -20, 44), 'x', -90) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("on its side, in a brick") << Ground + lcCheckAngleLine("3001.dat", lcVector3(0, -20, 36), 'x', -90) << 1 << 0 << 0 << 0 << true;

	// The slope is in the half with positive z, so there is space for a tile on it that is inside of its box.
	QTest::newRow("slope on brick") << Ground + lcCheckLine("3039.dat", 0, -48, 10) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("slopes side by side") << lcCheckLine("3039.dat", 0, -24, 0) + lcCheckLine("3039.dat", 40, -24, 0) + lcCheckLine("3039.dat", 0, -24, 40, 2) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("slopes in the same place") << lcCheckLine("3039.dat", 0, -24, 0) + lcCheckLine("3039.dat", 0, -24, 0) << 1 << 0 << 0 << 0 << true;
	QTest::newRow("slopes that share a stud") << lcCheckLine("3039.dat", 0, -24, 0) + lcCheckLine("3039.dat", 20, -24, 0) << 1 << 0 << 0 << 0 << true;
	QTest::newRow("brick in a slope") << lcCheckLine("3039.dat", 0, -24, 0) + lcCheckLine("3001.dat", 0, -24, 0) << 1 << 0 << 0 << 0 << true;

	// This plate has no data for its lower side.
	QTest::newRow("plate without data on brick") << Ground + lcCheckLine("3020.dat", 0, -32, 0) << 0 << 0 << 1 << 1 << true;
	QTest::newRow("brick on plate without data") << lcCheckLine("3020.dat", 0, -8, 0) + lcCheckLine("3001.dat", 0, -32, 0) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("brick held by plate without data") << Ground + lcCheckLine("3020.dat", 0, -32, 0) + lcCheckLine("3001.dat", 0, -56, 0) << 0 << 0 << 2 << 2 << true;
	QTest::newRow("plate without data next to brick") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3020.dat", 80, -40, 0) << 0 << 0 << 1 << 0 << true;
	QTest::newRow("floating plate without data") << Ground + lcCheckLine("3001.dat", 0, -48, 0) + lcCheckLine("3020.dat", 100, -40, 0) << 0 << 1 << 0 << 0 << true;
	QTest::newRow("only plates without data") << lcCheckLine("3020.dat", 0, -8, 0) + lcCheckLine("3020.dat", 0, -16, 0) + lcCheckLine("3020.dat", 0, -40, 0) << 0 << 1 << 1 << 1 << false;

	QTest::newRow("missing part") << Ground + lcCheckLine("missing.dat", 0, -24, 0) << 0 << 0 << 0 << 0 << true;
	QTest::newRow("removed later") << Ground + Hide + Ground << 0 << 0 << 0 << 0 << true;
}

void lcModelCheckTests::CheckModel()
{
	QFETCH(QByteArray, LDraw);
	QFETCH(int, Overlaps);
	QFETCH(int, Loose);
	QFETCH(int, NotChecked);
	QFETCH(int, NotCheckedStuds);
	QFETCH(bool, HoldChecked);

	// The result must not depend on the place or the rotation of the model.
	const QByteArray Places[] = { "0 0 0 1 0 0 0 1 0 0 0 1", "30000 -500 12345 0 0 1 0 1 0 -1 0 0", "-1000 0 300 0.8 0 0.6 0 1 0 -0.6 0 0.8" };

	for (const QByteArray& Place : Places)
	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n1 16 " + Place + " part.ldr\n0 FILE part.ldr\n" + LDraw));

		const lcMcpToolResult Result = Test.Call("check_model");
		QVERIFY2(Result.Ok, qPrintable(Result.Text));

		const QJsonObject Data = Result.Data.toObject();
		QVERIFY2(Data["overlap_count"].toInt() == Overlaps, qPrintable(Result.Text));
		QVERIFY2(Data["loose_count"].toInt() == Loose, qPrintable(Result.Text));
		QVERIFY2(Data["hold_not_checked"].toInt() == NotChecked, qPrintable(Result.Text));
		QVERIFY2(Data["hold_not_checked_with_stud"].toInt() == NotCheckedStuds, qPrintable(Result.Text));
		QVERIFY2(Data["hold_checked"].toBool() == HoldChecked, qPrintable(Result.Text));
		QCOMPARE(Data["held"].toInt() + Loose + NotChecked, Data["parts"].toInt());
		QCOMPARE(Data["not_checked"].toInt(), LDraw.contains("missing.dat") ? 1 : 0);
		QCOMPARE(Data["overlaps"].toArray().size(), Overlaps);
	}
}

// A wall of bricks where each layer is half a brick from the one below.
static QByteArray lcCheckWall(int Columns, int Rows)
{
	QByteArray LDraw;

	for (int Row = 0; Row < Rows; Row++)
		for (int Column = 0; Column < Columns; Column++)
			LDraw += lcCheckLine("3001.dat", Column * 80 + Row % 2 * 40, -24 * (Row + 1), 0);

	return LDraw;
}

void lcModelCheckTests::CheckModelSubmodels()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcCheckLine("3001.dat", 1000, -24, 0) +
		lcCheckLine("house.ldr", 0, 0, 0) + lcCheckLine("house.ldr", 0, -96, 0) + lcCheckLine("house.ldr", 0, -192, 2000, 1) +
		"0 FILE house.ldr\n" + lcCheckLine("wall.ldr", 0, 0, 0) + lcCheckLine("wall.ldr", 0, 0, 40) + lcCheckLine("3005.dat", 330, -24, 30) +
		"0 FILE wall.ldr\n" + lcCheckWall(4, 4)));

	// The second house is on the studs of the first one. The third one floats, and only the ground holds the small brick in the first one.
	// The walls of a house stand next to each other.
	QJsonObject Data = Test.Call("check_model").Data.toObject();
	QCOMPARE(Data["parts"].toInt(), 1 + 3 * 33);
	QCOMPARE(Data["overlap_count"].toInt(), 0);
	QCOMPARE(Data["loose_count"].toInt(), 33 + 1);
	QCOMPARE(Data["loose_group_count"].toInt(), 4);

	const QJsonObject Loose = Data["loose_groups"].toArray()[0].toObject();
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Test.GetModel()->GetPieces();
	const lcModel* House = Pieces[1]->mPieceData->GetModel();
	QCOMPARE(Loose["parts"].toInt(), 1);
	QCOMPARE(Loose["floats"].toBool(), false);
	QCOMPARE(Loose["first_part"].toObject()["part"].toString(), QString("3005.dat"));
	QCOMPARE(Loose["first_part"].toObject()["model"].toString(), QString("house.ldr"));
	QCOMPARE(Loose["first_part"].toObject()["id"].toInt(), static_cast<int>(House->GetPieces()[2]->GetId()));
	QCOMPARE(Loose["first_part"].toObject()["position"].toArray(), (QJsonArray{ 330, -120, 30 }));
	QCOMPARE(Loose["first_part"].toObject()["path"].toArray(), (QJsonArray{ QJsonObject{ { "id", static_cast<int>(Pieces[2]->GetId()) }, { "model", "main.ldr" } } }));

	// Only one model.
	Data = Test.Call("check_model", { { "model", "wall.ldr" } }).Data.toObject();
	QCOMPARE(Data["parts"].toInt(), 16);
	QCOMPARE(Data["held"].toInt(), 16);

}

void lcModelCheckTests::CheckModelPath()
{
	// An error in a submodel is found in all of its places, with the path to it.
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcCheckLine("house.ldr", 0, 0, 0) + "0 FILE house.ldr\n" + lcCheckLine("wall.ldr", 0, 0, 0) + lcCheckLine("wall.ldr", 0, 0, 40) +
		"0 FILE wall.ldr\n" + lcCheckWall(2, 2) + lcCheckLine("3001.dat", 10, -24, 0)));

	const QJsonObject Data = Test.Call("check_model").Data.toObject();
	QCOMPARE(Data["overlap_count"].toInt(), 4);

	const QJsonObject Part = Data["overlaps"].toArray()[3].toArray()[1].toObject();
	QCOMPARE(Part["model"].toString(), QString("wall.ldr"));
	QCOMPARE(Part["path"].toArray().size(), 2);
	QCOMPARE(Part["path"].toArray()[0].toObject()["model"].toString(), QString("main.ldr"));
	QCOMPARE(Part["path"].toArray()[1].toObject()["model"].toString(), QString("house.ldr"));
}

void lcModelCheckTests::CheckModelBrokenCopy()
{
	const QByteArray Good = lcCheckWall(6, 6);
	QList<QByteArray> Lines = Good.trimmed().split('\n');
	const auto Check = [](const QByteArray& LDraw)
	{
		lcMcpTestWindow Test;
		const QJsonObject Data = Test.Load("0 FILE main.ldr\n" + LDraw) ? Test.Call("check_model").Data.toObject() : QJsonObject();

		return std::make_tuple(Data["overlap_count"].toInt(-1), Data["loose_count"].toInt(-1), Data["loose_group_count"].toInt(-1));
	};

	QCOMPARE(Check(Good), std::make_tuple(0, 0, 0));

	// Move a brick by one stud, twice add one that is already there, and move one away from the wall.
	QList<QByteArray> Broken = Lines;
	Broken[14] = lcCheckLine("3001.dat", 2 * 80 + 20, -24 * 3, 0).trimmed();
	QCOMPARE(Check(Broken.join('\n') + '\n'), std::make_tuple(1, 0, 0));

	Broken = Lines;
	Broken += Lines[20];
	Broken += Lines[20];
	QCOMPARE(Check(Broken.join('\n') + '\n'), std::make_tuple(3, 0, 0));

	Broken = Lines;
	Broken[35] = lcCheckLine("3001.dat", 5 * 80 + 40, -24 * 7, 0).trimmed();
	QCOMPARE(Check(Broken.join('\n') + '\n'), std::make_tuple(0, 1, 1));

	// Without the third row, the upper half of the wall is loose.
	Broken = Lines.mid(0, 12) + Lines.mid(18);
	QCOMPARE(Check(Broken.join('\n') + '\n'), std::make_tuple(0, 18, 1));
}

void lcModelCheckTests::CheckModelInlinePart()
{
	const QByteArray Part = "0 FILE drawn.dat\n0 Drawn\n0 BFC CERTIFY CCW\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\n"
		"4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n4 16 -10 24 10 10 24 10 10 24 -10 -10 24 -10\n4 16 -10 0 -10 -10 24 -10 10 24 -10 10 0 -10\n"
		"4 16 10 0 10 10 24 10 -10 24 10 -10 0 10\n4 16 -10 0 10 -10 24 10 -10 24 -10 -10 0 -10\n4 16 10 0 -10 10 24 -10 10 24 10 10 0 10\n";
	const auto Check = [&Part](const QByteArray& LDraw)
	{
		lcMcpTestWindow Test;
		const QJsonObject Data = Test.Load("0 FILE main.ldr\n" + LDraw + Part) ? Test.Call("check_model").Data.toObject() : QJsonObject();

		return std::make_tuple(Data["overlap_count"].toInt(-1), Data["held"].toInt(-1), Data["hold_not_checked_with_stud"].toInt(-1), Data["loose_count"].toInt(-1));
	};

	// The stud isn't a part of the body, but nothing says what is on the lower side.
	QCOMPARE(Check(lcCheckLine("3001.dat", 0, -24, 0) + lcCheckLine("drawn.dat", 10, -48, 10) + lcCheckLine("3005.dat", 10, -72, 10)), std::make_tuple(0, 1, 2, 0));
	QCOMPARE(Check(lcCheckLine("3001.dat", 0, -24, 0) + lcCheckLine("drawn.dat", 10, -24, 10)), std::make_tuple(1, 2, 0, 0));
	QCOMPARE(Check(lcCheckLine("3001.dat", 0, -24, 0) + lcCheckLine("drawn.dat", 10, -60, 10)), std::make_tuple(0, 1, 0, 1));
}

void lcModelCheckTests::CheckModelResults()
{
	QByteArray LDraw = "0 FILE main.ldr\n" + lcCheckWall(4, 1);

	for (int Index = 0; Index < 30; Index++)
		LDraw += lcCheckLine("3001.dat", 200 * Index, -500, 0) + lcCheckLine("3001.dat", 200 * Index + 20, -500, 0);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(LDraw + "0 FILE other.ldr\n"));

	// The counts are complete, the lists are not.
	QJsonObject Data = Test.Call("check_model").Data.toObject();
	QCOMPARE(Data["overlap_count"].toInt(), 30);
	QCOMPARE(Data["overlaps"].toArray().size(), 20);
	QCOMPARE(Data["loose_count"].toInt(), 60);
	QCOMPARE(Data["loose_groups"].toArray().size(), 20);
	QCOMPARE(Data["loose_groups"].toArray()[0].toObject()["floats"].toBool(), false);

	QCOMPARE(Data["ground"].toDouble(), 0.0);
	QCOMPARE(Data["loose_groups"].toArray()[0].toObject()["bottom"].toDouble(), -476.0);

	// Everything stands on this level, or is below it.
	QCOMPARE(Test.Call("check_model", { { "ground", -476 } }).Data.toObject()["loose_count"].toInt(), 0);
	QCOMPARE(Test.Call("check_model", { { "ground", 100 } }).Data.toObject()["loose_count"].toInt(), 64);

	Data = Test.Call("check_model", { { "limit", 0 } }).Data.toObject();
	QCOMPARE(Data["overlap_count"].toInt(), 30);
	QCOMPARE(Data["overlaps"].toArray().size(), 0);

	Data = Test.Call("check_model", { { "limit", 1000 } }).Data.toObject();
	QCOMPARE(Data["overlaps"].toArray().size(), 30);
	QCOMPARE(Data["loose_groups"].toArray().size(), 60);

	QCOMPARE(Test.Call("check_model", { { "model", "other.ldr" } }).Data.toObject()["parts"].toInt(), 0);
	MCP_ERROR(Test.Call("check_model", { { "model", "nothing.ldr" } }), "nothing.ldr");
	MCP_ERROR(Test.Call("check_model", { { "limit", -1 } }), "limit");
	QVERIFY(!lcGetActiveProject()->IsModified());
}

void lcModelCheckTests::CheckModelPartLimit()
{
	// Each model has the one before it ten times, and the ones with many parts have them in the first model.
	const QByteArray Copies = lcCheckLine("wall.ldr", 0, 0, 0).repeated(100);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 FILE many.ldr\n" + lcCheckLine("floor.ldr", 0, 0, 0).repeated(1000) + "0 FILE floor.ldr\n" + Copies + "0 FILE wall.ldr\n" + lcCheckLine("3024.dat", 0, 0, 0).repeated(1000)));

	for (int Level = 0; Level < 3; Level++)
	{
		const QByteArray Part = Level ? "e" + QByteArray::number(Level - 1) + ".ldr" : QByteArray("3024.dat");
		QByteArray LDraw;

		for (int Index = 0; Index < 10; Index++)
			LDraw += lcCheckLine(Part.constData(), 0, -8 * Index * pow(10, Level), 0);

		MCP_VERIFY(Test.Call("put_model", { { "name", QString("e%1.ldr").arg(Level) }, { "ldraw", QString::fromLatin1(LDraw) } }));
	}

	MCP_ERROR(Test.Call("check_model", { { "model", "many.ldr" } }), "many.ldr has 100000000 parts with the ones in its submodels, and check_model can only look at 15000000 at a time");
	QCOMPARE(Test.Call("check_model", { { "model", "e2.ldr" } }).Data.toObject()["held"].toInt(), 1000);
}

void lcModelCheckTests::CheckModelCrowded()
{
	// 20000 bricks in one place, and a wall next to it with a brick that is there twice.
	const QByteArray Lines = lcCheckLine("3001.dat", 0, -24, 0).repeated(100);
	const QByteArray Copies = lcCheckLine("bricks.ldr", 0, 0, 0).repeated(200);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + Copies + lcCheckLine("wall.ldr", 1000, 0, 0) + "0 FILE bricks.ldr\n" + Lines + "0 FILE wall.ldr\n" + lcCheckWall(3, 3) + lcCheckLine("3001.dat", 0, -24, 0)));

	QElapsedTimer Timer;
	Timer.start();

	const lcMcpToolResult Result = Test.Call("check_model");
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["parts"].toInt(), 20010);
	QCOMPARE(Data["complete"], QJsonValue(false));
	QCOMPARE(Data["crowded_part"].toObject()["model"].toString(), QString("bricks.ldr"));
	QCOMPARE(Data["loose_count"].toInt(), 0);
	QVERIFY(Data["overlap_count"].toInt() > 1000000);
	QVERIFY2(Result.Text.contains("too many parts in one place"), qPrintable(Result.Text));

	// The counts can't be trusted without this, so it comes first, and only once.
	QVERIFY2(Result.Text.startsWith("Warning: the check is not complete"), qPrintable(Result.Text));
	QCOMPARE(Result.Text.count("the check is not complete"), 1);
	QVERIFY(Data["warnings"].toArray().first().toString().startsWith("the check is not complete"));

	// Looking at all pairs would take minutes.
	QVERIFY2(Timer.elapsed() < 30000, qPrintable(QString::number(Timer.elapsed())));

	// Everything is counted if there are only some of them.
	const QJsonObject Few = Test.Call("check_model", { { "model", "bricks.ldr" } }).Data.toObject();
	QCOMPARE(Few["overlap_count"].toInt(), 100 * 99 / 2);
	QCOMPARE(Few["complete"], QJsonValue(true));
}

void lcModelCheckTests::CheckModelTimeLimit()
{
	struct lcFastCommands : public lcMcpCommands
	{
		explicit lcFastCommands(qint64 MaxTime)
		{
			mMaxCheckTime = MaxTime;
		}
	};

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcCheckWall(50, 50) + lcCheckWall(50, 50)));

	const lcMcpToolResult Result = lcFastCommands(-1).CallTool("check_model", QJsonObject());
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QVERIFY2(Result.Text.contains("the check is not complete, it was stopped after"), qPrintable(Result.Text));
	QVERIFY(!Result.Text.contains("Loose parts"));

	const QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["complete"], QJsonValue(false));
	QCOMPARE(Data["hold_checked"], QJsonValue(false));
	QCOMPARE(Data["held"].toInt() + Data["loose_count"].toInt() + Data["hold_not_checked"].toInt(), 0);

	const QJsonObject Complete = lcFastCommands(100000).CallTool("check_model", QJsonObject()).Data.toObject();
	QCOMPARE(Complete["complete"], QJsonValue(true));
	QVERIFY(Complete["overlap_count"].toInt() >= 2500);
}

void lcModelCheckTests::CheckModelConnectionLibrary()
{
	// The built-in parts have no connection library.
	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n" + lcCheckLine("3001.dat", 0, -24, 0)));
		QVERIFY(!Test.Test.Library->HasConnectionLibrary());

		lcMcpToolResult Result = Test.Call("check_model");
		QCOMPARE(Result.Data.toObject()["connection_library"], QJsonValue(false));
		QCOMPARE(Result.Data.toObject()["warnings"].toArray().size(), 0);

		// It only matters if something isn't known to be held.
		MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "add" }, { "part", "3020.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, -32, 0 } } } }));
		Result = Test.Call("check_model");
		QCOMPARE(Result.Data.toObject()["hold_not_checked"].toInt(), 1);
		QVERIFY2(Result.Text.contains("the connection library (shadow.bin) isn't installed"), qPrintable(Result.Text));
	}

	const QByteArray Part = "0 Brick\n3 16 0 0 0 1 0 0 0 1 0\n";

	for (bool Installed : { false, true })
	{
		lcTestLibrary Test;
		const std::map<QByteArray, QByteArray> Connections = { { "parts/3001.dat", "0 !LDCAD SNAP_CYL [secs=R 6 4]\n" } };

		QVERIFY(Test.Load({ { "parts/3001.dat", Part } }, Installed ? Connections : std::map<QByteArray, QByteArray>()));
		QCOMPARE(Test.Library->HasConnectionLibrary(), Installed);
	}
}
