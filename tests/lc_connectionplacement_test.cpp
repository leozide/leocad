#include "lc_global.h"
#include "lc_connectionplacement_test.h"
#include "lc_mcptestproject.h"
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

// The connections are the ones of real parts, the shapes are simple.
static void lcMakePlacementLibrary(std::map<QByteArray, QByteArray>& Files, std::map<QByteArray, QByteArray>& Connections)
{
	const auto AddPart = [&Files, &Connections](const QByteArray& Name, const QByteArray& Description, const QByteArray& Geometry, const QByteArray& PartConnections)
	{
		Files["parts/" + Name] = "0 " + Description + "\n0 BFC CERTIFY CCW\n" + Geometry;
		Connections["parts/" + Name] = PartConnections;
	};

	QByteArray BrickStuds, PlateStuds;

	for (int x : { -10, 10 })
	{
		PlateStuds += lcMakePlacementBox(x - 5, -4, -5, x + 5, 0, 5);

		for (int z : { -10, 10 })
			BrickStuds += lcMakePlacementBox(x - 5, -4, z - 5, x + 5, 0, z + 5);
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
	bool LoadParts(const QByteArray& LDraw)
	{
		std::map<QByteArray, QByteArray> Files, Connections;

		lcMakePlacementLibrary(Files, Connections);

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
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Target + '\n'));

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
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 beam.dat\n1 0 0 10 -10 0 0 1 0 1 0 -1 0 0 pin.dat\n"));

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
		{ "finger1", "finger2", "fingers-fingers 1: 32; none: 427; receiver-stud 1: 131; receiver-stud 2: 123; stud-receiver 1: 152; stud-receiver 2: 135" },
		{ "finger2", "finger1", "fingers-fingers 1: 32; none: 434; receiver-stud 1: 138; receiver-stud 2: 123; stud-receiver 1: 138; stud-receiver 2: 135" },
		{ "ball", "socket", "ball-ball 1: 32; none: 461; receiver-stud 1: 105; receiver-stud 2: 123; stud-receiver 1: 146; stud-receiver 2: 133" },
		{ "socket", "ball", "ball-ball 1: 29; none: 478; receiver-stud 1: 89; receiver-stud 2: 123; stud-receiver 1: 145; stud-receiver 2: 136" }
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
	QVERIFY(Test.LoadParts("1 4 0 0 0 1 0 0 0 1 0 0 0 1 " + Target + '\n'));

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
	QVERIFY(Test.LoadParts(QByteArray()));

	QStringList Lines;
	QVERIFY(Test.AddDragPlaces(Target, Moving, Lines));
	QCOMPARE(lcCountPlaces(Lines), Expected);
}

// Needs the path of a complete library in LEOCAD_TEST_LIBRARY. Writes the place of each part to a file if there is one in LEOCAD_TEST_PLACEMENT_RESULTS,
// so that the files from before and after a change can be compared.
void lcConnectionPlacementTests::PlacementLibrary()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to test real parts.");

	lcPlacementTestWindow Test;
	QVERIFY(Test.LoadLibrary(QFile::decodeName(Path), QByteArray()));

	const char* const Pairs[][2] = { { "3001.dat", "3020.dat" }, { "3020.dat", "3001.dat" }, { "3003.dat", "3022.dat" }, { "3024.dat", "3003.dat" }, { "3023b.dat", "3070b.dat" }, { "3039.dat", "3022.dat" },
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

	QStringList Lines;

	for (const char* const (&Pair)[2] : Pairs)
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
