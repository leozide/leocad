#include "lc_global.h"
#include "lc_tests.h"
#include "lc_partkeywords.h"

void lcTests::PartKeywords_data()
{
	QTest::addColumn<QByteArray>("Text");
	QTest::addColumn<QStringList>("BrickLink");
	QTest::addColumn<QStringList>("Rebrickable");
	QTest::addColumn<QStringList>("Sets");

	const QStringList None;

	QTest::newRow("all") << QByteArray("BrickLink 3626p01, Rebrickable 3626bpr0001, set 1066, Set 1589") << QStringList{ "3626p01" } << QStringList{ "3626bpr0001" } << QStringList{ "1066", "1589" };
	QTest::newRow("upper and lower case") << QByteArray("bricklink 1a,BRICKLINK 2B, REbrickable 3") << QStringList{ "1a", "2B" } << QStringList{ "3" } << None;
	QTest::newRow("twice") << QByteArray("BrickLink x1, Bricklink X1, Set 505, set 505") << QStringList{ "x1" } << None << QStringList{ "505" };
	QTest::newRow("names") << QByteArray("BrickLink trainrim, BrickLink hngpltS, Bricklink Chevrolet, BrickLink sticker sheet") << QStringList{ "trainrim", "hngpltS" } << None << None;
	QTest::newRow("no number") << QByteArray("Bricklink, Rebrickable sticker, set, Set DOTS-SERIES, Set Unknown, Set DATABASE, Set DATABASE-2022, Set DBASE-6") << None << None << None;
	QTest::newRow("other words") << QByteArray("Bricklink 4178a (with magnets), Darth Vader; Bricklink 29632c07pb01, Set 6337 Fast Track Finish, Episode 4/5/6 Rebrickable 15144")
		<< QStringList{ "4178a", "29632c07pb01" } << QStringList{ "15144" } << QStringList{ "6337" };
	QTest::newRow("several in one") << QByteArray("Set 71285 Rebrickable 970c05pat10pr0001, set 10767 set 43212, Set 6066. Set 6103, Set 6280/6291, Set Set 76414")
		<< None << QStringList{ "970c05pat10pr0001" } << QStringList{ "71285", "10767", "43212", "6066", "6103", "6280", "6291", "76414" };
	QTest::newRow("set names") << QByteArray("Set 663-1, Set comcon023-1, Set 113-2-DBASE, Set 242.2, sets 7066") << None << None << QStringList{ "663-1", "comcon023-1", "113-2", "242.2", "7066" };
	QTest::newRow("set letters") << QByteArray("Set 102A, Set 1242D, set K8761, Set coltlnm-6, Set 42055-B, Set 2000430-2") << None << None << QStringList{ "102A", "1242D", "K8761", "coltlnm-6", "42055", "2000430-2" };
	QTest::newRow("set capital letters") << QByteArray("Set BL19003, Set LCP2012-1, Set BAM2019, Set BAM2020-4, Set Leonardo-1, set comcon023-1, Set COMCON023-1") << None << None << QStringList{ "BL19003", "LCP2012-1", "BAM2019", "BAM2020-4", "Leonardo-1", "comcon023-1" };
	QTest::newRow("old sets") << QByteArray("Set 10, Set 12, set 50, Set 3-8, Set 00-6") << None << None << QStringList{ "10", "12", "50", "3-8", "00-6" };
	QTest::newRow("not a set number") << QByteArray("Set 4707pb01, Set 0756672805, Set 5907762001021, Set PAB-2024, Set TOYFAIR-2012, Set DOTS-SERIES-6, Set Build-a-Mini-2019, Set DATABASE-HO-4, Set 1066") << None << None << QStringList{ "1066" };
	QTest::newRow("not a set") << QByteArray("tea set 4, train sets 9, setting 5, offset 6") << None << None << None;
}

void lcTests::PartKeywords()
{
	QFETCH(QByteArray, Text);

	const lcPartKeywords Keywords = lcParsePartKeywords("0 Part\n0 !KEYWORDS " + Text + "\n");

	QTEST(Keywords.BrickLink, "BrickLink");
	QTEST(Keywords.Rebrickable, "Rebrickable");
	QTEST(Keywords.Sets, "Sets");
}

void lcTests::PartKeywordsHeader()
{
	const lcPartKeywords Keywords = lcParsePartKeywords(
		"0 BrickLink 1\r\n"
		"0 !KEYWORDS BrickLink 2\r\n"
		"\r\n"
		"0\r\n"
		"0 KEYWORDS BrickLink 3\r\n"
		"  0  !KEYWORDS  BrickLink   4 \r\n"
		"0 // BrickLink 5\r\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\r\n"
		"0 !KEYWORDS BrickLink 6\r\n");

	QCOMPARE(Keywords.BrickLink, QStringList({ "2", "3", "4" }));

	QVERIFY(lcParsePartKeywords(QByteArray()).BrickLink.isEmpty());
	QVERIFY(lcParsePartKeywords("4 16 0 0 0 1 1 1 2 2 2 3 3 3").BrickLink.isEmpty());
}
