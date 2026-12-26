#include "lc_global.h"
#include "lc_steps_test.h"
#include "lc_mcptestproject.h"
#include "camera.h"
#include "lc_model.h"
#include "piece.h"
#include "project.h"
#include <random>

// A piece that can be recognized by its color.
static QByteArray lcStepsLine(int Color)
{
	return "1 " + QByteArray::number(Color) + " 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n";
}

static QByteArray lcGetStepsText(const lcModel* Model)
{
	QByteArray Text;
	QTextStream Stream(&Text, QIODevice::WriteOnly);
	Model->SaveLDraw(Stream, false, 0, lcModelSaveMode::Document);

	return Text;
}

// The lines of a model without the header.
static QByteArray lcGetStepsLines(const lcModel* Model)
{
	const QByteArray Text = lcGetStepsText(Model);
	const QByteArray Header("0 Author: \r\n");

	return Text.mid(Text.indexOf(Header) + Header.size());
}

// The color and step of each piece after saving and loading a model.
static QString lcGetSavedSteps(const lcModel* Model)
{
	QByteArray Text = lcGetStepsText(Model);
	QBuffer Buffer(&Text);
	Buffer.open(QIODevice::ReadOnly);

	lcModel Copy("copy.ldr", gApplication->mProject, false);
	Copy.LoadLDraw(Buffer, gApplication->mProject);
	QStringList Steps;

	for (const std::unique_ptr<lcPiece>& Piece : Copy.GetPieces())
		Steps.append(QString("%1:%2").arg(QString::number(Piece->GetColorCode()), QString::number(Piece->GetStepShow())));

	return QString("%1 at %2").arg(Steps.join(' '), QString::number(Copy.GetCurrentStep()));
}

static void lcSelectSteps(lcModel* Model, const std::vector<quint32>& Colors)
{
	std::vector<lcObject*> Objects;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		if (std::find(Colors.begin(), Colors.end(), Piece->GetColorCode()) != Colors.end())
			Objects.push_back(Piece.get());

	Model->SetSelectionAndFocusAction(Objects, nullptr, 0, lcSelectionMode::Single);
}

static void lcMergeSteps(lcModel* Model)
{
	std::vector<std::pair<lcPiece*, lcStep>> PieceSteps;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		PieceSteps.emplace_back(Piece.get(), (Piece->GetStepShow() + 1) / 2);

	Model->SetPieceSteps(PieceSteps);
}

using lcStepsChange = void (*)(lcModel* Model);
Q_DECLARE_METATYPE(lcStepsChange)

void lcStepsTests::StepsSaveFewer_data()
{
	QTest::addColumn<lcStepsChange>("Change");
	QTest::addColumn<QString>("Steps");

	const auto AddRow = [](const char* Name, lcStepsChange Change, const char* Steps)
	{
		QTest::newRow(Name) << Change << QString(Steps);
	};

	AddRow("show step", [](lcModel* Model) { lcSelectSteps(Model, { 3, 4 }); Model->SetSelectedPiecesStepShow(1); }, "1:1 3:1 4:1 2:2 at 2");
	AddRow("earlier", [](lcModel* Model) { lcSelectSteps(Model, { 4 }); Model->ShowSelectedPiecesEarlier(); }, "1:1 2:2 3:3 4:3 at 3");
	AddRow("hide step", [](lcModel* Model) { lcSelectSteps(Model, { 3, 4 }); Model->SetSelectedPiecesStepHide(2); }, "1:1 3:1 4:1 2:2 at 2");
	AddRow("timeline", lcMergeSteps, "1:1 2:1 3:2 4:2 at 2");
	AddRow("remove step", [](lcModel* Model) { Model->RemoveStepAction(2); Model->RemoveStepAction(2); }, "1:1 2:1 3:1 4:2 at 2");
	AddRow("delete", [](lcModel* Model) { lcSelectSteps(Model, { 3, 4 }); Model->DeleteSelectedObjects(); }, "1:1 2:2 at 2");
	AddRow("delete all", [](lcModel* Model) { lcSelectSteps(Model, { 1, 2, 3, 4 }); Model->DeleteSelectedObjects(); }, " at 1");
	AddRow("move to submodel", [](lcModel* Model) { lcSelectSteps(Model, { 2, 3, 4 }); Model->MoveSelectionToModel(gApplication->mProject->GetModels()[1].get()); }, "1:1 16:2 at 2");
	AddRow("edit step", [](lcModel* Model)
	{
		lcPieceEdit Edit;
		Edit.Type = lcPieceEditType::SetStep;
		Edit.Pieces = { Model->GetPieces()[3].get(), Model->GetPieces()[2].get() };
		Edit.Step = 1;
		Model->EditPieces({ Edit }, "Edit", nullptr);
	}, "1:1 3:1 4:1 2:2 at 2");
	AddRow("edit remove", [](lcModel* Model)
	{
		lcPieceEdit Edit;
		Edit.Type = lcPieceEditType::Remove;
		Edit.Pieces = { Model->GetPieces()[3].get(), Model->GetPieces()[2].get() };
		Model->EditPieces({ Edit }, "Edit", nullptr);
	}, "1:1 2:2 at 2");
}

void lcStepsTests::StepsSaveFewer()
{
	QFETCH(lcStepsChange, Change);
	QFETCH(QString, Steps);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcStepsLine(1) + "0 STEP\n" + lcStepsLine(2) + "0 STEP\n0 // text\n" + lcStepsLine(3) + "0 STEP\n" + lcStepsLine(4) + "0 FILE sub.ldr\n0 sub\n"));

	lcModel* Model = Test.GetModel();
	const QByteArray Text = lcGetStepsText(Model);
	QCOMPARE(lcGetSavedSteps(Model), QString("1:1 2:2 3:3 4:4 at 4"));

	Change(Model);
	QCOMPARE(lcGetSavedSteps(Model), Steps);
	QCOMPARE(lcGetStepsText(Model).count("0 // text"), 1);

	const QByteArray ChangedText = lcGetStepsText(Model);

	while (Model->CanUndo())
		Model->UndoAction();

	QCOMPARE(lcGetStepsText(Model), Text);

	while (Model->CanRedo())
		Model->RedoAction();

	QCOMPARE(lcGetStepsText(Model), ChangedText);
}

void lcStepsTests::StepsSaveEmpty_data()
{
	QTest::addColumn<QByteArray>("End");
	QTest::addColumn<QByteArray>("FewerEnd");

	// Many programs also write the end of the last step.
	QTest::newRow("none") << QByteArray() << QByteArray();
	QTest::newRow("last step") << QByteArray("0 STEP\r\n") << QByteArray("0 STEP\r\n");
	QTest::newRow("comment") << QByteArray("0 STEP\r\n0 // end\r\n") << QByteArray("0 STEP\r\n0 // end\r\n");
	QTest::newRow("several") << QByteArray("0 STEP\r\n0 STEP\r\n0 // end\r\n0 STEP\r\n") << QByteArray("0 STEP\r\n0 // end\r\n");
}

// Empty steps at the end of a file are only removed if the model gets fewer steps.
void lcStepsTests::StepsSaveEmpty()
{
	QFETCH(QByteArray, End);
	QFETCH(QByteArray, FewerEnd);

	lcMcpTestWindow Test;
	const QByteArray Lines = lcStepsLine(1) + "0 STEP\r\n" + lcStepsLine(2) + "0 STEP\r\n" + lcStepsLine(3) + End;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + Lines));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetStepsLines(Model), Lines);

	lcSelectSteps(Model, { 2 });
	Model->SetSelectedPiecesStepShow(3);
	QCOMPARE(lcGetStepsLines(Model), lcStepsLine(1) + "0 STEP\r\n0 STEP\r\n" + lcStepsLine(3) + lcStepsLine(2) + End);
	Model->UndoAction();

	Model->SetSelectedPiecesStepShow(1);
	Model->RemoveStepAction(2);
	QCOMPARE(lcGetStepsLines(Model), lcStepsLine(1) + lcStepsLine(2) + "0 STEP\r\n" + lcStepsLine(3) + FewerEnd);
	Model->UndoAction();
	Model->UndoAction();
	QCOMPARE(lcGetStepsLines(Model), Lines);
}

void lcStepsTests::StepsSaveReplacedModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcStepsLine(1) + "0 STEP\n0 STEP\n0 STEP\n" + lcStepsLine(2) + "0 STEP\n"));

	const QByteArray Lines = lcStepsLine(3) + "0 STEP\r\n" + lcStepsLine(4);
	MCP_VERIFY(Test.Call("put_model", { { "name", "main.ldr" }, { "ldraw", QString::fromLatin1("0 main\r\n" + Lines) }, { "replace", true } }));
	QCOMPARE(lcGetStepsLines(Test.GetModel()), Lines);

	lcSelectSteps(Test.GetModel(), { 4 });
	Test.GetModel()->SetSelectedPiecesStepShow(1);
	QCOMPARE(lcGetStepsLines(Test.GetModel()), lcStepsLine(3) + lcStepsLine(4));
}

void lcStepsTests::CameraSaveHidden_data()
{
	QTest::addColumn<bool>("Hidden");
	QTest::addColumn<bool>("Orthographic");

	QTest::newRow("visible") << false << false;
	QTest::newRow("orthographic") << false << true;
	QTest::newRow("hidden") << true << false;
	QTest::newRow("hidden orthographic") << true << true;
}

// Older versions saved the names of hidden cameras like this.
void lcStepsTests::CameraLoadHidden()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcStepsLine(1) + "0 !LEOCAD CAMERA HIDDENNAME First\r\n0 !LEOCAD CAMERA HIDDENORTHOGRAPHIC NAME Second one\r\n"));

	const std::vector<std::unique_ptr<lcCamera>>& Cameras = Test.GetModel()->GetCameras();
	QCOMPARE(Cameras.size(), size_t(2));
	QCOMPARE(Cameras[0]->GetName(), QString("First"));
	QVERIFY(Cameras[0]->IsHidden() && Cameras[1]->IsHidden());
	QCOMPARE(Cameras[1]->GetName(), QString("Second one"));
	QVERIFY(Cameras[1]->GetProjection() == lcCameraProjection::Orthographic);
}

void lcStepsTests::CameraSaveHidden()
{
	QFETCH(bool, Hidden);
	QFETCH(bool, Orthographic);

	lcMcpTestWindow Test;
	const QByteArray Flags = QByteArray(Hidden ? "HIDDEN " : "") + (Orthographic ? "ORTHOGRAPHIC " : "");
	const QByteArray Lines = "0 !LEOCAD CAMERA " + Flags + "NAME My camera\r\n0 !LEOCAD CAMERA NAME Other\r\n";
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcStepsLine(1) + Lines));

	const std::vector<std::unique_ptr<lcCamera>>& Cameras = Test.GetModel()->GetCameras();
	QCOMPARE(Cameras.size(), size_t(2));
	QCOMPARE(Cameras[0]->IsHidden(), Hidden);

	QByteArray Text = lcGetStepsText(Test.GetModel());
	QVERIFY2(Text.contains("0 !LEOCAD CAMERA " + Flags + "NAME My camera\r\n"), Text.constData());

	QBuffer Buffer(&Text);
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	lcModel Copy("copy.ldr", gApplication->mProject, false);
	Copy.LoadLDraw(Buffer, gApplication->mProject);
	QCOMPARE(Copy.GetCameras().size(), size_t(2));
	QCOMPARE(Copy.GetCameras()[0]->GetName(), QString("My camera"));
	QCOMPARE(Copy.GetCameras()[0]->IsHidden(), Hidden);
	QCOMPARE(Copy.GetCameras()[0]->GetProjection() == lcCameraProjection::Orthographic, Orthographic);
	QVERIFY(!Copy.GetCameras()[1]->IsHidden());
	QCOMPARE(lcGetStepsText(&Copy), Text);
}

static QString lcGetPieceSteps(const lcModel* Model)
{
	QStringList Steps;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		Steps.append(QString("%1:%2").arg(QString::number(Piece->GetColorCode()), QString::number(Piece->GetStepShow())));

	return Steps.join(' ');
}

void lcStepsTests::RotationSteps_data()
{
	QTest::addColumn<QByteArray>("Lines");
	QTest::addColumn<QString>("Steps");

	const QByteArray Rotation("0 ROTSTEP 30 -45.5  0 REL\r\n");
	const QByteArray End("0 ROTSTEP END\r\n");
	const QByteArray Step("0 STEP\r\n");
	const QByteArray Comment("0 // comment\r\n");

	// Programs write it instead of STEP.
	QTest::newRow("one") << lcStepsLine(1) + Rotation + lcStepsLine(2) << "1:1 2:2 at 2";
	QTest::newRow("mixed") << lcStepsLine(1) + Rotation + lcStepsLine(2) + Step + lcStepsLine(3) + End + lcStepsLine(4) << "1:1 2:2 3:3 4:4 at 4";
	QTest::newRow("last") << lcStepsLine(1) + Rotation + lcStepsLine(2) + End << "1:1 2:2 at 3";
	QTest::newRow("several") << lcStepsLine(1) + Rotation + End + lcStepsLine(2) << "1:1 2:3 at 3";

	// It doesn't end another step if there is nothing between them.
	QTest::newRow("after step") << lcStepsLine(1) + Step + Rotation + lcStepsLine(2) + Step + Comment + End + lcStepsLine(3) << "1:1 2:2 3:3 at 3";
	QTest::newRow("after last step") << lcStepsLine(1) + Step + Rotation << "1:1 at 2";
	QTest::newRow("two after step") << lcStepsLine(1) + Step + Rotation + End + lcStepsLine(2) << "1:1 2:3 at 3";
	QTest::newRow("first") << Comment + Rotation + lcStepsLine(1) + Step + lcStepsLine(2) << "1:1 2:2 at 2";
	QTest::newRow("before step") << lcStepsLine(1) + Rotation + Step + lcStepsLine(2) << "1:1 2:3 at 3";
}

void lcStepsTests::RotationSteps()
{
	QFETCH(QByteArray, Lines);
	QFETCH(QString, Steps);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n0 Author: \n" + Lines));

	lcModel* Model = Test.GetModel();
	QCOMPARE(QString("%1 at %2").arg(lcGetPieceSteps(Model), QString::number(Model->GetCurrentStep())), Steps);
	QCOMPARE(lcGetStepsLines(Model), Lines);
	QCOMPARE(lcGetSavedSteps(Model), Steps);
}

// Whatever happens to the steps, the file has the same ones when it's opened again, and no empty steps at the end.
void lcStepsTests::RotationStepsChanges()
{
	const QByteArray Lines = lcStepsLine(1) + "0 STEP\r\n0 ROTSTEP 1 0 0 ABS\r\n" + lcStepsLine(2) + "0 ROTSTEP 2 0 0 ABS\r\n" + lcStepsLine(3) + "0 STEP\r\n" + lcStepsLine(4) +
		"0 ROTSTEP 3 0 0 ABS\r\n0 ROTSTEP 4 0 0 ABS\r\n" + lcStepsLine(5) + "0 ROTSTEP END\r\n" + lcStepsLine(6);
	std::mt19937 Generator(1);
	const auto Random = [&Generator](unsigned int Count) { return static_cast<quint32>(Generator() % Count); };

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n0 Author: \n" + Lines));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetPieceSteps(Model), QString("1:1 2:2 3:3 4:4 5:6 6:7"));

	for (int ChangeIndex = 0; ChangeIndex < 500; ChangeIndex++)
	{
		switch (Random(5))
		{
		case 0:
			if (Model->GetLastStep() < 20)
				Model->InsertStepAction(Random(8) + 1);
			break;

		case 1:
			Model->RemoveStepAction(Random(8) + 1);
			break;

		case 2:
		case 3:
			lcSelectSteps(Model, { Random(6) + 1, Random(6) + 1 });
			Model->SetSelectedPiecesStepShow(Random(8) + 1);
			break;

		default:
			for (quint32 Count = Random(12); Count && Model->CanUndo(); Count--)
				Model->UndoAction();
			break;
		}

		QCOMPARE(lcGetSavedSteps(Model), QString("%1 at %2").arg(lcGetPieceSteps(Model), QString::number(Model->GetPieces().back()->GetStepShow())));
	}

	while (Model->CanUndo())
		Model->UndoAction();

	QCOMPARE(lcGetStepsLines(Model), Lines);
}
