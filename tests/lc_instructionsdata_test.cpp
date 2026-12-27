#include "lc_global.h"
#include "lc_instructionsdata_test.h"
#include "lc_mcptestproject.h"
#include "lc_instructionsdata.h"
#include "lc_modelhistory.h"
#include "piece.h"
#include <random>

static const QByteArray gInstructionsPrefix("0 !LEOCAD INSTRUCTIONS ");

static QByteArray lcInstructionsPiece(int Color)
{
	return "1 " + QByteArray::number(Color) + " 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n";
}

static QByteArray lcGetInstructionsText(const lcModel* Model, lcStep LastStep = 0, bool SelectedOnly = false)
{
	QByteArray Text;
	QTextStream Stream(&Text, QIODevice::WriteOnly);
	Model->SaveLDraw(Stream, SelectedOnly, LastStep, lcModelSaveMode::Document);

	return Text;
}

// What is left of the lines, without the part that all of them have.
static QString lcGetInstructionsLines(const QByteArray& Text)
{
	QStringList Lines;

	for (const QByteArray& Line : Text.split('\n'))
		if (Line.startsWith(gInstructionsPrefix))
			Lines.append(QString::fromLatin1(Line.mid(gInstructionsPrefix.size()).trimmed()));

	return Lines.join(" | ");
}

static lcInstructionsStepData lcMakeInstructionsView(float Longitude, bool ThisStepOnly = false)
{
	lcInstructionsStepData Data;
	Data.View = lcInstructionsStepData::lcStepView();
	Data.View->Longitude = Longitude;
	Data.View->ThisStepOnly = ThisStepOnly;

	return Data;
}

void lcInstructionsDataTests::InstructionsRoundTrip()
{
	const QByteArray Header("0 main\r\n0 Name: main.ldr\r\n0 Author: \r\n");
	const QByteArray Settings = gInstructionsPrefix + "PAGE SIZE 297 210.5 MARGINS 1 2 3.25 4 ROWS 2 COLUMNS 3 DIRECTION VERTICAL\r\n" + gInstructionsPrefix + "SHOW STEP_NUMBER 0 PARTS_LIST 1 BOM 0 HIGHLIGHT 0\r\n";
	const QByteArray Pieces = lcInstructionsPiece(1) + "0 STEP\r\n" + lcInstructionsPiece(2) + "0 STEP\r\n" + lcInstructionsPiece(3);
	const QByteArray Steps = gInstructionsPrefix + "STEP 1 HIDDEN\r\n" + gInstructionsPrefix + "STEP 2 VIEW -30 135.5 1 ZOOM 1.25 ONLY\r\n" + gInstructionsPrefix + "STEP 2 PAGE_BREAK\r\n" + gInstructionsPrefix + "STEP 3 VIEW 30 45 0 ZOOM 1\r\n";
	const QByteArray Camera("0 !LEOCAD CAMERA FOV 30 ZNEAR 25 ZFAR 50000\r\n0 !LEOCAD CAMERA POSITION 1 0 0 TARGET_POSITION 0 0 0 UP_VECTOR 0 0 1 \r\n0 !LEOCAD CAMERA NAME cam\r\n");
	lcMcpTestWindow Test;

	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + Header + Settings + Pieces + Steps + Camera));

	lcModel* const Model = Test.GetModel();
	const QByteArray Text = lcGetInstructionsText(Model);
	QVERIFY2(Text.startsWith(Header + Settings + Pieces + Steps), Text.constData());

	const lcInstructionsModelData Data = Model->GetInstructionsData();
	QCOMPARE(Data.mSettings.Width, 297.0f);
	QCOMPARE(Data.mSettings.Height, 210.5f);
	QCOMPARE(Data.mSettings.MarginLeft, 1.0f);
	QCOMPARE(Data.mSettings.MarginTop, 2.0f);
	QCOMPARE(Data.mSettings.MarginRight, 3.25f);
	QCOMPARE(Data.mSettings.MarginBottom, 4.0f);
	QCOMPARE(Data.mSettings.Rows, 2);
	QCOMPARE(Data.mSettings.Columns, 3);
	QVERIFY(Data.mSettings.Vertical && !Data.mSettings.StepNumber && Data.mSettings.PartsList && !Data.mSettings.BillOfMaterials && !Data.mSettings.Highlight);
	QCOMPARE(Data.GetSteps().size(), size_t(3));
	QVERIFY(Data.GetStep(1).Hidden && !Data.GetStep(1).PageBreak && !Data.GetStep(1).View);
	QVERIFY(Data.GetStep(2).PageBreak && !Data.GetStep(2).Hidden);
	QVERIFY(Data.GetStep(2).View == (lcInstructionsStepData::lcStepView{ -30.0f, 135.5f, 1.0f, 1.25f, true }));
	QVERIFY(Data.GetStep(3) == lcMakeInstructionsView(45.0f));

	// Files don't change if there is nothing to save, and parts of a model don't have the data.
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model, 0, true)), QString());
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model, 1)).count("STEP "), 1);
	Model->SetInstructionsDataAction(lcInstructionsModelData(), "Clear");
	QCOMPARE(lcGetInstructionsText(Model), QByteArray(Text).replace(Settings, "").replace(Steps, ""));
}

void lcInstructionsDataTests::InstructionsLines_data()
{
	QTest::addColumn<QByteArray>("Line");
	QTest::addColumn<QString>("Saved");

	const QString Page("PAGE SIZE %1 MARGINS %2 ROWS %3 COLUMNS %4 DIRECTION HORIZONTAL");
	const QString Margins("12.7 12.7 12.7 12.7");

	QTest::newRow("empty") << QByteArray("") << "";
	QTest::newRow("unknown") << QByteArray("STYLE  1 2 3 ") << "STYLE  1 2 3";
	QTest::newRow("defaults") << QByteArray("PAGE SIZE 210 297 MARGINS 12.7 12.7 12.7 12.7 ROWS 1 COLUMNS 1 DIRECTION HORIZONTAL") << "";
	QTest::newRow("part of a page") << QByteArray("PAGE ROWS 2 NEW_WORD COLUMNS 10") << Page.arg("210 297", Margins, "2", "10");
	QTest::newRow("too many rows") << QByteArray("PAGE ROWS 1000000 COLUMNS 2") << Page.arg("210 297", Margins, "1", "2");
	QTest::newRow("negative rows") << QByteArray("PAGE ROWS -1 COLUMNS 0") << "";
	QTest::newRow("huge page") << QByteArray("PAGE SIZE 1e30 297") << "";
	QTest::newRow("not a number") << QByteArray("PAGE SIZE nan inf MARGINS nan 1 1 1") << "";
	QTest::newRow("margins without page") << QByteArray("PAGE SIZE 100 100 MARGINS 50 0 45 0") << "";
	QTest::newRow("missing margins") << QByteArray("PAGE MARGINS 1 2") << "";
	QTest::newRow("show") << QByteArray("SHOW BOM 0 NEW_WORD 1 HIGHLIGHT 2") << "SHOW STEP_NUMBER 1 PARTS_LIST 1 BOM 0 HIGHLIGHT 1";
	QTest::newRow("show without value") << QByteArray("SHOW BOM") << "";
	QTest::newRow("view") << QByteArray("STEP 2 VIEW 10 20 30") << "STEP 2 VIEW 10 20 30 ZOOM 1";
	QTest::newRow("view with new words") << QByteArray("STEP 2 VIEW 10 20 30 NEW_WORD ZOOM 1e9 ONLY") << "STEP 2 VIEW 10 20 30 ZOOM 1 ONLY";
	QTest::newRow("view with bad angle") << QByteArray("STEP 2 VIEW 91 0 0") << "";
	QTest::newRow("view without angles") << QByteArray("STEP 2 VIEW") << "";
	QTest::newRow("view with text") << QByteArray("STEP 2 VIEW a b c") << "";
	QTest::newRow("step 0") << QByteArray("STEP 0 HIDDEN") << "";
	QTest::newRow("negative step") << QByteArray("STEP -1 HIDDEN") << "";
	QTest::newRow("huge step") << QByteArray("STEP 4294967295 HIDDEN") << "";
	QTest::newRow("larger than a step") << QByteArray("STEP 99999999999 HIDDEN") << "";
	QTest::newRow("no step") << QByteArray("STEP") << "";
	QTest::newRow("unknown step word") << QByteArray("STEP 2 CALLOUT my wall.ldr") << "STEP 2 CALLOUT my wall.ldr";
	QTest::newRow("unknown word of a step without a number") << QByteArray("STEP x CALLOUT wall.ldr") << "";
}

void lcInstructionsDataTests::InstructionsLines()
{
	QFETCH(QByteArray, Line);
	QFETCH(QString, Saved);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcInstructionsPiece(1) + "0 STEP\n" + gInstructionsPrefix + Line + "\r\n" + lcInstructionsPiece(2)));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Test.GetModel())), Saved);
	QCOMPARE(Test.GetModel()->GetPieces().size(), size_t(2));
}

void lcInstructionsDataTests::InstructionsChangeSteps_data()
{
	QTest::addColumn<QByteArray>("Steps"); // P: page break, H: hidden, V: view, O: view only for this step
	QTest::addColumn<int>("Insert");
	QTest::addColumn<int>("Remove");
	QTest::addColumn<QByteArray>("Expected");

	QTest::newRow("insert first") << QByteArray("PH--") << 1 << 0 << QByteArray("-PH--");
	QTest::newRow("insert middle") << QByteArray("PH-V") << 2 << 0 << QByteArray("P-H-V");
	QTest::newRow("insert after last") << QByteArray("PH-V") << 5 << 0 << QByteArray("PH-V-");
	QTest::newRow("remove first") << QByteArray("PH-O") << 0 << 1 << QByteArray("H-O");
	QTest::newRow("remove middle") << QByteArray("PH-O") << 0 << 2 << QByteArray("P-O");
	QTest::newRow("remove last") << QByteArray("PH-O") << 0 << 4 << QByteArray("PH-");
	QTest::newRow("remove after last") << QByteArray("PH-V") << 0 << 5 << QByteArray("PH-V");
	QTest::newRow("view stays") << QByteArray("-V--") << 0 << 2 << QByteArray("-V-");
	QTest::newRow("view of last step") << QByteArray("---V") << 0 << 4 << QByteArray("---");
	QTest::newRow("view before other view") << QByteArray("-VV-") << 0 << 2 << QByteArray("-V-");
	QTest::newRow("view only for step") << QByteArray("-O--") << 0 << 2 << QByteArray("---");
	QTest::newRow("view after view only for step") << QByteArray("-VOO-") << 0 << 2 << QByteArray("-OOV");
	QTest::newRow("view with only others") << QByteArray("-VOO") << 0 << 2 << QByteArray("-OO");
}

void lcInstructionsDataTests::InstructionsChangeSteps()
{
	QFETCH(QByteArray, Steps);
	QFETCH(int, Insert);
	QFETCH(int, Remove);
	QFETCH(QByteArray, Expected);

	QByteArray Lines("0 FILE main.ldr\n0 main\n");
	lcInstructionsModelData Data;

	for (int Index = 0; Index < Steps.size(); Index++)
	{
		const char Type = Steps[Index];
		lcInstructionsStepData Step = Type == 'V' || Type == 'O' ? lcMakeInstructionsView(static_cast<float>(Index), Type == 'O') : lcInstructionsStepData();

		Step.PageBreak = Type == 'P';
		Step.Hidden = Type == 'H';
		Data.SetStep(static_cast<lcStep>(Index + 1), Step);
		Lines += lcInstructionsPiece(Index) + "0 STEP\n";
	}

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Lines));

	lcModel* const Model = Test.GetModel();
	Model->SetInstructionsDataAction(Data, "Data");
	const QByteArray Before = lcGetInstructionsText(Model);

	if (Insert)
		Model->InsertStepAction(static_cast<lcStep>(Insert));
	else
		Model->RemoveStepAction(static_cast<lcStep>(Remove));

	QByteArray Result;

	for (int Index = 0; Index < Expected.size(); Index++)
	{
		const lcInstructionsStepData Step = Model->GetInstructionsData().GetStep(static_cast<lcStep>(Index + 1));

		Result += Step.PageBreak ? 'P' : Step.Hidden ? 'H' : !Step.View ? '-' : Step.View->ThisStepOnly ? 'O' : 'V';
	}

	QCOMPARE(Result, Expected);
	QVERIFY(Model->GetInstructionsData().GetSteps().empty() || Model->GetInstructionsData().GetSteps().rbegin()->first <= static_cast<lcStep>(Expected.size()));

	if (QTest::currentDataTag() == QByteArray("view stays"))
		QCOMPARE(Model->GetInstructionsData().GetStep(2).View->Longitude, 1.0f);

	while (Model->CanUndo() && Model->GetUndoDescription() != "Data")
		Model->UndoAction();

	QCOMPARE(lcGetInstructionsText(Model), Before);
}

void lcInstructionsDataTests::InstructionsUndo()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcInstructionsPiece(1) + "0 STEP\n" + lcInstructionsPiece(2) + "0 STEP\n" + lcInstructionsPiece(3)));

	lcModel* const Model = Test.GetModel();
	const QByteArray Empty = lcGetInstructionsText(Model);
	lcInstructionsModelData Data;

	// Nothing to undo if nothing has changed.
	Model->SetInstructionsDataAction(Data, "Data");
	QVERIFY(!Model->CanUndo());

	Data.mSettings.Rows = 2;
	Data.SetStep(2, lcMakeInstructionsView(90.0f));
	Data.SetStep(3, lcInstructionsStepData());
	Model->SetInstructionsDataAction(Data, "Data");
	QCOMPARE(Data.GetSteps().size(), size_t(1));
	QVERIFY(Model->GetInstructionsData() == Data);
	QVERIFY(Model->IsModified());

	const QByteArray Text = lcGetInstructionsText(Model);
	QVERIFY(Text != Empty);
	Model->UndoAction();
	QCOMPARE(lcGetInstructionsText(Model), Empty);
	QVERIFY(!Model->IsModified());
	Model->RedoAction();
	QCOMPARE(lcGetInstructionsText(Model), Text);

	// Other changes keep the data.
	Model->SetSelectionAndFocusAction({ Model->GetPieces()[1].get() }, nullptr, 0, lcSelectionMode::Single);
	Model->MoveSelectedObjects(lcVector3(20.0f, 0.0f, 0.0f), lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
	QVERIFY(Model->GetInstructionsData() == Data);
	Model->UndoAction();
	QVERIFY(Model->GetInstructionsData() == Data);

	// A step from the timeline.
	Model->InsertStepAndMoveSelectedPieces(1);
	QVERIFY(Model->GetInstructionsData().GetStep(3).View.has_value());
	Model->UndoAction();
	QCOMPARE(lcGetInstructionsText(Model), Text);

	// New steps don't have the data of the old ones, but the pages stay.
	QVERIFY(Model->SetSuggestedStepsAction({ 1, 1, 2 }));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), QString("PAGE SIZE 210 297 MARGINS 12.7 12.7 12.7 12.7 ROWS 2 COLUMNS 1 DIRECTION HORIZONTAL"));
	Model->UndoAction();
	QCOMPARE(lcGetInstructionsText(Model), Text);
}

void lcInstructionsDataTests::InstructionsRandomChanges()
{
	QByteArray Lines("0 FILE main.ldr\n0 main\n");

	for (int Index = 0; Index < 6; Index++)
		Lines += lcInstructionsPiece(Index) + "0 STEP\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Lines));

	lcModel* const Model = Test.GetModel();
	std::vector<QByteArray> Texts = { lcGetInstructionsText(Model) };
	std::mt19937 Generator(1);
	const auto Random = [&Generator](unsigned int Count) { return static_cast<quint32>(Generator() % Count); };

	for (int ChangeIndex = 0; ChangeIndex < 200; ChangeIndex++)
	{
		const quint64 Revision = Model->GetCurrentHistoryHeadRevision();

		if (Random(3) == 0 && Model->GetLastStep() < 15)
			Model->InsertStepAction(Random(8) + 1);
		else if (Random(3) == 0)
			Model->RemoveStepAction(Random(8) + 1);
		else
		{
			lcInstructionsModelData Data = Model->GetInstructionsData();
			lcInstructionsStepData Step;

			if (Random(2))
				Step = lcMakeInstructionsView(static_cast<float>(Random(90)), Random(2) != 0);

			Step.PageBreak = Random(2) != 0;
			Step.Hidden = Random(4) == 0;
			Data.SetStep(Random(8) + 1, Step);
			Model->SetInstructionsDataAction(Data, "Data");
		}

		if (Model->GetCurrentHistoryHeadRevision() != Revision)
			Texts.push_back(lcGetInstructionsText(Model));

		// The file has the same data.
		QByteArray Text = lcGetInstructionsText(Model);
		QBuffer Buffer(&Text);
		Buffer.open(QIODevice::ReadOnly);
		lcModel Copy("main.ldr", gApplication->mProject, false);
		Copy.LoadLDraw(Buffer, gApplication->mProject);

		// Without the steps that the model doesn't have any more.
		lcInstructionsModelData Saved = Model->GetInstructionsData();

		for (lcStep Step = Model->GetLastStep() + 1; Step < 40; Step++)
			Saved.SetStep(Step, lcInstructionsStepData());

		QVERIFY(Copy.GetInstructionsData() == Saved);
	}

	QVERIFY(Texts.size() > 100);

	for (size_t Index = Texts.size() - 1; Index > 0; Index--)
	{
		QCOMPARE(lcGetInstructionsText(Model), Texts[Index]);
		Model->UndoAction();
	}

	QCOMPARE(lcGetInstructionsText(Model), Texts[0]);
	QVERIFY(!Model->CanUndo());
}

void lcInstructionsDataTests::InstructionsReplacedModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcInstructionsPiece(1) + gInstructionsPrefix + "STEP 1 HIDDEN\n0 FILE wall.ldr\n0 wall\n" + lcInstructionsPiece(1) + gInstructionsPrefix + "STEP 1 PAGE_BREAK\n"));

	const std::vector<std::unique_ptr<lcModel>>& Models = gApplication->mProject->GetModels();
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Models[0].get())), QString("STEP 1 HIDDEN"));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Models[1].get())), QString("STEP 1 PAGE_BREAK"));

	MCP_VERIFY(Test.Call("put_model", { { "name", "wall.ldr" }, { "ldraw", QString::fromLatin1(lcInstructionsPiece(2) + gInstructionsPrefix + "STEP 1 VIEW 1 2 3\n") }, { "replace", true } }));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Models[1].get())), QString("STEP 1 VIEW 1 2 3 ZOOM 1"));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Models[0].get())), QString("STEP 1 HIDDEN"));
	QVERIFY(Test.GetLDraw({ { "model", "wall.ldr" } }).contains("INSTRUCTIONS STEP 1 VIEW 1 2 3 ZOOM 1"));
}

// The lines of steps that no model has can't use up the memory, and don't make edits slow.
void lcInstructionsDataTests::InstructionsManySteps()
{
	QByteArray Lines;

	for (int Step = 1; Step <= 20000; Step++)
		Lines += gInstructionsPrefix + "STEP " + QByteArray::number(Step) + " HIDDEN\r\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcInstructionsPiece(1) + "0 STEP\n" + lcInstructionsPiece(2) + Lines + gInstructionsPrefix + "STEP 4294967294 PAGE_BREAK\r\n"));

	lcModel* const Model = Test.GetModel();
	const std::map<lcStep, lcInstructionsStepData>& Steps = Model->GetInstructionsData().GetSteps();

	QCOMPARE(Steps.size(), size_t(10000));
	QCOMPARE(Steps.rbegin()->first, lcStep(10000));

	const std::vector<QString> Warnings = gApplication->mProject->GetLoadWarningDetails();
	QCOMPARE(Warnings.size(), size_t(1));
	QVERIFY2(Warnings.front().contains("main.ldr") && Warnings.front().contains("10000"), qPrintable(Warnings.front()));

	// Copies share their steps until one of them changes.
	lcInstructionsModelData Copy = Model->GetInstructionsData();
	QCOMPARE(&Copy.GetSteps(), &Steps);

	Copy.SetStep(1, lcInstructionsStepData());
	QVERIFY(&Copy.GetSteps() != &Steps);
	QCOMPARE(Copy.GetSteps().size(), size_t(9999));
	QCOMPARE(Steps.size(), size_t(10000));
}

// Undo brings pieces back and what was set for their steps, but files only have the steps that are there.
void lcInstructionsDataTests::InstructionsAfterLastStep()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcInstructionsPiece(1) + "0 STEP\n" + lcInstructionsPiece(2) + "0 STEP\n" + lcInstructionsPiece(3) + gInstructionsPrefix + "STEP 2 PAGE_BREAK\r\n" + gInstructionsPrefix + "STEP 3 HIDDEN\r\n"));

	lcModel* const Model = Test.GetModel();
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), QString("STEP 2 PAGE_BREAK | STEP 3 HIDDEN"));

	Model->SetSelectionAndFocusAction({ Model->GetPieces().back().get() }, nullptr, 0, lcSelectionMode::Single);
	Model->DeleteSelectedObjects();
	QCOMPARE(Model->GetLastStep(), lcStep(2));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), QString("STEP 2 PAGE_BREAK"));

	Model->UndoAction();
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), QString("STEP 2 PAGE_BREAK | STEP 3 HIDDEN"));
}

void lcInstructionsDataTests::InstructionsMirroredModel_data()
{
	QTest::addColumn<QVector<double>>("Axis");
	QTest::addColumn<QString>("View");

	QTest::newRow("x") << QVector<double>{ 1.0, 0.0, 0.0 } << "20 -30 -10";
	QTest::newRow("z") << QVector<double>{ 0.0, 0.0, 1.0 } << "20 150 -10";
	QTest::newRow("y") << QVector<double>{ 0.0, 1.0, 0.0 } << "-20 30 170";
}

// A mirrored copy of a submodel has the same instructions, seen from the mirrored direction.
void lcInstructionsDataTests::InstructionsMirroredModel()
{
	QFETCH(QVector<double>, Axis);
	QFETCH(QString, View);

	// The slope makes the submodel different from its mirror image.
	const QByteArray Settings = gInstructionsPrefix + "PAGE SIZE 148 210 MARGINS 10 10 10 10 ROWS 2 COLUMNS 1 DIRECTION VERTICAL\r\n";
	const QByteArray Wall = "0 FILE wall.ldr\r\n" + Settings + "1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\r\n0 STEP\r\n1 2 10 -24 30 1 0 0 0 1 0 0 0 1 3024.dat\r\n1 4 -30 -8 -10 0 0 1 0 1 0 -1 0 0 3005.dat\r\n";
	const QByteArray Steps = gInstructionsPrefix + "STEP 1 VIEW %1 ZOOM 1.5\r\n" + gInstructionsPrefix + "STEP 2 PAGE_BREAK\r\n";
	lcMcpTestWindow Test;

	QVERIFY(Test.Load("0 FILE main.ldr\r\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 wall.ldr\r\n" + Wall + QByteArray(Steps).replace("%1", "20 30 10")));

	const QJsonArray JsonAxis{ Axis[0], Axis[1], Axis[2] };
	const double Id = static_cast<uint32_t>(Test.GetModel()->GetPieces().front()->GetId());

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", QJsonArray{ Id } }, { "axis", JsonAxis }, { "center", QJsonArray{ 0, 0, 0 } }, { "copy", true } } }));
	QCOMPARE(gApplication->mProject->GetModels().size(), size_t(3));

	const QString Lines = lcGetInstructionsLines(lcGetInstructionsText(gApplication->mProject->GetModels().back().get()));
	const QString Expected = lcGetInstructionsLines(Settings + Steps).replace("%1", View);

	// Another axis can be used for the copy if the piece is turned.
	QCOMPARE(Lines, Expected);
}

// Lines that a later version adds are written back, and the ones for a step stay with it.
void lcInstructionsDataTests::InstructionsOfLaterVersions()
{
	const QByteArray Style = gInstructionsPrefix + "STYLE FONT Arial 12\r\n" + gInstructionsPrefix + "PAGE_ITEM 3 TEXT  Hello  World\r\n";
	const QByteArray Steps = gInstructionsPrefix + "STEP 2 PAGE_BREAK\r\n" + gInstructionsPrefix + "STEP 2 CALLOUT wall.ldr\r\n" + gInstructionsPrefix + "STEP 2 ARROW 1 2 3\r\n";
	lcMcpTestWindow Test;

	QVERIFY(Test.Load("0 FILE main.ldr\r\n0 main\r\n0 Name: main.ldr\r\n0 Author: \r\n" + Style + lcInstructionsPiece(1) + "0 STEP\r\n" + lcInstructionsPiece(2) + Steps +
		"0 FILE wall.ldr\r\n" + lcInstructionsPiece(1) + gInstructionsPrefix + "NEW wall\r\n"));

	lcModel* const Model = Test.GetModel();
	const QByteArray Text = lcGetInstructionsText(Model);

	QVERIFY2(Text.contains(Style) && Text.endsWith(Steps), Text.constData());
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(gApplication->mProject->GetModel("wall.ldr"))), QString("NEW wall"));

	Model->InsertStepAction(1);
	QCOMPARE(lcGetInstructionsText(Model).count("INSTRUCTIONS STEP 3 "), 3);

	Model->UndoAction();
	QCOMPARE(lcGetInstructionsText(Model), Text);
}

// There is a limit for them too.
void lcInstructionsDataTests::InstructionsManyUnknownLines()
{
	QByteArray Lines;

	for (int Line = 0; Line < 5000; Line++)
		Lines += gInstructionsPrefix + "STYLE " + QByteArray::number(Line) + "\r\n" + gInstructionsPrefix + "STEP 1 CALLOUT " + QByteArray::number(Line) + "\r\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + lcInstructionsPiece(1) + Lines));
	QCOMPARE(lcGetInstructionsText(Test.GetModel()).count("INSTRUCTIONS"), 1000);
	QCOMPARE(gApplication->mProject->GetLoadWarningDetails().size(), size_t(1));
}
