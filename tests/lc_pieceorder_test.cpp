#include "lc_global.h"
#include "lc_pieceorder_test.h"
#include "lc_application.h"
#include "lc_category.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_timelinewidget.h"
#include "piece.h"
#include "project.h"
#include <QtTest/QtTest>
#include <random>

// Opens a project in a main window with the built-in parts library.
struct lcPieceOrderProject
{
	lcPieceOrderProject()
	{
		gApplication->mLibrary = Library.get();
		Library->LoadBuiltinPieceLibrary();
	}

	~lcPieceOrderProject()
	{
		if (Window)
		{
			Window->RemoveAllModelTabs();
			Window.reset();
			gApplication->SetProject(nullptr);
		}

		gApplication->mClipboard = PreviousClipboard;
		gApplication->SetProject(PreviousProject);
		Library.reset();
		gApplication->mLibrary = PreviousLibrary;
		gCategories = PreviousCategories;
	}

	bool Load(const QByteArray& LDraw)
	{
		QFile File(Directory.filePath("model.mpd"));

		if (!File.open(QIODevice::WriteOnly) || File.write(LDraw) != LDraw.size())
			return false;

		File.close();

		const std::shared_ptr<Project> NewProject = gApplication->CreateProject();

		if (!NewProject->Load(File.fileName()))
			return false;

		gApplication->SetProject(NewProject);
		Window = std::make_unique<lcMainWindow>();
		Window->CreateWidgets();
		lcGetActiveProject()->SetActiveModel(0, true);
		Timeline = Window->findChild<lcTimelineWidget*>();

		return Timeline != nullptr;
	}

	lcModel* GetModel() const
	{
		return lcGetActiveProject()->GetActiveModel();
	}

	// Selects the pieces with these colors.
	void Select(const std::vector<quint32>& Colors) const
	{
		GetModel()->SetSelectionAndFocusAction(GetObjects(Colors), nullptr, 0, lcSelectionMode::Single);
	}

	std::vector<lcObject*> GetObjects(const std::vector<quint32>& Colors) const
	{
		std::vector<lcObject*> Objects;

		for (const std::unique_ptr<lcPiece>& Piece : GetModel()->GetPieces())
			if (std::find(Colors.begin(), Colors.end(), Piece->GetColorCode()) != Colors.end())
				Objects.push_back(Piece.get());

		return Objects;
	}

	// In the opposite order, to check that it doesn't matter.
	std::vector<lcPiece*> GetPieces(const std::vector<quint32>& Colors) const
	{
		std::vector<lcPiece*> Pieces;

		for (lcObject* Object : GetObjects(Colors))
			Pieces.insert(Pieces.begin(), static_cast<lcPiece*>(Object));

		return Pieces;
	}

	lcPiecesLibrary* PreviousLibrary = gApplication->mLibrary;
	std::shared_ptr<Project> PreviousProject = gApplication->GetProject();
	lcClipboardData PreviousClipboard = gApplication->mClipboard;
	std::vector<lcLibraryCategory> PreviousCategories = gCategories;
	std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
	QTemporaryDir Directory;
	std::unique_ptr<lcMainWindow> Window;
	lcTimelineWidget* Timeline = nullptr;
};

static QByteArray lcPieceLine(int Color, int Position = 0)
{
	return "1 " + QByteArray::number(Color) + ' ' + QByteArray::number(Position) + " 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";
}

// The color and the step of each piece.
static QString lcGetPieceOrder(const lcModel* Model)
{
	QStringList Order;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		Order.append(QString("%1:%2").arg(QString::number(Piece->GetColorCode()), QString::number(Piece->GetStepShow())));

	return Order.join(' ');
}

static QString lcGetTimelineOrder(const lcTimelineWidget* Timeline)
{
	QStringList Order;

	for (int StepIndex = 0; StepIndex < Timeline->topLevelItemCount(); StepIndex++)
	{
		const QTreeWidgetItem* StepItem = Timeline->topLevelItem(StepIndex);

		for (int PieceIndex = 0; PieceIndex < StepItem->childCount(); PieceIndex++)
		{
			const lcPiece* Piece = reinterpret_cast<lcPiece*>(StepItem->child(PieceIndex)->data(0, Qt::UserRole).value<uintptr_t>());
			Order.append(QString("%1:%2").arg(QString::number(Piece->GetColorCode()), QString::number(StepIndex + 1)));
		}
	}

	return Order.join(' ');
}

static std::vector<uint32_t> lcGetPieceIds(const lcModel* Model)
{
	std::vector<uint32_t> Ids;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		Ids.push_back(static_cast<uint32_t>(Piece->GetId()));

	return Ids;
}

static QByteArray lcGetSavedText(const lcModel* Model)
{
	QByteArray Text;
	QTextStream Stream(&Text, QIODevice::WriteOnly);
	Model->SaveLDraw(Stream, false, 0, lcModelSaveMode::Document);

	return Text;
}

// The lines of a saved model without the header: the color of each piece, a | for each step and the text of other lines.
static QString lcGetSavedOrder(const lcModel* Model)
{
	QStringList Order;

	for (const QByteArray& Line : lcGetSavedText(Model).split('\n'))
	{
		const QList<QByteArray> Tokens = Line.trimmed().split(' ');

		if (Tokens[0] == "1")
			Order.append(QString::fromLatin1(Tokens[1]));
		else if (Tokens.size() > 1 && Tokens[1] == "STEP")
			Order.append("|");
		else if (Tokens.size() > 1 && (Tokens[1] == "//" || Line.contains("STEP_HIDE") || Line.contains("GROUP")))
			Order.append('<' + QString::fromLatin1(Tokens.mid(2).join(' ')) + '>');
	}

	return Order.join(' ');
}

static const QByteArray gPieceOrderModel = lcPieceLine(1) + "0 STEP\n" + lcPieceLine(2) + lcPieceLine(3) + "0 STEP\n" + lcPieceLine(4) + lcPieceLine(5) + "0 STEP\n" + lcPieceLine(6);

void lcPieceOrderTests::PieceOrderLoad()
{
	lcPieceOrderProject Test;

	// The steps of a file are always in order, but it can have empty steps, and pieces that are removed before they are added.
	QVERIFY(Test.Load("0 FILE main.ldr\n0 Description\n0 STEP\n" + lcPieceLine(3) + "0 // first\n0 STEP\n0 STEP\n0 !LEOCAD PIECE STEP_HIDE 2\n" + lcPieceLine(1) +
		"0 !LEOCAD PIECE STEP_HIDE 9\n" + lcPieceLine(5) + "0 !LEOCAD GROUP BEGIN Group\n" + lcPieceLine(2) + "0 STEP\n0 !LEOCAD GROUP BEGIN Child\n" + lcPieceLine(4) +
		"0 !LEOCAD GROUP END\n0 !LEOCAD GROUP END\n" + lcPieceLine(6) + "0 STEP\n0 // last\n0 STEP\n0 FILE sub.ldr\n" + gPieceOrderModel));

	lcModel* Model = Test.GetModel();
	QCOMPARE(lcGetPieceOrder(Model), QString("3:2 1:4 5:4 2:4 4:5 6:5"));
	QCOMPARE(lcGetSavedOrder(Model), QString("| 3 <first> | | <PIECE STEP_HIDE 2> 1 <PIECE STEP_HIDE 9> 5 <GROUP BEGIN Group> 2 | <GROUP BEGIN Child> 4 <GROUP END> <GROUP END> 6 | <last> |"));
	QCOMPARE(lcGetPieceOrder(lcGetActiveProject()->GetModels()[1].get()), QString("1:1 2:2 3:2 4:3 5:3 6:4"));

	Test.Timeline->Update(true, true);
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));

	QByteArray Text = lcGetSavedText(Model);
	QBuffer Buffer(&Text);
	QVERIFY(Buffer.open(QIODevice::ReadOnly));

	lcModel Copy("copy.ldr", lcGetActiveProject(), false);
	QVERIFY(Copy.LoadLDraw(Buffer, lcGetActiveProject()));
	QCOMPARE(lcGetPieceOrder(&Copy), lcGetPieceOrder(Model));
	QCOMPARE(lcGetSavedOrder(&Copy), lcGetSavedOrder(Model));
}

void lcPieceOrderTests::PieceOrderChanges()
{
	struct lcChange
	{
		const char* Name;
		std::vector<quint32> Selection;
		std::function<void(lcPieceOrderProject&)> Function;
		QString Order;
		QString Saved;
	};

	const auto SetStep = [](std::vector<quint32> Colors, lcStep Step)
	{
		return [Colors = std::move(Colors), Step](lcPieceOrderProject& Test)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::SetStep;
			Edit.Pieces = Test.GetPieces(Colors);
			Edit.Step = Step;
			Test.GetModel()->EditPieces({ Edit }, "Edit", nullptr);
		};
	};

	const auto Rearrange = [](lcPieceOrderProject& Test)
	{
		std::vector<std::pair<lcPiece*, lcStep>> PieceSteps;

		for (const auto& [Color, Step] : std::vector<std::pair<quint32, lcStep>>{ { 1, 1 }, { 6, 1 }, { 3, 2 }, { 2, 2 }, { 5, 5 }, { 4, 6 } })
			PieceSteps.emplace_back(Test.GetPieces({ Color }).front(), Step);

		Test.GetModel()->SetPieceSteps(PieceSteps);
	};

	const std::vector<lcChange> Changes
	{
		{ "earlier", { 2, 4 }, [](lcPieceOrderProject& Test) { Test.GetModel()->ShowSelectedPiecesEarlier(); }, "1:1 2:1 3:2 4:2 5:3 6:4", "1 2 | 3 4 | 5 | 6" },
		{ "earlier end", { 1, 3, 5 }, [](lcPieceOrderProject& Test) { Test.GetModel()->ShowSelectedPiecesEarlier(); }, "1:1 3:1 2:2 5:2 4:3 6:4", "1 3 | 2 5 | 4 | 6" },
		{ "later", { 2, 4, 6 }, [](lcPieceOrderProject& Test) { Test.GetModel()->ShowSelectedPiecesLater(); }, "1:1 3:2 5:3 2:3 4:4 6:5", "1 | 3 | 5 2 | 4 | 6" },
		{ "show step", { 3, 4, 6 }, [](lcPieceOrderProject& Test) { Test.GetModel()->SetSelectedPiecesStepShow(1); }, "1:1 3:1 4:1 6:1 2:2 5:3", "1 3 4 6 | 2 | 5" },
		{ "show last step", { 1, 5 }, [](lcPieceOrderProject& Test) { Test.GetModel()->SetSelectedPiecesStepShow(7); }, "2:2 3:2 4:3 6:4 1:7 5:7", "| 2 3 | 4 | 6 | | | 1 5" },
		{ "hide step", { 1, 4 }, [](lcPieceOrderProject& Test) { Test.GetModel()->SetSelectedPiecesStepHide(4); }, "1:1 2:2 3:2 4:3 5:3 6:4", "<PIECE STEP_HIDE 4> 1 | 2 3 | <PIECE STEP_HIDE 4> 4 5 | 6" },
		{ "insert step", {}, [](lcPieceOrderProject& Test) { Test.GetModel()->InsertStepAction(2); }, "1:1 2:3 3:3 4:4 5:4 6:5", "1 | | 2 3 | 4 5 | 6" },
		{ "remove step", {}, [](lcPieceOrderProject& Test) { Test.GetModel()->RemoveStepAction(3); }, "1:1 2:2 3:2 4:2 5:2 6:3", "1 | 2 3 4 5 | 6" },
		{ "remove first step", {}, [](lcPieceOrderProject& Test) { Test.GetModel()->RemoveStepAction(1); }, "1:1 2:1 3:1 4:2 5:2 6:3", "1 2 3 | 4 5 | 6" },
		{ "move to new step", { 1, 5 }, [](lcPieceOrderProject& Test) { Test.GetModel()->InsertStepAndMoveSelectedPieces(2); }, "1:2 5:2 2:3 3:3 4:4 6:5", "| 1 5 | 2 3 | 4 | 6" },
		{ "duplicate", { 2, 6 }, [](lcPieceOrderProject& Test) { Test.GetModel()->DuplicateSelectedPieces(); }, "1:1 2:2 2:2 3:2 4:3 5:3 6:4 6:4", "1 | 2 2 3 | 4 5 | 6 6" },
		{ "delete", { 3, 4, 5 }, [](lcPieceOrderProject& Test) { Test.GetModel()->DeleteSelectedObjects(); }, "1:1 2:2 6:4", "1 | 2 | | 6" },
		{ "erase", {}, [](lcPieceOrderProject& Test) { Test.GetModel()->EraserToolClicked(Test.GetPieces({ 4 }).front()); }, "1:1 2:2 3:2 5:3 6:4", "1 | 2 3 | 5 | 6" },
		{ "timeline", {}, Rearrange, "1:1 6:1 3:2 2:2 5:5 4:6", "1 6 | 3 2 | | | 5 | 4" },
		{ "edit step", {}, SetStep({ 3, 4, 6 }, 1), "1:1 3:1 4:1 6:1 2:2 5:3", "1 3 4 6 | 2 | 5" },
		{ "edit same step", {}, SetStep({ 2, 4, 6 }, 3), "1:1 3:2 4:3 5:3 2:3 6:3", "1 | 3 | 4 5 2 6" }
	};

	for (const lcChange& Change : Changes)
	{
		lcPieceOrderProject Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel));

		lcModel* Model = Test.GetModel();
		Test.Timeline->Update(true, true);
		Test.Select(Change.Selection);

		const QByteArray Text = lcGetSavedText(Model);
		const std::vector<uint32_t> Ids = lcGetPieceIds(Model);
		QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 4:3 5:3 6:4"));

		Change.Function(Test);
		QVERIFY2(lcGetPieceOrder(Model) == Change.Order, qPrintable(QString("%1: %2").arg(Change.Name, lcGetPieceOrder(Model))));
		QVERIFY2(lcGetSavedOrder(Model) == Change.Saved, qPrintable(QString("%1: %2").arg(Change.Name, lcGetSavedOrder(Model))));
		QCOMPARE(lcGetTimelineOrder(Test.Timeline), Change.Order);

		const QByteArray ChangedText = lcGetSavedText(Model);
		const std::vector<uint32_t> ChangedIds = lcGetPieceIds(Model);

		for (int Repeat = 0; Repeat < 2; Repeat++)
		{
			Model->UndoAction();
			QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 4:3 5:3 6:4"));
			QCOMPARE(lcGetSavedText(Model), Text);
			QCOMPARE(lcGetPieceIds(Model), Ids);
			QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));

			Model->RedoAction();
			QCOMPARE(lcGetPieceOrder(Model), Change.Order);
			QCOMPARE(lcGetSavedText(Model), ChangedText);
			QCOMPARE(lcGetPieceIds(Model), ChangedIds);
			QCOMPARE(lcGetTimelineOrder(Test.Timeline), Change.Order);
		}
	}
}

void lcPieceOrderTests::PieceOrderEdits()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel));

	lcModel* Model = Test.GetModel();
	Test.Timeline->Update(true, true);

	const lcPieceDataRef PieceData = Model->GetPieces()[0]->mPieceData;
	const auto Add = [&PieceData](quint32 ColorCode, lcStep Step)
	{
		lcPieceEdit Edit;
		Edit.Type = lcPieceEditType::Add;
		Edit.PieceData = PieceData;
		Edit.PieceId = "3001.dat";
		Edit.ColorCode = ColorCode;
		Edit.Step = Step;

		return Edit;
	};

	const auto Change = [&Test](lcPieceEditType Type, const std::vector<quint32>& Colors, lcStep Step)
	{
		lcPieceEdit Edit;
		Edit.Type = Type;
		Edit.Pieces = Test.GetPieces(Colors);
		Edit.Step = Step;

		return Edit;
	};

	// Each edit sees the result of the ones before.
	const std::vector<lcPiece*> NewPieces = Model->EditPieces({ Add(7, 2), Change(lcPieceEditType::SetStep, { 1, 5 }, 2), Add(8, 2), Change(lcPieceEditType::SetStep, { 6 }, 1),
		Change(lcPieceEditType::SetStep, { 5 }, 1), Change(lcPieceEditType::Remove, { 3 }, 0), Add(9, 9), Add(10, 1), Change(lcPieceEditType::SetStep, { 6 }, 2) }, "Edit", nullptr);

	const QString Order("5:1 10:1 2:2 7:2 1:2 8:2 6:2 4:3 9:9");
	QCOMPARE(lcGetPieceOrder(Model), Order);
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), Order);
	QCOMPARE(NewPieces.size(), size_t(4));
	QCOMPARE(NewPieces[2]->GetColorCode(), quint32(9));

	Model->UndoAction();
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 4:3 5:3 6:4"));
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));
	Model->RedoAction();
	QCOMPARE(lcGetPieceOrder(Model), Order);
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), Order);

	// New pieces of the user go to the end of the current step.
	Model->SetCurrentStep(2, true);
	Test.Window->mColorIndex = lcGetColorIndex(11);
	QVERIFY(Model->AddPieceAction(PieceData.Get(), LC_PIECE_SECTION_INVALID));
	QCOMPARE(lcGetPieceOrder(Model), QString("5:1 10:1 2:2 7:2 1:2 8:2 6:2 11:2 4:3 9:9"));
	Model->UndoAction();
	QCOMPARE(lcGetPieceOrder(Model), Order);
}

void lcPieceOrderTests::PieceOrderPaste()
{
	for (const bool PasteToCurrentStep : { false, true })
	{
		lcPieceOrderProject Test;
		QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel));

		lcModel* Model = Test.GetModel();
		Test.Timeline->Update(true, true);
		Model->SetCurrentStep(3, true);
		gApplication->mClipboard.Data = lcPieceLine(7) + lcPieceLine(8) + "0 STEP\n0 STEP\n" + lcPieceLine(9) + "0 STEP\n0 STEP\n0 STEP\n" + lcPieceLine(10);

		const lcResult<void> Result = Model->Paste(PasteToCurrentStep);
		QVERIFY(Result.has_value());

		const QString Order(PasteToCurrentStep ? "1:1 2:2 3:2 4:3 5:3 7:3 8:3 9:3 10:3 6:4" : "1:1 7:1 8:1 2:2 3:2 4:3 5:3 9:3 6:4 10:6");
		QCOMPARE(lcGetPieceOrder(Model), Order);
		QCOMPARE(lcGetTimelineOrder(Test.Timeline), Order);
		QCOMPARE(lcGetSavedOrder(Model), QString(PasteToCurrentStep ? "1 | 2 3 | 4 5 7 8 9 10 | 6" : "1 7 8 | 2 3 | 4 5 9 | 6 | | 10"));

		const std::vector<uint32_t> Ids = lcGetPieceIds(Model);
		Model->UndoAction();
		QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 4:3 5:3 6:4"));
		Model->RedoAction();
		QCOMPARE(lcGetPieceOrder(Model), Order);
		QCOMPARE(lcGetPieceIds(Model), Ids);
		QCOMPARE(lcGetTimelineOrder(Test.Timeline), Order);
	}
}

void lcPieceOrderTests::PieceOrderMerge()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel));

	QByteArray Text = "0 Description\n0 STEP\n" + lcPieceLine(7) + "0 // comment\n" + lcPieceLine(8) + "0 STEP\n" + lcPieceLine(9) + "0 STEP\n0 STEP\n0 STEP\n" + lcPieceLine(10);
	QBuffer Buffer(&Text);
	QVERIFY(Buffer.open(QIODevice::ReadOnly));

	std::unique_ptr<lcModel> Other = std::make_unique<lcModel>("other.ldr", lcGetActiveProject(), false);
	QVERIFY(Other->LoadLDraw(Buffer, lcGetActiveProject()));
	const std::vector<uint32_t> OtherIds = lcGetPieceIds(Other.get());

	lcModel* Model = Test.GetModel();
	const std::vector<uint32_t> Ids = lcGetPieceIds(Model);
	Model->Merge(std::move(Other));

	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 7:2 8:2 4:3 5:3 9:3 6:4 10:6"));
	QCOMPARE(lcGetSavedOrder(Model), QString("1 | 2 3 7 8 | 4 5 9 | 6 | | 10"));
	QCOMPARE(lcGetPieceIds(Model), (std::vector<uint32_t>{ Ids[0], Ids[1], Ids[2], OtherIds[0], OtherIds[1], Ids[3], Ids[4], OtherIds[2], Ids[5], OtherIds[3] }));
}

void lcPieceOrderTests::PieceOrderSubmodels()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel + "0 FILE sub.ldr\n" + lcPieceLine(7) + "0 STEP\n" + lcPieceLine(8) + lcPieceLine(9)));

	lcModel* Model = Test.GetModel();
	lcModel* Submodel = lcGetActiveProject()->GetModels()[1].get();
	Test.Timeline->Update(true, true);

	// The submodel takes the place of the first piece, and its pieces keep their distance in steps.
	Test.Select({ 3, 4, 6 });
	Model->MoveSelectionToModel(Submodel);
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 16:2 5:3"));
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));
	QCOMPARE(lcGetPieceOrder(Submodel), QString("7:1 3:1 8:2 9:2 4:2 6:3"));

	// All pieces of the submodel get the step of the instance.
	Model->InlineSelectedModels();
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 7:2 3:2 8:2 9:2 4:2 6:2 5:3"));
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));

	const std::vector<uint32_t> Ids = lcGetPieceIds(Model);
	Model->UndoAction();
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 16:2 5:3"));
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));
	Model->RedoAction();
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 7:2 3:2 8:2 9:2 4:2 6:2 5:3"));
	QCOMPARE(lcGetPieceIds(Model), Ids);
}

void lcPieceOrderTests::PieceOrderReplaceContents()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPieceLine(9) + "0 STEP\n" + lcPieceLine(10)));

	lcModel* Model = Test.GetModel();
	const lcResult<lcModel*> Result = lcGetActiveProject()->SetModelLDraw("main.ldr", gPieceOrderModel);
	QVERIFY(Result.has_value());
	QCOMPARE(Result.value(), Model);
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 4:3 5:3 6:4"));
	Test.Timeline->Update(true, true);

	Test.Select({ 5 });
	Model->ShowSelectedPiecesEarlier();
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 5:2 4:3 6:4"));
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));
}

void lcPieceOrderTests::PieceOrderHideStep()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel));

	lcModel* Model = Test.GetModel();
	Test.Timeline->Update(true, true);

	// A piece can't be removed before it's added, so this also changes the step that adds it.
	Test.Select({ 2, 5, 6 });
	Model->SetSelectedPiecesStepHide(3);

	const QString Order("1:1 2:2 3:2 5:2 6:2 4:3");
	QCOMPARE(lcGetPieceOrder(Model), Order);
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), Order);

	QByteArray Text = lcGetSavedText(Model);
	QBuffer Buffer(&Text);
	QVERIFY(Buffer.open(QIODevice::ReadOnly));

	lcModel Copy("copy.ldr", lcGetActiveProject(), false);
	QVERIFY(Copy.LoadLDraw(Buffer, lcGetActiveProject()));
	QCOMPARE(lcGetPieceOrder(&Copy), Order);

	Model->UndoAction();
	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:2 3:2 4:3 5:3 6:4"));
	Model->RedoAction();
	QCOMPARE(lcGetPieceOrder(Model), Order);
}

void lcPieceOrderTests::PieceOrderTimelineLimit()
{
	lcPieceOrderProject Test;
	QByteArray LDraw = "0 FILE main.ldr\n" + lcPieceLine(1) + lcPieceLine(2);

	for (int StepIndex = 0; StepIndex < 10500; StepIndex++)
		LDraw += "0 STEP\n";

	QVERIFY(Test.Load(LDraw + lcPieceLine(3) + "0 STEP\n" + lcPieceLine(4)));

	lcModel* Model = Test.GetModel();
	Model->SetCurrentStep(1, true);
	Test.Timeline->Update(true, true);

	// The last item of the timeline has the pieces of several steps, new ones go behind them but get the first of these steps.
	QTreeWidgetItem* LastItem = Test.Timeline->topLevelItem(Test.Timeline->topLevelItemCount() - 1);
	QCOMPARE(LastItem->childCount(), 2);

	Test.Timeline->setCurrentItem(LastItem);
	Test.Timeline->clearSelection();
	Test.Timeline->topLevelItem(0)->child(1)->setSelected(true);
	Test.Timeline->MoveSelection();

	QCOMPARE(lcGetPieceOrder(Model), QString("1:1 2:10000 3:10501 4:10502"));
	QCOMPARE(lcGetSavedText(Model).count("0 STEP"), 10501);

	Test.Timeline->Update(false, false);
	QCOMPARE(LastItem->childCount(), 3);
	QCOMPARE(lcGetTimelineOrder(Test.Timeline), QString("1:1 2:10000 3:10000 4:10000"));
}

void lcPieceOrderTests::PieceOrderRemoveLaterStep()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel));

	lcModel* Model = Test.GetModel();
	const lcPiece* Piece = Model->GetPieces()[0].get();
	Test.Select({ 1 });
	Model->SetSelectedPiecesStepHide(3);

	// Only the steps after the removed one get another number.
	Model->RemoveStepAction(4);
	QCOMPARE(Piece->GetStepHide(), lcStep(3));
	Model->InsertStepAction(4);
	QCOMPARE(Piece->GetStepHide(), lcStep(3));
	Model->RemoveStepAction(2);
	QCOMPARE(Piece->GetStepHide(), lcStep(2));
	Model->InsertStepAction(2);
	QCOMPARE(Piece->GetStepHide(), lcStep(3));
}

void lcPieceOrderTests::PieceListFind()
{
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + gPieceOrderModel + "0 FILE sub.ldr\n" + lcPieceLine(7)));

	lcModel* Model = Test.GetModel();
	std::set<uint32_t> KnownIds;

	const auto Check = [Model, &KnownIds]()
	{
		const std::vector<uint32_t> Ids = lcGetPieceIds(Model);

		KnownIds.insert(Ids.begin(), Ids.end());
		QVERIFY(Model->GetPieceList().IsConsistent());

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			QCOMPARE(Model->GetPieceList().Find(static_cast<uint32_t>(Piece->GetId())), Piece.get());

		for (uint32_t Id : KnownIds)
			if (std::find(Ids.begin(), Ids.end(), Id) == Ids.end())
				QVERIFY(!Model->GetPieceList().Find(Id));

		QVERIFY(Model->GetPieceList().IsConsistent());
	};

	const std::vector<std::function<void()>> Changes
	{
		[&]() { Test.Select({ 2, 5 }); },
		[&]() { Model->ShowSelectedPiecesLater(); },
		[&]() { Model->DuplicateSelectedPieces(); },
		[&]() { Model->DeleteSelectedObjects(); },
		[&]() { Model->UndoAction(); },
		[&]() { Test.Select({ 3, 4 }); },
		[&]() { Model->MoveSelectionToModel(lcGetActiveProject()->GetModels()[1].get()); },
		[&]() { Model->InlineSelectedModels(); },
		[&]() { gApplication->mClipboard.Data = lcPieceLine(8) + lcPieceLine(9); QVERIFY(Model->Paste(false).has_value()); },
		[&]() { Model->EraserToolClicked(Model->GetPieces().front().get()); },
		[&]() { Model->InsertStepAction(2); },
		[&]() { Model->UndoAction(); },
		[&]() { Model->UndoAction(); },
		[&]() { Model->UndoAction(); },
		[&]() { Model->RedoAction(); },
		[&]() { QVERIFY(lcGetActiveProject()->SetModelLDraw("main.ldr", gPieceOrderModel).has_value()); }
	};

	Check();

	for (const std::function<void()>& Change : Changes)
	{
		Change();
		Check();
	}
}

// A simple model of the rules: a piece goes behind all pieces of its step, and is found by walking the whole list.
class lcPieceOrderReference
{
public:
	struct lcEntry
	{
		uint32_t Id; // 0 if the piece is new.
		int Tag;
		lcStep Step;
		bool Selected;
	};

	void Insert(const lcEntry& Entry)
	{
		size_t Index = 0;

		while (Index < Entries.size() && Entries[Index].Step <= Entry.Step)
			Index++;

		Entries.insert(Entries.begin() + Index, Entry);
	}

	// Takes out all pieces that change before putting them back one after the other.
	void ChangeSteps(const std::function<lcStep(const lcEntry&)>& GetStep, bool MoveUnchanged)
	{
		std::vector<lcEntry> Moved;

		for (size_t Index = 0; Index < Entries.size(); )
		{
			lcEntry Entry = Entries[Index];
			const lcStep Step = Entry.Selected ? GetStep(Entry) : Entry.Step;

			if (Entry.Selected && (MoveUnchanged || Step != Entry.Step))
			{
				Entry.Step = Step;
				Moved.push_back(Entry);
				Entries.erase(Entries.begin() + Index);
			}
			else
				Index++;
		}

		for (const lcEntry& Entry : Moved)
			Insert(Entry);
	}

	void RemoveSelected()
	{
		Entries.erase(std::remove_if(Entries.begin(), Entries.end(), [](const lcEntry& Entry) { return Entry.Selected; }), Entries.end());
	}

	// Compares the entries with a model and gets the ids of the new ones from it. Returns an error if they are different.
	QString Compare(const lcModel* Model)
	{
		const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
		std::set<uint32_t> Ids;

		if (Pieces.size() != Entries.size())
			return QString("%1 pieces, expected %2").arg(QString::number(Pieces.size()), QString::number(Entries.size()));

		for (const lcEntry& Entry : Entries)
			if (Entry.Id)
				Ids.insert(Entry.Id);

		for (size_t Index = 0; Index < Entries.size(); Index++)
		{
			lcEntry& Entry = Entries[Index];
			const uint32_t Id = static_cast<uint32_t>(Pieces[Index]->GetId());

			if (!Entry.Id && Ids.insert(Id).second)
				Entry.Id = Id;

			if (Entry.Id != Id || Entry.Tag != GetTag(Pieces[Index].get()) || Entry.Step != Pieces[Index]->GetStepShow())
				return QString("piece %1 has id %2 and step %3, expected %4 and %5").arg(QString::number(Index), QString::number(Id), QString::number(Pieces[Index]->GetStepShow()), QString::number(Entry.Id), QString::number(Entry.Step));
		}

		return QString();
	}

	QByteArray GetText() const
	{
		QByteArray Text;
		lcStep Step = 1;

		for (const lcEntry& Entry : Entries)
		{
			for (; Step < Entry.Step; Step++)
				Text += "0 STEP\n";

			Text += lcPieceLine(4, Entry.Tag);
		}

		return Text;
	}

	static int GetTag(const lcPiece* Piece)
	{
		return static_cast<int>(lroundf(Piece->mModelWorld.GetTranslation().x));
	}

	std::vector<lcEntry> Entries;
};

void lcPieceOrderTests::PieceOrderRandomChanges_data()
{
	QTest::addColumn<int>("Seed");

	for (int Seed = 1; Seed <= 4; Seed++)
		QTest::newRow(qPrintable(QString::number(Seed))) << Seed;
}

void lcPieceOrderTests::PieceOrderRandomChanges()
{
	QFETCH(int, Seed);

	constexpr int ChangeCount = 1500;
	constexpr lcStep StepCount = 8;
	lcPieceOrderProject Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n" + lcPieceLine(4, 1)));

	lcModel* Model = Test.GetModel();
	const lcPieceDataRef PieceData = Model->GetPieces()[0]->mPieceData;
	std::mt19937 Generator(static_cast<unsigned>(Seed));
	const auto Random = [&Generator](size_t Count) { return static_cast<size_t>(Generator() % Count); };
	const auto RandomStep = [&Random]() { return static_cast<lcStep>(Random(StepCount) + 1); };

	int NextTag = 2;
	lcPieceOrderReference Reference;
	Reference.Entries.push_back({ static_cast<uint32_t>(Model->GetPieces()[0]->GetId()), 1, 1, false });
	Test.Timeline->Update(true, true);

	// The map of the ids is only created when it's needed, and must then be updated by every change.
	const lcPieceList& PieceList = Model->GetPieceList();
	QVERIFY(PieceList.Find(Reference.Entries[0].Id));

	// The state after each entry in the undo history.
	std::map<quint64, std::vector<lcPieceOrderReference::lcEntry>> States;
	States[Model->GetCurrentHistoryHeadRevision()] = Reference.Entries;

	for (int ChangeIndex = 0; ChangeIndex < ChangeCount; ChangeIndex++)
	{
		std::vector<lcPieceOrderReference::lcEntry>& Entries = Reference.Entries;
		const bool Large = Entries.size() > 60;
		const int Change = static_cast<int>(Random(16));

		const auto MakeAddEdit = [&]()
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::Add;
			Edit.PieceData = PieceData;
			Edit.PieceId = "3001.dat";
			Edit.ColorCode = 4;
			Edit.Position = lcVector3(static_cast<float>(NextTag), 0.0f, 0.0f);
			Edit.Step = RandomStep();
			Reference.Insert({ 0, NextTag++, Edit.Step, false });

			return Edit;
		};

		const auto MakeSelectionEdit = [&](lcPieceEditType Type, lcStep Step)
		{
			lcPieceEdit Edit;
			Edit.Type = Type;
			Edit.Step = Step;

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
				if (Piece->IsSelected())
					Edit.Pieces.push_back(Piece.get());

			std::shuffle(Edit.Pieces.begin(), Edit.Pieces.end(), Generator);

			return Edit;
		};

		// Most changes use the selected pieces.
		if (Change < 12)
		{
			std::vector<lcObject*> Selection;
			const size_t Part = Random(6) + 1;

			for (size_t Index = 0; Index < Entries.size(); Index++)
			{
				Entries[Index].Selected = Random(Part) == 0;

				if (Entries[Index].Selected)
					Selection.push_back(Model->GetPieces()[Index].get());
			}

			Model->SetSelectionAndFocusAction(Selection, nullptr, 0, lcSelectionMode::Single);
			States[Model->GetCurrentHistoryHeadRevision()] = Entries;
		}

		const lcStep Step = RandomStep();
		const bool AnySelected = std::any_of(Entries.begin(), Entries.end(), [](const lcPieceOrderReference::lcEntry& Entry) { return Entry.Selected; });

		switch (Change)
		{
		case 0:
			Model->ShowSelectedPiecesEarlier();
			Reference.ChangeSteps([](const lcPieceOrderReference::lcEntry& Entry) { return Entry.Step > 1 ? Entry.Step - 1 : Entry.Step; }, false);
			break;

		case 1:
			Model->ShowSelectedPiecesLater();
			Reference.ChangeSteps([](const lcPieceOrderReference::lcEntry& Entry) { return Entry.Step + 1; }, false);
			break;

		case 2:
		case 3:
			Model->SetSelectedPiecesStepShow(Step);
			Reference.ChangeSteps([Step](const lcPieceOrderReference::lcEntry&) { return Step; }, false);
			break;

		case 4:
		case 5:
		{
			std::vector<lcPieceEdit> Edits;

			for (int EditIndex = 0; EditIndex < 3; EditIndex++)
			{
				const lcStep EditStep = RandomStep();

				Edits.push_back(MakeSelectionEdit(lcPieceEditType::SetStep, EditStep));
				Reference.ChangeSteps([EditStep](const lcPieceOrderReference::lcEntry&) { return EditStep; }, false);

				if (!Large)
					Edits.push_back(MakeAddEdit());
			}

			Model->EditPieces(Edits, "Edit", nullptr);
			break;
		}

		case 6:
			Model->InsertStepAndMoveSelectedPieces(Step);

			for (lcPieceOrderReference::lcEntry& Entry : Entries)
				if (Entry.Step >= Step)
					Entry.Step++;

			Reference.ChangeSteps([Step](const lcPieceOrderReference::lcEntry&) { return Step; }, true);
			break;

		case 7:
			if (Large || !AnySelected)
				break;

			Model->DuplicateSelectedPieces();

			for (size_t Index = 0; Index < Entries.size(); Index++)
			{
				if (!Entries[Index].Selected)
					continue;

				const lcPieceOrderReference::lcEntry Entry{ 0, Entries[Index].Tag, Entries[Index].Step, false };
				Entries.insert(Entries.begin() + ++Index, Entry);
			}
			break;

		case 8:
			if (!AnySelected)
				break;

			Model->DeleteSelectedObjects();
			Reference.RemoveSelected();
			break;

		case 9:
			if (!AnySelected)
				break;

			Model->EditPieces({ MakeSelectionEdit(lcPieceEditType::SetStep, Step), MakeSelectionEdit(lcPieceEditType::Remove, 0) }, "Edit", nullptr);
			Reference.RemoveSelected();
			break;

		case 10:
			// A piece can't be removed before the step that adds it.
			Model->SetSelectedPiecesStepHide(Step + 1);
			Reference.ChangeSteps([Step](const lcPieceOrderReference::lcEntry& Entry) { return lcMin(Entry.Step, Step); }, false);
			break;

		case 11:
		{
			// The timeline moves the pieces to any place in a step.
			std::vector<lcPieceOrderReference::lcEntry> Moved;

			for (size_t Index = 0; Index < Entries.size(); )
			{
				if (Entries[Index].Selected)
				{
					Moved.push_back(Entries[Index]);
					Entries.erase(Entries.begin() + Index);
				}
				else
					Index++;
			}

			for (lcPieceOrderReference::lcEntry& Entry : Moved)
			{
				const size_t Index = Random(Entries.size() + 1);

				Entry.Step = Index < Entries.size() ? Entries[Index].Step : Entries.empty() ? 1 : Entries.back().Step;
				Entries.insert(Entries.begin() + Index, Entry);
			}

			std::vector<std::pair<lcPiece*, lcStep>> PieceSteps;

			for (const lcPieceOrderReference::lcEntry& Entry : Entries)
			{
				const auto Piece = std::find_if(Model->GetPieces().begin(), Model->GetPieces().end(), [&Entry](const std::unique_ptr<lcPiece>& Other) { return static_cast<uint32_t>(Other->GetId()) == Entry.Id; });
				PieceSteps.emplace_back(Piece->get(), Entry.Step);
			}

			Model->SetPieceSteps(PieceSteps);
			break;
		}

		case 12:
			if (Random(2))
			{
				Model->InsertStepAction(Step);

				for (lcPieceOrderReference::lcEntry& Entry : Entries)
					if (Entry.Step >= Step)
						Entry.Step++;
			}
			else
			{
				Model->RemoveStepAction(Step);

				for (lcPieceOrderReference::lcEntry& Entry : Entries)
					if (Entry.Step >= Step && Entry.Step > 1)
						Entry.Step--;
			}
			break;

		case 13:
		{
			if (Large)
				break;

			const bool PasteToCurrentStep = Random(2) == 0;
			lcStep PieceStep = 1;

			Model->SetCurrentStep(Step, true);
			gApplication->mClipboard.Data = "0 Description\n"; // The first line is never a step.

			for (size_t PieceCount = Random(8) + 1; PieceCount; PieceCount--)
			{
				for (; Random(2); PieceStep++)
					gApplication->mClipboard.Data += "0 STEP\n";

				gApplication->mClipboard.Data += lcPieceLine(4, NextTag);
				Reference.Insert({ 0, NextTag++, PasteToCurrentStep ? Step : PieceStep, false });
			}

			QVERIFY(Model->Paste(PasteToCurrentStep).has_value());
			break;
		}

		default:
			for (size_t Count = Random(8) + 1; Count; Count--)
			{
				if (Change == 14 ? Model->CanUndo() : Model->CanRedo())
				{
					if (Change == 14)
						Model->UndoAction();
					else
						Model->RedoAction();
				}

				const auto State = States.find(Model->GetCurrentHistoryHeadRevision());
				QVERIFY(State != States.end());
				Entries = State->second;
				const QString Error = Reference.Compare(Model);
				QVERIFY2(Error.isEmpty(), qPrintable(QString("Seed %1, change %2 (%3): %4").arg(QString::number(Seed), QString::number(ChangeIndex), QString::number(Change), Error)));
			}
			break;
		}

		const QString Error = Reference.Compare(Model);
		QVERIFY2(Error.isEmpty(), qPrintable(QString("Seed %1, change %2 (%3): %4").arg(QString::number(Seed), QString::number(ChangeIndex), QString::number(Change), Error)));
		States[Model->GetCurrentHistoryHeadRevision()] = Entries;

		// Find() creates the map again if a change discarded it, so that the next change also has one.
		QVERIFY2(PieceList.IsConsistent(), qPrintable(QString("Seed %1, change %2 (%3)").arg(QString::number(Seed), QString::number(ChangeIndex), QString::number(Change))));
		QVERIFY(!PieceList.Find(0xffffffff));

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			QCOMPARE(PieceList.Find(static_cast<uint32_t>(Piece->GetId())), Piece.get());

		QCOMPARE(lcGetTimelineOrder(Test.Timeline), lcGetPieceOrder(Model));

		if (ChangeIndex % 10 == 0)
		{
			QByteArray Text;

			for (const QByteArray& Line : lcGetSavedText(Model).split('\n'))
				if (Line.startsWith("1 ") || Line.startsWith("0 STEP"))
					Text += Line.trimmed() + '\n';

			QCOMPARE(Text, Reference.GetText());
		}
	}
}
