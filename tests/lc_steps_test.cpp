#include "lc_global.h"
#include "lc_steps_test.h"
#include "lc_mcptestproject.h"
#include "camera.h"
#include "lc_model.h"
#include "lc_testlibrary.h"
#include "lc_timelinewidget.h"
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

// The step after the last one that these lines end.
static int lcGetFileSteps(const QByteArray& Lines)
{
	int Step = 1;
	bool AfterStep = true;

	for (const QByteArray& Line : Lines.split('\n'))
	{
		const bool IsStep = Line.startsWith("0 STEP");

		if (IsStep || (Line.startsWith("0 ROTSTEP") && !AfterStep))
			Step++;

		if (IsStep || Line.startsWith("0 ROTSTEP") || Line.startsWith("1 "))
			AfterStep = IsStep;
	}

	return Step;
}

// The color and step of each piece after saving and loading a model, and the step at the end of the file.
static QString lcGetSavedSteps(const lcModel* Model)
{
	QByteArray Text = lcGetStepsText(Model);
	QBuffer Buffer(&Text);
	Buffer.open(QIODevice::ReadOnly);

	lcModel Copy("copy.ldr", lcGetActiveProject(), false);
	const lcResult<void> Loaded = Copy.LoadLDraw(Buffer, lcGetActiveProject());

	if (!Loaded)
		return Loaded.error();

	QStringList Steps;

	for (const std::unique_ptr<lcPiece>& Piece : Copy.GetPieces())
		Steps.append(QString("%1:%2").arg(QString::number(Piece->GetColorCode()), QString::number(Piece->GetStepShow())));

	return QString("%1 at %2").arg(Steps.join(' '), QString::number(lcGetFileSteps(Text)));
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
	AddRow("move to submodel", [](lcModel* Model) { lcSelectSteps(Model, { 2, 3, 4 }); Model->MoveSelectionToModel(lcGetActiveProject()->GetModels()[1].get()); }, "1:1 16:2 at 2");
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

void lcStepsTests::StepsLoadCurrent_data()
{
	QTest::addColumn<QByteArray>("End");
	QTest::addColumn<int>("CurrentStep");

	QTest::newRow("none") << QByteArray() << 2;
	QTest::newRow("last step") << QByteArray("0 STEP\r\n") << 3;
	QTest::newRow("several") << QByteArray("0 STEP\r\n0 STEP\r\n") << 4;
	QTest::newRow("rotation") << QByteArray("0 ROTSTEP 1 0 0 ABS\r\n") << 3;
	QTest::newRow("camera key") << QByteArray("0 STEP\r\n0 !LEOCAD CAMERA POSITION_KEY 1 0 0 0 POSITION_KEY 3 0 0 10 TARGET_POSITION 9 9 9 UP_VECTOR 0 0 1\r\n0 !LEOCAD CAMERA NAME cam\r\n") << 3;
}

// The step after the last "0 STEP" is the current one, also if it's empty, and all numbers of steps include it.
void lcStepsTests::StepsLoadCurrent()
{
	QFETCH(QByteArray, End);
	QFETCH(int, CurrentStep);

	const QByteArray Lines = lcStepsLine(1) + "0 STEP\r\n" + lcStepsLine(2);
	const QByteArray SubmodelLine("1 16 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\r\n");

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 empty\n"));

	const auto CheckModel = [&]()
	{
		const QString Step = QString("tep %1 of %1").arg(CurrentStep);
		const lcMcpToolResult Result = Test.Call("get_project");
		QVERIFY2(Result.Text.contains("at s" + Step), qPrintable(Result.Text));
		QCOMPARE(Result.Data.toObject()["current_step"].toInt(), CurrentStep);

		for (const QJsonValue Model : Result.Data.toObject()["models"].toArray())
			if (Model.toObject()["active"].toBool())
				QCOMPARE(Model.toObject()["steps"].toInt(), CurrentStep);

		const lcMcpToolResult ModelResult = Test.Call("get_model");
		QVERIFY2(ModelResult.Text.contains(QString("step: %1 of %1").arg(CurrentStep)), qPrintable(ModelResult.Text));
		QCOMPARE(ModelResult.Data.toObject()["steps"].toInt(), CurrentStep);

		QStringList Labels;

		for (const QLabel* Label : Test.Window->statusBar()->findChildren<QLabel*>())
			Labels.append(Label->text());

		QVERIFY2(Labels.contains(QString("Step %1").arg(CurrentStep)), qPrintable(Labels.join('|')));

		const lcTimelineWidget* Timeline = Test.Window->findChild<lcTimelineWidget*>();
		QVERIFY(Timeline);
		QVERIFY(Timeline->topLevelItemCount() >= CurrentStep);

		for (int StepIndex = 0; StepIndex < Timeline->topLevelItemCount(); StepIndex++)
			QCOMPARE(Timeline->topLevelItem(StepIndex)->font(0).bold(), StepIndex + 1 == CurrentStep);

		// The empty steps stay in the file, new pieces are added to the last one.
		const QByteArray SavedLines = lcGetStepsLines(Test.GetModel());
		const QByteArray FileEnd = End.contains("0 !LEOCAD") ? End.left(End.indexOf("0 !LEOCAD")) : End;
		QVERIFY2(SavedLines.startsWith(Lines + FileEnd), SavedLines.constData());

		MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "add" }, { "part", "3001" }, { "color", 9 }, { "position", QJsonArray{ 0, 0, 0 } } } }));
		QCOMPARE(Test.GetModel()->GetPieces().back()->GetStepShow(), static_cast<lcStep>(CurrentStep));
		QVERIFY2(lcGetStepsLines(Test.GetModel()).startsWith(Lines + FileEnd + lcStepsLine(9)), lcGetStepsLines(Test.GetModel()).constData());
		Test.GetModel()->UndoAction();
		QCOMPARE(lcGetStepsLines(Test.GetModel()), SavedLines);

		const lcMcpToolResult StepResult = Test.Call("insert_step", { { "step", CurrentStep } });
		QVERIFY2(StepResult.Ok, qPrintable(StepResult.Text));
		Test.GetModel()->UndoAction();

		if (CurrentStep > 3)
			MCP_ERROR(Test.Call("remove_step"), "empty one at the end");
	};

	const auto CheckFile = [&](const char* FileName, const QByteArray& Data, int ModelIndex)
	{
		QFile File(Test.FilePath(FileName));
		QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size());
		File.close();

		MCP_VERIFY(Test.Call("open_project", { { "path", File.fileName() }, { "discard_changes", true } }));
		lcGetActiveProject()->SetActiveModel(ModelIndex, true);
		CheckModel();
	};

	const QByteArray Header("0 main\r\n0 Name: main.ldr\r\n0 Author: \r\n");

	CheckFile("steps.ldr", Header + Lines + End, 0);
	CheckFile("steps.mpd", "0 FILE main.ldr\r\n" + Header + Lines + End + "0 FILE sub.ldr\r\n0 sub\r\n" + lcStepsLine(3), 0);
	CheckFile("submodel.mpd", "0 FILE main.ldr\r\n0 main\r\n" + SubmodelLine + "0 FILE sub.ldr\r\n0 sub\r\n0 Author: \r\n" + Lines + End, 1);
	CheckFile("steps.io", lcCreateTestArchive({ { "model.ldr", "0 FILE main.ldr\r\n" + Header + Lines + End } }), 0);
}

// Opening and saving a file that wasn't changed gives the same bytes, with all of its empty steps.
void lcStepsTests::StepsSaveUnchanged()
{
	for (const char* End : { "", "0 STEP\r\n", "0 STEP\r\n0 STEP\r\n" })
	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load("0 empty\n"));

		QFile File(Test.FilePath("steps.mpd")), Saved(Test.FilePath("saved.mpd"));
		QVERIFY(File.open(QIODevice::WriteOnly));
		File.write("0 FILE main.ldr\r\n0 main\r\n0 Name: main.ldr\r\n0 Author: \r\n" + lcStepsLine(1) + "0 STEP\r\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\r\n" + End + "0 NOFILE\r\n" +
			"0 FILE sub.ldr\r\n0 sub\r\n0 Name: sub.ldr\r\n0 Author: \r\n" + lcStepsLine(2) + End + "0 NOFILE\r\n");
		File.close();

		MCP_VERIFY(Test.Call("open_project", { { "path", File.fileName() }, { "discard_changes", true } }));
		MCP_VERIFY(Test.Call("save_project", { { "path", Saved.fileName() } }));

		QVERIFY(File.open(QIODevice::ReadOnly) && Saved.open(QIODevice::ReadOnly));
		QCOMPARE(Saved.readAll(), File.readAll());
	}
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
	lcModel Copy("copy.ldr", lcGetActiveProject(), false);
	QVERIFY(Copy.LoadLDraw(Buffer, lcGetActiveProject()));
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
	QCOMPARE(QString("%1 at %2").arg(lcGetPieceSteps(Model), QString::number(lcGetFileSteps(Lines))), Steps);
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

	// It has no pieces anymore.
	AddRow("step is deleted", [](lcModel* Model) { lcSelectSteps(Model, { 1, 2 }); Model->DeleteSelectedObjects(); Model->RemoveStepAction(1); }, lcStepsLine(3) + Second + End);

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

void lcStepsTests::RotationStepsFollow_data()
{
	QTest::addColumn<QByteArray>("Lines");
	QTest::addColumn<QVector<int>>("Steps");
	QTest::addColumn<QByteArray>("Result");
	QTest::addColumn<int>("Removed");

	const QByteArray First("0 ROTSTEP 1 1 1 REL\r\n");
	const QByteArray Second("0 ROTSTEP 2 2 2 REL\r\n");
	const QByteArray Step("0 STEP\r\n");
	const QByteArray P1 = lcStepsLine(1);
	const QByteArray P2 = lcStepsLine(2);
	const QByteArray P3 = lcStepsLine(3);
	const QByteArray P4 = lcStepsLine(4);

	// The new steps of the pieces in the order of the file, 0 deletes one.
	const QByteArray Two = P1 + First + P2 + Second + P3;
	QTest::newRow("all move") << Two << QVector<int>{ 2, 3, 4 } << Step + P1 + First + P2 + Second + P3 << 0;
	QTest::newRow("later ones move") << Two << QVector<int>{ 1, 3, 4 } << P1 + First + Step + P2 + Second + P3 << 0;
	QTest::newRow("change places") << Two << QVector<int>{ 1, 3, 2 } << P1 + First + P3 + Step + P2 + Second << 0;
	QTest::newRow("opposite order") << Two << QVector<int>{ 3, 2, 1 } << P3 + Step + P2 + Second + P1 + First << 0;
	QTest::newRow("same step") << Two << QVector<int>{ 2, 2, 3 } << Step + P2 + P1 + Second + P3 << 1;
	QTest::newRow("delete") << Two << QVector<int>{ 1, 0, 3 } << P1 + First + Step + P3 << 1;
	QTest::newRow("delete and move") << Two << QVector<int>{ 0, 1, 2 } << P2 + Second + P3 << 1;

	const QByteArray Pair = P1 + P2 + Step + P3 + Second + P4;
	QTest::newRow("behind a step") << Pair << QVector<int>{ 1, 2, 3, 4 } << P1 + Step + P2 + Step + P3 + Second + P4 << 0;

	const QByteArray After = P1 + P2 + P3 + Step + Second + P4;
	QTest::newRow("most pieces") << After << QVector<int>{ 1, 4, 4, 2 } << P1 + Step + P4 + Step + Step + P2 + P3 + Step + Second << 0;
	QTest::newRow("first of equal steps") << After << QVector<int>{ 3, 4, 2, 5 } << Step + P3 + Step + Second + P1 + Step + P2 + Step + P4 << 0;

	// The step before it has no pieces.
	const QByteArray Empty = P1 + First + Second + P2 + Step + P3;
	QTest::newRow("empty step") << Empty << QVector<int>{ 1, 4, 5 } << P1 + First + Second + Step + P2 + Step + P3 << 0;
	QTest::newRow("empty step moves") << Empty << QVector<int>{ 2, 4, 5 } << Step + P1 + First + Second + P2 + Step + P3 << 0;
	QTest::newRow("empty step gets a piece") << Empty << QVector<int>{ 1, 2, 3 } << P1 + First + P2 + Step + P3 << 1;

	// The first one doesn't end a step, and doesn't have to do so if the pieces move.
	QTest::newRow("before the first piece") << First + P1 + Step + P2 << QVector<int>{ 2, 1 } << First + P2 + Step + P1 << 0;
}

static int lcGetRemovedRotations(const lcMcpToolResult& Result)
{
	const QJsonObject Data = Result.Data.toObject();
	const int Count = Data["removed_rotations"].toInt(-1);

	return Result.Text.contains(QString("%1 rotation steps (ROTSTEP) were removed").arg(Count)) == (Count > 0) && Data.contains("warnings") ? Count : -1;
}

// The rotation follows the pieces of its step if they get another number.
void lcStepsTests::RotationStepsFollow()
{
	QFETCH(QByteArray, Lines);
	QFETCH(QVector<int>, Steps);
	QFETCH(QByteArray, Result);
	QFETCH(int, Removed);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n0 Author: \n" + Lines));

	lcModel* const Model = Test.GetModel();
	const QJsonArray Ids = Test.GetIds();
	QJsonArray Ops;

	for (int Index = 0; Index < Steps.size(); Index++)
	{
		if (!Steps[Index])
			Ops.append(QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[Index] } } });
		else if (static_cast<lcStep>(Steps[Index]) != Model->GetPieces()[Index]->GetStepShow())
			Ops.append(QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Ids[Index] } }, { "step", Steps[Index] } });
	}

	const lcMcpToolResult Edited = Test.Edit(Ops);
	MCP_VERIFY(Edited);
	QCOMPARE(lcGetStepsLines(Model), Result);
	QCOMPARE(lcGetRemovedRotations(Edited), Removed);

	Model->UndoAction();
	QCOMPARE(lcGetStepsLines(Model), Lines);
	Model->RedoAction();
	QCOMPARE(lcGetStepsLines(Model), Result);
}

// The steps of a file: the colors of their pieces, and the step that each ROTSTEP line ends, or 0 for one that doesn't end a step.
struct lcStepsContent
{
	std::map<int, std::vector<int>> Pieces;
	std::map<QByteArray, int> Rotations;
};

static lcStepsContent lcParseSteps(const QByteArray& Lines)
{
	lcStepsContent Content;
	int Step = 1;
	bool AfterStep = true;

	for (const QByteArray& Line : Lines.split('\n'))
	{
		if (Line.startsWith("1 "))
		{
			Content.Pieces[Step].push_back(Line.split(' ')[1].toInt());
			AfterStep = false;
		}
		else if (Line.startsWith("0 STEP"))
		{
			Step++;
			AfterStep = true;
		}
		else if (Line.startsWith("0 ROTSTEP"))
		{
			if (!AfterStep)
				Step++;

			Content.Rotations[Line] = Step - 1;
			AfterStep = false;
		}
	}

	return Content;
}

// Random files and changes, each rotation has to end the step with most of its pieces, and never one that has none of them.
void lcStepsTests::RotationStepsRandom()
{
	constexpr unsigned int PieceCount = 8;
	std::mt19937 Generator(3);
	const auto Random = [&Generator](unsigned int Count) { return static_cast<unsigned int>(Generator() % Count); };
	int KeptCount = 0;
	int RemovedCount = 0;
	int EmptyCount = 0;

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcStepsLine(1)));

	for (int FileIndex = 0; FileIndex < 100; FileIndex++)
	{
		QByteArray Lines;
		int RotationIndex = 0;

		for (unsigned int Color = 1; Color <= PieceCount + 1; Color++)
		{
			for (unsigned int Count = Random(3); Count; Count--)
			{
				const unsigned int Type = Random(5);

				if (Type < 2)
					Lines += "0 STEP\r\n";
				else if (Type < 4)
					Lines += "0 ROTSTEP " + QByteArray::number(++RotationIndex) + " 0 0 ABS\r\n";
				else
					Lines += "0 // " + QByteArray::number(Random(1000)) + "\r\n";
			}

			if (Color <= PieceCount)
				Lines += lcStepsLine(static_cast<int>(Color));
		}

		MCP_VERIFY(Test.Call("put_model", { { "name", "main.ldr" }, { "ldraw", QString::fromLatin1("0 main\r\n0 Author: \r\n" + Lines) }, { "replace", true } }));

		lcModel* const Model = Test.GetModel();
		const lcStepsContent Original = lcParseSteps(Lines);
		QCOMPARE(lcGetStepsLines(Model), Lines);

		for (int ChangeIndex = 0; ChangeIndex < 30; ChangeIndex++)
		{
			lcChangeSteps(Model, Generator, PieceCount);

			const QByteArray SavedLines = lcGetStepsLines(Model);
			const lcStepsContent Saved = lcParseSteps(SavedLines);
			std::map<int, std::vector<int>> Pieces;
			std::map<int, int> ColorSteps;

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				Pieces[static_cast<int>(Piece->GetStepShow())].push_back(static_cast<int>(Piece->GetColorCode()));

				if (Piece->GetOriginalFileLine() >= 0)
					ColorSteps[static_cast<int>(Piece->GetColorCode())] = static_cast<int>(Piece->GetStepShow());
			}

			QVERIFY2(Saved.Pieces == Pieces, SavedLines.constData());
			QCOMPARE(Model->GetStepRotationCount(), Saved.Rotations.size());

			std::map<QByteArray, std::pair<int, int>> Targets; // The step and the number of pieces that were in the step of the rotation.
			std::map<int, int> LargestCounts;

			for (const auto& [Rotation, Step] : Original.Rotations)
			{
				const auto StepPieces = Original.Pieces.find(Step);
				std::map<int, int> Counts;

				if (StepPieces != Original.Pieces.end())
					for (int Color : StepPieces->second)
						if (ColorSteps.find(Color) != ColorSteps.end())
							Counts[ColorSteps[Color]]++;

				std::pair<int, int>& Target = Targets[Rotation];

				for (const auto& [NewStep, Count] : Counts)
					if (Count > Target.second)
						Target = { NewStep, Count };

				LargestCounts[Target.first] = std::max(LargestCounts[Target.first], Target.second);
			}

			for (const auto& [Rotation, Step] : Original.Rotations)
			{
				const auto SavedRotation = Saved.Rotations.find(Rotation);
				const QByteArray Message = Rotation + "\n" + Lines + "\n" + SavedLines;

				if (!Step)
					QVERIFY2(SavedRotation != Saved.Rotations.end() && !SavedRotation->second, Message.constData());
				else if (Original.Pieces.find(Step) == Original.Pieces.end())
				{
					QVERIFY2(SavedRotation == Saved.Rotations.end() || (SavedRotation->second && Pieces.find(SavedRotation->second) == Pieces.end()), Message.constData());
					EmptyCount += SavedRotation != Saved.Rotations.end();
				}
				else if (SavedRotation != Saved.Rotations.end())
				{
					QVERIFY2(SavedRotation->second == Targets[Rotation].first && Targets[Rotation].second == LargestCounts[SavedRotation->second], Message.constData());
					KeptCount++;
				}
				else if (Targets[Rotation].first)
				{
					// Only if another one ends the same step.
					QVERIFY2(std::any_of(Saved.Rotations.begin(), Saved.Rotations.end(), [&](const auto& Other) { return Other.second == Targets[Rotation].first; }), Message.constData());
					RemovedCount++;
				}
				else
					RemovedCount++;
			}
		}

		while (Model->CanUndo())
			Model->UndoAction();

		QCOMPARE(lcGetStepsLines(Model), Lines);
	}

	QVERIFY2(KeptCount > 1000 && RemovedCount > 100 && EmptyCount > 100, qPrintable(QString("%1 %2 %3").arg(KeptCount).arg(RemovedCount).arg(EmptyCount)));
}

// Commands of the window and tools say if a rotation is removed.
void lcStepsTests::RotationStepsWarning()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcStepsLine(1) + "0 ROTSTEP 1 0 0 ABS\n" + lcStepsLine(2) + "0 ROTSTEP 2 0 0 ABS\n" + lcStepsLine(3)));

	lcModel* const Model = Test.GetModel();
	const auto GetMessage = [&Test]() { return Test.Window->statusBar()->currentMessage(); };

	const lcMcpToolResult Inserted = Test.Call("insert_step", { { "step", 2 } });
	MCP_VERIFY(Inserted);
	QCOMPARE(lcGetRemovedRotations(Inserted), 0);
	QVERIFY(!GetMessage().contains("ROTSTEP"));
	Model->UndoAction();

	const lcMcpToolResult Removed = Test.Call("remove_step", { { "step", 1 } });
	MCP_VERIFY(Removed);
	QCOMPARE(lcGetRemovedRotations(Removed), 1);
	Model->UndoAction();
	QCOMPARE(Model->GetStepRotationCount(), size_t(2));

	// Like the timeline.
	Test.Window->statusBar()->clearMessage();
	lcMergeSteps(Model);
	QVERIFY2(GetMessage().contains("ROTSTEP") && GetMessage().contains(": 1."), qPrintable(GetMessage()));
	Model->UndoAction();

	Test.Window->statusBar()->clearMessage();
	lcSelectSteps(Model, { 1, 2 });
	Model->DeleteSelectedObjects();
	QVERIFY2(GetMessage().contains(": 2."), qPrintable(GetMessage()));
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
	Model->SetCurrentStep(3, true);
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

// Undo and redo don't leave the model at a step that only exists because of the change.
void lcStepsTests::UndoRestoresCurrentStep()
{
	QByteArray Lines("0 FILE main.ldr\n");

	for (int Layer = 0; Layer < 10; Layer++)
		Lines += "1 4 0 " + QByteArray::number(Layer * -24 - 24) + " 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Lines));

	const lcModel* const Model = Test.GetModel();
	const auto GetSteps = [Model]()
	{
		return QString("%1 of %2, %3").arg(QString::number(Model->GetCurrentStep()), QString::number(Model->GetStepCount()), QString::number(Model->GetLastStep()));
	};

	QCOMPARE(GetSteps(), QString("1 of 1, 1"));
	MCP_VERIFY(Test.Call("suggest_steps", { { "apply", true }, { "max_per_step", 1 } }));
	QCOMPARE(GetSteps(), QString("10 of 10, 10"));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetSteps(), QString("1 of 1, 1"));
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(GetSteps(), QString("10 of 10, 10"));

	// The user looks at another step meanwhile.
	MCP_VERIFY(Test.Call("set_step", { { "step", 5 } }));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetSteps(), QString("1 of 1, 1"));
	MCP_VERIFY(Test.Call("redo"));

	// Fewer steps than before.
	MCP_VERIFY(Test.Call("set_step", { { "step", 3 } }));
	MCP_VERIFY(Test.Call("suggest_steps", { { "apply", true }, { "max_per_step", 5 } }));
	QCOMPARE(GetSteps(), QString("5 of 5, 5"));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetSteps(), QString("3 of 10, 10"));

	// These don't change the current step on their own.
	MCP_VERIFY(Test.Call("insert_step", { { "step", 1 } }));
	QCOMPARE(GetSteps(), QString("3 of 11, 11"));
	MCP_VERIFY(Test.Call("set_step", { { "step", 11 } }));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetSteps(), QString("3 of 10, 10"));

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Test.GetIds()[0] } }, { "step", 20 } } }));
	MCP_VERIFY(Test.Call("set_step", { { "step", 20 } }));
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(GetSteps(), QString("3 of 10, 10"));

	// The last step can come and go with redo, too.
	MCP_VERIFY(Test.Call("remove_step", { { "step", 1 } }));
	QCOMPARE(GetSteps(), QString("3 of 9, 9"));
	MCP_VERIFY(Test.Call("undo"));
	MCP_VERIFY(Test.Call("set_step", { { "step", 10 } }));
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(GetSteps(), QString("3 of 9, 9"));
}

// The user starts a new step, adds a piece and takes it back. The next piece still gets this step.
void lcStepsTests::UndoKeepsCurrentStep()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcStepsLine(4) + "0 STEP\n" + lcStepsLine(1)));

	lcModel* const Model = Test.GetModel();
	const QJsonArray Add{ QJsonObject{ { "op", "add" }, { "part", "3001.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, -200, 0 } } } };

	Model->SetCurrentStep(3, true);
	MCP_VERIFY(Test.Edit(Add));
	QCOMPARE(Model->GetLastStep(), 3U);
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Model->GetCurrentStep(), 3U);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Model->GetCurrentStep(), 3U);

	// What the user looks at stays the same if the step is still there.
	Model->SetCurrentStep(1, true);
	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Model->GetCurrentStep(), 1U);
	MCP_VERIFY(Test.Call("redo"));
	QCOMPARE(Model->GetCurrentStep(), 1U);
}
