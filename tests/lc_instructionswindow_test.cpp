#include "lc_global.h"
#include "lc_instructionswindow_test.h"
#include "lc_rendertestproject.h"
#include "lc_instructions.h"
#include "lc_instructionsdialog.h"

static QByteArray lcWindowLine(int Color, int Height, const char* Part)
{
	return "1 " + QByteArray::number(Color) + " 0 " + QByteArray::number(Height * -24) + " 0 1 0 0 0 1 0 0 0 1 " + Part + "\n";
}

// Pages: wall 1, wall 2, main 1, main 2, main 3, and the list of parts.
static const QByteArray gWindowModel = "0 FILE main.ldr\n" + lcWindowLine(16, 0, "wall.ldr") + "0 STEP\n" + lcWindowLine(4, 3, "3001.dat") + "0 STEP\n" + lcWindowLine(1, 4, "3001.dat") + "0 STEP\n" +
	"0 FILE wall.ldr\n" + lcWindowLine(14, 0, "3003.dat") + "0 STEP\n" + lcWindowLine(14, 1, "3003.dat") + "0 STEP\n";

static lcModel* lcGetWindowModel(const char* Name)
{
	return gApplication->mProject->GetModel(QLatin1String(Name));
}

static lcInstructionsStepData lcGetWindowStep(const char* Model, lcStep Step)
{
	return lcGetWindowModel(Model)->GetInstructionsData().GetStep(Step);
}

// The window and what the tests need of it.
struct lcWindowTest
{
	explicit lcWindowTest(lcInstructionsDialog* Window)
		: Dialog(Window), List(Window->findChild<QListWidget*>()), View(Window->findChild<lcInstructionsPageView*>())
	{
	}

	template<typename T>
	T* Find(const char* Name) const
	{
		return Dialog->findChild<T*>(Name);
	}

	QAction* FindAction(const char* Text) const
	{
		for (QAction* Action : Dialog->findChildren<QAction*>())
			if (Action->text() == Text)
				return Action;

		return nullptr;
	}

	bool Trigger(const char* Text) const
	{
		QAction* const Action = FindAction(Text);

		if (!Action || !Action->isEnabled())
			return false;

		Action->trigger();

		return true;
	}

	// The step that the controls belong to.
	QString GetStep() const
	{
		for (const QGroupBox* Group : Dialog->findChildren<QGroupBox*>())
			if (Group->title().startsWith("Step ") || Group->title() == "No step")
				return Group->title();

		return QString();
	}

	lcInstructionsDialog* Dialog;
	QListWidget* List;
	lcInstructionsPageView* View;
};

// The window undoes its changes in the opposite order, no matter which model they belong to. Each model has a history of its own.
void lcInstructionsWindowTests::InstructionsWindowUndoOrder()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	const lcWindowTest Window(&Dialog);
	QDoubleSpinBox* const Latitude = Window.Find<QDoubleSpinBox>("Latitude");
	QCheckBox* const Break = Window.Find<QCheckBox>("PageBreak");
	const auto GetState = []()
	{
		const auto GetLatitude = [](const char* Model, lcStep Step)
		{
			const lcInstructionsStepData Data = lcGetWindowStep(Model, Step);
			return Data.View ? qRound(Data.View->Latitude) : 0;
		};

		return QString("%1 %2 %3 %4").arg(GetLatitude("wall.ldr", 2)).arg(GetLatitude("main.ldr", 2)).arg(lcGetWindowStep("wall.ldr", 2).PageBreak).arg(GetLatitude("main.ldr", 3));
	};

	QCOMPARE(Window.List->count(), 6);

	std::vector<QString> States{ GetState() };

	Window.List->setCurrentRow(1);
	Latitude->setValue(-20.0);
	States.push_back(GetState());
	Window.List->setCurrentRow(3);
	Latitude->setValue(50.0);
	States.push_back(GetState());
	Window.List->setCurrentRow(1);
	Break->click();
	States.push_back(GetState());
	Window.List->setCurrentRow(4);
	Latitude->setValue(60.0);
	States.push_back(GetState());

	QCOMPARE(States, std::vector<QString>({ "0 0 0 0", "-20 0 0 0", "-20 50 0 0", "-20 50 1 0", "-20 50 1 60" }));

	for (int Round = 0; Round < 2; Round++)
	{
		for (size_t State = States.size() - 1; State > 0; State--)
		{
			QVERIFY(Window.Trigger("Undo"));
			QCOMPARE(GetState(), States[State - 1]);
		}

		QVERIFY(!Window.Trigger("Undo"));
		QVERIFY(!gApplication->mProject->IsModified());

		for (size_t State = 1; State < States.size(); State++)
		{
			QVERIFY(Window.Trigger("Redo"));
			QCOMPARE(GetState(), States[State]);
		}

		QVERIFY(!Window.Trigger("Redo"));
	}

	// A new change in one model ends the redo in all of them.
	QVERIFY(Window.Trigger("Undo") && Window.Trigger("Undo"));
	Window.List->setCurrentRow(3);
	Latitude->setValue(10.0);
	QVERIFY(!Window.Trigger("Redo"));
	QCOMPARE(GetState(), QString("-20 10 0 0"));
	QVERIFY(Window.Trigger("Undo"));
	QCOMPARE(GetState(), States[2]);
}

// The window stays at the step that it shows when something else is undone.
void lcInstructionsWindowTests::InstructionsWindowUndoPosition()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(gWindowModel));

	lcInstructionsDialog Dialog(Test.Window.get(), gApplication->mProject);
	const lcWindowTest Window(&Dialog);
	QCheckBox* const Hidden = Window.Find<QCheckBox>("Hidden");

	Window.List->setCurrentRow(0);
	Hidden->click();
	QVERIFY(lcGetWindowStep("wall.ldr", 1).Hidden);
	QCOMPARE(Window.List->count(), 5);
	QCOMPARE(Window.GetStep(), QString("Step 2 of wall.ldr"));

	Window.List->setCurrentRow(2);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
	QVERIFY(Window.Trigger("Undo"));
	QCOMPARE(Window.List->count(), 6);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
	QCOMPARE(Window.List->currentRow(), 3);

	QVERIFY(Window.Trigger("Redo"));
	QCOMPARE(Window.List->currentRow(), 2);
	QCOMPARE(Window.GetStep(), QString("Step 2 of main.ldr"));
}
