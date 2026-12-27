#include "lc_global.h"
#include "lc_tests.h"
#include "lc_instructionslayout.h"
#include <random>

static std::vector<lcInstructionsPartSize> lcMakeInstructionsParts(int Count, const QSizeF& Image, const QSizeF& Text = QSizeF(15.0, 12.0))
{
	return std::vector<lcInstructionsPartSize>(Count, lcInstructionsPartSize{ Image, Text });
}

static bool lcCheckInstructionsRects(const std::vector<QRectF>& Rects, const QRectF& Area)
{
	const QRectF Outside = Area.adjusted(-0.001, -0.001, 0.001, 0.001);

	for (size_t Index = 0; Index < Rects.size(); Index++)
	{
		if (!Outside.contains(Rects[Index]))
			return false;

		for (size_t Other = Index + 1; Other < Rects.size(); Other++)
			if (Rects[Index].adjusted(0.001, 0.001, -0.001, -0.001).intersects(Rects[Other]))
				return false;
	}

	return true;
}

void lcTests::InstructionsCells_data()
{
	QTest::addColumn<int>("Rows");
	QTest::addColumn<int>("Columns");
	QTest::addColumn<bool>("Vertical");
	QTest::addColumn<QSizeF>("Size");

	QTest::newRow("one") << 1 << 1 << false << QSizeF(500.0, 700.0);
	QTest::newRow("horizontal") << 3 << 2 << false << QSizeF(500.0, 700.0);
	QTest::newRow("vertical") << 3 << 2 << true << QSizeF(500.0, 700.0);
	QTest::newRow("tiny") << 10 << 10 << false << QSizeF(20.0, 5.0);
}

void lcTests::InstructionsCells()
{
	QFETCH(int, Rows);
	QFETCH(int, Columns);
	QFETCH(bool, Vertical);
	QFETCH(QSizeF, Size);

	const QRectF Area(QPointF(36.0, 40.0), Size);
	const std::vector<QRectF> Cells = lcGetInstructionsCells(Area, Rows, Columns, Vertical);

	QCOMPARE(Cells.size(), static_cast<size_t>(Rows * Columns));
	QVERIFY(lcCheckInstructionsRects(Cells, Area));
	QCOMPARE(Cells.front().topLeft(), Area.topLeft());
	QVERIFY(qAbs(Cells.back().right() - Area.right()) < 0.001 && qAbs(Cells.back().bottom() - Area.bottom()) < 0.001);

	if (Cells.size() > 1)
		QCOMPARE(Cells[1].top() > Cells[0].top(), Vertical);
}

void lcTests::InstructionsParts()
{
	const std::vector<lcInstructionsPartSize> Parts = lcMakeInstructionsParts(100, QSizeF(40.0, 30.0));
	const QSizeF Area(300.0, 200.0);
	size_t First = 0;
	int Pages = 0;

	// 6 parts fit in a row, and 4 rows on a page.
	while (First < Parts.size())
	{
		const lcInstructionsPartsLayout Layout = lcLayoutInstructionsParts(Parts, First, Area, 1.0);
		std::vector<QRectF> Rects;

		for (const lcInstructionsPartRects& Part : Layout.Parts)
		{
			QCOMPARE(Part.Image.size(), QSizeF(40.0, 30.0));
			QCOMPARE(Part.Text.top(), Part.Image.bottom());
			Rects.push_back(Part.Image);
			Rects.push_back(Part.Text);
		}

		QVERIFY(lcCheckInstructionsRects(Rects, QRectF(QPointF(0.0, 0.0), Layout.Size)));
		QVERIFY(Layout.Size.width() <= Area.width() && Layout.Size.height() <= Area.height());
		QCOMPARE(Layout.Parts.size(), qMin<size_t>(24, Parts.size() - First));

		First += Layout.Parts.size();
		Pages++;
	}

	QCOMPARE(Pages, 5);

	// Images of a row stand on the same line.
	const lcInstructionsPartsLayout Row = lcLayoutInstructionsParts({ { QSizeF(40.0, 30.0), QSizeF(15.0, 12.0) }, { QSizeF(20.0, 60.0), QSizeF(30.0, 12.0) } }, 0, Area, 1.0);

	QCOMPARE(Row.Parts.size(), size_t(2));
	QCOMPARE(Row.Parts[0].Image.bottom(), Row.Parts[1].Image.bottom());
	QCOMPARE(Row.Size, QSizeF(78.0, 72.0));

	// There is always a part, and it fits.
	for (const QSizeF& Size : { QSizeF(100.0, 50.0), QSizeF(3.0, 3.0) })
	{
		const lcInstructionsPartsLayout Large = lcLayoutInstructionsParts(lcMakeInstructionsParts(3, QSizeF(1000.0, 5000.0)), 0, Size, 1.0);

		QVERIFY(!Large.Parts.empty());
		QVERIFY(Large.Parts[0].Image.width() <= Size.width() && Large.Parts[0].Image.height() <= Size.height());
		QVERIFY(!Large.Parts[0].Image.isEmpty());
	}
}

void lcTests::InstructionsCell_data()
{
	QTest::addColumn<int>("PartCount");
	QTest::addColumn<QSizeF>("Size");
	QTest::addColumn<bool>("Complete");
	QTest::addColumn<bool>("Smaller");

	QTest::newRow("no parts") << 0 << QSizeF(500.0, 700.0) << true << false;
	QTest::newRow("few parts") << 3 << QSizeF(500.0, 700.0) << true << false;
	QTest::newRow("many parts") << 50 << QSizeF(500.0, 700.0) << true << true;
	QTest::newRow("too many parts") << 400 << QSizeF(500.0, 700.0) << false << false;
	QTest::newRow("tiny") << 3 << QSizeF(30.0, 30.0) << false << false;
}

void lcTests::InstructionsCell()
{
	QFETCH(int, PartCount);
	QFETCH(QSizeF, Size);
	QFETCH(bool, Complete);
	QFETCH(bool, Smaller);

	const QRectF Cell(QPointF(36.0, 40.0), Size);
	lcInstructionsCellContent Content;

	Content.TitleHeight = 30.0;
	Content.Number = QSizeF(40.0, 45.0);
	Content.Parts = lcMakeInstructionsParts(PartCount, QSizeF(60.0, 40.0));

	const lcInstructionsCellLayout Layout = lcLayoutInstructionsCell(Cell, Content, 0.4);

	QCOMPARE(Layout.Complete, Complete);
	QCOMPARE(Layout.Parts.size(), Complete ? static_cast<size_t>(PartCount) : size_t(0));
	QVERIFY(Layout.Image.width() > 0.0 && Layout.Image.height() > 0.0);

	std::vector<QRectF> Rects = { Layout.Title, Layout.Number, Layout.Image };

	if (!Layout.Parts.empty())
	{
		Rects.push_back(Layout.PartsBox);
		QVERIFY(Layout.PartsBox.height() <= Size.height() * 0.4 + 0.001);
		QCOMPARE(Layout.Parts.front().Image.width() < 59.0, Smaller);

		for (const lcInstructionsPartRects& Part : Layout.Parts)
			QVERIFY(Layout.PartsBox.contains(Part.Image) && Layout.PartsBox.contains(Part.Text));
	}

	if (Size.width() > 100.0)
		QVERIFY(lcCheckInstructionsRects(Rects, Cell));
	else
		QVERIFY(Cell.contains(Layout.Image) && Cell.contains(Layout.Number));

	// Without anything else the picture has all of the room.
	const lcInstructionsCellLayout Empty = lcLayoutInstructionsCell(Cell, lcInstructionsCellContent(), 0.4);

	QVERIFY(Empty.Complete);
	QCOMPARE(Empty.Image, Cell);
}

static lcInstructionsCalloutContent lcMakeInstructionsCallout(int StepCount, int PartCount, const QSizeF& Part = QSizeF(30.0, 20.0))
{
	lcInstructionsCalloutContent Callout;

	Callout.Title = QSizeF(60.0, 14.0);

	for (int Step = 0; Step < StepCount; Step++)
		Callout.Steps.push_back(lcInstructionsCalloutStepContent{ StepCount > 1 ? QSizeF(12.0, 20.0) : QSizeF(), lcMakeInstructionsParts(PartCount, Part) });

	return Callout;
}

void lcTests::InstructionsCallouts_data()
{
	QTest::addColumn<QVector<int>>("Steps"); // Of each callout.
	QTest::addColumn<int>("PartCount");
	QTest::addColumn<QSizeF>("Size");
	QTest::addColumn<QSizeF>("Model");
	QTest::addColumn<QString>("Side"); // Empty if there isn't enough room.
	QTest::addColumn<int>("Rows"); // Of the first callout.

	const QSizeF Wide(400.0, 100.0), High(100.0, 400.0);

	QTest::newRow("one step below") << QVector<int>{ 1 } << 2 << QSizeF(500.0, 700.0) << Wide << "bottom" << 1;
	QTest::newRow("one step on the right") << QVector<int>{ 1 } << 2 << QSizeF(500.0, 700.0) << High << "right" << 1;
	QTest::newRow("three steps in a row") << QVector<int>{ 3 } << 2 << QSizeF(500.0, 700.0) << Wide << "bottom" << 1;
	QTest::newRow("three steps in a column") << QVector<int>{ 3 } << 2 << QSizeF(500.0, 700.0) << High << "right" << 3;
	QTest::newRow("six steps") << QVector<int>{ 6 } << 2 << QSizeF(500.0, 700.0) << Wide << "bottom" << 2;
	QTest::newRow("landscape") << QVector<int>{ 4 } << 2 << QSizeF(780.0, 480.0) << High << "right" << 2;
	QTest::newRow("two callouts") << QVector<int>{ 2, 1 } << 2 << QSizeF(500.0, 700.0) << Wide << "bottom" << 1;
	QTest::newRow("smaller for a larger model") << QVector<int>{ 5 } << 5 << QSizeF(523.0, 645.0) << QSizeF(400.0, 260.0) << "bottom" << 1;
	QTest::newRow("four callouts") << QVector<int>{ 1, 2, 1, 2 } << 1 << QSizeF(500.0, 700.0) << Wide << "bottom" << 1;
	QTest::newRow("many parts") << QVector<int>{ 6 } << 40 << QSizeF(500.0, 700.0) << Wide << "" << 0;
	QTest::newRow("many callouts") << QVector<int>{ 6, 6, 6, 6 } << 3 << QSizeF(500.0, 700.0) << Wide << "" << 0;
	QTest::newRow("small area") << QVector<int>{ 1 } << 1 << QSizeF(120.0, 100.0) << Wide << "" << 0;
	QTest::newRow("no area") << QVector<int>{ 1 } << 1 << QSizeF(1.0, 1.0) << Wide << "" << 0;
}

void lcTests::InstructionsCallouts()
{
	QFETCH(QVector<int>, Steps);
	QFETCH(int, PartCount);
	QFETCH(QSizeF, Size);
	QFETCH(QSizeF, Model);
	QFETCH(QString, Side);
	QFETCH(int, Rows);

	const QRectF Area(QPointF(36.0, 140.0), Size);
	std::vector<lcInstructionsCalloutContent> Contents;

	for (const int StepCount : Steps)
		Contents.push_back(lcMakeInstructionsCallout(StepCount, PartCount));

	const lcInstructionsCalloutsLayout Layout = lcLayoutInstructionsCallouts(Area, Contents, Model, 1.0);

	QCOMPARE(Layout.Complete, !Side.isEmpty());

	if (!Layout.Complete)
		return;

	QCOMPARE(Layout.Callouts.size(), Contents.size());
	QCOMPARE(Layout.Image.width() < Area.width() - 1.0, Side == "right");
	QCOMPARE(Layout.Image.height() < Area.height() - 1.0, Side == "bottom");
	QVERIFY(Layout.Image.width() >= Area.width() * 0.4 && Layout.Image.height() >= Area.height() * 0.4);

	std::vector<QRectF> Boxes = { Layout.Image };

	for (size_t Index = 0; Index < Contents.size(); Index++)
	{
		const lcInstructionsCalloutLayout& Callout = Layout.Callouts[Index];
		std::vector<QRectF> Rects = { Callout.Title };
		std::set<double> Tops;

		QCOMPARE(Callout.Steps.size(), Contents[Index].Steps.size());
		Boxes.push_back(Callout.Box);

		for (size_t StepIndex = 0; StepIndex < Callout.Steps.size(); StepIndex++)
		{
			const lcInstructionsCalloutStepLayout& Step = Callout.Steps[StepIndex];
			std::vector<QRectF> StepRects = { Step.Image };

			if (!Contents[Index].Steps[StepIndex].Number.isEmpty())
				StepRects.push_back(Step.Number);

			QCOMPARE(Step.Parts.size(), static_cast<size_t>(PartCount));

			for (const lcInstructionsPartRects& Part : Step.Parts)
			{
				StepRects.push_back(Part.Image);
				StepRects.push_back(Part.Text);

				// Equal parts have equal sizes in all steps.
				QCOMPARE(Part.Image.size(), Layout.Callouts[0].Steps[0].Parts[0].Image.size());
			}

			// Nothing gets too small.
			QVERIFY(Step.Image.width() >= 60.0 && Step.Image.height() >= 48.0);
			QCOMPARE(Step.Image.size(), Layout.Callouts[0].Steps[0].Image.size());
			QVERIFY(Step.Parts[0].Image.width() >= 30.0 * 0.7 - 0.001);
			QVERIFY(lcCheckInstructionsRects(StepRects, Step.Rect));

			Rects.push_back(Step.Rect);
			Tops.insert(Step.Rect.top());
		}

		// Inside of the box with a border.
		QVERIFY(lcCheckInstructionsRects(Rects, Callout.Box.adjusted(5.0, 5.0, -5.0, -5.0)));

		if (Index == 0)
			QCOMPARE(static_cast<int>(Tops.size()), Rows);
	}

	QVERIFY(lcCheckInstructionsRects(Boxes, Area));
}

// Any number of steps and parts either fits or isn't complete.
void lcTests::InstructionsRandomCallouts()
{
	std::mt19937 Random(7);
	const auto GetNumber = [&Random](int Min, int Max)
	{
		return Min + static_cast<int>(Random() % static_cast<unsigned int>(Max - Min + 1));
	};
	int Complete = 0;

	for (int Run = 0; Run < 500; Run++)
	{
		const QRectF Area(10.0, 20.0, GetNumber(50, 900), GetNumber(50, 900));
		std::vector<lcInstructionsCalloutContent> Contents;

		for (int Callout = GetNumber(1, 3); Callout > 0; Callout--)
			Contents.push_back(lcMakeInstructionsCallout(GetNumber(1, 6), GetNumber(0, 9), QSizeF(GetNumber(5, 110), GetNumber(5, 110))));

		const lcInstructionsCalloutsLayout Layout = lcLayoutInstructionsCallouts(Area, Contents, QSizeF(GetNumber(1, 900), GetNumber(1, 900)), GetNumber(35, 100) / 100.0);
		std::vector<QRectF> Boxes = { Layout.Image };

		if (!Layout.Complete)
			continue;

		Complete++;

		for (const lcInstructionsCalloutLayout& Callout : Layout.Callouts)
		{
			std::vector<QRectF> Rects = { Callout.Title };

			for (const lcInstructionsCalloutStepLayout& Step : Callout.Steps)
			{
				std::vector<QRectF> StepRects = { Step.Image };

				for (const lcInstructionsPartRects& Part : Step.Parts)
					StepRects.push_back(Part.Image);

				QVERIFY(lcCheckInstructionsRects(StepRects, Step.Rect));
				Rects.push_back(Step.Rect);
			}

			QVERIFY(lcCheckInstructionsRects(Rects, Callout.Box));
			Boxes.push_back(Callout.Box);
		}

		QVERIFY(lcCheckInstructionsRects(Boxes, Area));
	}

	QVERIFY(Complete > 100);
}

void lcTests::InstructionsPlacedRects()
{
	const QRectF Page(0.0, 0.0, 600.0, 800.0), Cell(100.0, 200.0, 400.0, 500.0);

	QCOMPARE(lcPlaceInstructionsRect(QRectF(0.25, 0.5, 0.5, 0.2), Cell, Page, QSizeF(10.0, 10.0)), QRectF(200.0, 450.0, 200.0, 100.0));
	QCOMPARE(lcGetInstructionsRelativeRect(QRectF(200.0, 450.0, 200.0, 100.0), Cell), QRectF(0.25, 0.5, 0.5, 0.2));

	// Moved back to the page with the same size.
	QCOMPARE(lcPlaceInstructionsRect(QRectF(-3.0, 9.0, 0.5, 0.2), Cell, Page, QSizeF(10.0, 10.0)), QRectF(0.0, 700.0, 200.0, 100.0));
	QCOMPARE(lcPlaceInstructionsRect(QRectF(20.0, -20.0, 0.5, 0.2), Cell, Page, QSizeF(10.0, 10.0)), QRectF(400.0, 0.0, 200.0, 100.0));

	// Not larger than the page, and not smaller than the minimum.
	QCOMPARE(lcPlaceInstructionsRect(QRectF(0.0, 0.0, 20.0, 20.0), Cell, Page, QSizeF(10.0, 10.0)), Page);
	QCOMPARE(lcPlaceInstructionsRect(QRectF(0.0, 0.0, 0.0, 0.001), Cell, Page, QSizeF(10.0, 20.0)), QRectF(100.0, 200.0, 10.0, 20.0));
}

void lcTests::InstructionsSnappedRects()
{
	const std::vector<double> VerticalLines = { 10.0, 100.0 }, HorizontalLines = { 50.0 };
	const QRectF Rect(13.0, 30.0, 40.0, 15.0);

	// The left side and the bottom are close.
	QCOMPARE(lcSnapInstructionsRect(Rect, Qt::Edges(), VerticalLines, HorizontalLines, 6.0), QRectF(10.0, 35.0, 40.0, 15.0));
	QCOMPARE(lcSnapInstructionsRect(Rect, Qt::Edges(), VerticalLines, HorizontalLines, 2.0), Rect);
	QCOMPARE(lcSnapInstructionsRect(Rect, Qt::Edges(), std::vector<double>(), std::vector<double>(), 6.0), Rect);

	// The other sides stay where they are.
	QCOMPARE(lcSnapInstructionsRect(Rect, Qt::LeftEdge | Qt::TopEdge, VerticalLines, HorizontalLines, 6.0), QRectF(QPointF(10.0, 30.0), QPointF(53.0, 45.0)));
	QCOMPARE(lcSnapInstructionsRect(Rect, Qt::BottomEdge | Qt::RightEdge, VerticalLines, HorizontalLines, 6.0), QRectF(QPointF(13.0, 30.0), QPointF(53.0, 50.0)));

	// The closest line of all.
	QCOMPARE(lcSnapInstructionsRect(QRectF(12.0, 0.0, 87.0, 10.0), Qt::Edges(), VerticalLines, HorizontalLines, 6.0).left(), 13.0);
}

void lcTests::InstructionsPartsBox()
{
	const std::vector<lcInstructionsPartSize> Parts = lcMakeInstructionsParts(12, QSizeF(40.0, 30.0));

	for (const QSizeF& Size : { QSizeF(400.0, 200.0), QSizeF(120.0, 700.0), QSizeF(700.0, 70.0), QSizeF(200.0, 150.0), QSizeF(60.0, 60.0), QSizeF(1.0, 1.0) })
	{
		const lcInstructionsPartsBoxLayout Layout = lcLayoutInstructionsPartsBox(Parts, Size);
		std::vector<QRectF> Rects;

		QCOMPARE(Layout.Parts.size(), Parts.size());
		QCOMPARE(Layout.Enlarged, Size.width() < 100.0);
		QVERIFY(Layout.Size.width() >= Size.width() && Layout.Size.height() >= Size.height());
		QCOMPARE(Layout.Size == Size, !Layout.Enlarged);

		for (const lcInstructionsPartRects& Part : Layout.Parts)
		{
			Rects.push_back(Part.Image);
			Rects.push_back(Part.Text);
			QVERIFY(Part.Image.width() >= 20.0 - 0.001);
			QCOMPARE(Part.Image.size(), Layout.Parts[0].Image.size());
		}

		QVERIFY(lcCheckInstructionsRects(Rects, QRectF(QPointF(0.0, 0.0), Layout.Size).adjusted(5.0, 5.0, -5.0, -5.0)));
	}
}

void lcTests::InstructionsCalloutBox()
{
	const lcInstructionsCalloutContent Content = lcMakeInstructionsCallout(4, 2);
	double LastWidth = 1000.0;

	// Larger boxes have larger pictures.
	for (const QSizeF& Size : { QSizeF(900.0, 900.0), QSizeF(500.0, 500.0), QSizeF(320.0, 350.0), QSizeF(190.0, 260.0), QSizeF(20.0, 20.0) })
	{
		const lcInstructionsCalloutBoxLayout Layout = lcLayoutInstructionsCalloutBox(Content, Size, 1.0);
		std::vector<QRectF> Rects = { Layout.Callout.Title };

		QCOMPARE(Layout.Enlarged, Size.width() < 100.0);
		QCOMPARE(Layout.Callout.Box.size() == Size, !Layout.Enlarged);
		QCOMPARE(Layout.Callout.Box.topLeft(), QPointF(0.0, 0.0));
		QCOMPARE(Layout.Callout.Steps.size(), size_t(4));
		QVERIFY(Layout.Callout.Steps[0].Image.width() < LastWidth || Layout.Enlarged);
		QVERIFY(Layout.Callout.Steps[0].Image.width() >= 60.0);
		LastWidth = Layout.Callout.Steps[0].Image.width();

		for (const lcInstructionsCalloutStepLayout& Step : Layout.Callout.Steps)
			Rects.push_back(Step.Rect);

		QVERIFY(lcCheckInstructionsRects(Rects, Layout.Callout.Box.adjusted(5.0, 5.0, -5.0, -5.0)));
	}
}
