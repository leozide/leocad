#include "lc_global.h"
#include "lc_problems_test.h"
#include "lc_mcptestproject.h"
#include "lc_model.h"
#include "lc_modelcheck.h"
#include "piece.h"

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
