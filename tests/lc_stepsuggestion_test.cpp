#include "lc_global.h"
#include "lc_stepsuggestion_test.h"
#include "lc_mcptestproject.h"
#include "lc_testlibrary.h"
#include "lc_testmemorylimit.h"
#include "lc_model.h"
#include "lc_stepsuggestion.h"
#include "lc_studioimport.h"
#include "piece.h"
#include "project.h"
#include <numeric>
#include <random>

static QByteArray lcSuggestLine(int Color, const char* Part, double x, double y, double z)
{
	return "1 " + QByteArray::number(Color) + ' ' + QByteArray::number(x, 'g', 10) + ' ' + QByteArray::number(y, 'g', 10) + ' ' + QByteArray::number(z, 'g', 10) + " 1 0 0 0 1 0 0 0 1 " + Part + '\n';
}

// The indices of the pieces in each step, separated by a |.
static QString lcGetSuggestedSteps(const lcStepSuggestion& Suggestion)
{
	std::vector<QStringList> Steps;

	for (size_t PieceIndex = 0; PieceIndex < Suggestion.GetSteps().size(); PieceIndex++)
	{
		const lcStep Step = Suggestion.GetSteps()[PieceIndex];

		if (Steps.size() < Step)
			Steps.resize(Step);

		Steps[Step - 1].append(QString::number(PieceIndex));
	}

	QStringList Text;

	for (const QStringList& Step : Steps)
		Text.append(Step.join(' '));

	return Text.join(" | ");
}

static QString lcSuggestSteps(const lcMcpTestProject& Test, const lcStepSuggestionOptions& Options = lcStepSuggestionOptions())
{
	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), Options);

	return Result ? lcGetSuggestedSteps(*Result.value()) : Result.error();
}

static lcStepSuggestionOptions lcMakeStepOptions(size_t MaxPieces)
{
	lcStepSuggestionOptions Options;
	Options.MaxPieces = MaxPieces;

	return Options;
}

void lcStepSuggestionTests::SuggestStepsTower()
{
	lcMcpTestProject Test;

	// From the top to the bottom in the file.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "3001.dat", 0, -96, 0) + lcSuggestLine(4, "3001.dat", 0, -72, 0) + lcSuggestLine(4, "3001.dat", 0, -48, 0) + lcSuggestLine(4, "3001.dat", 0, -24, 0)));

	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(1)), QString("3 | 2 | 1 | 0"));
	QCOMPARE(lcSuggestSteps(Test), QString("2 3 | 0 1")); // Not more than two pieces on top of each other.
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(1)), QString("3 | 2 | 1 | 0"));

	// Equal pieces of a level go together, the limit is never exceeded.
	QByteArray Wall = "0 FILE main.ldr\n";

	for (int Index = 0; Index < 10; Index++)
		Wall += lcSuggestLine(Index % 2 ? 4 : 1, "3005.dat", Index * 20, -24, 0);

	QVERIFY(Test.Load(Wall + lcSuggestLine(2, "3001.dat", 40, 0, 0) + lcSuggestLine(2, "3001.dat", 120, 0, 0)));
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(5)), QString("10 11 | 0 2 4 6 8 | 1 3 5 7 9"));
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(4)).count('|'), 3);
}

void lcStepSuggestionTests::SuggestStepsHanging()
{
	lcMcpTestProject Test;

	// A table: the piece 3 hangs on the top and doesn't reach the ground.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "3001.dat", 0, -48, 0) + lcSuggestLine(1, "3005.dat", -30, -24, -10) + lcSuggestLine(1, "3005.dat", 30, -24, -10) + lcSuggestLine(2, "3024.dat", 10, -24, 10)));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcMakeStepOptions(2));
	QVERIFY(Result.has_value());
	QCOMPARE(lcGetSuggestedSteps(*Result.value()), QString("1 2 | 0 3"));

	const lcResult<std::unique_ptr<lcStepSuggestion>> SingleResult = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcMakeStepOptions(1));
	QVERIFY(SingleResult.has_value());
	QCOMPARE(lcGetSuggestedSteps(*SingleResult.value()), QString("1 | 2 | 0 | 3"));
	QCOMPARE(SingleResult.value()->GetReport().Blocked, std::vector<uint32_t>({ 3 }));
	QCOMPARE(SingleResult.value()->GetReport().HangingCount, size_t(1));
	QCOMPARE(SingleResult.value()->GetReport().Floating, std::vector<uint32_t>());
	QCOMPARE(SingleResult.value()->GetReport().StepSizes, std::vector<size_t>({ 1, 1, 1, 1 }));
	QCOMPARE(SingleResult.value()->GetUncheckedCount(), size_t(0));
	QCOMPARE(SingleResult.value()->GetPreviousReport().StepSizes, std::vector<size_t>({ 4 }));
	QVERIFY(SingleResult.value()->GetPreviousReport().Blocked.empty());
}

void lcStepSuggestionTests::SuggestStepsWaiting()
{
	lcMcpTestProject Test;

	// The piece 2 hangs on the piece 3 and is below the piece 1, which is on the same level as 3. So 3 comes first, then 2.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(7, "3001.dat", 0, -24, 0) + lcSuggestLine(4, "3005.dat", -30, -72, -10) + lcSuggestLine(1, "3024.dat", 50, -48, 10) + lcSuggestLine(2, "3001.dat", 40, -72, 0) +
		lcSuggestLine(5, "3005.dat", -30, -48, -10) + lcSuggestLine(5, "3005.dat", 30, -48, -10) + lcSuggestLine(5, "3001.dat", 80, -80, 0)));

	const QStringList Steps = lcSuggestSteps(Test, lcMakeStepOptions(1)).split(" | ");
	QVERIFY2(Steps.indexOf("3") < Steps.indexOf("2"), qPrintable(Steps.join(" | ")));
	QCOMPARE(Steps.size(), 7);
}

void lcStepSuggestionTests::SuggestStepsGroups()
{
	lcMcpTestProject Test;

	// Two towers that aren't connected are built one after the other, the larger one first.
	const QByteArray SmallTower = lcSuggestLine(4, "3001.dat", 0, 0, 0) + lcSuggestLine(4, "3001.dat", 0, -24, 0);
	const QByteArray Tower = lcSuggestLine(1, "3001.dat", 200, 0, 0) + lcSuggestLine(1, "3001.dat", 200, -24, 0) + lcSuggestLine(1, "3001.dat", 200, -48, 0);

	QVERIFY(Test.Load("0 FILE main.ldr\n" + SmallTower + Tower));
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(1)), QString("2 | 3 | 4 | 0 | 1"));

	// The smaller one is first if it's below the other one.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + SmallTower + lcSuggestLine(1, "3001.dat", 0, -96, 0) + lcSuggestLine(1, "3001.dat", 0, -120, 0) + lcSuggestLine(1, "3001.dat", 0, -144, 0)));
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(1)), QString("0 | 1 | 2 | 3 | 4"));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcMakeStepOptions(1));
	QVERIFY(Result.has_value());
	QCOMPARE(Result.value()->GetReport().Floating, std::vector<uint32_t>({ 2 }));
	QVERIFY(Result.value()->GetReport().Blocked.empty());
}

void lcStepSuggestionTests::SuggestStepsLooseParts()
{
	lcMcpTestProject Test;
	QByteArray Lines;

	for (int Index = 0; Index < 6; Index++)
		Lines += lcSuggestLine(Index % 2 ? 4 : 1, "3005.dat", Index * 100, 0, 0);

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Lines));
	QCOMPARE(lcSuggestSteps(Test), QString("0 2 4 | 1 3 5"));
}

void lcStepSuggestionTests::SuggestStepsWithoutData()
{
	lcTestLibrary Library;
	QVERIFY(Library.Load({ { "parts/box.dat", "0 Box\n4 16 -10 0 -10 10 0 -10 10 24 10 -10 24 10\n4 16 -10 24 -10 10 24 -10 10 0 10 -10 0 10\n" } }, {}));

	Project BoxProject;
	QTemporaryDir Directory;
	QFile File(Directory.filePath("box.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write(lcSuggestLine(4, "box.dat", 0, -48, 0) + lcSuggestLine(4, "box.dat", 0, 0, 0) + lcSuggestLine(4, "box.dat", 0, -24, 0) + lcSuggestLine(4, "box.dat", 100, 0, 0) + lcSuggestLine(4, "missing.dat", 0, 200, 0));
	File.close();
	QVERIFY(BoxProject.Load(File.fileName()));

	// The first three touch each other.
	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(BoxProject.GetModels()[0].get(), lcMakeStepOptions(1));
	QVERIFY2(Result, Result ? "" : qPrintable(Result.error()));
	QCOMPARE(Result.value()->GetUncheckedCount(), size_t(3));
	QCOMPARE(Result.value()->GetSteps().size(), size_t(5));
	QVERIFY2(lcGetSuggestedSteps(*Result.value()).contains("1 | 2 | 0"), qPrintable(lcGetSuggestedSteps(*Result.value())));
}

// The data of some parts only has their studs. Nothing is known about how they are held, so they stand on the pieces that they touch.
void lcStepSuggestionTests::SuggestStepsOnlyStuds()
{
	const QByteArray Box("4 16 -10 0 -10 10 0 -10 10 24 10 -10 24 10\n4 16 -10 24 -10 10 24 -10 10 0 10 -10 0 10\n");
	const QByteArray Stud("0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4]\n");
	const QByteArray Receiver("0 !LDCAD SNAP_CYL [gender=F] [caps=one] [secs=S 6 4] [pos=0 24 0]\n");

	lcTestLibrary Library;
	QVERIFY(Library.Load({ { "parts/brick.dat", "0 Brick\n" + Box }, { "parts/wing.dat", "0 Wing\n" + Box } }, { { "parts/brick.dat", Stud + Receiver }, { "parts/wing.dat", Stud } }));

	Project WingProject;
	QTemporaryDir Directory;
	QFile File(Directory.filePath("wing.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write(lcSuggestLine(4, "brick.dat", 0, -48, 0) + lcSuggestLine(4, "wing.dat", 0, -24, 0) + lcSuggestLine(4, "brick.dat", 0, 0, 0) + lcSuggestLine(4, "brick.dat", 0, 24, 0));
	File.close();
	QVERIFY(WingProject.Load(File.fileName()));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(WingProject.GetModels()[0].get(), lcMakeStepOptions(1));
	QVERIFY2(Result, Result ? "" : qPrintable(Result.error()));
	QCOMPARE(lcGetSuggestedSteps(*Result.value()), QString("3 | 2 | 1 | 0"));
	QCOMPARE(Result.value()->GetReport().Floating, std::vector<uint32_t>());
	QCOMPARE(Result.value()->GetUncheckedCount(), size_t(1));
}

// Two thin pieces in the same place could each be below the other one.
void lcStepSuggestionTests::SuggestStepsThinParts()
{
	lcTestLibrary Library;
	QVERIFY(Library.Load({ { "parts/sheet.dat", "0 Sheet\n4 16 -10 0 -10 10 0 -10 10 1 10 -10 1 10\n" } }, {}));

	Project SheetProject;
	QTemporaryDir Directory;
	QFile File(Directory.filePath("sheet.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));

	for (int Index = 0; Index < 200; Index++)
		File.write(lcSuggestLine(4, "sheet.dat", 0, (Index % 5) * 0.5, 0));

	File.close();
	QVERIFY(SheetProject.Load(File.fileName()));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(SheetProject.GetModels()[0].get(), lcMakeStepOptions(8));
	QVERIFY2(Result, Result ? "" : qPrintable(Result.error()));
	QCOMPARE(Result.value()->GetReport().StepSizes.size(), size_t(25));
}

void lcStepSuggestionTests::SuggestStepsSubmodels()
{
	lcMcpTestProject Test;

	// The connections of the parts in a submodel are the ones of the piece.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "3001.dat", 0, -72, 0) + lcSuggestLine(16, "wall.ldr", 0, -24, 0) + lcSuggestLine(4, "3001.dat", 0, 0, 0) +
		"0 FILE wall.ldr\n" + lcSuggestLine(1, "3001.dat", 0, -24, 0) + lcSuggestLine(1, "3001.dat", 0, 0, 0)));
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(1)), QString("2 | 1 | 0"));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[1].get(), lcMakeStepOptions(1));
	QVERIFY(Result.has_value());
	QCOMPARE(lcGetSuggestedSteps(*Result.value()), QString("1 | 0"));
}

void lcStepSuggestionTests::SuggestStepsWithoutConnections()
{
	lcMcpTestProject Test;
	lcStepSuggestionOptions Options = lcMakeStepOptions(1);
	Options.UseConnections = false;

	// The piece that hangs on the table comes with the ones of its level.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "3001.dat", 0, -48, 0) + lcSuggestLine(1, "3005.dat", -30, -24, -10) + lcSuggestLine(1, "3005.dat", 30, -24, -10) + lcSuggestLine(2, "3024.dat", 10, -24, 10)));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), Options);
	QVERIFY(Result.has_value());
	QCOMPARE(lcGetSuggestedSteps(*Result.value()), QString("1 | 2 | 3 | 0"));
	QCOMPARE(Result.value()->GetReport().Floating, std::vector<uint32_t>({ 3 }));
	QVERIFY(Result.value()->GetReport().Blocked.empty());
}

void lcStepSuggestionTests::SuggestStepsReport()
{
	lcMcpTestProject Test;

	// Step 1 has the bottom and a piece in the air, step 3 is empty, and the piece in step 4 goes between them.
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "3001.dat", 0, 0, 0) + "0 STEP\n" + lcSuggestLine(4, "3001.dat", 0, -48, 0) + "0 STEP\n0 STEP\n" + lcSuggestLine(4, "3001.dat", 0, -24, 0) + lcSuggestLine(4, "3005.dat", 200, -24, 0)));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcStepSuggestionOptions());
	QVERIFY(Result.has_value());

	const lcStepReport& Report = Result.value()->GetPreviousReport();
	QCOMPARE(Report.StepSizes, std::vector<size_t>({ 1, 1, 0, 2 }));
	QCOMPARE(Report.Blocked, std::vector<uint32_t>({ 2 }));
	QCOMPARE(Report.HangingCount, size_t(0));
	QCOMPARE(Report.Floating, std::vector<uint32_t>({ 1, 3 }));
}

void lcStepSuggestionTests::SuggestStepsRandom_data()
{
	QTest::addColumn<int>("Seed");

	for (int Seed = 1; Seed <= 6; Seed++)
		QTest::newRow(qPrintable(QString::number(Seed))) << Seed;
}

// Random pieces, also inside of each other.
void lcStepSuggestionTests::SuggestStepsRandom()
{
	QFETCH(int, Seed);

	std::mt19937 Generator(static_cast<unsigned>(Seed));
	const auto Random = [&Generator](int Count) { return static_cast<int>(Generator() % static_cast<unsigned>(Count)); };
	const char* const Parts[] = { "3001.dat", "3005.dat", "3024.dat", "3003.dat" };
	QByteArray Lines;

	for (int Index = 0; Index < 400; Index++)
		Lines += lcSuggestLine(Random(4), Parts[Random(4)], Random(15) * 20, -Random(10) * 8 * Random(4), Random(10) * 20);

	lcMcpTestProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + Lines));

	const lcModel* Model = Test.Current->GetModels()[0].get();
	const size_t MaxPieces = static_cast<size_t>(Random(12) + 1);
	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Model, lcMakeStepOptions(MaxPieces));
	QVERIFY(Result.has_value());

	const lcStepReport& Report = Result.value()->GetReport();
	QCOMPARE(Result.value()->GetSteps().size(), Model->GetPieces().size());
	QCOMPARE(std::accumulate(Report.StepSizes.begin(), Report.StepSizes.end(), size_t(0)), Model->GetPieces().size());
	QVERIFY(std::all_of(Report.StepSizes.begin(), Report.StepSizes.end(), [MaxPieces](size_t Size) { return Size >= 1 && Size <= MaxPieces; }));

	// The same suggestion each time.
	QCOMPARE(lcSuggestSteps(Test, lcMakeStepOptions(MaxPieces)), lcGetSuggestedSteps(*Result.value()));
}

void lcStepSuggestionTests::SuggestStepsErrors()
{
	const QByteArray Line = lcSuggestLine(4, "3001.dat", 0, 0, 0);
	lcMcpTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n"));
	QVERIFY2(lcSuggestSteps(Test).contains("has no pieces"), qPrintable(lcSuggestSteps(Test)));

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Line + "0 !LEOCAD PIECE STEP_HIDE 3\n" + Line));
	QVERIFY2(lcSuggestSteps(Test).contains("removed in a later step"), qPrintable(lcSuggestSteps(Test)));

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Line + "0 !LEOCAD PIECE POSITION_KEY 1 0 0 0\n0 !LEOCAD PIECE POSITION_KEY 2 0 0 50\n" + Line));
	QVERIFY2(lcSuggestSteps(Test).contains("key frames"), qPrintable(lcSuggestSteps(Test)));

	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "shape.ldr", 0, 0, 0) + "0 FILE shape.ldr\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n" + Line));
	QCOMPARE(lcSuggestSteps(Test), QString("0"));

	// 1.1 million parts in submodels.
	QByteArray Submodels;

	for (int Level = 0; Level < 6; Level++)
		Submodels += "0 FILE level" + QByteArray::number(Level) + ".ldr\n" + lcSuggestLine(4, Level == 5 ? "3001.dat" : "level" + QByteArray::number(Level + 1) + ".ldr", 0, 0, 0).repeated(11);

	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "level0.ldr", 0, 0, 0) + Submodels));
	QVERIFY2(lcSuggestSteps(Test).contains("1771561 parts"), qPrintable(lcSuggestSteps(Test)));

	QByteArray Tower;

	for (int Index = 0; Index < 5000; Index++)
		Tower += lcSuggestLine(4, "3001.dat", 0, Index * 24, 0);

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Tower));
	lcStepSuggestionOptions Options;
	Options.MaxTime = -1;
	QVERIFY2(lcSuggestSteps(Test, Options).contains("seconds"), qPrintable(lcSuggestSteps(Test, Options)));
}

void lcStepSuggestionTests::SuggestStepsLarge()
{
	lcMcpTestProject Test;
	QByteArray Lines;

	// 20 x 20 x 25 bricks in a bond.
	for (int Level = 0; Level < 25; Level++)
		for (int Row = 0; Row < 20; Row++)
			for (int Column = 0; Column < 20; Column++)
				Lines += lcSuggestLine((Row + Column) % 5, "3001.dat", Column * 80 + (Level % 2) * 40, -Level * 24, Row * 40 + (Level % 2) * 20);

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Lines));

	QElapsedTimer Timer;
	Timer.start();
	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcStepSuggestionOptions());
	const qint64 Time = Timer.elapsed();

	QVERIFY(Result.has_value());
	QVERIFY2(Time < 5000, qPrintable(QString::number(Time)));
	QVERIFY(Result.value()->GetReport().Blocked.empty());
	QVERIFY(Result.value()->GetReport().Floating.empty());
	QCOMPARE(Result.value()->GetUncheckedCount(), size_t(0));
}

static QString lcGetModelSteps(const lcModel* Model)
{
	QStringList Steps;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		Steps.append(QString("%1:%2").arg(QString::number(Piece->GetColorCode()), QString::number(Piece->GetStepShow())));

	return Steps.join(' ');
}

static QByteArray lcGetSuggestModelText(const lcModel* Model)
{
	QByteArray Text;
	QTextStream Stream(&Text, QIODevice::WriteOnly);
	Model->SaveLDraw(Stream, false, 0, lcModelSaveMode::Document);

	return Text;
}

// The table of SuggestStepsHanging with other steps.
static QByteArray lcMakeTable()
{
	return lcSuggestLine(4, "3001.dat", 0, -48, 0) + "0 STEP\n0 // comment\n" + lcSuggestLine(1, "3005.dat", -30, -24, -10) + "0 STEP\n" + lcSuggestLine(2, "3005.dat", 30, -24, -10) + "0 STEP\n" + lcSuggestLine(3, "3024.dat", 10, -24, 10) + "0 STEP\n";
}

void lcStepSuggestionTests::SuggestStepsApply()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcMakeTable()));

	lcModel* const Model = Test.GetModel();
	const QByteArray Before = lcGetSuggestModelText(Model);
	std::map<lcObjectId, lcMatrix44> Positions;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		Positions[Piece->GetId()] = Piece->mModelWorld;

	Model->SetCurrentStep(2, true);
	QVERIFY(!Model->SetSuggestedStepsAction({ 1, 2 }));
	QVERIFY(!Model->SetSuggestedStepsAction({ 1, 2, 3, 4 }));
	QVERIFY(!Model->CanUndo());

	QVERIFY(Model->SetSuggestedStepsAction({ 2, 1, 1, 3 }));
	QCOMPARE(lcGetModelSteps(Model), QString("1:1 2:1 4:2 3:3"));
	QCOMPARE(Model->GetCurrentStep(), lcStep(3));
	QCOMPARE(Model->GetUndoDescription(), QString("Suggest Steps"));

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		QVERIFY(Positions.at(Piece->GetId()) == Piece->mModelWorld);

	// Three steps, the empty one at the end of the file, and the comment.
	const QByteArray After = lcGetSuggestModelText(Model);
	QCOMPARE(After.count("0 STEP"), 3);
	QCOMPARE(After.count("0 // comment"), 1);

	Model->UndoAction();
	QVERIFY(!Model->CanUndo());
	QCOMPARE(lcGetSuggestModelText(Model), Before);

	Model->RedoAction();
	QCOMPARE(lcGetSuggestModelText(Model), After);
}

// Runs the menu command and calls a function for the dialog that it opens.
static void lcTriggerSuggestSteps(lcMainWindow* Window, const std::function<void(QDialog*)>& Function, int& DialogCount)
{
	QTimer Timer;
	QPointer<QDialog> LastDialog;

	DialogCount = 0;
	QObject::connect(&Timer, &QTimer::timeout, [&Function, &DialogCount, &LastDialog]()
	{
		QDialog* const Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());

		if (!Dialog || Dialog == LastDialog)
			return;

		LastDialog = Dialog;
		DialogCount++;
		QTimer::singleShot(0, Dialog, [Dialog, &Function]()
		{
			Function(Dialog);

			// A check that failed leaves it open.
			if (Dialog->isVisible())
				Dialog->reject();
		});
	});

	Timer.start(20);
	Window->mActions[LC_PIECE_SUGGEST_STEPS]->trigger();
}

// What was set for the old steps is removed and reported before and after that. Everything else stays, also lines of later versions if their step is still there.
void lcStepSuggestionTests::SuggestStepsInstructions()
{
	const QByteArray ModelLines("0 !LEOCAD INSTRUCTIONS SHOW STEP_NUMBER 1 PARTS_LIST 0 BOM 1 HIGHLIGHT 1\r\n0 !LEOCAD INSTRUCTIONS FUTURE  a \"b\"\r\n");
	const QByteArray KeptLine("0 !LEOCAD INSTRUCTIONS STEP 1 FUTURE 1  2 3\r\n");
	const QByteArray StepLines("0 !LEOCAD INSTRUCTIONS STEP 1 PAGE_BREAK\r\n" + KeptLine + "0 !LEOCAD INSTRUCTIONS STEP 2 VIEW 30 135 0 ZOOM 1.2\r\n0 !LEOCAD INSTRUCTIONS STEP 2 CALLOUT sub.ldr\r\n"
		"0 !LEOCAD INSTRUCTIONS STEP 2 RECT CALLOUT 0.1 0.5 0.5 0.4 sub.ldr\r\n0 !LEOCAD INSTRUCTIONS STEP 3 HIDDEN\r\n0 !LEOCAD INSTRUCTIONS STEP 3 RECT STEP_IMAGE 0.3 0 0.7 0.5\r\n0 !LEOCAD INSTRUCTIONS STEP 4 FUTURE 4\r\n");

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\r\n0 main\r\n" + ModelLines + lcMakeTable() + StepLines + "0 FILE sub.ldr\r\n0 sub\r\n"));

	lcModel* const Model = Test.GetModel();
	const QByteArray Before = lcGetSuggestModelText(Model);
	QVERIFY2(Before.contains(ModelLines) && Before.endsWith(StepLines), Before.constData());

	const auto CheckResult = [](const lcMcpToolResult& Result, bool Applied, bool Removed)
	{
		const QJsonObject Data = Result.Data.toObject();
		const QString Warnings = Data["warnings"].toVariant().toStringList().join('|');

		QVERIFY2(Result.Ok, qPrintable(Result.Text));
		QVERIFY(Data["step_count"].toInt() < 4);
		QCOMPARE(Data["applied"].toBool(), Applied);
		QCOMPARE(Data["removed_callouts"].toInt(-1), Removed ? 1 : 0);
		QCOMPARE(Data["removed_places"].toInt(-1), Removed ? 2 : 0);
		QCOMPARE(Data["removed_views"].toInt(-1), Removed ? 1 : 0);
		QCOMPARE(Data["removed_page_breaks"].toInt(-1), Removed ? 1 : 0);
		QCOMPARE(Data["removed_hidden_steps"].toInt(-1), Removed ? 1 : 0);
		QCOMPARE(Data["removed_lines"].toInt(-1), Removed ? 1 : 0);
		QVERIFY2(Warnings.contains("callouts: 1, moved items: 2, views: 1, page breaks: 1, hidden steps: 1, lines of a later version: 1") == Removed, qPrintable(Warnings));
		QCOMPARE(Warnings.contains("is removed if"), Removed && !Applied);
		QCOMPARE(Warnings.contains("was removed"), Removed && Applied);
	};

	CheckResult(Test.Call("suggest_steps"), false, true);
	QCOMPARE(lcGetSuggestModelText(Model), Before);

	QStringList Reports;
	int DialogCount = 0;

	lcTriggerSuggestSteps(Test.Window.get(), [&Reports](QDialog* Dialog)
	{
		Reports.append(Dialog->findChild<QLabel*>("report")->text());
	}, DialogCount);

	QCOMPARE(DialogCount, 1);
	QVERIFY2(Reports.join('|').contains("callouts: 1, moved items: 2, views: 1, page breaks: 1, hidden steps: 1, lines of a later version: 1"), qPrintable(Reports.join('|')));

	CheckResult(Test.Call("suggest_steps", { { "apply", true } }), true, true);

	const QByteArray After = lcGetSuggestModelText(Model);
	QVERIFY2(After.contains(ModelLines) && After.endsWith(KeptLine), After.constData());
	QCOMPARE(After.count("INSTRUCTIONS"), 3);

	// These steps are there already, so nothing is removed.
	CheckResult(Test.Call("suggest_steps", { { "apply", true } }), false, false);
	CheckResult(Test.Call("suggest_steps"), false, false);

	Model->UndoAction();
	QVERIFY(!Model->CanUndo());
	QCOMPARE(lcGetSuggestModelText(Model), Before);

	Model->RedoAction();
	QCOMPARE(lcGetSuggestModelText(Model), After);
}

void lcStepSuggestionTests::SuggestStepsDialog()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcMakeTable()));

	lcModel* const Model = Test.GetModel();
	const QString Before = lcGetModelSteps(Model);
	int DialogCount = 0;

	QVERIFY(Test.Window->mActions[LC_PIECE_SUGGEST_STEPS]->isEnabled());

	lcTriggerSuggestSteps(Test.Window.get(), [](QDialog* Dialog)
	{
		QSpinBox* const MaxPieces = Dialog->findChild<QSpinBox*>("maxPieces");
		QTreeWidget* const Steps = Dialog->findChild<QTreeWidget*>("steps");
		QLabel* const Report = Dialog->findChild<QLabel*>("report");

		QCOMPARE(MaxPieces->value(), 8);
		MaxPieces->setValue(1);
		QCOMPARE(Steps->topLevelItemCount(), 4);
		QCOMPARE(Steps->topLevelItem(3)->text(1), QString("1"));
		QVERIFY2(Steps->topLevelItem(3)->text(2).startsWith("1x Dark Turquoise"), qPrintable(Steps->topLevelItem(3)->text(2)));
		QVERIFY(!Steps->topLevelItem(3)->text(3).isEmpty());
		QVERIFY(Steps->topLevelItem(2)->text(3).isEmpty());
		QVERIFY2(Report->text().startsWith("4 pieces in 4 steps."), qPrintable(Report->text()));
		QVERIFY2(Report->text().contains("1 pieces go below"), qPrintable(Report->text()));

		Dialog->findChild<QCheckBox*>("useConnections")->setChecked(false);
		QVERIFY2(Report->text().contains("1 pieces aren't held"), qPrintable(Report->text()));
		Dialog->findChild<QCheckBox*>("useConnections")->setChecked(true);

		MaxPieces->setValue(2);
		QCOMPARE(Steps->topLevelItemCount(), 2);
		Dialog->reject();
	}, DialogCount);
	QCOMPARE(DialogCount, 1);
	QCOMPARE(lcGetModelSteps(Model), Before);
	QVERIFY(!Model->CanUndo());

	// The last options are used again.
	lcTriggerSuggestSteps(Test.Window.get(), [](QDialog* Dialog)
	{
		QCOMPARE(Dialog->findChild<QSpinBox*>("maxPieces")->value(), 2);
		Dialog->accept();
	}, DialogCount);
	QCOMPARE(DialogCount, 1);
	QVERIFY(lcGetModelSteps(Model) != Before);
	Model->UndoAction();
	QCOMPARE(lcGetModelSteps(Model), Before);
	QVERIFY(!Model->CanUndo());

	// The other tests get the defaults.
	lcTriggerSuggestSteps(Test.Window.get(), [](QDialog* Dialog)
	{
		Dialog->findChild<QSpinBox*>("maxPieces")->setValue(8);
		Dialog->reject();
	}, DialogCount);

	// A message instead of the dialog if there can't be a suggestion.
	Model->GetPieces()[0]->SetStepHide(9);
	lcTriggerSuggestSteps(Test.Window.get(), [](QDialog* Dialog)
	{
		QMessageBox* const Message = qobject_cast<QMessageBox*>(Dialog);

		QVERIFY(Message);
		QVERIFY2(Message->text().contains("removed in a later step"), qPrintable(Message->text()));
		Dialog->accept();
	}, DialogCount);
	QCOMPARE(DialogCount, 1);
	QCOMPARE(lcGetModelSteps(Model), Before);
}

void lcStepSuggestionTests::McpSuggestSteps()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + lcMakeTable() + lcSuggestLine(16, "wall.ldr", 200, -24, 0) + "0 FILE wall.ldr\n0 wall\n" + lcSuggestLine(1, "3001.dat", 0, -48, 0) + lcSuggestLine(2, "3001.dat", 0, -24, 0) + lcSuggestLine(3, "3001.dat", 0, 0, 0)));

	lcModel* const Model = Test.GetModel();
	const QByteArray Before = lcGetSuggestModelText(Model);
	const QJsonArray Ids = Test.GetIds();

	const lcMcpToolResult Suggestion = Test.Call("suggest_steps", { { "max_per_step", 1 } });
	QVERIFY2(Suggestion.Ok, qPrintable(Suggestion.Text));

	const QJsonObject Data = Suggestion.Data.toObject();
	QCOMPARE(Data["model"].toString(), QString("main.ldr"));
	QVERIFY(!Data["applied"].toBool());
	QCOMPARE(Data["step_count"].toInt(), 5);
	QCOMPARE(Data["steps"].toArray().size(), 5);
	QCOMPARE(Data["steps"].toArray()[0].toObject()["step"].toInt(), 1);
	QCOMPARE(Data["blocked"].toArray(), QJsonArray({ Ids[3] }));
	QCOMPARE(Data["hanging_count"].toInt(), 1);
	QCOMPARE(Data["floating"].toArray(), QJsonArray());
	QCOMPARE(Data["before"].toObject()["step_count"].toInt(), 5);
	QCOMPARE(Data["submodels_without_steps"].toArray(), QJsonArray({ "wall.ldr" }));
	QVERIFY(Suggestion.Text.contains("Nothing was changed"));
	QCOMPARE(lcGetSuggestModelText(Model), Before);
	QVERIFY(!Model->CanUndo());

	const lcMcpToolResult Applied = Test.Call("suggest_steps", { { "max_per_step", 1 }, { "apply", true } });
	QVERIFY2(Applied.Ok, qPrintable(Applied.Text));
	QVERIFY(Applied.Data.toObject()["applied"].toBool());
	QCOMPARE(Applied.Data.toObject()["steps"], Data["steps"]);

	for (const QJsonValue Piece : Test.GetPieces())
		QVERIFY(Data["steps"].toArray()[Piece.toObject()["step"].toInt() - 1].toObject()["pieces"].toArray().contains(Piece.toObject()["id"]));

	// Nothing changes the second time.
	const lcMcpToolResult Again = Test.Call("suggest_steps", { { "max_per_step", 1 }, { "apply", true } });
	QVERIFY(Again.Ok);
	QVERIFY(!Again.Data.toObject()["applied"].toBool());

	MCP_VERIFY(Test.Call("undo"));
	QCOMPARE(lcGetSuggestModelText(Model), Before);
	QVERIFY(!Model->CanUndo());

	// The submodel isn't the active one.
	MCP_VERIFY(Test.Call("suggest_steps", { { "model", "wall.ldr" }, { "max_per_step", 1 }, { "apply", true } }));
	QCOMPARE(Test.GetModel(), Model);
	QCOMPARE(lcGetModelSteps(gApplication->mProject->GetModels()[1].get()), QString("3:1 2:2 1:3"));
	MCP_VERIFY(Test.Call("undo", { { "model", "wall.ldr" } }));
	QCOMPARE(lcGetModelSteps(gApplication->mProject->GetModels()[1].get()), QString("1:1 2:1 3:1"));

	MCP_ERROR(Test.Call("suggest_steps", { { "max_per_step", 0 } }), "max_per_step");
	MCP_ERROR(Test.Call("suggest_steps", { { "model", "other.ldr" } }), "other.ldr");
	MCP_ERROR(Test.Call("suggest_steps", { { "max_per_step", 1 }, { "first_step", 6 }, { "apply", true } }), "the suggestion has 5 steps");
	QCOMPARE(lcGetSuggestModelText(Model), Before);
}

// A step can only have one rotation, the ones that are removed are reported.
void lcStepSuggestionTests::McpSuggestStepsRotations()
{
	lcMcpTestWindow Test;
	QByteArray Lines;

	for (int Index = 0; Index < 3; Index++)
		Lines += lcSuggestLine(4, "3001.dat", 0, -24 * Index, 0) + "0 ROTSTEP " + QByteArray::number(Index) + " 0 0 ABS\n";

	QVERIFY(Test.Load("0 FILE main.ldr\n" + Lines + lcSuggestLine(4, "3001.dat", 0, -72, 0)));

	const auto GetRotationCount = [&Test]()
	{
		QByteArray Text;
		QTextStream Stream(&Text, QIODevice::WriteOnly);
		Test.GetModel()->SaveLDraw(Stream, false, 0, lcModelSaveMode::Document);

		return Text.count("0 ROTSTEP");
	};

	const lcMcpToolResult Single = Test.Call("suggest_steps", { { "max_per_step", 1 } });
	MCP_VERIFY(Single);
	QCOMPARE(Single.Data.toObject()["removed_rotations"].toInt(), 0);
	QVERIFY(!Single.Text.contains("ROTSTEP"));

	// Two pieces in each step, so two of the rotations are in the same one.
	const lcMcpToolResult Suggestion = Test.Call("suggest_steps", {});
	MCP_VERIFY(Suggestion);
	QCOMPARE(Suggestion.Data.toObject()["removed_rotations"].toInt(), 1);
	QVERIFY2(Suggestion.Text.contains("1 rotation steps (ROTSTEP) of the old steps are removed if"), qPrintable(Suggestion.Text));
	QCOMPARE(GetRotationCount(), 3);

	const lcMcpToolResult Applied = Test.Call("suggest_steps", { { "apply", true } });
	MCP_VERIFY(Applied);
	QCOMPARE(Applied.Data.toObject()["removed_rotations"].toInt(), 1);
	QVERIFY2(Applied.Text.contains("1 rotation steps (ROTSTEP) of the old steps were removed"), qPrintable(Applied.Text));
	QCOMPARE(GetRotationCount(), 2);

	Test.GetModel()->UndoAction();
	QCOMPARE(GetRotationCount(), 3);
}

void lcStepSuggestionTests::McpSuggestStepsPages()
{
	QByteArray Tower;

	for (int Index = 0; Index < 7; Index++)
		Tower += lcSuggestLine(4, "3001.dat", 0, -Index * 24, 0);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n0 main\n" + Tower));

	QJsonArray Steps;
	int FirstStep = 1;

	for (int Page = 0; Page < 3; Page++)
	{
		const lcMcpToolResult Result = Test.Call("suggest_steps", { { "max_per_step", 1 }, { "limit", 3 }, { "first_step", FirstStep } });
		QVERIFY2(Result.Ok, qPrintable(Result.Text));

		for (const QJsonValue Step : Result.Data.toObject()["steps"].toArray())
			Steps.append(Step.toObject()["pieces"].toArray()[0]);

		FirstStep = Result.Data.toObject()["next_step"].toInt(0);
		QCOMPARE(FirstStep, Page == 2 ? 0 : Page * 3 + 4);
	}

	QCOMPARE(Steps, Test.GetIds());

	const lcMcpToolResult Result = Test.Call("suggest_steps", { { "max_per_step", 1 }, { "limit", 0 } });
	QCOMPARE(Result.Data.toObject()["steps"].toArray(), QJsonArray());
	QCOMPARE(Result.Data.toObject()["step_count"].toInt(), 7);
	QCOMPARE(Result.Data.toObject()["next_step"].toInt(), 1);
}

void lcStepSuggestionTests::SuggestStepsCrowded_data()
{
	QTest::addColumn<int>("Count");
	QTest::addColumn<int>("Kind");

	QTest::newRow("one place") << 10000 << 0;
	QTest::newRow("nearly one place") << 20000 << 1;
	QTest::newRow("one stack") << 20000 << 2;
	QTest::newRow("stacks") << 60000 << 3;
	QTest::newRow("flat") << 60000 << 4;
}

// Many pieces in one place are all next to each other and take more memory and time than usual. Either there is a result in time, or it's refused.
void lcStepSuggestionTests::SuggestStepsCrowded()
{
	QFETCH(int, Count);
	QFETCH(int, Kind);

	lcMcpTestProject Test;
	QByteArray Lines = "0 FILE main.ldr\n";

	for (int Index = 0; Index < Count; Index++)
	{
		switch (Kind)
		{
		case 0:
			Lines += lcSuggestLine(4, "3001.dat", 0, 0, 0);
			break;

		case 1:
			Lines += lcSuggestLine(4, "3001.dat", Index % 7, -(Index % 5), Index % 3);
			break;

		case 2:
			Lines += lcSuggestLine(4, "3024.dat", 0, -8.0 * Index, 0);
			break;

		case 3:
			Lines += lcSuggestLine(4, "3024.dat", 40 * (Index % 50), -8 * (Index / 50), 0);
			break;

		default:
			Lines += lcSuggestLine(4, "3024.dat", 20 * (Index % 250), 0, 20 * (Index / 250));
			break;
		}
	}

	QVERIFY(Test.Load(Lines));

	lcStepSuggestionOptions Options;
	Options.MaxTime = 1000;

	QElapsedTimer Timer;
	Timer.start();
	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), Options);
	const qint64 Time = Timer.elapsed();

	QVERIFY2(Result || Result.error().contains("more than 1 seconds"), qPrintable(Result ? QString() : Result.error()));
	QVERIFY2(Time < 3000, qPrintable(QString::number(Time)));

	if (Result)
		QCOMPARE(std::accumulate(Result.value()->GetReport().StepSizes.begin(), Result.value()->GetReport().StepSizes.end(), size_t(0)), static_cast<size_t>(Count));
}

// Pieces in one place are not all remembered as neighbours of each other. If there isn't enough memory, this is an error.
void lcStepSuggestionTests::SuggestStepsMemory()
{
	lcMcpTestProject Test;

	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcSuggestLine(4, "3001.dat", 0, 0, 0).repeated(8000)));

	QString Steps;
	QString Error;

	{
		const lcTestMemoryLimit Limit(250 * 1024 * 1024);

		if (!Limit.IsValid())
			QSKIP("The memory of the process can't be limited here.");

		const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcStepSuggestionOptions());

		if (Result)
			Steps = QString::number(Result.value()->GetReport().StepSizes.size());
		else
			Error = Result.error();
	}

	QCOMPARE(Error, QString());
	QCOMPARE(Steps, QString("1000"));

	{
		const lcTestMemoryLimit Limit(1024 * 1024);
		const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcStepSuggestionOptions());

		if (!Result)
			Error = Result.error();
	}

	QVERIFY2(Error.contains("not enough memory"), qPrintable(Error));
}

// Each of these is above all of the ones before it, which are too many pairs to look at. Then they are built from the bottom to the top.
void lcStepSuggestionTests::SuggestStepsLooseStack()
{
	lcMcpTestProject Test;
	QByteArray Lines = "0 FILE main.ldr\n";
	const int Count = 4000;

	for (int Index = 0; Index < Count; Index++)
		Lines += lcSuggestLine(4, "3024.dat", 0, 20.0 * Index, 0);

	QVERIFY(Test.Load(Lines));

	const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Test.Current->GetModels()[0].get(), lcMakeStepOptions(1));
	QVERIFY(Result.has_value());
	QVERIFY(Result.value()->GetReport().Blocked.empty());

	for (int Index = 0; Index < Count; Index++)
		QCOMPARE(Result.value()->GetSteps()[Index], static_cast<lcStep>(Count - Index));
}

struct lcStepComparison
{
	double SameOrder = 0.0;
	double SameSteps = 0.0;
};

// Compares each pair of pieces: the share of the ones in different steps that have the same order, and how well the pairs in the same step match (F1).
static lcStepComparison lcCompareSteps(const std::vector<lcStep>& First, const std::vector<lcStep>& Second)
{
	double Same = 0.0, Opposite = 0.0, Both = 0.0, OnlyOne = 0.0;

	for (size_t Index = 0; Index < First.size(); Index++)
	{
		for (size_t Other = Index + 1; Other < First.size(); Other++)
		{
			const bool FirstTogether = First[Index] == First[Other];
			const bool SecondTogether = Second[Index] == Second[Other];

			if (!FirstTogether && !SecondTogether)
				((First[Index] < First[Other]) == (Second[Index] < Second[Other]) ? Same : Opposite) += 1.0;

			Both += FirstTogether && SecondTogether;
			OnlyOne += FirstTogether != SecondTogether;
		}
	}

	return { Same / std::max(Same + Opposite, 1.0), 2.0 * Both / std::max(2.0 * Both + OnlyOne, 1.0) };
}

// Compares the suggested steps with the ones of the authors, and writes the results to the log.
void lcStepSuggestionTests::SuggestStepsSamples()
{
	const QString Path = QFile::decodeName(qgetenv("LEOCAD_TEST_STUDIO_FILES"));
	const QByteArray LibraryPath = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty() || LibraryPath.isEmpty())
		QSKIP("Set LEOCAD_TEST_STUDIO_FILES to a folder with .io files and LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(LibraryPath), false, false));

	QStringList FileNames;

	for (QDirIterator Iterator(Path, { "*.io" }, QDir::Files, QDirIterator::Subdirectories); Iterator.hasNext(); )
		FileNames.append(Iterator.next());

	FileNames.sort();
	QVERIFY(!FileNames.isEmpty());

	for (const QString& FileName : FileNames)
	{
		Project Studio;

		if (!Studio.Load(FileName))
			continue;

		for (const bool UseConnections : { true, false })
		{
			lcStepSuggestionOptions Options;
			Options.UseConnections = UseConnections;
			size_t PieceCount = 0, AuthorSteps = 0, Steps = 0, AuthorBlocked = 0, Blocked = 0, AuthorHanging = 0, Hanging = 0, AuthorFloating = 0, Floating = 0, Unchecked = 0, MaxModel = 0;
			double SameOrder = 0.0, SameSteps = 0.0, Compared = 0.0;
			qint64 MaxTime = 0;

			for (const std::unique_ptr<lcModel>& Model : Studio.GetModels())
			{
				if (Model->GetPieces().size() < 5 || Model->IsInlinePart())
					continue;

				QElapsedTimer Timer;
				Timer.start();
				const lcResult<std::unique_ptr<lcStepSuggestion>> Result = lcStepSuggestion::Create(Model.get(), Options);
				MaxTime = std::max(MaxTime, Timer.elapsed());

				if (!Result)
				{
					qInfo("%s: %s", qPrintable(QFileInfo(FileName).fileName()), qPrintable(Result.error()));
					continue;
				}

				const lcStepSuggestion& Suggestion = *Result.value();
				const lcStepReport& AuthorReport = Suggestion.GetPreviousReport();
				const lcStepReport& Report = Suggestion.GetReport();
				std::vector<lcStep> ModelSteps;

				for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
					ModelSteps.push_back(Piece->GetStepShow());

				PieceCount += ModelSteps.size();
				MaxModel = std::max(MaxModel, ModelSteps.size());
				AuthorSteps += static_cast<size_t>(std::count_if(AuthorReport.StepSizes.begin(), AuthorReport.StepSizes.end(), [](size_t Size) { return Size != 0; }));
				Steps += Report.StepSizes.size();
				AuthorBlocked += AuthorReport.Blocked.size();
				Blocked += Report.Blocked.size();
				AuthorHanging += AuthorReport.HangingCount;
				Hanging += Report.HangingCount;
				AuthorFloating += AuthorReport.Floating.size();
				Floating += Report.Floating.size();
				Unchecked += Suggestion.GetUncheckedCount();

				if (AuthorReport.StepSizes.size() > 1 && ModelSteps.size() < 20000)
				{
					const lcStepComparison Comparison = lcCompareSteps(ModelSteps, Suggestion.GetSteps());

					SameOrder += Comparison.SameOrder * ModelSteps.size();
					SameSteps += Comparison.SameSteps * ModelSteps.size();
					Compared += static_cast<double>(ModelSteps.size());
				}

				QCOMPARE(std::accumulate(Report.StepSizes.begin(), Report.StepSizes.end(), size_t(0)), ModelSteps.size());
				QVERIFY(std::all_of(Report.StepSizes.begin(), Report.StepSizes.end(), [&Options](size_t Size) { return Size >= 1 && Size <= Options.MaxPieces; }));
			}

			qInfo("%s %s: %d pieces, largest model %d | steps %d -> %d | same order %.2f, same steps %.2f of %.0f pieces | blocked (hanging) %d (%d) -> %d (%d) | floating %d -> %d | unchecked %d | %lld ms",
				qPrintable(QFileInfo(FileName).absoluteDir().dirName()), UseConnections ? "connections" : "layers", static_cast<int>(PieceCount), static_cast<int>(MaxModel), static_cast<int>(AuthorSteps), static_cast<int>(Steps),
				SameOrder / std::max(Compared, 1.0), SameSteps / std::max(Compared, 1.0), Compared, static_cast<int>(AuthorBlocked), static_cast<int>(AuthorHanging), static_cast<int>(Blocked), static_cast<int>(Hanging),
				static_cast<int>(AuthorFloating), static_cast<int>(Floating), static_cast<int>(Unchecked), static_cast<long long>(MaxTime));
		}
	}
}
