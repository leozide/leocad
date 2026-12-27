#include "lc_global.h"
#include "lc_tests.h"
#include "lc_instructionslayout.h"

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
