#include "lc_global.h"
#include "lc_problems_test.h"
#include "lc_mcptestproject.h"
#include "lc_model.h"
#include "lc_modelcheck.h"
#include "lc_piecedata.h"
#include "lc_problemchecker.h"
#include "lc_scene.h"
#include "lc_view.h"
#include "camera.h"
#include "piece.h"
#include "project.h"

static QByteArray lcProblemLine(const char* Part, int x, int y, int z, const char* Rotation = "1 0 0 0 1 0 0 0 1")
{
	return "1 4 " + QByteArray::number(x) + ' ' + QByteArray::number(y) + ' ' + QByteArray::number(z) + ' ' + Rotation + ' ' + Part + '\n';
}

// Has all types of problems, also in submodels.
static QByteArray lcMakeProblemModel()
{
	return "0 FILE main.ldr\n" +
		lcProblemLine("3001.dat", 0, -24, 0) + lcProblemLine("3001.dat", 0, -48, 0) + lcProblemLine("3001.dat", 20, -48, 0) + // Overlap.
		lcProblemLine("3020.dat", 0, -56, 0) + // No data for the lower side.
		lcProblemLine("3024.dat", 200, -8, 0) + lcProblemLine("3024.dat", 220, -40, 0) + // Floats.
		lcProblemLine("tower.ldr", 400, 0, 0) + lcProblemLine("tower.ldr", 600, 0, 0, "-1 0 0 0 1 0 0 0 1") + "0 STEP\n" + lcProblemLine("tower.ldr", 800, -200, 0, "0.8 0 0.6 0 1 0 -0.6 0 0.8") +
		"0 FILE tower.ldr\n" + lcProblemLine("3001.dat", 0, -24, 0) + lcProblemLine("3039.dat", 20, -48, 10) + lcProblemLine("3039.dat", 20, -48, 0) + lcProblemLine("3005.dat", 60, -24, 30);
}

// The ids of pieces are different in each run.
static QString lcReplaceProblemIds(const QString& Text)
{
	static const QRegularExpression Id("piece (\\d+)");
	QRegularExpressionMatchIterator Matches = Id.globalMatch(Text);
	QStringList Ids;
	QString Result;
	int End = 0;

	while (Matches.hasNext())
	{
		const QRegularExpressionMatch Match = Matches.next();

		if (!Ids.contains(Match.captured(1)))
			Ids.append(Match.captured(1));

		Result += Text.mid(End, Match.capturedStart() - End) + QString("piece #%1").arg(Ids.indexOf(Match.captured(1)) + 1);
		End = Match.capturedEnd();
	}

	return Result + Text.mid(End);
}

void lcProblemsTests::CheckModelTextOfFixedModel()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));

	const lcMcpToolResult Result = Test.Call("check_model");
	QVERIFY(Result.Ok);
	QCOMPARE(lcReplaceProblemIds(Result.Text), QString(
		"Model: main.ldr\n"
		"Parts that were checked, including the ones in submodels: 18\n"
		"Overlapping pairs: 4\n"
		"Held by connections: 10\n"
		"Loose parts: 7 in 6 groups, with the ground at y = 0\n"
		"Hold not checked: 1 parts, because some parts have no connection data. 1 of them have a stud of another part inside or are held by one of these, 0 only touch other parts.\n"
		"\n"
		"Overlapping pairs, 4 of 4:\n"
		"- main.ldr > piece #1, 3001.dat at 0 -48 0\n"
		"  with main.ldr > piece #2, 3001.dat at 20 -48 0\n"
		"- main.ldr > tower.ldr (piece #3) > piece #4, 3039.dat at 420 -48 10\n"
		"  with main.ldr > tower.ldr (piece #3) > piece #5, 3039.dat at 420 -48 0\n"
		"- main.ldr > tower.ldr (piece #6) > piece #4, 3039.dat at 580 -48 10\n"
		"  with main.ldr > tower.ldr (piece #6) > piece #5, 3039.dat at 580 -48 0\n"
		"- main.ldr > tower.ldr (piece #7) > piece #4, 3039.dat at 822 -248 -4\n"
		"  with main.ldr > tower.ldr (piece #7) > piece #5, 3039.dat at 816 -248 -12\n"
		"\n"
		"Loose groups, 6 of 6, with one part of each:\n"
		"- main.ldr > piece #8, 3024.dat at 220 -40 0 | 1 parts down to y = -32, floats\n"
		"- main.ldr > tower.ldr (piece #3) > piece #5, 3039.dat at 420 -48 0 | 1 parts down to y = -24, touches other parts but isn't connected to them\n"
		"- main.ldr > tower.ldr (piece #6) > piece #5, 3039.dat at 580 -48 0 | 1 parts down to y = -24, touches other parts but isn't connected to them\n"
		"- main.ldr > tower.ldr (piece #7) > piece #9, 3001.dat at 800 -224 0 | 2 parts down to y = -200, touches other parts but isn't connected to them\n"
		"- main.ldr > tower.ldr (piece #7) > piece #5, 3039.dat at 816 -248 -12 | 1 parts down to y = -224, touches other parts but isn't connected to them\n"
		"- main.ldr > tower.ldr (piece #7) > piece #10, 3005.dat at 866 -224 -12 | 1 parts down to y = -200, floats\n"
		"Warning: the connection library (shadow.bin) isn't installed next to the parts library, so LeoCAD doesn't know what most parts connect to. Tell the user that it's needed to find out if parts are held, it comes with the LeoCAD packages.\n"
		"Warning: there is no data for the places that studs connect to in 1 types of parts: 3020.dat\n"));
}

// The parts of a mirrored submodel have the same problems as the ones of the original.
void lcProblemsTests::CheckModelMirroredSubmodel()
{
	const QByteArray Submodel = "0 FILE tower.ldr\n" + lcProblemLine("3001.dat", 0, -24, 0) + lcProblemLine("3039.dat", 20, -48, 10) + lcProblemLine("3039.dat", 20, -48, 0) + lcProblemLine("3005.dat", 60, -24, 30);
	QJsonObject Results[2];

	for (int Index = 0; Index < 2; Index++)
	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n" + lcProblemLine("tower.ldr", 0, 0, 0, Index ? "-1 0 0 0 1 0 0 0 1" : "1 0 0 0 1 0 0 0 1") + Submodel));
		Results[Index] = Test.Call("check_model").Data.toObject();
	}

	QVERIFY(Results[0]["overlap_count"].toInt() > 0);

	for (const char* Name : { "parts", "overlap_count", "held", "loose_count", "loose_group_count", "hold_not_checked", "hold_not_checked_with_stud", "ground" })
		QCOMPARE(Results[1][Name], Results[0][Name]);
}

static lcModelCheckOptions lcGetProblemOptions()
{
	return lcModelCheckOptions{ 100, std::nullopt, 60000, nullptr, true };
}

// A check in the background must not depend on what happens to the model.
void lcProblemsTests::SnapshotWithoutModel()
{
	std::shared_ptr<const lcModelCheckSnapshot> Snapshot;
	std::vector<lcObjectId> Path;
	size_t Counts[2][3];

	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load(lcMakeProblemModel()));

		Test.GetModel()->WaitForAssets();
		Snapshot = std::make_shared<lcModelCheckSnapshot>(Test.GetModel(), nullptr, 60000);

		const lcModelCheck Check(Snapshot, lcGetProblemOptions());
		Path = Check.GetPath(Check.GetOverlaps()[1].First);

		Counts[0][0] = Check.GetOverlapCount();
		Counts[0][1] = Check.GetHoldCount(lcModelCheck::lcHold::Loose);
		Counts[0][2] = Check.GetHoldCount(lcModelCheck::lcHold::Held);

		QCOMPARE(lcModelCheckSnapshot::FindPieces(Test.GetModel(), Path).size(), size_t(2));
		QVERIFY(lcModelCheckSnapshot::FindPieces(Test.GetModel(), { static_cast<lcObjectId>(~0U) }).empty());
	}

	const lcModelCheck Check(Snapshot, lcGetProblemOptions());

	Counts[1][0] = Check.GetOverlapCount();
	Counts[1][1] = Check.GetHoldCount(lcModelCheck::lcHold::Loose);
	Counts[1][2] = Check.GetHoldCount(lcModelCheck::lcHold::Held);

	QCOMPARE(Counts[1][0], size_t(4));

	for (int Index = 0; Index < 3; Index++)
		QCOMPARE(Counts[1][Index], Counts[0][Index]);

	QVERIFY(Check.GetPath(Check.GetOverlaps()[1].First) == Path);
}

void lcProblemsTests::SnapshotShapeCache()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	lcModelCheckSnapshot::lcShapeCache Cache;
	const lcModelCheckSnapshot First(Test.GetModel(), &Cache, 60000);
	const lcModelCheckSnapshot Second(Test.GetModel(), &Cache, 60000);

	QCOMPARE(First.GetParts().size(), size_t(18));
	QCOMPARE(Second.GetParts().size(), size_t(18));
	QVERIFY(First.GetPartsWithoutData() == std::set<QString>{ "3020.dat" });
	QVERIFY(Second.GetPartsWithoutData() == First.GetPartsWithoutData());

	for (size_t Index = 0; Index < First.GetParts().size(); Index++)
		QVERIFY(Second.GetParts()[Index].Shape == First.GetParts()[Index].Shape);
}

void lcProblemsTests::CheckProblemsOfParts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	const std::shared_ptr<const lcModelCheckSnapshot> Snapshot = std::make_shared<lcModelCheckSnapshot>(Test.GetModel(), nullptr, 60000);
	const lcModelCheck Check(Snapshot, lcGetProblemOptions());
	size_t Overlap = 0, Loose = 0, Unchecked = 0;

	for (uint32_t Part = 0; Part < Check.GetPartCount(); Part++)
	{
		const lcPartProblems Problems = Check.GetProblems(Part);

		Overlap += Problems.testFlag(lcPartProblem::Overlap);
		Loose += Problems.testFlag(lcPartProblem::Loose);
		Unchecked += Problems.testFlag(lcPartProblem::HoldUnchecked);
		QVERIFY(!Problems.testFlag(lcPartProblem::Loose) || !Problems.testFlag(lcPartProblem::HoldUnchecked));
	}

	// The four pairs don't share a part. All parts of a loose group are marked, and not only the first one.
	QCOMPARE(Overlap, 2 * Check.GetOverlapCount());
	QCOMPARE(Loose, Check.GetHoldCount(lcModelCheck::lcHold::Loose));
	QCOMPARE(Loose, Check.GetLooseGroupCount() + 1);
	QCOMPARE(Unchecked, size_t(1));

	lcModelCheckOptions Options = lcGetProblemOptions();
	Options.KeepPartProblems = false;
	QVERIFY(!lcModelCheck(Snapshot, Options).GetProblems(0));
}

void lcProblemsTests::CheckCanceled()
{
	QByteArray LDraw = "0 FILE main.ldr\n";

	for (int Index = 0; Index < 2000; Index++)
		LDraw += lcProblemLine("3001.dat", (Index % 50) * 60, -24, (Index / 50) * 30);

	lcMcpTestWindow Test;
	QVERIFY(Test.Load(LDraw));
	Test.GetModel()->WaitForAssets();

	const std::shared_ptr<const lcModelCheckSnapshot> Snapshot = std::make_shared<lcModelCheckSnapshot>(Test.GetModel(), nullptr, 60000);
	const std::shared_ptr<std::atomic<bool>> Cancel = std::make_shared<std::atomic<bool>>(false);
	lcModelCheckOptions Options = lcGetProblemOptions();
	Options.Cancel = Cancel;

	QVERIFY(!lcModelCheck(Snapshot, Options).IsStopped());

	*Cancel = true;
	const lcModelCheck Check(Snapshot, Options);
	QVERIFY(Check.IsStopped());
	QCOMPARE(Check.GetHoldCount(lcModelCheck::lcHold::Held), size_t(0));

	// A snapshot that isn't complete doesn't give results.
	const std::shared_ptr<const lcModelCheckSnapshot> Stopped = std::make_shared<lcModelCheckSnapshot>(Test.GetModel(), nullptr, -1);
	QVERIFY(Stopped->IsStopped());
	QVERIFY(lcModelCheck(Stopped, lcGetProblemOptions()).IsStopped());
}

// LeoCAD waits for the thread of a check when it ends, so the check looks at the flag before it compares the parts too. That takes a second for a million of them.
void lcProblemsTests::CheckCanceledEarly()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcProblemLine("3001.dat", 0, -24, 0)));
	Test.GetModel()->WaitForAssets();

	lcModelCheckOptions Options = lcGetProblemOptions();
	Options.Cancel = std::make_shared<std::atomic<bool>>(true);
	QVERIFY(lcModelCheck(std::make_shared<lcModelCheckSnapshot>(Test.GetModel(), nullptr, 60000), Options).IsStopped());
}

static const lcModel* lcGetProblemTestModel()
{
	return gApplication->mProject ? gApplication->mProject->GetActiveModel() : nullptr;
}

static QJsonArray lcMakeProblemMove(const QJsonValue& Id, int x, int y, int z)
{
	return QJsonArray{ QJsonObject{ { "op", "move" }, { "pieces", QJsonArray{ Id } }, { "by", QJsonArray{ x, y, z } } } };
}

// Returns as soon as the state is reached. A check can be over in a few milliseconds.
static bool lcWaitForCheck(lcProblemChecker& Checker, lcProblemChecker::lcState State)
{
	QEventLoop Loop;

	QObject::connect(&Checker, &lcProblemChecker::ProblemsChanged, &Loop, [&Checker, &Loop, State]()
	{
		if (Checker.GetState() == State)
			Loop.exit(1);
	});

	QTimer::singleShot(10000, &Loop, &QEventLoop::quit);

	return Checker.GetState() == State || Loop.exec() == 1;
}

void lcProblemsTests::CheckerDelay()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
	QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Disabled);

	Checker.SetDelay(100);
	Checker.SetEnabled(true);
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
	QCOMPARE(Checker.GetCheckCount(), 1);

	// Several changes in a row are checked once.
	const QJsonValue Id = Test.GetIds()[0];

	for (int Index = 0; Index < 10; Index++)
	{
		QVERIFY(Test.Edit(lcMakeProblemMove(Id, 1, 0, 0)).Ok);
		Checker.ModelChanged();
		QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Waiting);
		QVERIFY(Checker.GetProblems());
		QTest::qWait(5);
	}

	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
	QCOMPARE(Checker.GetCheckCount(), 2);

	// Nothing to do if nothing changed.
	Checker.ModelChanged();
	QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Finished);

	// Selecting a piece isn't a change.
	QVERIFY(Test.Call("select", { { "pieces", QJsonArray{ Id } } }).Ok);
	Checker.ModelChanged();
	QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Finished);
}

void lcProblemsTests::CheckerFindsParts()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));

	lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
	Checker.SetDelay(1);
	Checker.SetEnabled(true);
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));

	const lcProblemSet* const Problems = Checker.GetProblems();
	QVERIFY(Problems);
	QVERIFY(Problems->Model == Test.GetModel());
	QVERIFY(Problems->IsComplete);
	QCOMPARE(Problems->PartCount, size_t(18));
	QCOMPARE(Problems->OverlapCount, size_t(4));
	QCOMPARE(Problems->LooseCount, size_t(7));
	QCOMPARE(Problems->UncheckedCount, size_t(1));
	QVERIFY(Problems->PartsWithoutData == std::set<QString>{ "3020.dat" });
	QCOMPARE(Problems->Problems.size(), size_t(4 + 6));

	// All parts of a problem are known, with the pieces that lead to them.
	size_t PartCount = 0;

	for (const lcProblem& Problem : Problems->Problems)
	{
		QCOMPARE(Problem.Parts.size(), Problem.PartCount);
		PartCount += Problem.PartCount;

		for (const std::vector<lcObjectId>& Path : Problem.Parts)
			QCOMPARE(lcModelCheckSnapshot::FindPieces(Test.GetModel(), Path).size(), Path.size());
	}

	QCOMPARE(PartCount, size_t(2 * 4 + 7));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Test.GetModel()->GetPieces();
	const std::vector<std::unique_ptr<lcPiece>>& TowerPieces = Pieces[6]->mPieceData->GetModel()->GetPieces();

	QCOMPARE(Problems->Root.Parts.size(), size_t(3)); // Without the part that can't be checked.
	QVERIFY(Problems->Root.Parts.at(Pieces[1]->GetId()) == lcPartProblems(lcPartProblem::Overlap));
	QVERIFY(Problems->Root.Parts.at(Pieces[5]->GetId()) == lcPartProblems(lcPartProblem::Loose));
	QCOMPARE(Problems->Root.Submodels.size(), size_t(3));

	// The first brick only has a problem in the tower that is in the air.
	QCOMPARE(Problems->Root.Submodels.at(Pieces[6]->GetId())->Parts.count(TowerPieces[0]->GetId()), size_t(0));
	QCOMPARE(Problems->Root.Submodels.at(Pieces[8]->GetId())->Parts.count(TowerPieces[0]->GetId()), size_t(1));
}

void lcProblemsTests::CheckerDropsOldResults()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcProblemLine("3001.dat", 0, -24, 0) + lcProblemLine("3001.dat", 20, -24, 0)));
	Test.GetModel()->WaitForAssets();

	lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
	Checker.SetDelay(1);
	Checker.SetEnabled(true);
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Checking));

	// The result of the first check can be there, but the window doesn't know about it yet.
	QVERIFY(Test.Edit(lcMakeProblemMove(Test.GetIds()[1], 200, 0, 0)).Ok);
	Checker.ModelChanged();
	QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Waiting);

	bool FoundOld = false;
	connect(&Checker, &lcProblemChecker::ProblemsChanged, this, [&Checker, &FoundOld]()
	{
		FoundOld |= Checker.GetProblems() && Checker.GetProblems()->OverlapCount;
	});

	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
	QVERIFY(!FoundOld);
	QCOMPARE(Checker.GetProblems()->OverlapCount, size_t(0));

	// Undo, and back to the result that is known.
	Test.GetModel()->UndoAction();
	Checker.ModelChanged();
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
	QCOMPARE(Checker.GetProblems()->OverlapCount, size_t(1));
}

void lcProblemsTests::CheckerModelReplaced()
{
	lcMcpTestWindow Test;
	QByteArray LDraw = "0 FILE main.ldr\n";

	for (int Index = 0; Index < 5000; Index++)
		LDraw += lcProblemLine("3001.dat", (Index % 50) * 60, -24, (Index / 50) * 30);

	QVERIFY(Test.Load(LDraw));
	Test.GetModel()->WaitForAssets();

	lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
	Checker.SetDelay(1);
	Checker.SetEnabled(true);
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Checking));

	// The model and its pieces are deleted during the check.
	QVERIFY(Test.Call("new_project", { { "discard_changes", true } }).Ok);
	Checker.ModelChanged();
	QVERIFY(!Checker.GetProblems());
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
	QVERIFY(Checker.GetProblems()->Model == Test.GetModel());
	QCOMPARE(Checker.GetProblems()->PartCount, size_t(0));
}

// The window can be closed at any time.
void lcProblemsTests::CheckerDeletedDuringCheck()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	for (int Index = 0; Index < 20; Index++)
	{
		lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
		Checker.SetDelay(1);
		Checker.SetEnabled(true);
		QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Checking));
	}
}

void lcProblemsTests::CheckerLimit()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
	Checker.SetDelay(1);
	Checker.SetMaxPartCount(17); // The parts in submodels count, too.
	Checker.SetEnabled(true);
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::TooLarge));
	QVERIFY(!Checker.GetProblems());
	QCOMPARE(Checker.GetCheckCount(), 0);

	Checker.CheckNow();
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
	QCOMPARE(Checker.GetProblems()->OverlapCount, size_t(4));

	// Only until the next change.
	QVERIFY(Test.Edit(lcMakeProblemMove(Test.GetIds()[0], 1, 0, 0)).Ok);
	Checker.ModelChanged();
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::TooLarge));
	QCOMPARE(Checker.GetCheckCount(), 1);

	Checker.SetMaxPartCount(18);
	QVERIFY(Test.Edit(lcMakeProblemMove(Test.GetIds()[0], -1, 0, 0)).Ok);
	Checker.ModelChanged();
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Finished));
}

void lcProblemsTests::CheckerDisabled()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	lcProblemChecker Checker(lcGetProblemTestModel, nullptr);
	Checker.SetDelay(1);
	Checker.ModelChanged();
	Checker.CheckNow();
	QTest::qWait(50);
	QCOMPARE(Checker.GetCheckCount(), 0);
	QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Disabled);

	Checker.SetEnabled(true);
	QVERIFY(lcWaitForCheck(Checker, lcProblemChecker::lcState::Checking));
	Checker.SetEnabled(false);
	QTest::qWait(50);
	QVERIFY(Checker.GetState() == lcProblemChecker::lcState::Disabled);
	QVERIFY(!Checker.GetProblems());
	QCOMPARE(Checker.GetCheckCount(), 1);
}

void lcProblemsTests::SceneProblemStates()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMakeProblemModel()));
	Test.GetModel()->WaitForAssets();

	const std::shared_ptr<const lcModelCheckSnapshot> Snapshot = std::make_shared<lcModelCheckSnapshot>(Test.GetModel(), nullptr, 60000);
	const std::shared_ptr<const lcProblemSet> Problems = lcProblemChecker::FindProblems(Snapshot, nullptr);
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Test.GetModel()->GetPieces();
	const std::vector<std::unique_ptr<lcPiece>>& TowerPieces = Pieces[6]->mPieceData->GetModel()->GetPieces();
	lcScene Scene;

	// Problems are not shown.
	QVERIFY(Scene.GetProblemState(Pieces[1].get(), lcRenderMeshState::Default) == lcRenderMeshState::Default);

	Scene.SetProblems(Problems.get());
	QVERIFY(Scene.GetProblemState(Pieces[0].get(), lcRenderMeshState::Default) == lcRenderMeshState::Default);
	QVERIFY(Scene.GetProblemState(Pieces[3].get(), lcRenderMeshState::Default) == lcRenderMeshState::Default); // Not checked isn't loose.
	QVERIFY(Scene.GetProblemState(Pieces[5].get(), lcRenderMeshState::Default) == lcRenderMeshState::Loose);

	for (lcRenderMeshState State : { lcRenderMeshState::Default, lcRenderMeshState::Faded, lcRenderMeshState::Highlighted })
		QVERIFY(Scene.GetProblemState(Pieces[1].get(), State) == lcRenderMeshState::Overlap);

	for (lcRenderMeshState State : { lcRenderMeshState::Selected, lcRenderMeshState::Focused, lcRenderMeshState::Preview })
		QVERIFY(Scene.GetProblemState(Pieces[1].get(), State) == State);

	// The same brick has a problem in one of the submodels.
	QVERIFY(Scene.GetProblemState(TowerPieces[0].get(), lcRenderMeshState::Default) == lcRenderMeshState::Default);

	Scene.PushSubmodelInstance(Pieces[6].get());
	QVERIFY(Scene.GetProblemState(TowerPieces[0].get(), lcRenderMeshState::Default) == lcRenderMeshState::Default);
	QVERIFY(Scene.GetProblemState(TowerPieces[1].get(), lcRenderMeshState::Default) == lcRenderMeshState::Overlap);
	Scene.PopSubmodelInstance();

	Scene.PushSubmodelInstance(Pieces[8].get());
	QVERIFY(Scene.GetProblemState(TowerPieces[0].get(), lcRenderMeshState::Default) == lcRenderMeshState::Loose);

	// Submodels without problems.
	Scene.PushSubmodelInstance(Pieces[8].get());
	QVERIFY(Scene.GetProblemState(TowerPieces[0].get(), lcRenderMeshState::Default) == lcRenderMeshState::Default);
	Scene.PopSubmodelInstance();
	Scene.PopSubmodelInstance();
	QVERIFY(Scene.GetProblemState(Pieces[1].get(), lcRenderMeshState::Default) == lcRenderMeshState::Overlap);
}

static QToolButton* lcFindProblemsButton(const lcMcpTestWindow& Test)
{
	return Test.Window->findChild<QToolButton*>("problems");
}

void lcProblemsTests::HighlightCommand()
{
	const bool Previous = lcGetPreferences().mHighlightProblems;
	lcGetPreferences().mHighlightProblems = false;

	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load(lcMakeProblemModel()));
		Test.GetModel()->WaitForAssets();

		QAction* const Action = Test.Window->mActions[LC_VIEW_HIGHLIGHT_PROBLEMS];
		QToolButton* const Button = lcFindProblemsButton(Test);
		QVERIFY(Button && Button->isHidden());
		QVERIFY(Action->isCheckable() && !Action->isChecked());

		Action->trigger();
		QVERIFY(Action->isChecked());
		QVERIFY(lcGetPreferences().mHighlightProblems);
		QVERIFY(!Button->isHidden());
		QCOMPARE(Button->text(), QString("Problems: ..."));
		QTRY_COMPARE(Button->text(), QString("Overlaps: 4, loose: 7, hold not checked: 1"));
		QVERIFY(Button->toolTip().contains("3020.dat"));
		QVERIFY(Button->toolTip().contains("shadow.bin"));

		// The window notices the changes of a client.
		QVERIFY(Test.Edit(lcMakeProblemMove(Test.GetIds()[2], 300, 0, 300)).Ok);
		QCOMPARE(Button->text(), QString("Overlaps: 4, loose: 7, hold not checked: 1 ..."));
		QTRY_COMPARE(Button->text(), QString("Overlaps: 3, loose: 8, hold not checked: 1"));

		// Also the ones in submodels, and undo.
		const QString Before = Button->text();
		const QJsonArray Pieces = Test.GetPieces({ { "model", "tower.ldr" } });
		QVERIFY(Test.Call("edit_model", { { "model", "tower.ldr" }, { "ops", QJsonArray{ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Pieces[1].toObject()["id"], Pieces[2].toObject()["id"] } } } } } }).Ok);
		QTRY_COMPARE(Button->text(), QString("Overlaps: 0, loose: 4, hold not checked: 1"));
		QVERIFY(Test.Call("undo", { { "model", "tower.ldr" } }).Ok);
		QTRY_COMPARE(Button->text(), Before);

		Action->trigger();
		QVERIFY(!Action->isChecked());
		QVERIFY(Button->isHidden());
		QVERIFY(!Test.Window->GetProblems(Test.GetModel()));
	}

	lcGetPreferences().mHighlightProblems = Previous;
}

void lcProblemsTests::ProblemsList()
{
	const bool Previous = lcGetPreferences().mHighlightProblems;
	lcGetPreferences().mHighlightProblems = false;

	{
		lcMcpTestWindow Test;
		QVERIFY(Test.Load(lcMakeProblemModel()));
		Test.GetModel()->WaitForAssets();

		QDockWidget* const Dock = Test.Window->findChild<QDockWidget*>("ProblemsToolbar");
		QVERIFY(Dock && Dock->isHidden());
		Dock->setFloating(true); // The views of the window need a renderer.
		Test.Window->mActions[LC_VIEW_TOOLBAR_PROBLEMS]->trigger();
		QVERIFY(Dock->isVisible());

		QTreeWidget* const Tree = Dock->findChild<QTreeWidget*>();
		QLabel* const Summary = Dock->findChild<QLabel*>("summary");
		QLabel* const Description = Dock->findChild<QLabel*>("description");
		QCOMPARE(Tree->topLevelItemCount(), 0);
		QCOMPARE(Summary->text(), QString("The model isn't checked"));

		// The button of the list also turns the check on.
		for (QPushButton* Button : Dock->findChildren<QPushButton*>())
			if (Button->text() == "Check Now")
				Button->click();

		QVERIFY(Test.Window->mActions[LC_VIEW_HIGHLIGHT_PROBLEMS]->isChecked());
		QTRY_COMPARE(Summary->text(), QString("Overlaps: 4, loose: 7, hold not checked: 1"));
		QVERIFY(Description->text().contains("3020.dat"));
		QCOMPARE(Tree->topLevelItemCount(), 4 + 6);

		lcModel* const Model = Test.GetModel();
		const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
		const auto GetSelected = [&Pieces]()
		{
			std::vector<size_t> Selected;

			for (size_t Index = 0; Index < Pieces.size(); Index++)
				if (Pieces[Index]->IsSelected())
					Selected.push_back(Index);

			return Selected;
		};

		// Two pieces of the model itself.
		QCOMPARE(Tree->topLevelItem(0)->text(0), QString("Overlap"));
		QCOMPARE(Tree->topLevelItem(0)->text(3), QString());
		lcView* const View = Test.Window->GetActiveView();
		View->SetSize(800, 600);
		View->GetCamera()->SetViewpoint(lcVector3(5000, 5000, 5000), lcVector3(4000, 4000, 4000), lcVector3(0, 0, 1));
		Tree->setCurrentItem(Tree->topLevelItem(0));
		QVERIFY(GetSelected() == (std::vector<size_t>{ 1, 2 }));

		// They are in the middle of the view, large enough to see them, and not cut off.
		lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);
		Pieces[1]->CompareBoundingBox(Pieces[1]->GetWorldMatrix(), Min, Max);
		Pieces[2]->CompareBoundingBox(Pieces[2]->GetWorldMatrix(), Min, Max);
		lcVector3 Corners[8];
		lcGetBoxCorners(Min, Max, Corners);
		float Left = FLT_MAX, Right = -FLT_MAX;
		for (const lcVector3& Corner : Corners)
		{
			const lcVector3 Screen = View->ProjectPoint(Corner);
			QVERIFY(Screen.x > 0.0f && Screen.x < 800.0f && Screen.y > 0.0f && Screen.y < 600.0f);
			Left = std::min(Left, Screen.x);
			Right = std::max(Right, Screen.x);
		}
		QVERIFY(Right - Left > 100.0f);

		// Parts in a submodel select it. It's in the second step, so it has to be shown first.
		Model->SetCurrentStep(1, true);
		QCOMPARE(Tree->topLevelItem(3)->text(2), QString("2"));
		QCOMPARE(Tree->topLevelItem(3)->text(3), QString("tower.ldr"));
		Tree->setCurrentItem(Tree->topLevelItem(3));
		QVERIFY(GetSelected() == (std::vector<size_t>{ 8 }));
		QCOMPARE(Model->GetCurrentStep(), lcStep(2));

		// Also while the submodel is edited.
		Model->SetSelectionAndFocusAction({ Pieces[6].get() }, Pieces[6].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
		Test.Window->GetActiveView()->SetSelectedSubmodelActive();
		QVERIFY(Test.Window->GetActiveView()->GetActiveModel() != Model);
		Tree->setCurrentItem(Tree->topLevelItem(4));
		QVERIFY(Test.Window->GetActiveView()->GetActiveModel() == Model);
		QVERIFY(GetSelected() == (std::vector<size_t>{ 5 }));

		Tree->selectAll();
		QVERIFY(GetSelected() == (std::vector<size_t>{ 1, 2, 5, 6, 7, 8 }));

		// Rows of pieces that don't exist any more don't do anything.
		const QJsonArray Ids = Test.GetIds();
		QVERIFY(Test.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Ids[5] } } } }).Ok);
		QVERIFY(Test.Call("select", { { "pieces", QJsonArray() } }).Ok);
		Tree->setCurrentItem(Tree->topLevelItem(4));
		QVERIFY(GetSelected().empty());

		QTRY_COMPARE(Tree->topLevelItemCount(), 4 + 5);

		// Closing the project empties the list.
		QVERIFY(Test.Call("new_project", { { "discard_changes", true } }).Ok);
		QTRY_COMPARE(Summary->text(), QString("No problems found"));
		QCOMPARE(Tree->topLevelItemCount(), 0);

		Test.Window->mActions[LC_VIEW_HIGHLIGHT_PROBLEMS]->trigger();
	}

	lcGetPreferences().mHighlightProblems = Previous;
}
