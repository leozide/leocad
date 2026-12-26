#include "lc_global.h"
#include "lc_connectionplacement_test.h"
#include "lc_mainwindow.h"
#include "lc_mcptestproject.h"
#include "lc_modelhistory.h"
#include "lc_piecedata.h"
#include "lc_placement.h"
#include "lc_testlibrary.h"
#include "lc_view.h"
#include "camera.h"
#include "piece.h"

// Returns the lines of a box with a corner at the first point.
static QByteArray lcMakePlacementBox(int MinX, int MinY, int MinZ, int MaxX, int MaxY, int MaxZ)
{
	const int Points[2][3] = { { MinX, MinY, MinZ }, { MaxX, MaxY, MaxZ } };
	const int Faces[6][4] = { { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 } };
	QByteArray Lines;

	for (const int (&Face)[4] : Faces)
	{
		Lines += "4 16";

		for (int Corner : Face)
			for (int Axis = 0; Axis < 3; Axis++)
				Lines += ' ' + QByteArray::number(Points[(Corner >> Axis) & 1][Axis]);

		Lines += '\n';
	}

	return Lines;
}

// The connections are the ones of real parts, the shapes are simple. The check for overlaps only recognizes studs that are not larger than a round one.
static void lcMakePlacementLibrary(std::map<QByteArray, QByteArray>& Files, std::map<QByteArray, QByteArray>& Connections, int StudSize)
{
	const auto AddPart = [&Files, &Connections](const QByteArray& Name, const QByteArray& Description, const QByteArray& Geometry, const QByteArray& PartConnections)
	{
		Files["parts/" + Name] = "0 " + Description + "\n0 BFC CERTIFY CCW\n" + Geometry;
		Connections["parts/" + Name] = PartConnections;
	};

	QByteArray BrickStuds, PlateStuds;

	for (int x : { -10, 10 })
	{
		PlateStuds += lcMakePlacementBox(x - StudSize, -4, -StudSize, x + StudSize, 0, StudSize);

		for (int z : { -10, 10 })
			BrickStuds += lcMakePlacementBox(x - StudSize, -4, z - StudSize, x + StudSize, 0, z + StudSize);
	}

	const QByteArray PlateShape = lcMakePlacementBox(-20, 0, -10, 20, 8, 10) + PlateStuds;
	const QByteArray PlateConnections = "0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4] [grid=C 2 1 20 0]\n"
		"0 !LDCAD SNAP_CYL [gender=F] [caps=one] [secs=S 6 4] [pos=0 8 0] [grid=C 2 1 20 0]\n";

	AddPart("brick.dat", "Brick 2 x 2", lcMakePlacementBox(-20, 0, -20, 20, 24, 20) + BrickStuds, "0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4] [grid=C 2 C 2 20 20]\n"
		"0 !LDCAD SNAP_CYL [gender=F] [caps=one] [secs=S 6 4] [pos=0 24 0] [grid=C 2 C 2 20 20]\n");
	AddPart("plate.dat", "Plate 1 x 2", PlateShape, PlateConnections);

	// The hole goes through the brick from one side to the other one.
	AddPart("beam.dat", "Technic Brick 1 x 2 with Hole", lcMakePlacementBox(-20, 0, -10, -8, 24, 10) + lcMakePlacementBox(8, 0, -10, 20, 24, 10) +
		lcMakePlacementBox(-8, 0, -10, 8, 2, 10) + lcMakePlacementBox(-8, 18, -10, 8, 24, 10) + PlateStuds,
		"0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4] [grid=C 2 1 20 0]\n0 !LDCAD SNAP_CYL [gender=F] [caps=one] [secs=S 6 4] [pos=0 24 0] [grid=C 2 1 20 0]\n"
		"0 !LDCAD SNAP_CYL [gender=F] [caps=none] [secs=R 8 2   R 6 16   R 8 2] [center=true] [slide=true] [pos=0 10 0] [ori=1 0 0 0 0 1 0 -1 0]\n");
	AddPart("pin.dat", "Technic Pin", lcMakePlacementBox(-20, -4, -4, 20, 4, 4),
		"0 !LDCAD SNAP_CYL [gender=M] [caps=none] [secs=L_ 6.25 2   R 6 16   R 8 4   R 6 16   _L 6.25 2] [center=true] [slide=true] [ori=0 -1 0 1 0 0 0 0 1]\n");
	AddPart("axle.dat", "Technic Axle 4", lcMakePlacementBox(-40, -3, -3, 40, 3, 3),
		"0 !LDCAD SNAP_CYL [gender=M] [caps=none] [secs=A 6 80] [center=true] [slide=true] [ori=0 -1 0 1 0 0 0 0 1]\n");
	AddPart("gear.dat", "Technic Gear", lcMakePlacementBox(-20, -20, -10, 20, -6, 10) + lcMakePlacementBox(-20, 6, -10, 20, 20, 10) +
		lcMakePlacementBox(-20, -6, -10, -6, 6, 10) + lcMakePlacementBox(6, -6, -10, 20, 6, 10),
		"0 !LDCAD SNAP_CYL [gender=F] [caps=none] [secs=A 6 20] [center=true] [slide=true] [ori=1 0 0 0 0 1 0 -1 0]\n");

	AddPart("handle.dat", "Plate 1 x 2 with Handle", PlateShape + lcMakePlacementBox(-14, -1, -23, 14, 5, -17),
		PlateConnections + "0 !LDCAD SNAP_CYL [gender=M] [caps=two] [secs=R 4 28] [center=true] [slide=true] [pos=0 2 -20] [ori=0 1 0 -1 0 0 0 0 1]\n");
	AddPart("clip.dat", "Plate 1 x 2 with Clip", PlateShape + lcMakePlacementBox(-4, 0, -26, 4, 1, -10),
		PlateConnections + "0 !LDCAD SNAP_CLP [radius=4] [length=8] [center=true] [slide=true] [pos=0 4 -20] [ori=0 1 0 -1 0 0 0 0 1]\n");
	AddPart("finger1.dat", "Hinge Plate 1 x 2 with Single Finger", PlateShape + lcMakePlacementBox(20, 0, -4, 35, 8, 4),
		PlateConnections + "0 !LDCAD SNAP_FGR [group=lckHng] [genderOfs=M] [seq=8] [center=true] [pos=30 4 0] [ori=1 0 0 0 0 1 0 -1 0]\n");
	AddPart("finger2.dat", "Hinge Plate 1 x 2 with Dual Finger", PlateShape + lcMakePlacementBox(20, 0, -8, 35, 8, -4) + lcMakePlacementBox(20, 0, 4, 35, 8, 8),
		PlateConnections + "0 !LDCAD SNAP_FGR [group=lckHng] [genderOfs=M] [seq=4 8 4] [center=true] [pos=30 4 0] [ori=1 0 0 0 0 1 0 -1 0]\n");
	AddPart("ball.dat", "Plate 1 x 2 with Ball", PlateShape + lcMakePlacementBox(24, -1, -5, 36, 9, 5),
		PlateConnections + "0 !LDCAD SNAP_GEN [gender=M] [bounding=sph 8] [placement=free] [pos=30 4 0]\n");
	AddPart("socket.dat", "Plate 1 x 2 with Socket", PlateShape + lcMakePlacementBox(22, -4, -8, 26, 12, 8),
		PlateConnections + "0 !LDCAD SNAP_GEN [gender=F] [bounding=sph 8] [placement=free] [pos=30 4 0]\n");
}

static const char* lcGetPlacementKind(const lcConnection& Connection)
{
	if (const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape))
	{
		if (Cylinder->StudType != lcStudType::None)
			return Cylinder->StudType == lcStudType::Male ? "stud" : "receiver";

		return Cylinder->Gender == lcConnectionGender::Male ? "shaft" : "hole";
	}

	if (std::holds_alternative<lcClipConnection>(Connection.Shape))
		return "clip";

	return std::holds_alternative<lcFingersConnection>(Connection.Shape) ? "fingers" : "ball";
}

// Lists the connections between two parts and how many there are.
static QString lcGetPlacementMates(const lcPieceData* Target, const lcMatrix44& TargetTransform, const lcPieceData* Moving, const lcMatrix44& MovingTransform)
{
	std::map<QString, int> Counts;

	for (const lcConnection& First : Target->GetConnections())
		for (const lcConnection& Second : Moving->GetConnections())
			if (lcConnectionSeating::AreMated(First, TargetTransform, Second, MovingTransform))
				Counts[QString("%1-%2").arg(lcGetPlacementKind(First), lcGetPlacementKind(Second))]++;

	QStringList Mates;

	for (const auto& [Name, Count] : Counts)
		Mates.append(QString("%1 %2").arg(Name, QString::number(Count)));

	return Mates.isEmpty() ? QString("none") : Mates.join(", ");
}

// The position and the first two axes, rounded so that it's the same everywhere.
static QString lcGetPlacementText(const lcMatrix44& Transform)
{
	QStringList Numbers;

	for (int Row : { 3, 0, 1 })
		for (int Column = 0; Column < 3; Column++)
			Numbers.append(QString::number(roundf(Transform[Row][Column] * 100.0f) / 100.0f + 0.0f));

	return Numbers.join(' ');
}

// The window must be destroyed before the parts.
struct lcPlacementTestParts
{
	lcTestLibrary Parts;
};

struct lcPlacementTestWindow : lcPlacementTestParts, lcMcpTestWindow
{
	bool LoadParts(const QByteArray& LDraw, int StudSize)
	{
		std::map<QByteArray, QByteArray> Files, Connections;

		lcMakePlacementLibrary(Files, Connections, StudSize);

		return Parts.Load(Files, Connections) && LoadLibrary(Parts.Directory.path(), LDraw);
	}

	bool LoadLibrary(const QString& Path, const QByteArray& LDraw)
	{
		if (!Test.Library->Load(Path, false, false) || !Load(LDraw))
			return false;

		View = Window->GetActiveView();
		View->SetSize(1200, 900);
		Camera.SetProjection(lcCameraProjection::Orthographic);
		View->SetCamera(&Camera, true);

		return static_cast<bool>(GetModel()->EnsureAssetsReady());
	}

	// Replaces all pieces, without a new window.
	bool SetPieces(const QByteArray& LDraw)
	{
		lcModel* const Model = GetModel();
		QBuffer Buffer;

		if (!Model->GetPieces().empty())
		{
			Model->SelectAllPiecesAction();
			Model->DeleteSelectedObjects();
		}

		Buffer.setData(LDraw);

		if (!Buffer.open(QIODevice::ReadOnly))
			return false;

		Model->LoadLDraw(Buffer, gApplication->mProject);

		return static_cast<bool>(Model->EnsureAssetsReady());
	}

	lcPieceDataRef GetPart(const QByteArray& Name) const
	{
		lcPieceDataRef Part = lcGetPiecesLibrary()->AcquirePieceData(Name.constData(), nullptr, lcAcquirePieceDataFlag::None);

		if (Part)
			lcGetPiecesLibrary()->WaitForPieceData(Part);

		return Part;
	}

	// Looks at a point from one of eight directions.
	void LookAt(const lcVector3& Target, int Direction)
	{
		const float Angle = LC_PI * (0.25f * Direction + 0.1f);

		Camera.SetViewpoint(Target + lcVector3(cosf(Angle) * 300.0f, sinf(Angle) * 300.0f, Direction % 2 ? 180.0f : -120.0f), Target, lcVector3(0.0f, 0.0f, 1.0f));
		View->SetCamera(&Camera, true);
	}

	void PointAt(const lcVector3& Position, int OffsetX = 0, int OffsetY = 0)
	{
		const lcVector3 Screen = View->ProjectPoint(Position);

		View->SetMousePosition(qRound(Screen.x) + OffsetX, qRound(Screen.y) + OffsetY);
	}

	// Moves the mouse with a new part over all connections of the first piece that fit, and adds a line for each place.
	void AddInsertPlaces(const lcPieceDataRef& Moving, int GridSize, QStringList& Lines)
	{
		const lcPiece* const Target = GetModel()->GetPieces().front().get();
		const lcConnections& Connections = Target->mPieceData->GetConnections();

		for (size_t ConnectionIndex = 0; ConnectionIndex < Connections.size(); ConnectionIndex++)
		{
			const lcConnection& Connection = Connections[ConnectionIndex];

			if (std::none_of(Moving->GetConnections().begin(), Moving->GetConnections().end(), [&Connection](const lcConnection& Other) { return Other.IsCompatibleWith(Connection); }))
				continue;

			const lcVector3 Position = lcMul31(Connection.Frame.GetTranslation(), Target->mModelWorld);

			for (int Direction = 0; Direction < 8; Direction++)
			{
				LookAt(Position, Direction);

				for (int OffsetX = -GridSize; OffsetX <= GridSize; OffsetX++)
				{
					for (int OffsetY = -GridSize; OffsetY <= GridSize; OffsetY++)
					{
						PointAt(Position, OffsetX * 15, OffsetY * 15);
						View->EndDrag(false);
						Window->SetInsertPieceData(Moving.Get());
						Window->SetTool(lcTool::Insert);
						View->UpdatePiecePreview();

						const std::vector<lcPreviewInsertPieceInfo>& Preview = GetModel()->GetPreviewInsertPieceInfo();
						const QString Name = QString("%1 %2 %3 %4 %5").arg(QString::number(ConnectionIndex), lcGetPlacementKind(Connection), QString::number(Direction), QString::number(OffsetX), QString::number(OffsetY));
						const QString Place = Preview.empty() ? QString("no preview\t") : lcGetPlacementMates(Target->mPieceData.Get(), Target->mModelWorld, Moving.Get(), Preview.back().Transform) + '\t' + lcGetPlacementText(Preview.back().Transform);

						Lines.append(Name + '\t' + Place);
					}
				}
			}
		}

		View->EndDrag(false);
		GetModel()->SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>());
	}

	// Drags a second piece to the connections of the first one, except to studs, and adds a line for each time.
	bool AddDragPlaces(const QByteArray& TargetName, const QByteArray& MovingName, QStringList& Lines)
	{
		const lcPieceDataRef TargetPart = GetPart(TargetName), MovingPart = GetPart(MovingName);

		for (const lcConnection& First : TargetPart->GetConnections())
		{
			for (const lcConnection& Second : MovingPart->GetConnections())
			{
				if (First.GetStudType() != lcStudType::None || !Second.IsCompatibleWith(First))
					continue;

				for (int Direction = 0; Direction < 8; Direction++)
				{
					if (!SetPieces("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + TargetName + "\n1 1 200 0 0 " + (Direction & 4 ? "0 0 1 0 1 0 -1 0 0 " : "1 0 0 0 1 0 0 0 1 ") + MovingName + '\n'))
						return false;

					const lcPiece* const Target = GetModel()->GetPieces()[0].get();
					lcPiece* const Moving = GetModel()->GetPieces()[1].get();
					const lcVector3 To = First.Frame.GetTranslation();
					const lcVector3 From = lcMul31(Second.Frame.GetTranslation(), Moving->mModelWorld);
					const float Angle = LC_PI * (Direction & 1 ? 0.5f : 1.5f) + (Direction & 2 ? 0.2f : -0.2f);

					Camera.SetViewpoint(To + lcVector3(cosf(Angle) * 500.0f, sinf(Angle) * 500.0f, 60.0f), To, lcVector3(0.0f, 0.0f, 1.0f));
					View->SetCamera(&Camera, true);
					View->EndDrag(false);
					PointAt(From);

					const QString Name = QString("%1-%2 %3").arg(lcGetPlacementKind(First), lcGetPlacementKind(Second), QString::number(Direction));

					if (View->FindObjectUnderPointer(true, false).Object != Moving)
					{
						Lines.append(Name + "\thidden\t");
						continue;
					}

					GetModel()->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
					Window->SetTool(lcTool::Select);
					View->OnMouseMove();
					View->OnLeftButtonDown();
					PointAt(From + (To - From) * 0.5f);
					View->OnMouseMove();
					PointAt(To);
					View->OnMouseMove();
					Lines.append(Name + '\t' + lcGetPlacementMates(Target->mPieceData.Get(), Target->mModelWorld, Moving->mPieceData.Get(), Moving->mModelWorld) + '\t' + lcGetPlacementText(Moving->mModelWorld));
					View->StopTracking(false);
				}
			}
		}

		return true;
	}

	lcView* View = nullptr;
	lcCamera Camera = lcCamera(true);
};

// Counts the results of the lines, without the places.
static QString lcCountPlaces(const QStringList& Lines)
{
	std::map<QString, int> Counts;
	QStringList Results;

	for (const QString& Line : Lines)
		Counts[Line.section('\t', 1, 1)]++;

	for (const auto& [Name, Count] : Counts)
		Results.append(QString("%1: %2").arg(Name, QString::number(Count)));

	return Results.join("; ");
}

// These are not requirements, but show if a change of the placement code has other results than before.
void lcConnectionPlacementTests::PlacementSnap_data()
{
	QTest::addColumn<QByteArray>("Target");
	QTest::addColumn<QByteArray>("Moving");
	QTest::addColumn<bool>("Turned");
	QTest::addColumn<QString>("Expected");

	struct lcSnapTest
	{
		const char* Target;
		const char* Moving;
		bool Turned;
		const char* Expected;
	};

	const lcSnapTest Tests[] =
	{
		{ "brick", "plate", false, "stud-receiver 2 @ 0 -10 8 1 0 0 0 1 0\nreceiver-stud 2 @ 0 -10 -24 1 0 0 0 1 0" },
		{ "brick", "plate", true, "-\n-" },
		{ "plate", "brick", false, "stud-receiver 2 @ 0 10 24 1 0 0 0 1 0\nreceiver-stud 2 @ 0 10 -8 1 0 0 0 1 0" },
		{ "plate", "brick", true, "-\n-" },
		{ "beam", "pin", false, "receiver-shaft 1 @ -10 0 -40 0 0 1 0 1 0\nhole-shaft 1 @ 0 10 -10 0 1 0 0 0 -1" },
		{ "beam", "pin", true, "receiver-shaft 1 @ -10 0 -40 0 0 1 0 1 0\nhole-shaft 1 @ 0 10 -10 0 1 0 0 0 -1" },
		{ "pin", "beam", false, "shaft-receiver 1 @ 40 0 -10 0 0 -1 0 1 0\nshaft-hole 1 @ -10 -10 0 0 0 -1 1 0 0" },
		{ "pin", "beam", true, "shaft-receiver 1 @ 40 3.43 -9.39 0 0.34 -0.94 0 0.94 0.34\nshaft-hole 1 @ -10 -9.39 -3.43 0 0.34 -0.94 1 0 0" },
		{ "beam", "axle", false, "hole-shaft 1 @ 0 1.5 -10 0 1 0 0 0 -1" },
		{ "beam", "axle", true, "hole-shaft 1 @ 0 1.75 -10 0 1 0 0 0 -1" },
		{ "gear", "axle", false, "hole-shaft 1 @ 0 1.5 0 0 1 0 0 0 -1" },
		{ "gear", "axle", true, "hole-shaft 1 @ 0 1.75 0 0 1 0 0 0 -1" },
		{ "axle", "gear", false, "shaft-hole 1 @ 2 0 0 0 0 -1 1 0 0" },
		{ "axle", "gear", true, "shaft-hole 1 @ 2 0 0 0 0 -1 1 0 0" },
		{ "handle", "clip", false, "shaft-clip 1 @ 2 0 2 1 0 0 0 1 0\nshaft-clip 1 @ 2 0 2 1 0 0 0 1 0\nshaft-clip 1 @ 2 0 2 1 0 0 0 1 0" },
		{ "handle", "clip", true, "shaft-clip 1 @ 2 -2.58 8.62 1 0 0 0 0.94 0.34\nshaft-clip 1 @ 2 -2.58 8.62 1 0 0 0 0.94 0.34\nshaft-clip 1 @ 2 -2.58 8.62 1 0 0 0 0.94 0.34" },
		{ "clip", "handle", false, "clip-shaft 1 @ 2 0 -2 1 0 0 0 1 0\nclip-shaft 1 @ 2 0 -2 1 0 0 0 1 0\nclip-shaft 1 @ 2 0 -2 1 0 0 0 1 0" },
		{ "clip", "handle", true, "clip-shaft 1 @ 2 -1.9 4.74 1 0 0 0 0.94 0.34\nclip-shaft 1 @ 2 -1.9 4.74 1 0 0 0 0.94 0.34\nclip-shaft 1 @ 2 -1.9 4.74 1 0 0 0 0.94 0.34" },
		{ "finger1", "finger2", false, "stud-receiver 2 @ 0 0 8 1 0 0 0 1 0\nreceiver-stud 2 @ 0 0 -8 1 0 0 0 1 0\nstud-receiver 2 @ 0 0 8 1 0 0 0 1 0" },
		{ "finger1", "finger2", true, "fingers-fingers 1 @ 0 0 0 1 0 0 0 1 0\nfingers-fingers 1 @ 0 0 0 1 0 0 0 1 0\nfingers-fingers 1 @ 0 0 0 1 0 0 0 1 0" },
		{ "finger2", "finger1", false, "stud-receiver 2 @ 0 0 8 1 0 0 0 1 0\nreceiver-stud 2 @ 0 0 -8 1 0 0 0 1 0\nstud-receiver 2 @ 0 0 8 1 0 0 0 1 0" },
		{ "finger2", "finger1", true, "fingers-fingers 1 @ 0 0 0 1 0 0 0 1 0\nfingers-fingers 1 @ 0 0 0 1 0 0 0 1 0\nfingers-fingers 1 @ 0 0 0 1 0 0 0 1 0" },
		{ "ball", "socket", false, "stud-receiver 2 @ 0 0 8 1 0 0 0 1 0\nreceiver-stud 2 @ 0 0 -8 1 0 0 0 1 0\nstud-receiver 2 @ 0 0 8 1 0 0 0 1 0" },
		{ "ball", "socket", true, "ball-ball 1 @ 0 -1.37 -0.24 1 0 0 0 0.94 0.34\nball-ball 1 @ 0 -1.37 -0.24 1 0 0 0 0.94 0.34\nball-ball 1 @ 0 -1.37 -0.24 1 0 0 0 0.94 0.34" },
		{ "socket", "ball", false, "stud-receiver 2 @ 0 0 8 1 0 0 0 1 0\nreceiver-stud 2 @ 0 0 -8 1 0 0 0 1 0\nstud-receiver 2 @ 0 0 8 1 0 0 0 1 0" },
		{ "socket", "ball", true, "ball-ball 1 @ 0 -1.37 -0.24 1 0 0 0 0.94 0.34\nball-ball 1 @ 0 -1.37 -0.24 1 0 0 0 0.94 0.34\nball-ball 1 @ 0 -1.37 -0.24 1 0 0 0 0.94 0.34" }
	};

	for (const lcSnapTest& Test : Tests)
		QTest::newRow(qPrintable(QString("%1-%2%3").arg(Test.Target, Test.Moving, Test.Turned ? " turned" : ""))) << QByteArray(Test.Target) + ".dat" << QByteArray(Test.Moving) + ".dat" << Test.Turned << QString(Test.Expected);
}

// Moves a piece away from where it belongs and lets it snap back, for each kind of connections that fit.
void lcConnectionPlacementTests::PlacementSnap()
{
	QFETCH(QByteArray, Target);
	QFETCH(QByteArray, Moving);
	QFETCH(bool, Turned);
	QFETCH(QString, Expected);

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Target + '\n', 5));

	const lcPiece* const Piece = Test.GetModel()->GetPieces().front().get();
	const lcPieceDataRef Part = Test.GetPart(Moving);
	std::set<QString> Kinds;
	QStringList Results;

	for (const lcConnection& First : Piece->mPieceData->GetConnections())
	{
		for (const lcConnection& Second : Part->GetConnections())
		{
			const std::vector<lcConnectionMating> Matings = Second.GetMatings(First);

			// One of each kind is enough.
			if (Matings.empty() || !Kinds.insert(QString("%1-%2").arg(lcGetPlacementKind(First), lcGetPlacementKind(Second))).second)
				continue;

			lcMatrix44 FirstFrame = First.Frame, SecondFrame = Second.Frame;
			FirstFrame.SetTranslation(lcVector3(0.0f, 0.0f, 0.0f));
			SecondFrame.SetTranslation(lcVector3(0.0f, 0.0f, 0.0f));

			const lcMatrix44 Flip = Matings.front().Direction < 0.0f ? lcMatrix44RotationX(LC_PI) : lcMatrix44Identity();
			lcMatrix44 Transform = lcMul(lcMul(lcMatrix44AffineInverse(SecondFrame), Flip), FirstFrame);

			if (Turned)
				Transform = lcMul(Transform, lcMatrix44RotationX(0.35f));

			const lcVector3 Seat = lcMul31(lcVector3(0.0f, 0.0f, Matings.front().SecondOffset), First.Frame);
			const lcVector3 Offset = lcMul30(lcMul31(lcVector3(0.0f, 0.0f, Matings.front().FirstOffset), Second.Frame), Transform);
			Transform.SetTranslation(Seat - Offset + lcVector3(2.0f, 1.5f, 1.0f));

			const lcMatrix44 Projection = lcMul(lcMatrix44Translation(lcVector3(0.0f, 0.0f, -300.0f)), lcMatrix44Ortho(-100.0f, 100.0f, -100.0f, 100.0f, 1.0f, 900.0f));
			const lcPlacementConnectionSnapContext Context{ Projection, lcVector2(400.0f, 400.0f), lcVector3(0.0f, 0.0f, -1.0f), Piece, true };
			const lcPlacementPieceInfo Info{ Part.Get(), Transform, 0 };
			lcPlacementSolver Solver(nullptr);
			const std::optional<lcMatrix44> Correction = Solver.GetConnectionSnapTransform(*Test.GetModel(), lcMatrix44Identity(), Transform, Context, &Info);

			Results.append(Correction ? lcGetPlacementMates(Piece->mPieceData.Get(), Piece->mModelWorld, Part.Get(), lcMul(Transform, *Correction)) + " @ " + lcGetPlacementText(lcMul(Transform, *Correction)) : QString("-"));
		}
	}

	QCOMPARE(Results.join('\n'), Expected);
}

// A pin that is in one part can hold a second one on its other side, but not where the first one is.
void lcConnectionPlacementTests::PlacementPinInTwoParts()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 beam.dat\n1 0 0 10 -10 0 0 1 0 1 0 -1 0 0 pin.dat\n", 5));

	const lcPiece* const Pin = Test.GetModel()->GetPieces()[1].get();
	const lcPieceDataRef Beam = Test.GetPart("beam.dat");
	const lcMatrix44 Projection = lcMul(lcMatrix44Translation(lcVector3(0.0f, 0.0f, -300.0f)), lcMatrix44Ortho(-100.0f, 100.0f, -100.0f, 100.0f, 1.0f, 900.0f));
	const lcPlacementConnectionSnapContext Context{ Projection, lcVector2(400.0f, 400.0f), lcVector3(0.0f, 0.0f, -1.0f), Pin, true };

	QCOMPARE(lcGetPlacementMates(Test.GetModel()->GetPieces()[0]->mPieceData.Get(), lcMatrix44Identity(), Pin->mPieceData.Get(), Pin->mModelWorld), QString("hole-shaft 1"));

	const auto Snap = [&Test, &Beam, &Context](const lcVector3& Position)
	{
		const lcMatrix44 Transform = lcMatrix44Translation(Position);
		const lcPlacementPieceInfo Info{ Beam.Get(), Transform, 0 };
		lcPlacementSolver Solver(nullptr);
		const std::optional<lcMatrix44> Correction = Solver.GetConnectionSnapTransform(*Test.GetModel(), lcMatrix44Identity(), Transform, Context, &Info);

		return Correction ? lcGetPlacementText(lcMul(Transform, *Correction)) : QString("none");
	};

	QCOMPARE(Snap(lcVector3(2.0f, -21.5f, 1.0f)), QString("0 -20 0 1 0 0 0 1 0"));
	QCOMPARE(Snap(lcVector3(2.0f, 1.5f, 1.0f)), QString("none"));
}

void lcConnectionPlacementTests::PlacementInsertGrid_data()
{
	QTest::addColumn<QByteArray>("Target");
	QTest::addColumn<QByteArray>("Moving");
	QTest::addColumn<QString>("Expected");

	const char* const Pairs[][3] =
	{
		{ "brick", "plate", "none: 890; receiver-stud 1: 140; receiver-stud 2: 176; stud-receiver 1: 186; stud-receiver 2: 208" },
		{ "plate", "brick", "none: 332; receiver-stud 1: 96; receiver-stud 2: 112; stud-receiver 1: 126; stud-receiver 2: 134" },
		{ "beam", "pin", "hole-shaft 1: 76; none: 472; receiver-shaft 1: 52" },
		{ "pin", "beam", "none: 200" },
		{ "gear", "axle", "hole-shaft 1: 30; none: 170" },
		{ "axle", "gear", "none: 200" },
		{ "handle", "clip", "none: 442; receiver-stud 1: 98; receiver-stud 2: 141; shaft-clip 1: 43; stud-receiver 1: 128; stud-receiver 2: 148" },
		{ "clip", "handle", "clip-shaft 1: 28; none: 442; receiver-stud 1: 97; receiver-stud 2: 137; stud-receiver 1: 130; stud-receiver 2: 166" },
		{ "finger1", "finger2", "fingers-fingers 1: 46; none: 413; receiver-stud 1: 131; receiver-stud 2: 123; stud-receiver 1: 152; stud-receiver 2: 135" },
		{ "finger2", "finger1", "fingers-fingers 1: 69; none: 397; receiver-stud 1: 138; receiver-stud 2: 123; stud-receiver 1: 138; stud-receiver 2: 135" },
		{ "ball", "socket", "ball-ball 1: 206; none: 287; receiver-stud 1: 105; receiver-stud 2: 123; stud-receiver 1: 146; stud-receiver 2: 133" },
		{ "socket", "ball", "ball-ball 1: 220; none: 287; receiver-stud 1: 89; receiver-stud 2: 123; stud-receiver 1: 145; stud-receiver 2: 136" }
	};

	for (const char* const (&Pair)[3] : Pairs)
		QTest::newRow(qPrintable(QString("%1-%2").arg(Pair[0], Pair[1]))) << QByteArray(Pair[0]) + ".dat" << QByteArray(Pair[1]) + ".dat" << QString(Pair[2]);
}

// Counts what a new part is connected to with the mouse around the connections of a piece, from different sides.
void lcConnectionPlacementTests::PlacementInsertGrid()
{
	QFETCH(QByteArray, Target);
	QFETCH(QByteArray, Moving);
	QFETCH(QString, Expected);

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Target + '\n', 5));

	QStringList Lines;
	Test.AddInsertPlaces(Test.GetPart(Moving), 2, Lines);
	QCOMPARE(lcCountPlaces(Lines), Expected);
}

void lcConnectionPlacementTests::PlacementDrag_data()
{
	QTest::addColumn<QByteArray>("Target");
	QTest::addColumn<QByteArray>("Moving");
	QTest::addColumn<QString>("Expected");

	const char* const Pairs[][3] =
	{
		{ "beam", "pin", "none: 8" },
		{ "gear", "axle", "none: 8" },
		{ "handle", "clip", "hidden: 4; shaft-clip 1: 2; stud-receiver 2: 2" },
		{ "clip", "handle", "clip-shaft 1: 4; none: 4" },
		{ "finger1", "finger2", "fingers-fingers 1: 7; none: 1" },
		{ "finger2", "finger1", "fingers-fingers 1: 7; none: 1" },
		{ "ball", "socket", "ball-ball 1: 2; hidden: 4; none: 2" },
		{ "socket", "ball", "ball-ball 1: 8" }
	};

	for (const char* const (&Pair)[3] : Pairs)
		QTest::newRow(qPrintable(QString("%1-%2").arg(Pair[0], Pair[1]))) << QByteArray(Pair[0]) + ".dat" << QByteArray(Pair[1]) + ".dat" << QString(Pair[2]);
}

// Drags the end of a piece to the place where it fits.
void lcConnectionPlacementTests::PlacementDrag()
{
	QFETCH(QByteArray, Target);
	QFETCH(QByteArray, Moving);
	QFETCH(QString, Expected);

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(QByteArray(), 5));

	QStringList Lines;
	QVERIFY(Test.AddDragPlaces(Target, Moving, Lines));
	QCOMPARE(lcCountPlaces(Lines), Expected);
}

static lcSeatRequest lcMakeSeatRequest(const lcPieceDataRef& Part, const lcPiece* Target, const std::optional<lcConnectorType>& Type, size_t MaxSeats)
{
	lcSeatRequest Request;

	Request.PieceData = Part.Get();
	Request.TargetPiece = Target;
	Request.StartTransform = lcConnectionPlacement::GetStartTransform(Target);
	Request.Type = Type;
	Request.MaxSeats = MaxSeats;

	return Request;
}

void lcConnectionPlacementTests::SeatPairs_data()
{
	QTest::addColumn<QByteArray>("Target");
	QTest::addColumn<QByteArray>("Moving");
	QTest::addColumn<int>("Type");
	QTest::addColumn<QString>("Expected");

	struct lcSeatTest
	{
		const char* Target;
		const char* Moving;
		lcConnectorType Type;
		const char* Expected;
	};

	const lcSeatTest Tests[] =
	{
		{ "brick", "brick", lcConnectorType::Tube, "stud-receiver 4 @ 0 0 24 1 0 0 0 1 0" },
		{ "brick", "plate", lcConnectorType::Tube, "stud-receiver 2 @ 0 -10 8 1 0 0 0 1 0" },
		{ "plate", "brick", lcConnectorType::Tube, "stud-receiver 2 @ 0 10 24 1 0 0 0 1 0" },
		{ "beam", "pin", lcConnectorType::PinHole, "hole-shaft 1 @ 0 10 -10 0 1 0 -1 0 0" },
		{ "pin", "beam", lcConnectorType::PinHole, "shaft-hole 1 @ -10 0 10 0 -1 0 1 0 0" },
		{ "beam", "axle", lcConnectorType::PinHole, "hole-shaft 1 @ 0 0 -10 0 1 0 -1 0 0" },
		{ "gear", "axle", lcConnectorType::AxleHole, "hole-shaft 1 @ 0 0 0 0 1 0 -1 0 0" },
		{ "axle", "gear", lcConnectorType::AxleHole, "shaft-hole 1 @ 0 0 0 0 -1 0 1 0 0" },
		{ "handle", "clip", lcConnectorType::Clip, "shaft-clip 1 @ 0 -40 2 -1 0 0 0 -1 0" },
		{ "clip", "handle", lcConnectorType::Clip, "clip-shaft 1 @ 0 -40 -2 -1 0 0 0 -1 0" },
		{ "finger1", "finger2", lcConnectorType::ClickFingers, "fingers-fingers 1 @ 60 0 0 -1 0 0 0 -1 0" },
		{ "finger2", "finger1", lcConnectorType::ClickFingers, "fingers-fingers 1 @ 60 0 0 -1 0 0 0 -1 0" },
		{ "ball", "socket", lcConnectorType::Ball, "ball-ball 1 @ 30 -30 0 0 1 0 -1 0 0" },
		{ "socket", "ball", lcConnectorType::Ball, "ball-ball 1 @ 30 -30 0 0 1 0 -1 0 0" }
	};

	for (const lcSeatTest& Test : Tests)
		QTest::newRow(qPrintable(QString("%1-%2").arg(Test.Target, Test.Moving))) << QByteArray(Test.Target) + ".dat" << QByteArray(Test.Moving) + ".dat" << static_cast<int>(Test.Type) << QString(Test.Expected);
}

// Finds a place for each kind of connection without a view. The mouse has to snap to the same place.
void lcConnectionPlacementTests::SeatPairs()
{
	QFETCH(QByteArray, Target);
	QFETCH(QByteArray, Moving);
	QFETCH(int, Type);
	QFETCH(QString, Expected);

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Target + '\n', 4));

	const lcPiece* const Piece = Test.GetModel()->GetPieces().front().get();
	const lcPieceDataRef Part = Test.GetPart(Moving);
	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Part, Piece, static_cast<lcConnectorType>(Type), 1000));

	QVERIFY(Result.Compatible);
	QVERIFY(!Result.Seats.empty());
	QVERIFY(Result.Seats.size() <= Result.PlaceCount);

	const lcConnectionSeat& Best = Result.Seats.front();

	QCOMPARE(lcGetPlacementMates(Piece->mPieceData.Get(), Piece->mModelWorld, Part.Get(), Best.Transform) + " @ " + lcGetPlacementText(Best.Transform), Expected);

	const lcMatrix44 Projection = lcMul(lcMatrix44Translation(lcVector3(0.0f, 0.0f, -300.0f)), lcMatrix44Ortho(-100.0f, 100.0f, -100.0f, 100.0f, 1.0f, 900.0f));
	const lcPlacementConnectionSnapContext Context{ Projection, lcVector2(400.0f, 400.0f), lcVector3(0.0f, 0.0f, -1.0f), Piece, true };

	for (const lcConnectionSeat& Seat : Result.Seats)
	{
		const lcConnection& First = Piece->mPieceData->GetConnections()[Seat.TargetConnector];
		const lcConnection& Second = Part->GetConnections()[Seat.MovingConnector];

		QVERIFY(Seat.Overlaps.empty());
		QVERIFY(Seat.ContactCount > 0);
		QVERIFY(lcConnectionSeating::AreMated(Second, Seat.Transform, First, Piece->mModelWorld));

		const lcMatrix44 Transform = lcMul(Seat.Transform, lcMatrix44Translation(lcVector3(0.5f, 0.5f, 0.5f)));
		const lcPlacementPieceInfo Info{ Part.Get(), Transform, 0 };
		lcPlacementSolver Solver(nullptr);
		const std::optional<lcMatrix44> Correction = Solver.GetConnectionSnapTransform(*Test.GetModel(), lcMatrix44Identity(), Transform, Context, &Info);

		QVERIFY(Correction.has_value());

		// The mouse can also be next to a stud if the two parts are inside of each other.
		if (&Seat != &Best && lcGetPlacementMates(Piece->mPieceData.Get(), Piece->mModelWorld, Part.Get(), lcMul(Transform, *Correction)) != lcGetPlacementMates(Piece->mPieceData.Get(), Piece->mModelWorld, Part.Get(), Seat.Transform))
			continue;

		// Some of the parts slide along the other one.
		const lcVector3 Axis = lcConnectionPlacement::GetConnectors(*Test.GetModel(), Piece)[Seat.TargetConnector].Axis;
		const lcMatrix44 Snapped = lcMul(Transform, *Correction);
		const lcVector3 Distance = Snapped.GetTranslation() - Seat.Transform.GetTranslation();

		QVERIFY2(lcLength(Distance - lcDot(Distance, Axis) * Axis) < 0.01f, qPrintable(lcGetPlacementText(Seat.Transform) + " / " + lcGetPlacementText(Snapped)));
		QVERIFY(lcLength(Distance) < 0.9f);

		for (int Row = 0; Row < 3; Row++)
			QVERIFY(lcLength(lcVector3(Snapped[Row]) - lcVector3(Seat.Transform[Row])) < 0.001f);
	}
}

void lcConnectionPlacementTests::SeatOrder()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n", 4));

	const lcPiece* const Target = Test.GetModel()->GetPieces().front().get();
	const lcPieceDataRef Plate = Test.GetPart("plate.dat"), Brick = Test.GetPart("brick.dat");
	lcSeatRequest Request = lcMakeSeatRequest(Brick, Target, lcConnectorType::Tube, 100);

	// On top of the target with as many studs as possible, without a turn.
	lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
	QCOMPARE(Result.Seats.front().ContactCount, size_t(4));
	QVERIFY(Result.Complete);

	// The places below the target are only used after all others.
	const auto IsBelow = [](const lcConnectionSeat& Seat)
	{
		return Seat.Transform[3][2] < 0.0f;
	};

	QVERIFY(IsBelow(Result.Seats.back()));

	for (size_t Index = 1; Index < Result.Seats.size(); Index++)
	{
		const lcConnectionSeat& Previous = Result.Seats[Index - 1];
		const lcConnectionSeat& Seat = Result.Seats[Index];

		QVERIFY(IsBelow(Previous) < IsBelow(Seat) || (IsBelow(Previous) == IsBelow(Seat) && Previous.ContactCount >= Seat.ContactCount));
	}

	// The same request always has the same result.
	const lcSeatResult Same = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
	QCOMPARE(Same.Seats.size(), Result.Seats.size());

	for (size_t Index = 0; Index < Result.Seats.size(); Index++)
		QCOMPARE(lcGetPlacementText(Same.Seats[Index].Transform), lcGetPlacementText(Result.Seats[Index].Transform));

	// The stud next to the point is more important than the number of studs, but it doesn't choose worse ones without a need.
	Request = lcMakeSeatRequest(Plate, Target, lcConnectorType::Tube, 100);
	Request.TargetNear = lcVector3(11.0f, -9.0f, 2.0f);
	Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
	QCOMPARE(lcGetPlacementText(Result.Seats.front().Transform), QString("0 -10 8 1 0 0 0 1 0"));
	QCOMPARE(Result.Seats.front().ContactCount, size_t(2));

	Request.TargetNear.reset();
	Request.MovingConnector = Result.Seats.front().MovingConnector;
	Request.TargetConnector = Result.Seats.front().TargetConnector;
	Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
	QCOMPARE(Result.Seats.size(), size_t(4));
	QCOMPARE(lcGetPlacementText(Result.Seats.front().Transform), QString("0 -10 8 1 0 0 0 1 0"));

	for (const lcConnectionSeat& Seat : Result.Seats)
	{
		QCOMPARE(Seat.MovingConnector, *Request.MovingConnector);
		QCOMPARE(Seat.TargetConnector, *Request.TargetConnector);
	}

	Request.MaxSeats = 1;
	QCOMPARE(lcConnectionPlacement::FindSeats(*Test.GetModel(), Request).Seats.size(), size_t(1));

	// It keeps the direction of the start.
	Request = lcMakeSeatRequest(Brick, Target, lcConnectorType::Tube, 1);
	Request.StartTransform = lcMul(lcMatrix44RotationZ(LC_PI * 0.5f), lcMatrix44Translation(lcVector3(300.0f, 0.0f, 0.0f)));
	QCOMPARE(lcGetPlacementText(lcConnectionPlacement::FindSeats(*Test.GetModel(), Request).Seats.front().Transform), QString("0 0 24 0 1 0 -1 0 0"));
}

void lcConnectionPlacementTests::SeatOccupied()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 4 0 -8 -10 1 0 0 0 1 0 0 0 1 plate.dat\n", 4));

	const lcPiece* const Brick = Test.GetModel()->GetPieces()[0].get();
	const lcPiece* const Plate = Test.GetModel()->GetPieces()[1].get();
	const std::vector<lcPieceConnector> Connectors = lcConnectionPlacement::GetConnectors(*Test.GetModel(), Brick);
	int Free = 0, Taken = 0;

	for (const lcPieceConnector& Connector : Connectors)
	{
		if (lcConnectionPlacement::GetType(*Connector.Connection) != lcConnectorType::Stud)
			continue;

		(Connector.IsFree ? Free : Taken)++;
		QCOMPARE(Connector.Mates.empty(), Connector.IsFree);

		if (Connector.IsFree)
			continue;

		QCOMPARE(Connector.Mates.size(), size_t(1));
		QCOMPARE(Connector.Mates.front().first, Plate);

		lcSeatRequest Request = lcMakeSeatRequest(Test.GetPart("plate.dat"), Brick, std::nullopt, 10);
		Request.TargetConnector = Connector.Index;

		const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
		QVERIFY(Result.Seats.empty());
		QVERIFY(Result.Compatible);
		QVERIFY(Result.Taken);
	}

	QCOMPARE(Free, 2);
	QCOMPARE(Taken, 2);

	// The other two studs are still free.
	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Test.GetPart("plate.dat"), Brick, lcConnectorType::Stud, 1));
	QCOMPARE(lcGetPlacementText(Result.Seats.front().Transform), QString("0 10 8 1 0 0 0 1 0"));

	// Two clips have room on the bar, but not in the same place.
	QVERIFY(Test.SetPieces("1 4 0 0 0 1 0 0 0 1 0 0 0 1 handle.dat\n1 1 6 -2 -40 -1 0 0 0 1 0 0 0 -1 clip.dat\n"));

	const lcPiece* const Handle = Test.GetModel()->GetPieces()[0].get();
	const std::vector<lcPieceConnector> HandleConnectors = lcConnectionPlacement::GetConnectors(*Test.GetModel(), Handle);
	const auto Bar = std::find_if(HandleConnectors.begin(), HandleConnectors.end(), [](const lcPieceConnector& Connector) { return lcConnectionPlacement::GetType(*Connector.Connection) == lcConnectorType::Bar; });
	QVERIFY(Bar != HandleConnectors.end());
	QCOMPARE(Bar->Mates.size(), size_t(1));
	QVERIFY(Bar->IsFree);
}

// A place where the piece would be inside of another one is only used if there is no other place.
void lcConnectionPlacementTests::SeatOverlap()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 plate.dat\n1 1 0 -24 -20 1 0 0 0 1 0 0 0 1 brick.dat\n", 4));

	const lcPiece* const Plate = Test.GetModel()->GetPieces()[0].get();
	const lcPieceDataRef Part = Test.GetPart("brick.dat");

	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Part, Plate, lcConnectorType::Tube, 100));
	const auto UsesTube = [&Part](const lcConnectionSeat& Seat)
	{
		return lcConnectionPlacement::GetType(Part->GetConnections()[Seat.MovingConnector]) == lcConnectorType::Tube;
	};

	for (const lcConnectionSeat& Seat : Result.Seats)
		QVERIFY(Seat.Overlaps.empty());

	QVERIFY(!Result.Seats.empty());
	QVERIFY(std::none_of(Result.Seats.begin(), Result.Seats.end(), UsesTube));

	// The second row of studs of the brick would be in the other one.
	QVERIFY(Test.SetPieces("1 4 0 0 0 1 0 0 0 1 0 0 0 1 plate.dat\n1 1 0 -24 -20 1 0 0 0 1 0 0 0 1 brick.dat\n1 1 0 -24 20 1 0 0 0 1 0 0 0 1 brick.dat\n"));

	const lcPiece* const Target = Test.GetModel()->GetPieces()[0].get();
	lcSeatRequest Request = lcMakeSeatRequest(Part, Target, std::nullopt, 100);

	for (const lcPieceConnector& Connector : lcConnectionPlacement::GetConnectors(*Test.GetModel(), Target))
	{
		if (lcConnectionPlacement::GetType(*Connector.Connection) != lcConnectorType::Stud)
			continue;

		Request.TargetConnector = Connector.Index;
		const lcSeatResult Blocked = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
		QVERIFY(!Blocked.Seats.empty());

		for (const lcConnectionSeat& Seat : Blocked.Seats)
			QVERIFY(!Seat.Overlaps.empty() && std::find(Seat.Overlaps.begin(), Seat.Overlaps.end(), Target) == Seat.Overlaps.end());
	}
}

void lcConnectionPlacementTests::SeatAngle()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 finger1.dat\n", 4));

	const lcPiece* Target = Test.GetModel()->GetPieces().front().get();
	lcSeatRequest Request = lcMakeSeatRequest(Test.GetPart("finger2.dat"), Target, lcConnectorType::ClickFingers, 10);
	Request.Angle = 30.0f * LC_DTOR;

	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
	QVERIFY(!Result.Seats.empty());

	const lcPieceConnector Hinge = lcConnectionPlacement::GetConnectors(*Test.GetModel(), Target)[Result.Seats.front().TargetConnector];
	const lcMatrix33 Rotation = lcMatrix33FromAxisAngle(Hinge.Axis, *Request.Angle);

	QVERIFY(std::any_of(Result.Seats.begin(), Result.Seats.end(), [&Rotation](const lcConnectionSeat& Seat)
	{
		return lcLength(lcVector3(Seat.Transform[0]) - Rotation[0]) < 0.001f && lcLength(lcVector3(Seat.Transform[2]) - Rotation[2]) < 0.001f;
	}));

	// An axle has edges.
	QVERIFY(Test.SetPieces("1 4 0 0 0 1 0 0 0 1 0 0 0 1 gear.dat\n"));
	Request = lcMakeSeatRequest(Test.GetPart("axle.dat"), Test.GetModel()->GetPieces().front().get(), lcConnectorType::Axle, 10);
	Request.Angle = 90.0f * LC_DTOR;
	QVERIFY(!lcConnectionPlacement::FindSeats(*Test.GetModel(), Request).Seats.empty());
	Request.Angle = 30.0f * LC_DTOR;

	const lcSeatResult Fixed = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);
	QVERIFY(Fixed.Seats.empty());
	QVERIFY(Fixed.Compatible);
	QVERIFY(Fixed.FixedAngle);
}

// A new piece has the direction of the target, but isn't mirrored with it.
void lcConnectionPlacementTests::SeatTurnedTarget()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 40 -30 7 0.866025 0 0.5 0 1 0 -0.5 0 0.866025 brick.dat\n", 4));

	const lcPieceDataRef Brick = Test.GetPart("brick.dat");
	const lcPiece* Target = Test.GetModel()->GetPieces().front().get();
	lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Brick, Target, lcConnectorType::Tube, 1));

	QCOMPARE(Result.Seats.front().ContactCount, size_t(4));

	for (int Row = 0; Row < 3; Row++)
		QVERIFY(lcLength(lcVector3(Result.Seats.front().Transform[Row]) - lcVector3(Target->mModelWorld[Row])) < 0.001f);

	QVERIFY(Test.SetPieces("1 4 0 0 0 -1 0 0 0 1 0 0 0 1 brick.dat\n"));
	Target = Test.GetModel()->GetPieces().front().get();
	Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Brick, Target, lcConnectorType::Tube, 1));

	QCOMPARE(Result.Seats.front().ContactCount, size_t(4));

	const lcMatrix33 Rotation(Result.Seats.front().Transform);
	QVERIFY(lcDot(lcCross(Rotation[0], Rotation[1]), Rotation[2]) > 0.0f);
}

// A submodel has the connections of all of its parts.
void lcConnectionPlacementTests::SeatSubmodels()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 16 0 0 0 0 0 1 0 1 0 -1 0 0 sub.ldr\n0 NOFILE\n0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 4 40 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n0 NOFILE\n", 4));

	const lcPiece* const Target = Test.GetModel()->GetPieces().front().get();
	const std::vector<lcPieceConnector> Connectors = lcConnectionPlacement::GetConnectors(*Test.GetModel(), Target);

	QCOMPARE(Connectors.size(), size_t(16));

	for (size_t Index = 0; Index < Connectors.size(); Index++)
		QCOMPARE(Connectors[Index].Index, static_cast<uint32_t>(Index));

	const lcPieceDataRef Submodel(Target->mPieceData);
	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Submodel, Target, lcConnectorType::Tube, 100));

	QCOMPARE(Result.Seats.front().ContactCount, size_t(8));

	for (const lcConnectionSeat& Seat : Result.Seats)
		QVERIFY(Seat.Overlaps.empty());
}

static QString lcMakeTestModels(const QStringList& Lines, const QString& Submodel)
{
	return "0 FILE main.ldr\n" + Lines.join('\n') + "\n0 NOFILE\n0 FILE sub.ldr\n" + Submodel + "0 NOFILE\n";
}

void lcConnectionPlacementTests::SeatLargeSubmodels_data()
{
	QTest::addColumn<int>("Width");
	QTest::addColumn<int>("Height");
	QTest::addColumn<bool>("OriginOnTop");

	QTest::newRow("tower") << 1 << 60 << false;
	QTest::newRow("tower with origin on top") << 1 << 120 << true;
	QTest::newRow("slab") << 12 << 1 << true;
	QTest::newRow("block") << 8 << 8 << true;
}

// The bottom of a submodel goes on top of the target, even if there are thousands of studs that could meet each other.
void lcConnectionPlacementTests::SeatLargeSubmodels()
{
	QFETCH(int, Width);
	QFETCH(int, Height);
	QFETCH(bool, OriginOnTop);

	QString Submodel;

	// Each other layer is turned to have another order of the connections.
	for (int Layer = 0; Layer < Height; Layer++)
		for (int X = 0; X < Width; X++)
			for (int Z = 0; Z < Width; Z++)
				Submodel += QString("1 4 %1 %2 %3 %4 brick.dat\n").arg(QString::number(X * 40), QString::number(OriginOnTop ? Layer * 24 : -24 - Layer * 24), QString::number(Z * 40), Layer & 1 ? "0 0 1 0 1 0 -1 0 0" : "1 0 0 0 1 0 0 0 1");

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(lcMakeTestModels({ "1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat", "1 4 2000 0 0 1 0 0 0 1 0 0 0 1 sub.ldr" }, Submodel).toLatin1(), 4));

	const lcPiece* const Target = Test.GetModel()->GetPieces()[0].get();
	const lcPieceDataRef Part(Test.GetModel()->GetPieces()[1]->mPieceData);
	const float Bottom = OriginOnTop ? Height * 24.0f : 0.0f;
	lcSeatRequest Request;

	Request.PieceData = Part.Get();
	Request.TargetPiece = Target;
	Request.StartTransform = lcConnectionPlacement::GetStartTransform(Target);
	Request.MaxSeats = 1000;
	Request.MaxTime = 60000;

	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);

	QVERIFY(!Result.Seats.empty());

	const lcConnectionSeat& Best = Result.Seats.front();

	QVERIFY(Best.Overlaps.empty());
	QCOMPARE(Best.ContactCount, size_t(4));
	QCOMPARE(Best.Transform[3][2], Bottom);
	QCOMPARE(lcMatrix33(Best.Transform)[2], lcVector3(0.0f, 0.0f, 1.0f));

	// Only studs that aren't covered by other parts of the submodel are used.
	const std::vector<lcPieceConnector> Connectors = lcConnectionPlacement::GetConnectors(Part.Get());

	for (const lcConnectionSeat& Seat : Result.Seats)
		QVERIFY(Connectors[Seat.MovingConnector].IsFree);

	QCOMPARE(std::count_if(Connectors.begin(), Connectors.end(), [](const lcPieceConnector& Connector) { return Connector.IsFree; }), static_cast<std::ptrdiff_t>(Width * Width * 8));
}

// The search ends after some time, but always tries the best place.
void lcConnectionPlacementTests::SeatTime()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n", 4));

	const lcPieceDataRef Brick = Test.GetPart("brick.dat");
	lcSeatRequest Request = lcMakeSeatRequest(Brick, Test.GetModel()->GetPieces().front().get(), lcConnectorType::Tube, 100);

	Request.MaxTime = -1;

	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);

	QVERIFY(!Result.Complete);
	QCOMPARE(Result.PlaceCount, size_t(1));
	QCOMPARE(Result.Seats.size(), size_t(1));
	QVERIFY(Result.Seats.front().Overlaps.empty());

	// A place that wasn't tried is never one without overlaps.
	QVERIFY(Test.SetPieces("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 4 0 -30 0 1 0 0 0 1 0 0 0 1 brick.dat\n"));
	Request.TargetPiece = Test.GetModel()->GetPieces().front().get();

	const lcSeatResult Blocked = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);

	QVERIFY(!Blocked.Complete);
	QCOMPARE(Blocked.Seats.size(), size_t(1));
	QCOMPARE(Blocked.Seats.front().Overlaps.size(), size_t(1));
}

void lcConnectionPlacementTests::McpListConnectors()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 100 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 1 100 -8 10 1 0 0 0 1 0 0 0 1 plate.dat\n", 4));

	const QJsonArray Ids = Test.GetIds();
	QJsonObject Data = Test.Call("list_connectors", { { "piece", Ids[0] }, { "type", "stud" } }).Data.toObject();
	QJsonArray Connectors = Data["connectors"].toArray();

	QCOMPARE(Data["total"].toInt(), 8);
	QCOMPARE(Data["matching"].toInt(), 4);
	QCOMPARE(Data["types"].toObject(), (QJsonObject{ { "stud", 4 }, { "tube", 4 } }));
	QCOMPARE(Connectors.size(), 4);

	for (const QJsonValue Value : Connectors)
	{
		const QJsonObject Connector = Value.toObject();
		const QJsonArray Position = Connector["position"].toArray();
		const bool Taken = Position[2].toDouble() == 10.0;

		QCOMPARE(Connector["type"].toString(), QString("stud"));
		QCOMPARE(fabs(Position[0].toDouble() - 100.0), 10.0);
		QCOMPARE(Position[1].toDouble(), 0.0);
		QCOMPARE(Connector["axis"].toArray(), (QJsonArray{ 0, -1, 0 }));
		QCOMPARE(Connector["free"].toBool(), !Taken);
		QCOMPARE(Connector["connected_to"].toArray().size(), Taken ? 1 : 0);

		if (Taken)
			QCOMPARE(Connector["connected_to"].toArray()[0].toObject()["piece"], Ids[1]);
	}

	QCOMPARE(Test.Call("list_connectors", { { "piece", Ids[0] }, { "type", "stud" }, { "free_only", true } }).Data.toObject()["connectors"].toArray().size(), 2);

	// In pages.
	Data = Test.Call("list_connectors", { { "piece", Ids[0] }, { "offset", 6 }, { "limit", 5 } }).Data.toObject();
	QCOMPARE(Data["connectors"].toArray().size(), 2);
	QCOMPARE(Data["connectors"].toArray()[0].toObject()["index"].toInt(), 6);
	const lcMcpToolResult Page = Test.Call("list_connectors", { { "piece", Ids[0] }, { "limit", 5 } });
	QVERIFY2(Page.Text.contains("continue with offset 5"), qPrintable(Page.Text));
	QCOMPARE(Test.Call("list_connectors", { { "piece", Ids[0] }, { "offset", 100 } }).Data.toObject()["connectors"].toArray().size(), 0);

	// Relative to the origin of a part.
	Data = Test.Call("list_connectors", { { "part", "finger1.dat" }, { "type", "click_fingers" } }).Data.toObject();
	Connectors = Data["connectors"].toArray();
	QCOMPARE(Connectors.size(), 1);
	QCOMPARE(Connectors[0].toObject()["position"].toArray(), (QJsonArray{ 30, 4, 0 }));
	QVERIFY(!Connectors[0].toObject().contains("free"));

	const auto GetTypes = [&Test](const char* Part)
	{
		return Test.Call("list_connectors", { { "part", Part } }).Data.toObject()["types"].toObject().keys().join(' ');
	};

	QCOMPARE(GetTypes("beam.dat"), QString("pin_hole stud tube"));
	QCOMPARE(GetTypes("pin.dat"), QString("pin"));
	QCOMPARE(GetTypes("axle.dat"), QString("axle"));
	QCOMPARE(GetTypes("gear.dat"), QString("axle_hole"));
	QCOMPARE(GetTypes("handle.dat"), QString("bar stud tube"));
	QCOMPARE(GetTypes("clip.dat"), QString("clip stud tube"));
	QCOMPARE(GetTypes("ball.dat"), QString("ball stud tube"));
	QCOMPARE(GetTypes("socket.dat"), QString("socket stud tube"));

	const auto GetError = [&Test](const QJsonObject& Arguments)
	{
		const lcMcpToolResult Result = Test.Call("list_connectors", Arguments);
		return !Result.Ok ? Result.Text : QString("no error");
	};

	QVERIFY(GetError({}).contains("Either piece or part"));
	QVERIFY(GetError({ { "piece", Ids[0] }, { "part", "brick.dat" } }).contains("Either piece or part"));
	QVERIFY(GetError({ { "piece", 99999 } }).contains("there is no piece with the id 99999"));
	QVERIFY(GetError({ { "part", "nothing.dat" } }).contains("Unknown part"));
	QVERIFY(GetError({ { "part", "brick.dat" }, { "model", "model.ldr" } }).contains("model can only be used with piece"));
}

void lcConnectionPlacementTests::McpAttach()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n", 4));

	const QString Before = Test.GetLDraw();
	const QJsonValue Target = Test.GetIds()[0];

	// Nothing changes with dry_run.
	QJsonObject Data = Test.Call("attach", { { "part", "brick.dat" }, { "color", 1 }, { "to", Target }, { "type", "tube" }, { "dry_run", true } }).Data.toObject();
	QCOMPARE(Data["position"].toArray(), (QJsonArray{ 0, -24, 0 }));
	QVERIFY(!Data["changed"].toBool());
	QVERIFY(!Data.contains("id"));
	QCOMPARE(Test.GetLDraw(), Before);

	const lcMcpToolResult Result = Test.Call("attach", { { "part", "brick.dat" }, { "color", 1 }, { "to", Target }, { "type", "tube" } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	Data = Result.Data.toObject();

	QVERIFY(Data["changed"].toBool());
	QCOMPARE(Data["position"].toArray(), (QJsonArray{ 0, -24, 0 }));
	QCOMPARE(Data["rotation"].toArray(), (QJsonArray{ 1, 0, 0, 0, 1, 0, 0, 0, 1 }));
	QCOMPARE(Data["contacts"].toInt(), 4);
	QCOMPARE(Data["connector"].toObject()["type"].toString(), QString("tube"));
	QCOMPARE(Data["to_connector"].toObject()["type"].toString(), QString("stud"));
	QCOMPARE(Data["overlaps"].toArray().size(), 0);
	QCOMPARE(Data["alternatives"].toArray().size(), 5);
	QCOMPARE(Data["id"], Test.GetIds()[1]);
	QVERIFY(Test.GetLDraw().contains("1 1 0 -24 0 1 0 0 0 1 0 0 0 1 brick.dat"));

	// It is a single undo step.
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Test.GetIds().size(), 2);
	MCP_VERIFY(Test.Call("undo"));

	// One of the alternatives of the first call.
	const QJsonObject Alternative = Data["alternatives"].toArray()[2].toObject();
	Data = Test.Call("attach", { { "part", "brick.dat" }, { "color", 1 }, { "to", Target }, { "type", "tube" }, { "seat", Alternative["seat"] } }).Data.toObject();
	QCOMPARE(Data["position"], Alternative["position"]);
	QCOMPARE(Data["rotation"], Alternative["rotation"]);
	MCP_VERIFY(Test.Call("undo"));

	// The bottom of the new brick next to a corner of the target.
	Data = Test.Call("attach", { { "part", "plate.dat" }, { "color", 1 }, { "to", Target }, { "connector", QJsonArray{ 0, 8, 0 } }, { "to_connector", QJsonArray{ 10, 0, 10 } } }).Data.toObject();
	QCOMPARE(Data["position"].toArray(), (QJsonArray{ 0, -8, 10 }));
	QCOMPARE(Data["contacts"].toInt(), 2);

	// Other models and steps work too, and the first piece of the chain is found by its id.
	Data = Test.Call("attach", { { "part", "plate.dat" }, { "color", "Red" }, { "step", 1 }, { "to", Data["id"] }, { "type", "tube" } }).Data.toObject();
	QCOMPARE(Data["position"].toArray(), (QJsonArray{ 0, -16, 10 }));

	QCOMPARE(Test.Call("check_model").Data.toObject()["overlap_count"].toInt(), 0);
	QCOMPARE(Test.Call("check_model").Data.toObject()["loose_count"].toInt(), 0);
}

// All numbers below seat_count can be used as seat.
void lcConnectionPlacementTests::McpAttachSeats()
{
	QString Submodel;

	for (int X = 0; X < 4; X++)
		for (int Z = 0; Z < 4; Z++)
			Submodel += QString("1 4 %1 0 %2 1 0 0 0 1 0 0 0 1 brick.dat\n").arg(QString::number(X * 40), QString::number(Z * 40));

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(lcMakeTestModels({ "1 4 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr" }, Submodel).toLatin1(), 4));

	QJsonObject Arguments{ { "part", "brick.dat" }, { "color", 1 }, { "to", Test.GetIds()[0] }, { "dry_run", true } };
	QJsonObject Data = Test.Call("attach", Arguments).Data.toObject();
	const int Count = Data["seat_count"].toInt();

	QVERIFY(Count > 100);
	QCOMPARE(Data["position"].toArray()[1].toInt(), -24);
	QCOMPARE(Data["warnings"].toArray(), QJsonArray());

	Arguments["seat"] = Count - 1;
	Data = Test.Call("attach", Arguments).Data.toObject();
	QCOMPARE(Data["seat"].toInt(), Count - 1);
	QCOMPARE(Data["seat_count"].toInt(), Count);
	QCOMPARE(Data["overlaps"].toArray(), QJsonArray());

	Arguments["seat"] = Count;
	MCP_ERROR(Test.Call("attach", Arguments), QString("There are only %1 seats").arg(Count));
}

// A submodel with too many levels is refused before looking for its connectors.
void lcConnectionPlacementTests::McpAttachLevels()
{
	QString Models = "0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n0 NOFILE\n";

	for (int Level = 0; Level < 250; Level++)
		Models += QString("0 FILE level%1.ldr\n%20 NOFILE\n").arg(QString::number(Level), Level < 249 ? QString("1 4 0 0 0 1 0 0 0 1 0 0 0 1 level%1.ldr\n").arg(Level + 1) : QString("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n"));

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(Models.toLatin1(), 4));

	const QJsonValue Target = Test.GetIds()[0];
	const QString Before = Test.GetLDraw();

	for (const bool DryRun : { true, false })
		MCP_ERROR(Test.Call("attach", { { "part", "level0.ldr" }, { "color", 1 }, { "to", Target }, { "dry_run", DryRun } }), "levels of submodels");

	QCOMPARE(Test.GetLDraw(), Before);
	MCP_VERIFY(Test.Call("attach", { { "part", "level1.ldr" }, { "color", 1 }, { "to", Target } }));
}

void lcConnectionPlacementTests::McpAttachMove()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 finger1.dat\n1 1 200 50 30 -1 0 0 0 1 0 0 0 -1 finger2.dat\n", 4));

	const QJsonArray Ids = Test.GetIds();
	const QString Before = Test.GetLDraw();

	lcMcpToolResult Result = Test.Call("attach", { { "piece", Ids[1] }, { "to", Ids[0] }, { "type", "click_fingers" } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QVERIFY2(Result.Text.contains("click hinge"), qPrintable(Result.Text));

	// It keeps its direction.
	QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["id"], Ids[1]);
	QCOMPARE(Data["position"].toArray(), (QJsonArray{ 60, 0, 0 }));
	QCOMPARE(Data["rotation"].toArray(), (QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, -1 }));
	QCOMPARE(Test.GetIds(), Ids);
	const QString Straight = Test.GetLDraw();
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);

	// The angle has the same direction as the one of edit_model with the axis of the connector.
	QJsonArray Expected;
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Test.GetLDraw(), Straight);
	const QJsonObject Hinge = Test.Call("list_connectors", { { "piece", Ids[0] }, { "type", "click_fingers" } }).Data.toObject()["connectors"].toArray()[0].toObject();
	QCOMPARE(Hinge["connected_to"].toArray()[0].toObject()["piece"], Ids[1]);
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "rotate" }, { "pieces", QJsonArray{ Ids[1] } }, { "axis", Hinge["axis"] }, { "center", Hinge["position"] }, { "angle", 45 } } }));
	const QJsonObject Turned = Test.GetPieces()[1].toObject();
	QCOMPARE(Test.Call("list_connectors", { { "piece", Ids[0] }, { "type", "click_fingers" } }).Data.toObject()["connectors"].toArray()[0].toObject()["connected_to"].toArray().size(), 1);
	MCP_VERIFY(Test.Call("undo"));

	Data = Test.Call("attach", { { "piece", Ids[1] }, { "to", Ids[0] }, { "type", "click_fingers" }, { "angle", 45 } }).Data.toObject();

	const auto Compare = [&Data, &Turned](const char* Name, int Count)
	{
		const QJsonArray First = Data[Name].toArray(), Second = Turned[Name].toArray();
		double Difference = First.size() == Count && Second.size() == Count ? 0.0 : 1.0;

		for (int Index = 0; Index < Count; Index++)
			Difference = std::max(Difference, fabs(First[Index].toDouble() - Second[Index].toDouble()));

		return Difference;
	};

	QVERIFY(Compare("position", 3) < 0.01);
	QVERIFY(Compare("rotation", 9) < 0.001);
}

// Parts with a ball don't fill their box, so their polygons are compared. The sides of two plates on top of each other have a common edge.
void lcConnectionPlacementTests::CheckStackedShapes()
{
	lcPlacementTestWindow Test;

	const auto GetOverlapCount = [&Test]()
	{
		return Test.Call("check_model").Data.toObject()["overlap_count"].toInt();
	};

	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ball.dat\n1 1 0 -8 0 -1 0 0 0 1 0 0 0 -1 ball.dat\n", 4));
	QCOMPARE(GetOverlapCount(), 0);

	for (const char* const Position : { "0 -8 20", "-40 0 0", "-20 -8 0" })
	{
		QVERIFY(Test.SetPieces(QByteArray("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ball.dat\n1 1 ") + Position + " -1 0 0 0 1 0 0 0 -1 ball.dat\n"));
		QCOMPARE(GetOverlapCount(), 0);
	}

	for (const char* const Position : { "0 -5 0", "-10 0 0", "10 -6 10" })
	{
		QVERIFY(Test.SetPieces(QByteArray("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ball.dat\n1 1 ") + Position + " -1 0 0 0 1 0 0 0 -1 ball.dat\n"));
		QCOMPARE(GetOverlapCount(), 1);
	}
}

static const char gPivotModel[] = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 finger1.dat\n1 1 60 0 0 -1 0 0 0 1 0 0 0 -1 finger2.dat\n1 2 0 -8 0 1 0 0 0 1 0 0 0 1 plate.dat\n";

// Moving a piece says which other ones lost their connection, or takes them along.
void lcConnectionPlacementTests::McpAttachConnected()
{
	// Two bricks next to each other are the target, with a brick on the first one. A plate and another brick are on top of it.
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(
		"0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n1 1 0 -24 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 2 0 -32 10 1 0 0 0 1 0 0 0 1 plate.dat\n1 3 0 -56 20 1 0 0 0 1 0 0 0 1 brick.dat\n0 NOFILE\n"
		"0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 4 80 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n0 NOFILE\n", 4));

	const QJsonArray Ids = Test.GetIds();
	const QString Before = Test.GetLDraw();
	QJsonObject Arguments{ { "piece", Ids[1] }, { "to", Ids[0] }, { "connector", QJsonArray{ 0, 0, 0 } }, { "to_connector", QJsonArray{ 80, 0, 0 } }, { "dry_run", true } };

	const auto HasWarning = [](const QJsonObject& Data, const char* Text)
	{
		const QJsonArray Warnings = Data["warnings"].toArray();

		return std::any_of(Warnings.begin(), Warnings.end(), [Text](const QJsonValue& Warning) { return Warning.toString().contains(Text); });
	};

	QJsonObject Data = Test.Call("attach", Arguments).Data.toObject();
	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(Data["disconnected"].toArray().size(), 1);
	QVERIFY(HasWarning(Data, "with_connected"));

	Arguments.remove("dry_run");
	Data = Test.Call("attach", Arguments).Data.toObject();
	QCOMPARE(Data["position"].toArray(), (QJsonArray{ 80, -24, 0 }));
	QCOMPARE(Data["moved"].toArray(), (QJsonArray{ Ids[1] }));
	QCOMPARE(Data["disconnected"].toArray().size(), 1);

	const QJsonObject Disconnected = Data["disconnected"].toArray()[0].toObject();
	QCOMPARE(Disconnected["piece"], Ids[2]);
	QVERIFY(HasWarning(Data, "with_connected"));
	QVERIFY(HasWarning(Data, qPrintable(QString::number(Ids[2].toInt()))));
	QCOMPARE(Test.Call("check_model").Data.toObject()["loose_count"].toInt(), 2);

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);

	// The connector is one that was connected to the piece.
	const QJsonArray Connectors = Test.Call("list_connectors", { { "piece", Ids[2] } }).Data.toObject()["connectors"].toArray();
	QCOMPARE(Connectors[Disconnected["connector"].toInt()].toObject()["connected_to"].toArray()[0].toObject()["piece"], Ids[1]);

	// Everything above it moves with it.
	Arguments["with_connected"] = true;
	Data = Test.Call("attach", Arguments).Data.toObject();
	QCOMPARE(Data["moved"].toArray(), (QJsonArray{ Ids[1], Ids[2], Ids[3] }));
	QCOMPARE(Data["disconnected"].toArray(), QJsonArray());
	QVERIFY(!HasWarning(Data, "connected"));
	QVERIFY(Test.GetLDraw().contains("1 1 80 -24 0 1 0 0 0 1 0 0 0 1 brick.dat"));
	QVERIFY(Test.GetLDraw().contains("1 2 80 -32 10 1 0 0 0 1 0 0 0 1 plate.dat"));
	QVERIFY(Test.GetLDraw().contains("1 3 80 -56 20 1 0 0 0 1 0 0 0 1 brick.dat"));
	QCOMPARE(Test.Call("check_model").Data.toObject()["loose_count"].toInt(), 0);
	QCOMPARE(Test.Call("check_model").Data.toObject()["overlap_count"].toInt(), 0);

	// It is a single undo step.
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);

	// The pieces that move with it must not overlap others.
	QJsonArray Ops;

	for (int X = 40; X <= 160; X += 40)
		for (int Z = -40; Z <= 40; Z += 40)
			Ops.append(QJsonObject{ { "op", "add" }, { "part", "brick.dat" }, { "color", 5 }, { "position", QJsonArray{ X, -60, Z } } });

	MCP_VERIFY(Test.Edit(Ops));
	const QString Blocked = Test.GetLDraw();
	Arguments["connector"] = Data["connector"].toObject()["index"];
	Arguments["to_connector"] = Data["to_connector"].toObject()["index"];
	MCP_ERROR(Test.Call("attach", Arguments), "overlap");
	QCOMPARE(Test.GetLDraw(), Blocked);

	MCP_ERROR(Test.Call("attach", { { "part", "brick.dat" }, { "color", 1 }, { "to", Ids[0] }, { "with_connected", true } }), "with piece");
}

// A piece that is turned at its hinge takes along what is on it, but not what is on the side of the target.
void lcConnectionPlacementTests::McpAttachConnectedHinge()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(gPivotModel, 4));

	const QJsonArray Ids = Test.GetIds();
	const int Loose = Test.Call("check_model").Data.toObject()["loose_count"].toInt();
	QJsonObject Data = Test.Call("attach", { { "piece", Ids[1] }, { "to", Ids[0] }, { "type", "click_fingers" }, { "angle", 45 }, { "with_connected", true } }).Data.toObject();
	const QJsonArray Moved = Data["moved"].toArray();

	QVERIFY(!Moved.isEmpty());
	QCOMPARE(Moved[0], Ids[1]);
	QVERIFY(!Moved.contains(Ids[0]));
	QCOMPARE(Data["disconnected"].toArray(), QJsonArray());
	QCOMPARE(Test.Call("check_model").Data.toObject()["loose_count"].toInt(), Loose);

	// The other side is free to move too.
	Data = Test.Call("attach", { { "piece", Ids[0] }, { "to", Ids[1] }, { "type", "click_fingers" }, { "with_connected", true } }).Data.toObject();
	QCOMPARE(Data["moved"].toArray().size() + Moved.size(), Ids.size());
	QCOMPARE(Data["disconnected"].toArray(), QJsonArray());
}

// The halves of a hinge are between each other at the joint, but one of them must not be turned into the body of the other one.
void lcConnectionPlacementTests::McpAttachFolded()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 finger1.dat\n", 4));

	const QString Before = Test.GetLDraw();
	const QJsonValue Target = Test.GetIds()[0];
	QJsonObject Arguments{ { "part", "finger2.dat" }, { "color", 1 }, { "to", Target }, { "type", "click_fingers" } };

	for (const int Angle : { 90, 135, 180, 225, 270 })
	{
		Arguments["angle"] = Angle;

		const lcMcpToolResult Result = Test.Call("attach", Arguments);
		QVERIFY2(Result.Ok, qPrintable(Result.Text));
		QCOMPARE(Test.Call("check_model").Data.toObject()["overlap_count"].toInt(), 0);
		QCOMPARE(Result.Data.toObject()["overlaps"].toArray(), QJsonArray());
		MCP_VERIFY(Test.Call("undo"));
	}

	Arguments["angle"] = 0;

	const lcMcpToolResult Folded = Test.Call("attach", Arguments);
	const QRegularExpressionMatch Match = QRegularExpression("nearest angle without an overlap is (-?\\d+) degrees").match(Folded.Text);

	QVERIFY(!Folded.Ok);
	QVERIFY2(Folded.Text.contains("overlap"), qPrintable(Folded.Text));
	QVERIFY2(Folded.Text.contains("allow_overlap"), qPrintable(Folded.Text));
	QVERIFY2(Match.hasMatch(), qPrintable(Folded.Text));
	QCOMPARE(Test.GetLDraw(), Before);

	// The angle in the error works, and is really the nearest one.
	const int Free = Match.captured(1).toInt();
	QVERIFY(Free && abs(Free) < 90);
	Arguments["dry_run"] = true;
	Arguments["angle"] = Free;
	MCP_VERIFY(Test.Call("attach", Arguments));
	Arguments["angle"] = Free > 0 ? Free - 5 : Free + 5;
	MCP_ERROR(Test.Call("attach", Arguments), "overlap");

	Arguments["dry_run"] = false;
	Arguments["angle"] = 0;
	Arguments["allow_overlap"] = true;

	const lcMcpToolResult Allowed = Test.Call("attach", Arguments);
	QVERIFY2(Allowed.Ok, qPrintable(Allowed.Text));
	QCOMPARE(Allowed.Data.toObject()["overlaps"].toArray(), (QJsonArray{ Target }));
	QVERIFY2(Allowed.Data.toObject()["warnings"].toArray()[1].toString().contains("overlaps"), qPrintable(Allowed.Text));
	QCOMPARE(Test.Call("check_model").Data.toObject()["overlap_count"].toInt(), 1);
}

// The warning about the point says whether another connector would have been closer.
void lcConnectionPlacementTests::McpAttachNear()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(lcMakeTestModels({ "1 4 100 0 0 1 0 0 0 1 0 0 0 1 sub.ldr" }, "1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 4 40 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n").toLatin1(), 4));

	const QJsonValue Target = Test.GetIds()[0];
	QJsonObject Arguments{ { "part", "brick.dat" }, { "color", 1 }, { "to", Target }, { "type", "tube" }, { "to_connector", QJsonArray{ 150, 0, 10 } } };

	const auto GetWarnings = [&Test, &Arguments]()
	{
		const lcMcpToolResult Result = Test.Call("attach", Arguments);
		QStringList Warnings;

		for (const QJsonValue Warning : Result.Data.toObject()["warnings"].toArray())
			Warnings.append(Warning.toString());

		return Result.Ok ? Warnings.join('|') : Result.Text;
	};

	// It uses the nearest stud of the submodel, even if the point is not so close to it.
	Arguments["dry_run"] = true;
	QCOMPARE(GetWarnings(), QString());
	Arguments["to_connector"] = QJsonArray{ 150, -30, 10 };
	QCOMPARE(GetWarnings(), QString("the nearest connector that fits is 30.0 units away from the point in to_connector"));

	// The nearest stud is taken.
	Arguments["to_connector"] = QJsonArray{ 150, 0, 10 };
	Arguments["dry_run"] = false;
	QCOMPARE(GetWarnings(), QString());

	const QString Warnings = GetWarnings();
	QVERIFY2(Warnings.contains("couldn't be connected to connector") && Warnings.contains("units away"), qPrintable(Warnings));
}

// The angle turns a piece around the axis of the ball, but never upside down.
void lcConnectionPlacementTests::McpAttachBallAngle()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ball.dat\n", 4));

	const QString Before = Test.GetLDraw();
	QJsonObject Arguments{ { "part", "socket.dat" }, { "color", 1 }, { "to", Test.GetIds()[0] }, { "type", "ball" }, { "angle", 0 } };

	// Both plates would be in the same place.
	MCP_ERROR(Test.Call("attach", Arguments), "nearest angle without an overlap");
	QCOMPARE(Test.GetLDraw(), Before);

	for (const int Angle : { 90, 180, 270 })
	{
		Arguments["angle"] = Angle;

		const lcMcpToolResult Result = Test.Call("attach", Arguments);
		QVERIFY2(Result.Ok, qPrintable(Result.Text));
		QCOMPARE(Result.Data.toObject()["rotation"].toArray()[4].toDouble(), 1.0);
		QCOMPARE(Result.Data.toObject()["seat_count"].toInt(), 1);
		MCP_VERIFY(Test.Call("undo"));
	}
}

// A ball can be turned in all directions, but only if the exact rotation is known.
void lcConnectionPlacementTests::McpAttachRotation()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ball.dat\n", 4));

	const QJsonValue Target = Test.GetIds()[0];
	const QString Before = Test.GetLDraw();
	// Straight on, and then up by 30 degrees.
	const QJsonArray Tilted{ -0.866025, -0.5, 0, -0.5, 0.866025, 0, 0, 0, -1 };
	QJsonObject Arguments{ { "part", "socket.dat" }, { "color", 1 }, { "to", Target }, { "type", "ball" }, { "rotation", Tilted } };
	lcMcpToolResult Result = Test.Call("attach", Arguments);

	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Data = Result.Data.toObject();

	for (int Index = 0; Index < 9; Index++)
		QVERIFY(fabs(Data["rotation"].toArray()[Index].toDouble() - Tilted[Index].toDouble()) < 0.0001);

	// Both centers are in the same place.
	const auto GetCenter = [&Test](const QJsonValue& Id, const char* Type)
	{
		return Test.Call("list_connectors", { { "piece", Id }, { "type", Type } }).Data.toObject()["connectors"].toArray()[0].toObject();
	};

	const QJsonObject Ball = GetCenter(Target, "ball"), Socket = GetCenter(Data["id"], "socket");

	for (int Axis = 0; Axis < 3; Axis++)
		QVERIFY(fabs(Ball["position"].toArray()[Axis].toDouble() - Socket["position"].toArray()[Axis].toDouble()) < 0.01);

	QCOMPARE(Ball["connected_to"].toArray()[0].toObject()["piece"], Data["id"]);

	// A piece that is already there turns too, and its rotation doesn't have to be the start.
	Arguments = QJsonObject{ { "piece", Data["id"] }, { "to", Target }, { "type", "ball" }, { "rotation", QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, -1 } } };
	Result = Test.Call("attach", Arguments);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["rotation"].toArray(), Arguments["rotation"].toArray());
	QCOMPARE(Result.Data.toObject()["disconnected"].toArray(), QJsonArray());

	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);

	// Studs only turn around their axis.
	Arguments = QJsonObject{ { "part", "brick.dat" }, { "color", 1 }, { "to", Target }, { "type", "tube" }, { "rotation", QJsonArray{ 0, 0, 1, 0, 1, 0, -1, 0, 0 } } };
	Result = Test.Call("attach", Arguments);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["rotation"].toArray(), Arguments["rotation"].toArray());
	MCP_VERIFY(Test.Call("undo"));
	Arguments["rotation"] = Tilted;
	MCP_ERROR(Test.Call("attach", Arguments), "can't be turned");
	Arguments["rotation"] = QJsonArray{ 1, 0, 0 };
	MCP_ERROR(Test.Call("attach", Arguments), "9 numbers");
	Arguments["rotation"] = QJsonArray{ -1, 0, 0, 0, 1, 0, 0, 0, 1 };
	MCP_ERROR(Test.Call("attach", Arguments), "rotation matrix");
	Arguments["angle"] = 0;
	MCP_ERROR(Test.Call("attach", Arguments), "together");
	QCOMPARE(Test.GetLDraw(), Before);
}

void lcConnectionPlacementTests::McpAttachErrors()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 1 0 -8 10 1 0 0 0 1 0 0 0 1 plate.dat\n1 1 200 0 0 1 0 0 0 1 0 0 0 1 gear.dat\n0 NOFILE\n", 4));

	const QJsonArray Ids = Test.GetIds();
	const QString Before = Test.GetLDraw();
	const auto GetError = [&Test, &Before](const QJsonObject& Arguments)
	{
		const lcMcpToolResult Result = Test.Call("attach", Arguments);

		if (Test.GetLDraw() != Before)
			return QString("the model was changed");

		return !Result.Ok ? Result.Text : QString("no error");
	};

	QVERIFY(GetError({ { "to", Ids[0] } }).contains("Either piece or part"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "piece", Ids[1] }, { "part", "brick.dat" } }).contains("Either piece or part"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "brick.dat" } }).contains("color is required"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "piece", Ids[1] }, { "color", 4 } }).contains("only be used with part"));
	QVERIFY(GetError({ { "to", 99999 }, { "piece", Ids[1] } }).contains("to: there is no piece"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "piece", 99999 } }).contains("piece: there is no piece"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "piece", Ids[0] } }).contains("attached to itself"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "nothing.dat" }, { "color", 4 } }).contains("Unknown part"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "main.ldr" }, { "color", 4 } }).contains("because it contains it"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "brick.dat" }, { "color", "no color" } }).contains("color"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "brick.dat" }, { "color", 4 }, { "connector", 8 } }).contains("connector must be less than 8"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "brick.dat" }, { "color", 4 }, { "to_connector", QJsonArray{ 1, 2 } } }).contains("to_connector must be an index or a point"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "brick.dat" }, { "color", 4 }, { "to_connector", QJsonArray{ 1e20, 0, 0 } } }).contains("out of range"));
	QVERIFY(GetError({ { "to", Ids[0] }, { "part", "brick.dat" }, { "color", 4 }, { "seat", 1000 } }).contains("There are only"));

	// The kinds on both sides.
	QString Error = GetError({ { "to", Ids[2] }, { "part", "brick.dat" }, { "color", 4 } });
	QVERIFY2(Error.contains("don't fit") && Error.contains("4 stud, 4 tube") && Error.contains("1 axle_hole"), qPrintable(Error));

	Error = GetError({ { "to", Ids[0] }, { "part", "plate.dat" }, { "color", 4 }, { "type", "clip" } });
	QVERIFY2(Error.contains("of the type clip"), qPrintable(Error));

	Error = GetError({ { "to", Ids[2] }, { "part", "axle.dat" }, { "color", 4 }, { "angle", 30 } });
	QVERIFY2(Error.contains("can't be turned like that"), qPrintable(Error));

	// A stud that is already used.
	const QJsonArray Studs = Test.Call("list_connectors", { { "piece", Ids[0] }, { "type", "stud" } }).Data.toObject()["connectors"].toArray();

	for (const QJsonValue Stud : Studs)
	{
		if (Stud.toObject()["free"].toBool())
			continue;

		Error = GetError({ { "to", Ids[0] }, { "part", "plate.dat" }, { "color", 4 }, { "to_connector", Stud.toObject()["index"] } });
		QVERIFY2(Error.contains(QString("already connected to piece %1").arg(Ids[1].toInt())), qPrintable(Error));
	}

	// The brick would be inside of the plate that is on the target.
	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "add" }, { "part", "brick.dat" }, { "color", 2 }, { "position", QJsonArray{ 0, -24, -20 } } }, QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[1] } } } }));

	for (const QJsonValue Stud : Studs)
	{
		const QJsonObject Connector = Stud.toObject();

		if (Connector["position"].toArray()[2].toDouble() < 0.0)
			continue;

		const lcMcpToolResult Result = Test.Call("attach", { { "to", Ids[0] }, { "part", "handle.dat" }, { "color", 4 }, { "connector", QJsonArray{ -10, 8, 0 } }, { "to_connector", Connector["index"] }, { "angle", 0 } });
		QVERIFY(!Result.Ok);
		QVERIFY2(Result.Text.contains("would overlap others in all"), qPrintable(Result.Text));
	}
}

void lcConnectionPlacementTests::McpAttachWithoutData()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3070b.dat\n"));

	const lcMcpToolResult Result = Test.Call("list_connectors", { { "piece", Test.GetIds()[0] } });

	if (!Result.Ok)
		QVERIFY2(Result.Text.contains("shadow.bin"), qPrintable(Result.Text));

	const lcMcpToolResult Attach = Test.Call("attach", { { "part", "3070b.dat" }, { "color", 4 }, { "to", Test.GetIds()[0] } });
	QVERIFY(!Attach.Ok);
}

static const char* const gPlacementPairs[][2] = { { "3001.dat", "3020.dat" }, { "3020.dat", "3001.dat" }, { "3003.dat", "3022.dat" }, { "3024.dat", "3003.dat" }, { "3023b.dat", "3070b.dat" }, { "3039.dat", "3022.dat" },
	{ "3700.dat", "2780.dat" },
	{ "32524.dat", "2780.dat" },
	{ "3700.dat", "3705.dat" },
	{ "32524.dat", "3705.dat" },
	{ "3705.dat", "4019.dat" },
	{ "3705.dat", "32064a.dat" },
	{ "32064a.dat", "3705.dat" },
	{ "32316.dat", "6558.dat" },
	{ "48336.dat", "60470a.dat" },
	{ "30374.dat", "4085c.dat" },
	{ "30374.dat", "2555.dat" },
	{ "44301a.dat", "44302a.dat" },
	{ "44302a.dat", "44301a.dat" },
	{ "60471.dat", "44301a.dat" },
	{ "2429.dat", "2430.dat" },
	{ "3937.dat", "3938.dat" },
	{ "4275b.dat", "4276b.dat" },
	{ "3831.dat", "3830.dat" },
	{ "3680.dat", "3679.dat" },
	{ "22890.dat", "14418.dat" },
	{ "14418.dat", "14417.dat" },
	{ "57909.dat", "92013.dat" },
	{ "63082.dat", "22890.dat" },
	{ "3184.dat", "3183a.dat" },
	{ "60616a.dat", "60596.dat" },
	{ "3820.dat", "30374.dat" }
};

// Needs the path of a complete library in LEOCAD_TEST_LIBRARY. Writes the place of each part to a file if there is one in LEOCAD_TEST_PLACEMENT_RESULTS,
// so that the files from before and after a change can be compared.
void lcConnectionPlacementTests::PlacementLibrary()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to test real parts.");

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadLibrary(QFile::decodeName(Path), QByteArray()));

	QStringList Lines;

	for (const char* const (&Pair)[2] : gPlacementPairs)
	{
		QStringList PairLines;

		QVERIFY(Test.SetPieces(QByteArray("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ") + Pair[0] + '\n'));
		Test.AddInsertPlaces(Test.GetPart(Pair[1]), 3, PairLines);

		for (const QString& Line : PairLines)
			Lines.append(QString("insert %1 %2 ").arg(Pair[0], Pair[1]) + Line);

		PairLines.clear();
		QVERIFY(Test.AddDragPlaces(Pair[0], Pair[1], PairLines));

		for (const QString& Line : PairLines)
			Lines.append(QString("drag %1 %2 ").arg(Pair[0], Pair[1]) + Line);
	}

	QVERIFY(!Lines.empty());

	QFile File(QFile::decodeName(qgetenv("LEOCAD_TEST_PLACEMENT_RESULTS")));

	if (!File.fileName().isEmpty())
	{
		QVERIFY(File.open(QIODevice::WriteOnly));
		File.write(Lines.join('\n').toLatin1() + '\n');
	}
}

// Real parts have to fit into each other at the angles where they are used, and not where one half is inside of the other one.
void lcConnectionPlacementTests::JointLibrary()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to test real parts.");

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadLibrary(QFile::decodeName(Path), QByteArray()));

	QStringList Refused;

	for (const char* const (&Pair)[2] : gPlacementPairs)
	{
		QVERIFY(Test.SetPieces(QByteArray("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ") + Pair[0] + '\n'));

		const lcPiece* const Target = Test.GetModel()->GetPieces().front().get();
		const lcPieceDataRef Part = Test.GetPart(Pair[1]);

		for (const lcConnection& Connection : Target->mPieceData->GetConnections())
		{
			const lcConnectorType Type = lcConnectionPlacement::GetType(Connection);

			if (std::none_of(Part->GetConnections().begin(), Part->GetConnections().end(), [&Connection](const lcConnection& Other) { return Other.IsCompatibleWith(Connection); }))
				continue;

			// The pin below a plate with a ball fits into the hole of a socket, but only if one of the plates is inside of the other one.
			if (Pair[0] == QByteArray("63082.dat") && Type == lcConnectorType::BarHole)
				continue;

			const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), lcMakeSeatRequest(Part, Target, Type, 1));

			if (Result.Seats.empty() || !Result.Seats.front().Overlaps.empty())
				Refused.append(QString("%1 %2 %3").arg(Pair[0], Pair[1], QString::number(static_cast<int>(Type))));
		}
	}

	Refused.removeDuplicates();
	QVERIFY2(Refused.empty(), qPrintable(Refused.join(", ")));

	struct lcAngleTest
	{
		const char* Target;
		const char* Moving;
		lcConnectorType Type;
		int Angle;
		bool Fits;
	};

	const lcAngleTest Angles[] =
	{
		{ "3937.dat", "3938.dat", lcConnectorType::Fingers, 0, true },
		{ "3937.dat", "3938.dat", lcConnectorType::Fingers, 45, true },
		{ "3937.dat", "3938.dat", lcConnectorType::Fingers, 90, true },
		{ "3937.dat", "3938.dat", lcConnectorType::Fingers, 180, false },
		{ "3937.dat", "3938.dat", lcConnectorType::Fingers, -90, false },
		{ "44301a.dat", "44302a.dat", lcConnectorType::ClickFingers, 90, true },
		{ "44301a.dat", "44302a.dat", lcConnectorType::ClickFingers, 135, true },
		{ "44301a.dat", "44302a.dat", lcConnectorType::ClickFingers, 180, true },
		{ "44301a.dat", "44302a.dat", lcConnectorType::ClickFingers, 225, true },
		{ "44301a.dat", "44302a.dat", lcConnectorType::ClickFingers, 270, true },
		{ "44301a.dat", "44302a.dat", lcConnectorType::ClickFingers, 0, false },
		{ "3831.dat", "3830.dat", lcConnectorType::PinHole, 0, true },
		{ "3831.dat", "3830.dat", lcConnectorType::PinHole, 180, true },
		{ "22890.dat", "14418.dat", lcConnectorType::Ball, 180, true },
		{ "22890.dat", "14418.dat", lcConnectorType::Ball, 0, false }
	};

	QStringList Wrong;

	for (const lcAngleTest& Angle : Angles)
	{
		QVERIFY(Test.SetPieces(QByteArray("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ") + Angle.Target + '\n'));

		const lcPieceDataRef Part = Test.GetPart(Angle.Moving);
		lcSeatRequest Request = lcMakeSeatRequest(Part, Test.GetModel()->GetPieces().front().get(), Angle.Type, 1);

		Request.Angle = Angle.Angle * LC_DTOR;

		const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Test.GetModel(), Request);

		if ((!Result.Seats.empty() && Result.Seats.front().Overlaps.empty()) != Angle.Fits)
			Wrong.append(QString("%1 %2 %3").arg(Angle.Target, Angle.Moving, QString::number(Angle.Angle)));
	}

	QVERIFY2(Wrong.empty(), qPrintable(Wrong.join(", ")));
}

void lcConnectionPlacementTests::PivotTurned()
{
	// The rotation of the pivot point is relative to the piece, like its position. They are only the same if one of them isn't turned.
	const lcMatrix33 PieceRotation = lcMatrix33RotationX(90.0f * LC_DTOR), PivotRotation = lcMatrix33RotationY(90.0f * LC_DTOR);
	lcPiece Piece(nullptr);

	Piece.SetFileLine(1);
	Piece.Initialize(lcMatrix44(PieceRotation, lcVector3(10.0f, 20.0f, 30.0f)), 1);
	Piece.SetFocused(LC_PIECE_SECTION_POSITION, true);
	Piece.RotatePivotPoint(PivotRotation);

	const lcMatrix33 Expected = lcMul(PivotRotation, PieceRotation);
	const lcMatrix33 Rotation = Piece.GetRelativeRotation();

	for (int Row = 0; Row < 3; Row++)
		for (int Column = 0; Column < 3; Column++)
			QCOMPARE(Rotation[Row][Column] + 0.0f, Expected[Row][Column] + 0.0f);
}

void lcConnectionPlacementTests::PivotTurnsPiece()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 0 0 1 0 1 0 -1 0 0 brick.dat\n", 4));

	lcModel* const Model = Test.GetModel();
	lcPiece* const Piece = Model->GetPieces().front().get();
	Model->SetSelectionAndFocusAction({ Piece }, Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	// The X axis of the pivot point is the one that is drawn, and the piece turns around it.
	Model->RotateSelectedObjects(lcMatrix33RotationX(90.0f * LC_DTOR), lcModelTransformFlag::Relative | lcModelTransformFlag::RotatePivotPoint, lcModelHistoryEditMerge::None);
	Model->RotateSelectedObjects(lcMatrix33RotationZ(90.0f * LC_DTOR), lcModelTransformFlag::Relative | lcModelTransformFlag::RotatePivotPoint, lcModelHistoryEditMerge::None);
	const lcVector3 Axis = lcMul30(lcVector3(1.0f, 0.0f, 0.0f), lcMul(Piece->mPivotMatrix, Piece->mModelWorld));
	const lcVector3 PieceAxis = lcMul30(Axis, lcMatrix44AffineInverse(Piece->mModelWorld));

	gMainWindow->SetRelativeTransform(true);
	Model->RotateSelectedObjects(lcMatrix33RotationX(30.0f * LC_DTOR), lcModelTransformFlag::Relative, lcModelHistoryEditMerge::None);
	QVERIFY(lcLength(lcMul30(PieceAxis, Piece->mModelWorld) - Axis) < 0.001f);
}

static void lcSelectPivotPieces(lcModel* Model, const std::vector<int>& Indices, int FocusIndex)
{
	std::vector<lcObject*> Objects;

	for (int Index : Indices)
		Objects.push_back(Model->GetPieces()[Index].get());

	Model->SetSelectionAndFocusAction(Objects, FocusIndex < 0 ? nullptr : Model->GetPieces()[FocusIndex].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
}

static bool lcIsPivotAt(const lcPiece* Piece, const lcVector3& Position, const lcVector3& Axis)
{
	const lcMatrix44 Pivot = lcMul(Piece->mPivotMatrix, Piece->mModelWorld);

	return Piece->HasPivotPoint() && lcLength(Pivot.GetTranslation() - Position) < 0.01f && lcLength(lcVector3(Pivot[2][0], Pivot[2][1], Pivot[2][2]) - Axis) < 0.001f &&
		fabsf(lcMatrix44(lcMatrix33(Pivot), lcVector3(0.0f, 0.0f, 0.0f)).Determinant() - 1.0f) < 0.001f;
}

void lcConnectionPlacementTests::PivotToConnection()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(gPivotModel, 4));

	lcModel* const Model = Test.GetModel();
	const lcPiece* const Piece = Model->GetPieces()[1].get();
	const lcVector3 Hinge(30.0f, 0.0f, -4.0f), Axis(0.0f, 1.0f, 0.0f);
	const QString Before = Test.GetLDraw();

	// The rotate tool turns the piece around the hinge.
	lcSelectPivotPieces(Model, { 1 }, 1);
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(1));
	QVERIFY(lcIsPivotAt(Piece, Hinge, Axis));

	Model->RotateSelectedObjects(lcVector3(0.0f, 0.0f, 90.0f), lcModelTransformFlag::Relative | lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
	QVERIFY(lcIsPivotAt(Piece, Hinge, Axis));
	QVERIFY(lcLength(Piece->mModelWorld.GetTranslation() - lcVector3(34.0f, 0.0f, -34.0f)) < 0.01f);
	QCOMPARE(lcConnectionPlacement::GetAxes(*Model, { Piece }).size(), size_t(1));

	// Each of the two changes is a single step.
	Model->UndoAction();
	QVERIFY(Piece->HasPivotPoint());
	Model->UndoAction();
	QVERIFY(!Piece->HasPivotPoint());
	QCOMPARE(Test.GetLDraw(), Before);

	// Something that turns with the piece doesn't have to be connected itself, or have the focus.
	lcSelectPivotPieces(Model, { 0, 2 }, -1);
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(1));
	QVERIFY(Model->GetPieces()[0]->IsFocused());
	QVERIFY(Model->GetPieces()[2]->IsSelected());
	QVERIFY(lcIsPivotAt(Model->GetPieces()[0].get(), Hinge, Axis));

	lcSelectPivotPieces(Model, { 0, 2 }, 2);
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(1));
	QVERIFY(lcIsPivotAt(Model->GetPieces()[2].get(), Hinge, Axis));
	Model->RotateSelectedObjects(lcVector3(0.0f, 0.0f, 45.0f), lcModelTransformFlag::Relative, lcModelHistoryEditMerge::None);
	QCOMPARE(lcConnectionPlacement::GetAxes(*Model, { Piece }).size(), size_t(1));
	QCOMPARE(lcConnectionPlacement::GetAxes(*Model, { Model->GetPieces()[2].get() }).size(), size_t(2));
}

void lcConnectionPlacementTests::PivotToConnectionOrder()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(gPivotModel, 4));

	// The hinge is first, and then the two studs.
	lcModel* const Model = Test.GetModel();
	const lcPiece* const Piece = Model->GetPieces()[0].get();
	std::vector<float> Positions;
	lcSelectPivotPieces(Model, { 0 }, 0);

	for (int Repeat = 0; Repeat < 4; Repeat++)
	{
		QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(3));
		Positions.push_back(lcMul(Piece->mPivotMatrix, Piece->mModelWorld).GetTranslation().x);
		QVERIFY(lcIsPivotAt(Piece, Repeat % 3 ? lcVector3(Positions.back(), 0.0f, 0.0f) : lcVector3(30.0f, 0.0f, -4.0f), Repeat % 3 ? lcVector3(0.0f, 0.0f, 1.0f) : lcVector3(0.0f, 1.0f, 0.0f)));
	}

	QCOMPARE(Positions[0], Positions[3]);
	QCOMPARE(std::set<int>({ qRound(Positions[1]), qRound(Positions[2]) }), std::set<int>({ -10, 10 }));

	// The menu does the same, and says that the piece can't turn.
	QAction* const Action = Test.Window->mActions[LC_PIECE_PIVOT_TO_CONNECTION];
	QVERIFY(Action->isEnabled());
	Action->trigger();
	QCOMPARE(lcMul(Piece->mPivotMatrix, Piece->mModelWorld).GetTranslation().x, Positions[1]);
	QVERIFY2(Test.Window->statusBar()->currentMessage().contains("3 places"), qPrintable(Test.Window->statusBar()->currentMessage()));

	Model->ClearSelectionAction();
	QVERIFY(!Action->isEnabled());
}

void lcConnectionPlacementTests::PivotToConnectionBall()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 ball.dat\n1 1 60 0 0 -1 0 0 0 1 0 0 0 -1 socket.dat\n", 4));

	// A ball has no axis, so the pivot point has the direction of the piece.
	lcModel* const Model = Test.GetModel();
	const lcPiece* const Piece = Model->GetPieces()[1].get();
	lcSelectPivotPieces(Model, { 1 }, 1);
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(1));
	QVERIFY(lcIsPivotAt(Piece, lcVector3(30.0f, 0.0f, -4.0f), lcVector3(0.0f, 0.0f, 1.0f)));

	const lcMatrix33 Rotation = Piece->GetRelativeRotation();

	for (int Row = 0; Row < 3; Row++)
		QVERIFY(lcLength(Rotation.r[Row] - lcMatrix33(Piece->mModelWorld).r[Row]) < 0.001f);

	Model->RotateSelectedObjects(lcVector3(30.0f, 0.0f, 0.0f), lcModelTransformFlag::Relative, lcModelHistoryEditMerge::None);
	QCOMPARE(lcConnectionPlacement::GetAxes(*Model, { Piece }).size(), size_t(1));
}

void lcConnectionPlacementTests::PivotToConnectionNone()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n1 1 100 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n", 4));

	lcModel* const Model = Test.GetModel();
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(0));
	lcSelectPivotPieces(Model, { 0 }, 0);

	const QString Before = Test.GetLDraw();
	const QString Undo = Test.Window->mActions[LC_EDIT_UNDO]->text();
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(0));
	QVERIFY(!Model->GetPieces()[0]->HasPivotPoint());
	QCOMPARE(Test.GetLDraw(), Before);
	QCOMPARE(Test.Window->mActions[LC_EDIT_UNDO]->text(), Undo);

	// All of them together aren't connected to anything else.
	QVERIFY(Test.SetPieces(gPivotModel));
	lcSelectPivotPieces(Model, { 0, 1, 2 }, 0);
	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(0));
}

void lcConnectionPlacementTests::PivotToConnectionOptions_data()
{
	QTest::addColumn<bool>("Relative");
	QTest::addColumn<bool>("Separate");

	QTest::newRow("relative together") << true << false;
	QTest::newRow("relative separate") << true << true;
	QTest::newRow("absolute together") << false << false;
	QTest::newRow("absolute separate") << false << true;
}

// The options for transforms belong to the user. The hinge turns with all of them, until the user changes them or selects something else.
void lcConnectionPlacementTests::PivotToConnectionOptions()
{
	QFETCH(bool, Relative);
	QFETCH(bool, Separate);

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts(gPivotModel, 4));

	lcModel* const Model = Test.GetModel();
	const lcPiece* const Other = Model->GetPieces()[1].get();
	const lcVector3 Angles(0.0f, 0.0f, 45.0f);

	const auto HasOptions = [&Test, Relative, Separate]()
	{
		return Test.Window->GetRelativeTransform() == Relative && Test.Window->GetSeparateTransform() == Separate &&
			Test.Window->mActions[Relative ? LC_EDIT_TRANSFORM_RELATIVE : LC_EDIT_TRANSFORM_ABSOLUTE]->isChecked() && Test.Window->mActions[Separate ? LC_EDIT_TRANSFORM_SEPARATELY : LC_EDIT_TRANSFORM_TOGETHER]->isChecked();
	};

	const auto IsConnected = [Model, Other]()
	{
		return lcConnectionPlacement::GetAxes(*Model, { Other }).size() == 1 && lcConnectionPlacement::GetAxes(*Model, { Model->GetPieces()[0].get() }).size() == 3;
	};

	Test.Window->SetRelativeTransform(Relative);
	Test.Window->SetSeparateTransform(Separate);
	const QString Before = Test.GetLDraw();

	lcSelectPivotPieces(Model, { 0, 2 }, 0);
	Test.Window->mActions[LC_PIECE_PIVOT_TO_CONNECTION]->trigger();
	QVERIFY(HasOptions());
	QCOMPARE(Test.Window->statusBar()->currentMessage().contains("turn together"), !Relative || Separate);
	Model->RotateSelectedObjects(Angles, lcModelTransformFlag::Relative | lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
	QVERIFY(IsConnected());
	QVERIFY(Test.GetLDraw() != Before);
	QVERIFY(HasOptions());

	// The same after undo and redo of both changes.
	for (int Count = 0; Count < 2; Count++)
		Model->UndoAction();

	QVERIFY(HasOptions());
	QCOMPARE(Test.GetLDraw(), Before);
	QVERIFY(!Model->UsesConnectionPivot());

	Model->RedoAction();
	QVERIFY(Model->UsesConnectionPivot());
	Model->RotateSelectedObjects(Angles, lcModelTransformFlag::Relative, lcModelHistoryEditMerge::None);
	QVERIFY(IsConnected());

	// Another piece turns as the options say.
	lcSelectPivotPieces(Model, { 1 }, 1);
	QVERIFY(!Model->UsesConnectionPivot());
	QCOMPARE(Model->IsTransformRelative(), Relative);
	QCOMPARE(Model->IsTransformSeparate(), Separate);
	lcSelectPivotPieces(Model, { 0, 2 }, 0);
	QVERIFY(Model->UsesConnectionPivot());

	// The user can still change the options.
	Test.Window->mActions[Separate ? LC_EDIT_TRANSFORM_SEPARATELY : LC_EDIT_TRANSFORM_TOGETHER]->trigger();
	QVERIFY(HasOptions());
	QVERIFY(!Model->UsesConnectionPivot());

	QCOMPARE(Model->SetSelectedPiecesPivotToConnection(), size_t(1));
	QVERIFY(Model->UsesConnectionPivot());
	Model->ResetSelectedPiecesPivotPoint();
	QVERIFY(!Model->UsesConnectionPivot());
	QVERIFY(HasOptions());
}

void lcConnectionPlacementTests::PlacementInsertJoint()
{
	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadParts("1 4 0 0 0 0 0 1 0 1 0 -1 0 0 ball.dat\n1 4 200 0 0 1 0 0 0 1 0 0 0 1 brick.dat\n", 4));

	const lcPieceDataRef Socket = Test.GetPart("socket.dat");
	lcModel* const Model = Test.GetModel();
	const lcPiece* const Target = Model->GetPieces()[0].get();
	const lcVector3 Ball = lcMul31(lcVector3(30.0f, 0.0f, -4.0f), Target->mModelWorld);

	const auto GetPreview = [&Test, &Socket, Model](const lcVector3& Position)
	{
		Test.LookAt(Position, 3);
		Test.PointAt(Position);
		Test.View->EndDrag(false);
		Test.Window->SetInsertPieceData(Socket.Get());
		Test.Window->SetTool(lcTool::Insert);
		Test.View->UpdatePiecePreview();

		return Model->GetPreviewInsertPieceInfo().empty() ? QString() : lcGetPlacementText(Model->GetPreviewInsertPieceInfo().back().Transform);
	};

	// The mouse and the MCP tool use the same place.
	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Model, lcMakeSeatRequest(Socket, Target, lcConnectorType::Ball, 1));
	QVERIFY(!Result.Seats.empty());
	const QString Expected = lcGetPlacementText(Result.Seats.front().Transform);
	QCOMPARE(GetPreview(Ball), Expected);

	// It isn't used next to the ball, or if the ball is taken.
	QVERIFY(GetPreview(lcVector3(200.0f, -20.0f, -12.0f)) != Expected);
	QCOMPARE(GetPreview(Ball), Expected);
	MCP_VERIFY(Test.Call("attach", { { "part", "socket.dat" }, { "color", 4 }, { "to", Test.GetIds()[0] }, { "type", "ball" } }));
	QCOMPARE(lcGetPlacementText(Model->GetPieces().back()->mModelWorld), Expected);

	const QString Taken = GetPreview(Ball);
	QVERIFY(!Taken.isEmpty());
	QVERIFY(Taken != Expected);
	QCOMPARE(lcConnectionPlacement::GetAxes(*Model, { Target }).size(), size_t(1));

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetPreview(Ball), Expected);

	Test.View->EndDrag(false);
	Model->SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>());
}
