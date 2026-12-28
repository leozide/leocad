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
		QVERIFY(Copy.LoadLDraw(Buffer, gApplication->mProject));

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
		Lines += gInstructionsPrefix + "STYLE " + QByteArray::number(Line) + "\r\n" + gInstructionsPrefix + "STEP 1 ARROW " + QByteArray::number(Line) + "\r\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + lcInstructionsPiece(1) + Lines));
	QCOMPARE(lcGetInstructionsText(Test.GetModel()).count("INSTRUCTIONS"), 1000);
	QCOMPARE(gApplication->mProject->GetLoadWarningDetails().size(), size_t(1));
}

static QByteArray lcInstructionsSubModel(int Height, const QByteArray& Name)
{
	return "1 16 0 " + QByteArray::number(Height * -24) + " 0 1 0 0 0 1 0 0 0 1 " + Name + "\r\n";
}

void lcInstructionsDataTests::InstructionsCallouts()
{
	const QByteArray Steps = gInstructionsPrefix + "STEP 1 VIEW 30 135 0 ZOOM 1\r\n" + gInstructionsPrefix + "STEP 1 PAGE_BREAK\r\n" + gInstructionsPrefix + "STEP 1 CALLOUT my  side wall.ldr\r\n" + gInstructionsPrefix + "STEP 1 CALLOUT door.ldr\r\n" +
		gInstructionsPrefix + "STEP 1 ARROW 1 2 3\r\n" + gInstructionsPrefix + "STEP 3 CALLOUT door.ldr\r\n";
	lcMcpTestWindow Test;

	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + lcInstructionsSubModel(0, "my  side wall.ldr") + lcInstructionsSubModel(1, "door.ldr") + "0 STEP\r\n" + lcInstructionsPiece(1) + "0 STEP\r\n" + lcInstructionsSubModel(2, "door.ldr") + Steps +
		"0 FILE my  side wall.ldr\r\n" + lcInstructionsPiece(1) + "0 FILE door.ldr\r\n" + lcInstructionsPiece(1)));

	lcModel* const Model = Test.GetModel();
	const QByteArray Text = lcGetInstructionsText(Model);
	lcInstructionsModelData Data = Model->GetInstructionsData();

	QVERIFY2(Text.endsWith(Steps), Text.constData());
	QCOMPARE(Data.GetStep(1).Callouts, QStringList({ "my  side wall.ldr", "door.ldr" }));
	QVERIFY(Data.HasCallouts() && Data.GetStep(3).HasCallout("DOOR.ldr") && !Data.GetStep(2).HasCallout("door.ldr"));

	lcInstructionsStepData Step = Data.GetStep(1);

	Step.SetCallout("Door.ldr", true);
	QVERIFY(Step == Data.GetStep(1));
	Step.SetCallout("Door.ldr", false);
	Data.SetStep(1, Step);
	Data.SetStep(3, lcInstructionsStepData());
	Model->SetInstructionsDataAction(Data, "Data");
	QVERIFY(lcGetInstructionsText(Model).endsWith("STEP 1 CALLOUT my  side wall.ldr\r\n" + gInstructionsPrefix + "STEP 1 ARROW 1 2 3\r\n"));

	Model->UndoAction();
	QCOMPARE(lcGetInstructionsText(Model), Text);
}

void lcInstructionsDataTests::InstructionsCalloutLimits()
{
	QByteArray Lines = gInstructionsPrefix + "STEP 2 CALLOUT\r\n" + gInstructionsPrefix + "STEP 2 CALLOUT " + QByteArray(300, 'a') + "\r\n";

	for (int Line = 0; Line < 5000; Line++)
		Lines += gInstructionsPrefix + "STEP 1 CALLOUT " + QByteArray::number(Line) + ".ldr\r\n";

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + lcInstructionsPiece(1) + "0 STEP\r\n" + lcInstructionsPiece(1) + Lines));
	QCOMPARE(Test.GetModel()->GetInstructionsData().GetStep(1).Callouts.size(), lcInstructionsMaxCallouts);
	QVERIFY(Test.GetModel()->GetInstructionsData().GetStep(2) == lcInstructionsStepData());
	QCOMPARE(gApplication->mProject->GetLoadWarningDetails().size(), size_t(2)); // One for the names and one for the number of callouts.
}

void lcInstructionsDataTests::InstructionsCalloutsRemoveStep_data()
{
	QTest::addColumn<int>("Remove");
	QTest::addColumn<QString>("Expected");

	// The callouts go where the pieces go, which is the step before.
	QTest::newRow("first") << 1 << "STEP 1 CALLOUT wall.ldr | STEP 1 CALLOUT door.ldr | STEP 2 CALLOUT wall.ldr";
	QTest::newRow("second") << 2 << "STEP 1 CALLOUT door.ldr | STEP 1 CALLOUT wall.ldr | STEP 2 CALLOUT wall.ldr";
	QTest::newRow("same callout") << 3 << "STEP 1 CALLOUT door.ldr | STEP 2 CALLOUT wall.ldr";
	QTest::newRow("after the last") << 4 << "STEP 1 CALLOUT door.ldr | STEP 2 CALLOUT wall.ldr | STEP 3 CALLOUT wall.ldr";
}

void lcInstructionsDataTests::InstructionsCalloutsRemoveStep()
{
	QFETCH(int, Remove);
	QFETCH(QString, Expected);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcInstructionsSubModel(0, "door.ldr") + "0 STEP\n" + lcInstructionsSubModel(1, "wall.ldr") + "0 STEP\n" + lcInstructionsSubModel(2, "wall.ldr") +
		gInstructionsPrefix + "STEP 1 CALLOUT door.ldr\n" + gInstructionsPrefix + "STEP 2 CALLOUT wall.ldr\n" + gInstructionsPrefix + "STEP 3 CALLOUT wall.ldr\n" +
		"0 FILE wall.ldr\n" + lcInstructionsPiece(1) + "0 FILE door.ldr\n" + lcInstructionsPiece(1)));

	lcModel* const Model = Test.GetModel();
	const QByteArray Text = lcGetInstructionsText(Model);

	Model->RemoveStepAction(static_cast<lcStep>(Remove));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), Expected);

	// Each callout is at a step that has a piece for it.
	for (const auto& [Step, Data] : Model->GetInstructionsData().GetSteps())
		for (const QString& Callout : Data.Callouts)
			QVERIFY(std::any_of(Model->GetPieces().begin(), Model->GetPieces().end(), [Step = Step, &Callout](const std::unique_ptr<lcPiece>& Piece) { return Piece->GetStepShow() == Step && Piece->GetID() == Callout; }));

	if (Model->CanUndo())
		Model->UndoAction();

	QCOMPARE(lcGetInstructionsText(Model), Text);
}

// The version before callouts reads these lines like any others that it doesn't know. Words that no version knows do the same here.
void lcInstructionsDataTests::InstructionsNewLinesInOldVersion()
{
	const QList<QPair<QByteArray, QByteArray>> Words = { { " CALLOUT ", " LATER_WORD_1 " } };
	const QByteArray Lines = gInstructionsPrefix + "STEP 1 VIEW 30 135 0 ZOOM 1\r\n" + gInstructionsPrefix + "STEP 1 HIDDEN\r\n" + gInstructionsPrefix + "STEP 1 CALLOUT side wall.ldr\r\n" + gInstructionsPrefix + "STEP 2 CALLOUT side wall.ldr\r\n";
	const QByteArray Models("0 FILE side wall.ldr\r\n" + lcInstructionsPiece(1));
	const QByteArray Main = "0 FILE main.ldr\r\n" + lcInstructionsSubModel(0, "side wall.ldr") + "0 STEP\r\n" + lcInstructionsSubModel(1, "side wall.ldr");
	QByteArray OldLines = Lines;

	for (const QPair<QByteArray, QByteArray>& Word : Words)
		OldLines.replace(Word.first, Word.second);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(Main + OldLines + Models));

	lcModel* const Model = Test.GetModel();

	QVERIFY(!Model->GetInstructionsData().HasCallouts());
	Model->InsertStepAction(1);
	Model->UndoAction();
	Model->SetSelectionAndFocusAction({ Model->GetPieces()[1].get() }, nullptr, 0, lcSelectionMode::Single);
	Model->MoveSelectedObjects(lcVector3(20.0f, 0.0f, 0.0f), lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);

	QByteArray Saved = lcGetInstructionsText(Model);

	for (const QPair<QByteArray, QByteArray>& Word : Words)
		Saved.replace(Word.second, Word.first);

	QVERIFY2(Saved.endsWith(Lines), Saved.constData());
}

// Changes the list of submodels like a user, and returns the texts of the messages after that.
static QStringList lcEditInstructionsModels(const std::function<void(QListWidget*)>& Edit)
{
	QStringList Messages;
	QTimer Timer;

	QObject::connect(&Timer, &QTimer::timeout, [&]()
	{
		if (QMessageBox* const Message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
		{
			Messages.append(Message->text());
			Message->accept();
		}
		else if (QDialog* const Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
		{
			Edit(Dialog->findChild<QListWidget*>("ModelList"));
			Dialog->accept();
		}
	});

	Timer.start(10);
	gApplication->mProject->ShowModelListDialog();

	return Messages;
}

static QListWidgetItem* lcFindInstructionsModel(QListWidget* List, const QString& Name)
{
	return List->findItems(Name, Qt::MatchExactly).value(0);
}

static const char* const gInstructionsCalloutModels =
	"1 16 0 0 0 1 0 0 0 1 0 0 0 1 wall.ldr\n"
	"0 STEP\n"
	"1 16 0 -24 0 1 0 0 0 1 0 0 0 1 door.ldr\n"
	"0 !LEOCAD INSTRUCTIONS STEP 1 CALLOUT wall.ldr\n"
	"0 !LEOCAD INSTRUCTIONS STEP 2 CALLOUT door.ldr\n"
	"0 FILE wall.ldr\n"
	"1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 FILE door.ldr\n"
	"1 2 0 0 0 1 0 0 0 1 0 0 0 1 3003.dat\n"
	"1 2 0 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n";

void lcInstructionsDataTests::InstructionsRenamedCallouts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(QByteArray("0 FILE main.ldr\n") + gInstructionsCalloutModels));

	lcModel* const Model = Test.GetModel();
	const auto GetLines = [Model]()
	{
		return lcGetInstructionsLines(lcGetInstructionsText(Model));
	};

	// A change that can be undone, and one that can be done again.
	lcInstructionsModelData Data = Model->GetInstructionsData();
	lcInstructionsStepData Step = Data.GetStep(1);

	Step.SetCallout("wall.ldr", false);
	Data.SetStep(1, Step);
	Model->SetInstructionsDataAction(Data, "Remove");
	Data.SetStep(2, lcInstructionsStepData());
	Model->SetInstructionsDataAction(Data, "Remove");
	Model->UndoAction();
	QCOMPARE(GetLines(), QString("STEP 2 CALLOUT door.ldr"));

	// The submodels swap their names, and one is copied.
	QCOMPARE(lcEditInstructionsModels([](QListWidget* List)
	{
		QListWidgetItem* const Wall = lcFindInstructionsModel(List, "wall.ldr");
		QListWidgetItem* const Door = lcFindInstructionsModel(List, "door.ldr");

		Wall->setText("door.ldr");
		Door->setText("wall.ldr");
	}), QStringList());

	QCOMPARE(Model->GetPieces()[1]->GetID(), QString("wall.ldr"));
	QCOMPARE(GetLines(), QString("STEP 2 CALLOUT wall.ldr"));
	Model->UndoAction();
	QCOMPARE(GetLines(), QString("STEP 1 CALLOUT door.ldr | STEP 2 CALLOUT wall.ldr"));

	// A copy of a model has the same callouts, and the copy of a submodel changes nothing.
	QCOMPARE(lcEditInstructionsModels([Model](QListWidget* List)
	{
		const lcModel* const Wall = gApplication->mProject->GetModel("wall.ldr");

		for (const std::pair<const lcModel*, QString>& Copy : { std::pair<const lcModel*, QString>(Model, "copy.ldr"), std::pair<const lcModel*, QString>(Wall, "second wall.ldr") })
		{
			QListWidgetItem* const Item = new QListWidgetItem(Copy.second);

			Item->setData(Qt::UserRole + 1, QVariant::fromValue<uintptr_t>(reinterpret_cast<uintptr_t>(Copy.first)));
			List->addItem(Item);
		}
	}), QStringList());
	QCOMPARE(gApplication->mProject->GetModels().size(), size_t(5));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(gApplication->mProject->GetModel("copy.ldr"))), GetLines());
	QCOMPARE(GetLines(), QString("STEP 1 CALLOUT door.ldr | STEP 2 CALLOUT wall.ldr"));

	Model->RedoAction();
	Model->RedoAction();
	QCOMPARE(GetLines(), QString());
}

void lcInstructionsDataTests::InstructionsDeletedCallouts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(QByteArray("0 FILE main.ldr\n") + gInstructionsCalloutModels + "0 FILE spare.ldr\n" + lcInstructionsPiece(1)));

	lcModel* const Model = Test.GetModel();

	// Nothing to say about a submodel that isn't a callout.
	QCOMPARE(lcEditInstructionsModels([](QListWidget* List) { delete lcFindInstructionsModel(List, "spare.ldr"); }), QStringList());

	const QStringList Messages = lcEditInstructionsModels([](QListWidget* List) { delete lcFindInstructionsModel(List, "wall.ldr"); });

	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), QString("STEP 2 CALLOUT door.ldr"));
	QCOMPARE(Messages.size(), 1);
	QVERIFY2(Messages[0].contains("wall.ldr") && !Messages[0].contains("door.ldr"), qPrintable(Messages[0]));

	// The pieces use the submodel that has the name now, and so does the callout.
	QCOMPARE(lcEditInstructionsModels([](QListWidget* List)
	{
		QListWidgetItem* const New = new QListWidgetItem("door.ldr");

		delete lcFindInstructionsModel(List, "door.ldr");
		List->addItem(New);
	}), QStringList());

	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Model)), QString("STEP 2 CALLOUT door.ldr"));
}

void lcInstructionsDataTests::InstructionsMergedCallouts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(QByteArray("0 FILE main.ldr\n") + gInstructionsCalloutModels));

	QFile File(Test.FilePath("other.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(QByteArray("0 FILE other.ldr\n") + gInstructionsCalloutModels) > 0);
	File.close();

	std::unique_ptr<Project> Other = std::make_unique<Project>();
	QVERIFY(Other->Load(File.fileName()));

	const lcModel* const Merged = Other->GetMainModel();

	QVERIFY(gApplication->mProject->Merge({ Other.get() }));
	QCOMPARE(Merged->GetPieces()[0]->GetID(), QString("Merged wall.ldr"));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Merged)), QString("STEP 1 CALLOUT Merged wall.ldr | STEP 2 CALLOUT Merged door.ldr"));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Test.GetModel())), QString("STEP 1 CALLOUT wall.ldr | STEP 2 CALLOUT door.ldr"));
}

void lcInstructionsDataTests::InstructionsMirroredCallouts_data()
{
	QTest::addColumn<bool>("Copy");
	QTest::addColumn<int>("Count");
	QTest::addColumn<QString>("Expected");

	QTest::newRow("all pieces") << false << 2 << "STEP 1 CALLOUT wall mirrored.ldr";
	QTest::newRow("one piece") << false << 1 << "STEP 1 CALLOUT wall.ldr | STEP 1 CALLOUT wall mirrored.ldr";
	QTest::newRow("copy") << true << 2 << "STEP 1 CALLOUT wall.ldr | STEP 1 CALLOUT wall mirrored.ldr";
}

void lcInstructionsDataTests::InstructionsMirroredCallouts()
{
	QFETCH(bool, Copy);
	QFETCH(int, Count);
	QFETCH(QString, Expected);

	// Both submodels are different from their mirror images.
	const QByteArray Uneven("1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 2 10 -24 30 1 0 0 0 1 0 0 0 1 3024.dat\n1 4 -30 -8 -10 0 0 1 0 1 0 -1 0 0 3005.dat\n");
	lcMcpTestWindow Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcInstructionsSubModel(0, "wall.ldr") + lcInstructionsSubModel(4, "wall.ldr") + gInstructionsPrefix + "STEP 1 CALLOUT wall.ldr\n" +
		"0 FILE wall.ldr\n" + Uneven + lcInstructionsSubModel(2, "door.ldr") + gInstructionsPrefix + "STEP 1 CALLOUT door.ldr\n" + "0 FILE door.ldr\n" + Uneven));

	const QString Before = Test.GetLDraw();
	QJsonArray Ids = Test.GetIds();

	if (Count == 1)
		Ids.removeLast();

	MCP_VERIFY(Test.Edit({ QJsonObject{ { "op", "mirror" }, { "pieces", Ids }, { "axis", QJsonArray{ 1, 0, 0 } }, { "center", QJsonArray{ 0, 0, 0 } }, { "copy", Copy } } }));

	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(Test.GetModel())), Expected);
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(gApplication->mProject->GetModel("wall mirrored.ldr"))), QString("STEP 1 CALLOUT door mirrored.ldr"));
	QCOMPARE(lcGetInstructionsLines(lcGetInstructionsText(gApplication->mProject->GetModel("wall.ldr"))), QString("STEP 1 CALLOUT door.ldr"));

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(Test.GetLDraw(), Before);
}

void lcInstructionsDataTests::InstructionsRects()
{
	const QByteArray Prefix = gInstructionsPrefix + "STEP 1 ";
	const QByteArray Steps = Prefix + "HIDDEN\r\n" + Prefix + "CALLOUT my wall.ldr\r\n" + Prefix + "RECT STEP_IMAGE 0 0.25 1 0.75\r\n" + Prefix + "RECT STEP_NUMBER -0.1 0 0.125 0.0625\r\n" + Prefix + "RECT PARTS_LIST 0.3 0 0.5 0.2\r\n" +
		Prefix + "RECT CALLOUT 0.3333 1.2 0.5 0.2 my wall.ldr\r\n" + Prefix + "RECT ARROW 1 2 3 4 5\r\n";
	lcMcpTestWindow Test;

	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + lcInstructionsSubModel(0, "my wall.ldr") + "0 STEP\r\n" + lcInstructionsPiece(1) + Steps + "0 FILE my wall.ldr\r\n" + lcInstructionsPiece(1)));

	lcModel* const Model = Test.GetModel();
	const QByteArray Text = lcGetInstructionsText(Model);
	lcInstructionsModelData Data = Model->GetInstructionsData();
	lcInstructionsStepData Step = Data.GetStep(1);

	QVERIFY2(Text.endsWith(Steps), Text.constData());
	QCOMPARE(Step.Rects.size(), size_t(4));
	QCOMPARE(Step.UnknownLines, QStringList("RECT ARROW 1 2 3 4 5"));
	QVERIFY((Step.Rects[lcInstructionsElementId{ lcInstructionsElementType::Callout, "my wall.ldr" }] == lcInstructionsRect{ 0.3333f, 1.2f, 0.5f, 0.2f }));

	// What is saved is what was set, and the name of the callout is the one that it has.
	Step.SetRect(lcInstructionsElementId{ lcInstructionsElementType::Callout, "My Wall.ldr" }, lcInstructionsRect{ 1.0f / 3.0f, 1.2f, 0.5f, 0.2f });
	QVERIFY(Step == Data.GetStep(1));
	Step.SetRect(lcInstructionsElementId{ lcInstructionsElementType::PartsList, QString() }, std::nullopt);
	Step.SetRect(lcInstructionsElementId{ lcInstructionsElementType::StepImage, QString() }, lcInstructionsRect{ 0.5f, 0.0f, 0.5f, 0.5f });
	Data.SetStep(1, Step);
	Model->SetInstructionsDataAction(Data, "Data");

	const QByteArray Changed = lcGetInstructionsText(Model);
	QVERIFY(Changed.contains("RECT STEP_IMAGE 0.5 0 0.5 0.5\r\n") && !Changed.contains("PARTS_LIST"));

	// The place goes with the callout.
	Step.SetCallout("my wall.ldr", false);
	QCOMPARE(Step.Rects.size(), size_t(2));

	Model->UndoAction();
	QCOMPARE(lcGetInstructionsText(Model), Text);
	Model->RedoAction();
	QCOMPARE(lcGetInstructionsText(Model), Changed);
}

void lcInstructionsDataTests::InstructionsRectNumbers_data()
{
	QTest::addColumn<QByteArray>("Line");
	QTest::addColumn<QByteArray>("Saved"); // Empty if it's ignored.

	QTest::newRow("digits") << QByteArray("RECT PARTS_LIST 0.12345 1e-1 .5 20") << QByteArray("RECT PARTS_LIST 0.1235 0.1 0.5 20");
	QTest::newRow("missing") << QByteArray("RECT PARTS_LIST 0.1 0.1 0.5") << QByteArray();
	QTest::newRow("no number") << QByteArray("RECT PARTS_LIST a 0.1 0.5 1") << QByteArray();
	QTest::newRow("nan") << QByteArray("RECT PARTS_LIST nan 0.1 0.5 1") << QByteArray();
	QTest::newRow("infinite") << QByteArray("RECT PARTS_LIST 0.1 inf 0.5 1") << QByteArray();
	QTest::newRow("large") << QByteArray("RECT PARTS_LIST 0.1 0.1 20.1 1") << QByteArray();
	QTest::newRow("negative size") << QByteArray("RECT PARTS_LIST 0.1 0.1 -0.1 1") << QByteArray();
	QTest::newRow("no callout") << QByteArray("RECT CALLOUT 0.1 0.1 0.1 1 wall.ldr") << QByteArray();
	QTest::newRow("no item") << QByteArray("RECT") << QByteArray("RECT");
}

void lcInstructionsDataTests::InstructionsRectNumbers()
{
	QFETCH(QByteArray, Line);
	QFETCH(QByteArray, Saved);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\r\n" + lcInstructionsPiece(1) + gInstructionsPrefix + "STEP 1 " + Line + "\r\n"));

	const QByteArray Text = lcGetInstructionsText(Test.GetModel());

	QCOMPARE(Text.count("INSTRUCTIONS"), Saved.isEmpty() ? 0 : 1);
	QVERIFY2(Saved.isEmpty() || Text.endsWith("STEP 1 " + Saved + "\r\n"), Text.constData());
}

// The place of a callout stays with it when submodels get other names, also if they swap them.
void lcInstructionsDataTests::InstructionsRectNames()
{
	const lcInstructionsElementId A{ lcInstructionsElementType::Callout, "a.ldr" }, B{ lcInstructionsElementType::Callout, "b.ldr" }, C{ lcInstructionsElementType::Callout, "c.ldr" };
	const lcInstructionsElementId Number{ lcInstructionsElementType::StepNumber, QString() };
	const lcInstructionsRect First{ 0.0f, 0.0f, 0.5f, 0.5f }, Second{ 0.5f, 0.0f, 0.5f, 0.5f };
	lcInstructionsStepData Step;
	lcInstructionsModelData Data;

	Step.SetRect(A, First);
	Step.SetRect(B, Second);
	Step.SetRect(Number, First);
	QCOMPARE(Step.Callouts, QStringList({ "a.ldr", "b.ldr" }));
	Data.SetStep(1, Step);

	QCOMPARE(Data.RenameCallouts({ lcInstructionsRename{ "a.ldr", "b.ldr" }, lcInstructionsRename{ "b.ldr", "a.ldr" } }), QStringList());
	QCOMPARE(Data.GetStep(1).Callouts, QStringList({ "b.ldr", "a.ldr" }));
	QVERIFY(Data.GetStep(1).Rects[B] == First && Data.GetStep(1).Rects[A] == Second && Data.GetStep(1).Rects.size() == 3);

	QCOMPARE(Data.RenameCallouts({ lcInstructionsRename{ "a.ldr", QString() }, lcInstructionsRename{ "b.ldr", "c.ldr" } }), QStringList("a.ldr"));
	QVERIFY(Data.GetStep(1).Rects[C] == First && Data.GetStep(1).Rects[Number] == First && Data.GetStep(1).Rects.size() == 2);
}
