#include "lc_global.h"
#include "lc_mcplarge_test.h"
#include "lc_mcptestproject.h"
#include "lc_piecedata.h"
#include "piece.h"

// A part of 20 x 16 x 20 units with a stud on top, drawn with polygons.
static const char gMcpInlinePart[] =
	"0 Drawn brick\n"
	"0 Name: drawn.dat\n"
	"0 BFC CERTIFY CCW\n"
	"4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n"
	"4 16 -10 16 10 10 16 10 10 16 -10 -10 16 -10\n"
	"4 16 -10 0 -10 -10 16 -10 10 16 -10 10 0 -10\n"
	"4 16 10 0 10 10 16 10 -10 16 10 -10 0 10\n"
	"3 4 -10 0 10 -10 16 10 -10 16 -10\n"
	"2 24 10 0 -10 10 0 10\n"
	"1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\n";

void lcMcpLargeTests::McpLongComments()
{
	// What is behind the first 1023 characters of a comment looks like a large triangle.
	const QByteArray Comment = QByteArray("0 !OTHER {\"text\": \"").leftJustified(1023, 'x') + "3 4 0 0 0 5000 0 0 0 0 5000\n";
	const QByteArray Part = Comment + gMcpInlinePart + Comment;

	lcMcpTestWindow Test;
	QVERIFY(Test.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 drawn.dat\n0 FILE drawn.dat\n0 Title\n" + Part));

	const auto GetWidth = [&Test](const char* Name)
	{
		return Test.Call("get_model", { { "model", Name }, { "summary", true } }).Data.toObject()["bounding_box"].toObject()["size"].toArray()[0].toDouble();
	};

	QCOMPARE(GetWidth("main.ldr"), 20.0);
}
