#include "lc_global.h"
#include "lc_mirror_test.h"
#include "lc_mcptestproject.h"
#include "group.h"
#include "piece.h"

// Four pieces with everything that a piece can have, in two steps.
static const char* const lcMirrorPieces =
	"0 FILE main.ldr\n"
	"1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	"0 !LEOCAD PIECE STEP_HIDE 7\n"
	"1 2 100 0 0 0 0 1 0 1 0 -1 0 0 3005.dat\n"
	"0 STEP\n"
	"0 !LEOCAD PIECE HIDDEN\n"
	"0 !LEOCAD PIECE PIVOT  1 2 3 1 0 0 0 1 0 0 0 1\n"
	"1 3 200 -24 0 1 0 0 0 1 0 0 0 1 3024.dat\n"
	"0 !LEOCAD PIECE POSITION_KEY 2 300 0 0\n"
	"0 !LEOCAD PIECE POSITION_KEY 3 320 0 0\n"
	"1 0x2FF8000 300 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

// The parts, colors, steps and groups of a model in the order of its pieces.
static QString lcGetMirrorPieces(const lcModel* Model)
{
	QStringList Pieces;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		QString Text = QString("%1 %2 %3").arg(Piece->GetID(), QString::number(Piece->GetColorCode(), 16), QString::number(Piece->GetStepShow()));

		for (const lcGroup* Group = Piece->GetGroup(); Group; Group = Group->mGroup)
			Text += '/' + Group->mName;

		Pieces.append(Text);
	}

	return Pieces.join(", ");
}

static std::vector<lcObject*> lcGetMirrorObjects(const lcModel* Model, const std::vector<size_t>& Indices)
{
	std::vector<lcObject*> Objects;

	for (size_t Index : Indices)
		Objects.push_back(Model->GetPieces()[Index].get());

	return Objects;
}

void lcMirrorTests::DuplicateKeepsOrderStepsAndProperties()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMirrorPieces));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1, 3005.dat 2 1, 3024.dat 3 2, 3001.dat 2ff8000 2"));

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	Pieces[2]->SetHidden(false);
	Model->SetCurrentStep(2);
	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 1, 2, 3 }), nullptr, 0, lcSelectionMode::Single);
	Pieces[2]->SetHidden(true);
	Model->DuplicateSelectedPieces();

	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1, 3005.dat 2 1, 3005.dat 2 1, 3024.dat 3 2, 3024.dat 3 2, 3001.dat 2ff8000 2, 3001.dat 2ff8000 2"));
	QVERIFY(Model->GetPieceList().IsConsistent());

	for (size_t Index : { 1, 3, 5 })
	{
		lcPieceHistoryState Original = Pieces[Index]->GetHistoryState();
		const lcPieceHistoryState Copy = Pieces[Index + 1]->GetHistoryState();

		QVERIFY(Original.Id != Copy.Id);
		Original.Id = Copy.Id;
		Original.FileLine = Copy.FileLine;
		QVERIFY(Original == Copy);
		QVERIFY(Pieces[Index]->mModelWorld == Pieces[Index + 1]->mModelWorld);
		QCOMPARE(Copy.FileLine, -1);
	}

	QCOMPARE(Pieces[2]->GetStepHide(), lcStep(7));
	QVERIFY(Pieces[4]->IsHidden());
	QVERIFY(Pieces[6]->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, 3));
	QVERIFY(Pieces[4]->GetHistoryState().PivotPointValid);
}

void lcMirrorTests::DuplicateCopiesNestedGroups()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n"
		"0 !LEOCAD GROUP BEGIN Outer #1\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"0 !LEOCAD GROUP BEGIN Inner\n1 2 100 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 3 200 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 !LEOCAD GROUP END\n0 !LEOCAD GROUP END\n"
		"1 4 300 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1/Outer #1, 3001.dat 2 1/Inner/Outer #1, 3001.dat 3 1/Inner/Outer #1, 3001.dat 4 1"));

	// The whole group is selected with one of its pieces.
	Model->SetSelectionAndFocusAction({}, Model->GetPieces()[1].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();
	QCOMPARE(lcGetMirrorPieces(Model), QString("3001.dat 1 1/Outer #1, 3001.dat 1 1/Outer #2, 3001.dat 2 1/Inner/Outer #1, 3001.dat 2 1/Inner1/Outer #2, "
		"3001.dat 3 1/Inner/Outer #1, 3001.dat 3 1/Inner1/Outer #2, 3001.dat 4 1"));
	QCOMPARE(Model->GetGroups().size(), size_t(4));
}

void lcMirrorTests::DuplicateIsOneUndoStep()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMirrorPieces));

	lcModel* Model = Test.GetModel();
	const QString Before = Test.GetLDraw();

	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 0, 1 }), nullptr, 0, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();

	const QString After = Test.GetLDraw();
	QVERIFY(Before != After);
	QCOMPARE(Model->GetUndoDescription(), QString("Duplicate"));

	Model->UndoAction();
	QCOMPARE(Test.GetLDraw(), Before);

	Model->RedoAction();
	QCOMPARE(Test.GetLDraw(), After);
}

void lcMirrorTests::DuplicateSelectsCopies()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcMirrorPieces));

	lcModel* Model = Test.GetModel();
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();

	Model->SetSelectionAndFocusAction(lcGetMirrorObjects(Model, { 0, 1 }), Pieces[1].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Model->DuplicateSelectedPieces();

	QCOMPARE(Pieces.size(), size_t(6));

	for (size_t Index = 0; Index < Pieces.size(); Index++)
		QCOMPARE(Pieces[Index]->IsSelected(), Index == 1 || Index == 3);

	QCOMPARE(Model->GetFocusObject(), Pieces[3].get());
}
