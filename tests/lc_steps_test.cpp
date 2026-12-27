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

static QByteArray lcGetStepsText(const lcModel* Model, lcStep LastStep = 0, bool SelectedOnly = false)
{
	QByteArray Text;
	QTextStream Stream(&Text, QIODevice::WriteOnly);
	Model->SaveLDraw(Stream, SelectedOnly, LastStep, lcModelSaveMode::Document);

	return Text;
}

// The lines of a model without the header.
static QByteArray lcGetStepsLines(const lcModel* Model, lcStep LastStep = 0, bool SelectedOnly = false)
{
	const QByteArray Text = lcGetStepsText(Model, LastStep, SelectedOnly);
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

void lcStepsTests::RotationStepsKept_data()
{
	QTest::addColumn<lcStepsChange>("Change");
	QTest::addColumn<QByteArray>("Result");

	const QByteArray First("0 ROTSTEP 1 0 0 ABS\r\n");
	const QByteArray Second("0 STEP\r\n0 ROTSTEP 2 0 0 ABS\r\n");
	const QByteArray Step("0 STEP\r\n");
	const QByteArray End = lcStepsLine(4) + Step + lcStepsLine(5);

	const auto AddRow = [](const char* Name, lcStepsChange Change, const QByteArray& Result)
	{
		QTest::newRow(Name) << Change << Result;
	};

	AddRow("not changed", [](lcModel*) {}, lcStepsLine(1) + lcStepsLine(2) + First + lcStepsLine(3) + Second + End);
	AddRow("piece moves away", [](lcModel* Model) { lcSelectSteps(Model, { 2 }); Model->SetSelectedPiecesStepShow(3); }, lcStepsLine(1) + First + lcStepsLine(3) + Second + lcStepsLine(4) + lcStepsLine(2) + Step + lcStepsLine(5));
	AddRow("pieces change places", [](lcModel* Model) { lcSelectSteps(Model, { 3 }); Model->SetSelectedPiecesStepShow(3); lcSelectSteps(Model, { 4 }); Model->SetSelectedPiecesStepShow(2); }, lcStepsLine(1) + lcStepsLine(2) + First + lcStepsLine(4) + Step + lcStepsLine(3) + Second + lcStepsLine(5));
	AddRow("next step is removed", [](lcModel* Model) { lcSelectSteps(Model, { 3 }); Model->DeleteSelectedObjects(); Model->RemoveStepAction(2); }, lcStepsLine(1) + lcStepsLine(2) + First + End);
	AddRow("other steps are deleted", [](lcModel* Model) { lcSelectSteps(Model, { 3, 4, 5 }); Model->DeleteSelectedObjects(); }, lcStepsLine(1) + lcStepsLine(2) + First);
	AddRow("step is inserted", [](lcModel* Model) { Model->InsertStepAction(1); }, Step + lcStepsLine(1) + lcStepsLine(2) + First + lcStepsLine(3) + Second + End);
	AddRow("joined with the next step", [](lcModel* Model) { Model->RemoveStepAction(3); }, lcStepsLine(1) + lcStepsLine(2) + First + lcStepsLine(3) + lcStepsLine(4) + Second + lcStepsLine(5));

	// Before the first piece it doesn't end a step.
	AddRow("step is deleted", [](lcModel* Model) { lcSelectSteps(Model, { 1, 2 }); Model->DeleteSelectedObjects(); Model->RemoveStepAction(1); }, First + lcStepsLine(3) + Second + End);

	// Only one is left.
	AddRow("both are joined", [](lcModel* Model) { Model->RemoveStepAction(1); }, lcStepsLine(1) + lcStepsLine(2) + lcStepsLine(3) + First + End);
}

// The rotation stays at the end of the step that it belongs to.
void lcStepsTests::RotationStepsKept()
{
	QFETCH(lcStepsChange, Change);
	QFETCH(QByteArray, Result);

	lcMcpTestWindow Test;
	const QByteArray Lines = lcStepsLine(1) + lcStepsLine(2) + "0 ROTSTEP 1 0 0 ABS\r\n" + lcStepsLine(3) + "0 STEP\r\n0 ROTSTEP 2 0 0 ABS\r\n" + lcStepsLine(4) + "0 STEP\r\n" + lcStepsLine(5);
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n0 Author: \n" + Lines));

	lcModel* Model = Test.GetModel();

	Change(Model);
	QCOMPARE(lcGetStepsLines(Model), Result);

	while (Model->CanUndo())
		Model->UndoAction();

	QCOMPARE(lcGetStepsLines(Model), Lines);
}

// Whatever happens to the steps, the file has the same ones when it's opened again, and no empty steps at the end except after a rotation.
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

		// The rotation of the last step also ends it.
		const QByteArray SavedLines = lcGetStepsLines(Model);
		const lcStep SavedStep = Model->GetPieces().back()->GetStepShow() + SavedLines.mid(SavedLines.lastIndexOf("3001.dat")).contains("0 ROTSTEP ");

		QCOMPARE(lcGetSavedSteps(Model), QString("%1 at %2").arg(lcGetPieceSteps(Model), QString::number(SavedStep)));
	}

	while (Model->CanUndo())
		Model->UndoAction();

	QCOMPARE(lcGetStepsLines(Model), Lines);
}

// How the lines between the pieces were saved before ROTSTEP was read, for files without it and pieces without groups.
static QByteArray lcGetReferenceLines(const lcModel* Model, lcStep FileLastStep, lcStep FileEmptySteps, lcStep LastStep, bool SelectedOnly)
{
	const QStringList& Lines = Model->GetFileLines();
	QByteArray Text;
	QTextStream Stream(&Text, QIODevice::WriteOnly);
	lcStep Step = 1;
	int CurrentLine = 0;
	int AddedSteps = 0;
	bool SavedStep = false;

	const auto IsStep = [](const QString& Line)
	{
		return Line.simplified() == QLatin1String("0 STEP");
	};

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		if (SelectedOnly && !Piece->IsSelected())
			continue;

		while (Piece->GetFileLine() > CurrentLine && CurrentLine < Lines.size())
		{
			bool Skip = false;

			if (IsStep(Lines[CurrentLine]))
			{
				if (Piece->GetStepShow() > Step)
				{
					if (LastStep && Step >= LastStep)
					{
						SavedStep = true;
						break;
					}

					Step++;
				}
				else
					Skip = true;
			}

			if (!Skip)
			{
				Stream << Lines[CurrentLine];

				if (AddedSteps > 0)
					AddedSteps--;
			}

			CurrentLine++;
		}

		if (SavedStep || (LastStep && Piece->GetStepShow() > LastStep))
			break;

		while (Piece->GetStepShow() > Step)
		{
			Stream << QLatin1String("0 STEP\r\n");
			AddedSteps++;
			Step++;
		}

		Piece->SaveLDraw(Stream);
	}

	const lcStep MaxStep = LastStep ? LC_STEP_MAX : Step + (Step < FileLastStep ? lcMin(FileEmptySteps, static_cast<lcStep>(1)) : FileEmptySteps);

	while (!SavedStep && CurrentLine < Lines.size())
	{
		bool Skip = false;

		if (IsStep(Lines[CurrentLine]))
		{
			if (AddedSteps-- > 0 || Step >= MaxStep)
				Skip = true;
			else
			{
				if (LastStep && Step >= LastStep)
					break;

				Step++;
			}
		}

		if (!Skip)
			Stream << Lines[CurrentLine];

		CurrentLine++;
	}

	Stream.flush();

	return Text;
}

// A random change of the steps or the pieces, which have colors up to a number. Can also be undo or redo.
static void lcChangeSteps(lcModel* Model, std::mt19937& Generator, unsigned int ColorCount)
{
	const auto Random = [&Generator](unsigned int Count) { return static_cast<quint32>(Generator() % Count); };
	std::vector<lcPiece*> Pieces;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		if (!Random(3))
			Pieces.push_back(Piece.get());

	switch (Random(9))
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
		lcSelectSteps(Model, { Random(ColorCount) + 1, Random(ColorCount) + 1 });
		Model->SetSelectedPiecesStepShow(Random(8) + 1);
		break;

	case 4:
	{
		std::vector<std::pair<lcPiece*, lcStep>> PieceSteps;

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			PieceSteps.emplace_back(Piece.get(), Random(3) ? Piece->GetStepShow() : Random(8) + 1);

		Model->SetPieceSteps(PieceSteps);
		break;
	}

	case 5:
	{
		std::vector<lcPieceEdit> Edits;

		for (lcPiece* Piece : Pieces)
		{
			lcPieceEdit Edit;
			Edit.Type = Random(8) ? lcPieceEditType::SetStep : lcPieceEditType::Remove;
			Edit.Pieces = { Piece };
			Edit.Step = Random(8) + 1;
			Edits.push_back(Edit);
		}

		if (!Edits.empty())
			Model->EditPieces(Edits, "Edit", nullptr);
		break;
	}

	case 6:
		lcSelectSteps(Model, { Random(ColorCount) + 1 });

		if (Model->AnyPiecesSelected())
			Model->DuplicateSelectedPieces();
		break;

	case 7:
		for (quint32 Count = Random(6); Count && Model->CanRedo(); Count--)
			Model->RedoAction();
		break;

	default:
		for (quint32 Count = Random(6); Count && Model->CanUndo(); Count--)
			Model->UndoAction();
		break;
	}
}

// Files without rotations are saved like in the versions that didn't read them.
void lcStepsTests::StepsSaveReference()
{
	constexpr unsigned int PieceCount = 7;
	std::mt19937 Generator(2);
	const auto Random = [&Generator](unsigned int Count) { return static_cast<unsigned int>(Generator() % Count); };

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcStepsLine(1)));

	for (int FileIndex = 0; FileIndex < 60; FileIndex++)
	{
		QByteArray Lines;

		for (unsigned int Color = 1; Color <= PieceCount + 1; Color++)
		{
			for (unsigned int Count = Random(4); Count; Count--)
				Lines += Random(3) ? QByteArray("0 STEP\r\n") : "0 // " + QByteArray::number(Random(1000)) + "\r\n";

			if (Color <= PieceCount)
				Lines += lcStepsLine(static_cast<int>(Color));
		}

		MCP_VERIFY(Test.Call("put_model", { { "name", "main.ldr" }, { "ldraw", QString::fromLatin1("0 main\r\n0 Author: \r\n" + Lines) }, { "replace", true } }));

		lcModel* const Model = Test.GetModel();
		const lcStep FileLastStep = Model->GetPieces().back()->GetStepShow();
		const lcStep FileEmptySteps = static_cast<lcStep>(Lines.count("0 STEP")) + 1 - FileLastStep;
		QCOMPARE(lcGetStepsLines(Model), Lines);

		for (int ChangeIndex = 0; ChangeIndex < 20; ChangeIndex++)
		{
			lcChangeSteps(Model, Generator, PieceCount);

			for (lcStep LastStep = 0; LastStep < 4; LastStep++)
				QCOMPARE(lcGetStepsLines(Model, LastStep), lcGetReferenceLines(Model, FileLastStep, FileEmptySteps, LastStep, false));

			QCOMPARE(lcGetStepsLines(Model, 0, true), lcGetReferenceLines(Model, FileLastStep, FileEmptySteps, 0, true));
		}
	}
}

// A piece in each of the steps 1 to 4, and a piece, camera and light with keys.
static QByteArray lcGetKeysModel()
{
	return "0 FILE main.ldr\n0 main\n0 Author: \n" + lcStepsLine(1) + "0 STEP\r\n" +
		"0 !LEOCAD PIECE STEP_HIDE 4\r\n0 !LEOCAD PIECE POSITION_KEY 1 0 0 0 POSITION_KEY 2 0 0 10 POSITION_KEY 3 0 0 20\r\n" + lcStepsLine(2) + "0 STEP\r\n" + lcStepsLine(3) + "0 STEP\r\n" + lcStepsLine(4) +
		"0 !LEOCAD CAMERA FOV 30 ZNEAR 25 ZFAR 50000\r\n0 !LEOCAD CAMERA POSITION_KEY 1 0 0 0 POSITION_KEY 2 0 0 10 POSITION_KEY 4 0 0 20 TARGET_POSITION 9 9 9 UP_VECTOR 0 0 1\r\n0 !LEOCAD CAMERA NAME cam\r\n"
		"0 !LEOCAD LIGHT TYPE POINT\r\n0 !LEOCAD LIGHT POSITION_KEY 1 0 0 0 POSITION_KEY 3 0 0 10\r\n0 !LEOCAD LIGHT NAME light\r\n";
}

// The color and step of each piece, and then the steps of all other things in the order of the file.
static QString lcGetKeySteps(const lcModel* Model)
{
	QString Steps = lcGetPieceSteps(Model);
	QRegularExpressionMatchIterator Matches = QRegularExpression("!LEOCAD (PIECE|CAMERA|LIGHT) |(POSITION_KEY|STEP_HIDE) ([0-9]+)").globalMatch(QString::fromUtf8(lcGetStepsText(Model)));
	QString Object;
	QString LastObject;

	while (Matches.hasNext())
	{
		const QRegularExpressionMatch Match = Matches.next();

		if (!Match.captured(1).isEmpty())
		{
			Object = Match.captured(1).toLower();
			continue;
		}

		if (Object != LastObject)
			Steps += ", " + Object;

		LastObject = Object;
		Steps += (Match.captured(2) == "STEP_HIDE" ? " until " : " ") + Match.captured(3);
	}

	return Steps;
}

static void lcCheckStepChange(const std::function<void(lcModel*)>& Change, const QString& Before, const QString& Steps, int CurrentStep)
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetKeysModel()));

	lcModel* const Model = Test.GetModel();
	Model->SetCurrentStep(3);
	QCOMPARE(lcGetKeySteps(Model), Before);

	const QByteArray Text = lcGetStepsText(Model);
	Change(Model);
	QCOMPARE(lcGetKeySteps(Model), Steps);
	QCOMPARE(Model->GetCurrentStep(), static_cast<lcStep>(CurrentStep));

	if (Steps == Before)
	{
		QVERIFY(!Model->CanUndo());
		return;
	}

	const QByteArray ChangedText = lcGetStepsText(Model);
	Model->UndoAction();
	QVERIFY(!Model->CanUndo());
	QCOMPARE(lcGetStepsText(Model), Text);
	Model->RedoAction();
	QCOMPARE(lcGetStepsText(Model), ChangedText);
}

static const char* const gKeySteps = "1:1 2:2 3:3 4:4, piece until 4 1 2 3, camera 1 2 4, light 1 3";

void lcStepsTests::InsertStepMovesKeys_data()
{
	QTest::addColumn<int>("Step");
	QTest::addColumn<QString>("Steps");

	QTest::newRow("first") << 1 << "1:2 2:3 3:4 4:5, piece until 5 1 3 4, camera 1 3 5, light 1 4";
	QTest::newRow("middle") << 2 << "1:1 2:3 3:4 4:5, piece until 5 1 3 4, camera 1 3 5, light 1 4";
	QTest::newRow("last") << 4 << "1:1 2:2 3:3 4:5, piece until 5 1 2 3, camera 1 2 5, light 1 3";
	QTest::newRow("after last") << 5 << gKeySteps;
}

void lcStepsTests::InsertStepMovesKeys()
{
	QFETCH(int, Step);
	QFETCH(QString, Steps);

	lcCheckStepChange([Step](lcModel* Model) { Model->InsertStepAction(static_cast<lcStep>(Step)); }, gKeySteps, Steps, 3);
}

void lcStepsTests::RemoveStepMovesKeys_data()
{
	QTest::addColumn<int>("Step");
	QTest::addColumn<QString>("Steps");

	QTest::newRow("first") << 1 << "1:1 2:1 3:2 4:3, piece until 3 1 1 2, camera 1 1 3, light 1 2";
	QTest::newRow("middle") << 2 << "1:1 2:1 3:2 4:3, piece until 3 1 2, camera 1 3, light 1 2";
	QTest::newRow("last") << 4 << "1:1 2:2 3:3 4:3, piece until 3 1 2 3, camera 1 2, light 1 3";
	QTest::newRow("after last") << 5 << gKeySteps;
}

void lcStepsTests::RemoveStepMovesKeys()
{
	QFETCH(int, Step);
	QFETCH(QString, Steps);

	lcCheckStepChange([Step](lcModel* Model) { Model->RemoveStepAction(static_cast<lcStep>(Step)); }, gKeySteps, Steps, 3);
}
