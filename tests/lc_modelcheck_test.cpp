#include "lc_global.h"
#include "lc_modelcheck_test.h"
#include "lc_mcptestproject.h"
#include "lc_boxgrid.h"
#include "lc_piecedata.h"
#include "lc_placement.h"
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
					if (lcPlacementSolver::AreConnectionsMated(FirstConnection, FirstTransform, SecondConnection, SecondTransform))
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
	lcModel* Model = gApplication->mProject->GetActiveModel();
	QVERIFY(Model->EnsureAssetsReady());

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	std::vector<lcCheckShapes> Shapes;

	for (const std::unique_ptr<lcPiece>& Piece : Pieces)
	{
		lcCheckShapes PieceShapes;

		if (Piece->mPieceData->IsModel())
			for (const std::unique_ptr<lcPiece>& Child : Piece->mPieceData->GetModel()->GetPieces())
				PieceShapes.emplace_back(&Child->mPieceData->GetConnections(), lcMul(Child->GetWorldMatrix(1), Piece->GetWorldMatrix(1)));
		else
			PieceShapes.emplace_back(&Piece->mPieceData->GetConnections(), Piece->GetWorldMatrix(1));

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

	lcModel* Model = gApplication->mProject->GetActiveModel();
	QVERIFY(Model->EnsureAssetsReady());
	QCOMPARE(Model->GetPieces().size(), size_t(6));

	Model->SetCurrentStep(3);
	QCOMPARE(lcCheckSelect(Model, 0, lcSelectionMode::Connected), (std::vector<size_t>{ 0, 1, 2, 3, 4 }));
	QCOMPARE(lcCheckSelect(Model, 1, lcSelectionMode::Adjacent), (std::vector<size_t>{ 0, 1, 2 }));

	// A submodel without parts isn't connected to anything.
	QCOMPARE(lcCheckSelect(Model, 5, lcSelectionMode::Connected), (std::vector<size_t>{ 5 }));

	Model->SetCurrentStep(2);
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
