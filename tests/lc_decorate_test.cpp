#include "lc_global.h"
#include "lc_decorate_test.h"
#include "lc_bricklink.h"
#include "lc_colors.h"
#include "lc_file.h"
#include "lc_imagereader.h"
#include "lc_piecedata.h"
#include "lc_qpropertiesdialog.h"
#include "lc_rendertestproject.h"
#include "lc_texture.h"
#include "lc_texturemanager.h"
#include "lc_zipfile.h"

#include <random>

static QByteArray lcSavePicture(const QImage& Image, const char* Format)
{
	QByteArray Data;
	QBuffer Buffer(&Data);

	Buffer.open(QIODevice::WriteOnly);
	Image.save(&Buffer, Format);

	return Data;
}

static QImage lcMakePicture(int Width, int Height, QImage::Format Format = QImage::Format_ARGB32)
{
	QImage Image(Width, Height, Format);

	for (int y = 0; y < Height; y++)
		for (int x = 0; x < Width; x++)
			Image.setPixelColor(x, y, QColor((x * 37) % 256, (y * 59) % 256, (x * y) % 256, Format == QImage::Format_ARGB32 ? (x * 11) % 256 : 255));

	return Image;
}

// Changes the size in the header of a PNG file, with a correct checksum.
static QByteArray lcSetPngSize(QByteArray Data, quint32 Width, quint32 Height)
{
	const auto Write = [&Data](int Position, quint32 Value)
	{
		for (int ByteIndex = 0; ByteIndex < 4; ByteIndex++)
			Data[Position + ByteIndex] = static_cast<char>(Value >> (24 - 8 * ByteIndex));
	};

	Write(16, Width);
	Write(20, Height);

	quint32 Checksum = 0xffffffff;

	for (int ByteIndex = 12; ByteIndex < 29; ByteIndex++)
	{
		Checksum ^= static_cast<quint8>(Data[ByteIndex]);

		for (int Bit = 0; Bit < 8; Bit++)
			Checksum = Checksum & 1 ? (Checksum >> 1) ^ 0xedb88320 : Checksum >> 1;
	}

	Write(29, ~Checksum);

	return Data;
}

static QByteArray lcMakeData(const QByteArray& Name, const QByteArray& Picture)
{
	QByteArray Block = "0 !DATA " + Name + "\n";
	const QByteArray Encoded = Picture.toBase64();

	for (int Position = 0; Position < Encoded.size(); Position += 80)
		Block += "0 !: " + Encoded.mid(Position, 80) + '\n';

	return Block;
}

// All pictures of a complete library look like they did when Qt was used directly.
void lcDecorateTests::LibraryTexturesDecode()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcZipFile Library;
	QVERIFY(Library.OpenRead(QFile::decodeName(Path)));

	lcTextureManager Textures;
	int Count = 0;

	for (quint32 FileIndex = 0; FileIndex < Library.mFiles.size(); FileIndex++)
	{
		if (!QByteArray(Library.mFiles[FileIndex].file_name).toLower().endsWith(".png"))
			continue;

		lcMemFile File;
		QVERIFY(Library.ExtractFile(FileIndex, File));
		File.Seek(0, SEEK_SET);

		const QImage Expected = lcTexture::PrepareImage(QImage::fromData(File.mBuffer, static_cast<int>(File.mFileSize)));
		const lcTextureBuildResult Result = Textures.BuildTextureData(File);

		QVERIFY2(!Result.DecodedImage.isNull(), Library.mFiles[FileIndex].file_name);
		QCOMPARE(Result.DecodedImage, Expected);
		Count++;
	}

	QVERIFY(Count > 100);
}

void lcDecorateTests::ImageReaderFiles_data()
{
	QTest::addColumn<QByteArray>("Data");
	QTest::addColumn<QString>("Error");

	const QImage Picture = lcMakePicture(20, 10);
	const QImage Opaque = lcMakePicture(20, 10, QImage::Format_RGB32);
	const QByteArray Png = lcSavePicture(Picture, "PNG");
	const QByteArray Jpeg = lcSavePicture(Opaque, "JPG");
	QImage Gray16(8, 8, QImage::Format_RGBA64);
	Gray16.fill(Qt::red);

	QTest::newRow("png") << Png << QString();
	QTest::newRow("png without alpha") << lcSavePicture(Opaque, "PNG") << QString();
	QTest::newRow("png with palette") << lcSavePicture(Picture.convertToFormat(QImage::Format_Indexed8), "PNG") << QString();
	QTest::newRow("png with two colors") << lcSavePicture(Picture.convertToFormat(QImage::Format_Mono), "PNG") << QString();
	QTest::newRow("png with 16 bits") << lcSavePicture(Gray16, "PNG") << QString();
	QTest::newRow("jpeg") << Jpeg << QString();
	QTest::newRow("jpeg in gray") << lcSavePicture(Opaque.convertToFormat(QImage::Format_Grayscale8), "JPG") << QString();
	QTest::newRow("jpeg with text after it") << Jpeg + "text" << QString();
	QTest::newRow("largest side") << lcSavePicture(QImage(8192, 1, QImage::Format_Mono), "PNG") << QString();

	QTest::newRow("empty") << QByteArray() << "not a PNG or JPEG";
	QTest::newRow("text") << QByteArray("root:x:0:0") << "not a PNG or JPEG";
	QTest::newRow("bmp") << lcSavePicture(Opaque, "BMP") << "not a PNG or JPEG";
	QTest::newRow("svg") << QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"9\" height=\"9\"/>") << "not a PNG or JPEG";
	QTest::newRow("only the start of png") << Png.left(8) << "damaged";
	QTest::newRow("only the header of png") << Png.left(33) << "damaged";
	QTest::newRow("only the start of jpeg") << Jpeg.left(3) << "damaged";
	QTest::newRow("half a png") << Png.left(Png.size() / 2) << "damaged";
	QTest::newRow("half a jpeg") << Jpeg.left(Jpeg.size() - 10) << "damaged";
	QTest::newRow("too wide") << lcSavePicture(QImage(8193, 1, QImage::Format_Mono), "PNG") << "8193 x 1 pixels";
	QTest::newRow("too high") << lcSavePicture(QImage(1, 8193, QImage::Format_Mono), "PNG") << "1 x 8193 pixels";
	QTest::newRow("too many pixels") << lcSavePicture(QImage(8000, 8000, QImage::Format_Mono), "PNG") << "8000 x 8000 pixels";
	QTest::newRow("huge size in the header") << lcSetPngSize(Png, 0x7fffffff, 0x7fffffff) << "";
	QTest::newRow("negative size in the header") << lcSetPngSize(Png, 0xffffffff, 0xffffffff) << "damaged";
	QTest::newRow("no size in the header") << lcSetPngSize(Png, 0, 10) << "damaged";
	QTest::newRow("larger size in the header") << lcSetPngSize(Png, 5000, 5000) << "damaged";
	QTest::newRow("too many scans") << QByteArray(Jpeg).insert(Jpeg.size() - 2, QByteArray("\xff\xda").repeated(100)) << "too many scans";
	QTest::newRow("too many bytes") << Png + QByteArray(8 * 1024 * 1024, 0) << "more than 8 MiB";
}

void lcDecorateTests::ImageReaderFiles()
{
	QFETCH(QByteArray, Data);
	QFETCH(QString, Error);

	const lcResult<QImage> Result = lcReadUntrustedImage(Data);

	if (Error.isNull())
	{
		QVERIFY2(Result, qPrintable(Result ? QString() : Result.error()));
		QCOMPARE(Result.value(), QImage::fromData(Data));
	}
	else
	{
		QVERIFY(!Result);
		QVERIFY2(Result.error().contains(Error), qPrintable(Result.error()));
	}
}

void lcDecorateTests::ImageReaderDamagedFiles_data()
{
	QTest::addColumn<QByteArray>("Data");

	QTest::newRow("png") << lcSavePicture(lcMakePicture(32, 32), "PNG");
	QTest::newRow("png with palette") << lcSavePicture(lcMakePicture(32, 32).convertToFormat(QImage::Format_Indexed8), "PNG");
	QTest::newRow("jpeg") << lcSavePicture(lcMakePicture(32, 32, QImage::Format_RGB32), "JPG");
}

// Any result is good as long as it's a picture in the limits or an error. The same files are used each time.
void lcDecorateTests::ImageReaderDamagedFiles()
{
	QFETCH(QByteArray, Data);

	const auto Check = [](const QByteArray& Damaged)
	{
		const lcResult<QImage> Result = lcReadUntrustedImage(Damaged);

		return Result ? !Result.value().isNull() && Result.value().width() <= 8192 && Result.value().height() <= 8192 : !Result.error().isEmpty();
	};

	for (int Size = 0; Size < Data.size() - 2; Size++)
		QVERIFY2(!lcReadUntrustedImage(Data.left(Size)) || Data.startsWith("\x89PNG"), qPrintable(QString::number(Size)));

	std::mt19937 Random(1);

	for (int Round = 0; Round < 3000; Round++)
	{
		QByteArray Damaged = Data;

		for (int Change = 0; Change <= Round % 5; Change++)
		{
			const int Position = static_cast<int>(Random() % static_cast<unsigned int>(Damaged.size()));

			if (Random() % 4)
				Damaged[Position] = static_cast<char>(Random());
			else if (Random() % 2)
				Damaged.remove(Position, static_cast<int>(Random() % 20));
			else
				Damaged.insert(Position, Damaged.left(static_cast<int>(Random() % 40)));

			if (Damaged.isEmpty())
				Damaged = Data;
		}

		QVERIFY2(Check(Damaged), qPrintable(QString::number(Round)));
	}
}

void lcDecorateTests::ImageReaderDevices()
{
	const QByteArray Png = lcSavePicture(lcMakePicture(20, 10), "PNG");
	QByteArray Data = "text" + Png;
	QBuffer Buffer(&Data);

	QVERIFY(Buffer.open(QIODevice::ReadOnly) && Buffer.seek(4));

	const lcResult<QImage> Result = lcReadUntrustedImage(Buffer);

	QVERIFY(Result);
	QCOMPARE(Result.value(), lcMakePicture(20, 10));
	QCOMPARE(Buffer.pos(), qint64(4));

#ifdef Q_OS_LINUX
	QFile Zero("/dev/zero");
	QVERIFY(Zero.open(QIODevice::ReadOnly));
	QVERIFY(!lcReadUntrustedImage(Zero));
#endif
}

static QString lcGetPictureError(const Project& Project, const QString& Name)
{
	const std::shared_ptr<const lcEmbeddedData> Data = Project.FindEmbeddedData(Name);

	return Data ? Data->Error : QString("missing");
}

// A small file can have pictures that need the whole memory. They are left out, and stay in the file.
void lcDecorateTests::EmbeddedPictureLimits()
{
	const QByteArray Picture = lcSavePicture(QImage(8000, 4000, QImage::Format_Mono), "PNG");
	QByteArray LDraw = "0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n";

	for (int PictureIndex = 0; PictureIndex < 9; PictureIndex++)
		LDraw += lcMakeData("p" + QByteArray::number(PictureIndex) + ".png", Picture);

	LDraw += lcMakeData("small.png", lcSavePicture(lcMakePicture(4, 4), "PNG"));
	LDraw += lcMakeData("text.txt", "text");

	lcMcpTestWindow Window;
	QVERIFY(Window.Load(LDraw));

	const Project& Current = *gApplication->mProject;

	for (int PictureIndex = 0; PictureIndex < 8; PictureIndex++)
		QCOMPARE(lcGetPictureError(Current, QString("p%1.png").arg(PictureIndex)), QString());

	QVERIFY(lcGetPictureError(Current, "p8.png").contains("256 megapixels"));
	QCOMPARE(lcGetPictureError(Current, "small.png"), QString());
	QCOMPARE(lcGetPictureError(Current, "text.txt"), QString());

	const QString Saved = Window.FilePath("saved.mpd");
	QVERIFY(gApplication->mProject->Save(Saved));

	QFile File(Saved);
	QVERIFY(File.open(QIODevice::ReadOnly));
	QCOMPARE(File.readAll().count("0 !DATA "), 11);
}

void lcDecorateTests::EmbeddedPicturesMany()
{
	const QByteArray Picture = lcSavePicture(lcMakePicture(2, 2), "PNG");
	QByteArray LDraw = "0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 many.dat\n0 FILE many.dat\n0 Many\n0 Name: many.dat\n0 !LDRAW_ORG Unofficial_Part\n0 BFC CERTIFY CCW\n";
	QByteArray Pictures;

	for (int PictureIndex = 0; PictureIndex < 10000; PictureIndex++)
	{
		const QByteArray Name = "t" + QByteArray::number(PictureIndex) + ".png";
		const QByteArray X = QByteArray::number(PictureIndex % 100), Z = QByteArray::number(PictureIndex / 100);
		const QByteArray NextX = QByteArray::number(PictureIndex % 100 + 1), NextZ = QByteArray::number(PictureIndex / 100 + 1);

		LDraw += "0 !TEXMAP NEXT PLANAR " + X + " 0 " + Z + ' ' + NextX + " 0 " + Z + ' ' + X + " 0 " + NextZ + ' ' + Name + "\n4 16 " + X + " 0 " + Z + ' ' + X + " 0 " + NextZ + ' ' + NextX + " 0 " + NextZ + ' ' + NextX + " 0 " + Z + '\n';
		Pictures += lcMakeData(Name, Picture);
	}

	QElapsedTimer Timer;
	Timer.start();

	lcMcpTestWindow Window;
	QVERIFY(Window.Load(LDraw + Pictures));
	QCOMPARE(gApplication->mProject->GetEmbeddedData().size(), size_t(10000));
	gApplication->mProject->GetModels()[0]->WaitForAssets();

	// It's about a second, but it was minutes if something went over all pictures for each of them.
	QVERIFY2(Timer.elapsed() < 60000, qPrintable(QString::number(Timer.elapsed())));
}

// The part is drawn without the picture, and the message says why.
void lcDecorateTests::EmbeddedPictureErrors()
{
	const auto GetWarnings = [](const QByteArray& Picture)
	{
		static QStringList Messages;
		const QtMessageHandler Handler = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& Message) { Messages += Message; });

		Messages.clear();

		{
			lcMcpTestWindow Window;

			if (Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 print.dat\n0 FILE print.dat\n0 Print\n0 Name: print.dat\n0 !LDRAW_ORG Unofficial_Part\n0 BFC CERTIFY CCW\n"
			                "0 !TEXMAP START PLANAR -20 0 -20 20 0 -20 -20 0 20 p.png\n4 16 -20 0 -20 20 0 -20 20 0 20 -20 0 20\n0 !TEXMAP END\n" + lcMakeData("p.png", Picture)))
				gApplication->mProject->GetModels()[0]->WaitForAssets();
		}

		qInstallMessageHandler(Handler);

		return Messages.join('\n');
	};

	QVERIFY(GetWarnings("text").contains("The picture is not a PNG or JPEG file."));
	QVERIFY(GetWarnings(lcSetPngSize(lcSavePicture(lcMakePicture(4, 4), "PNG"), 16000, 16000)).contains("16000 x 16000 pixels"));
}

// Parts that are drawn in the project are parts like others, and models that are made of parts aren't.
void lcDecorateTests::PartsListInlineParts()
{
	const QByteArray Matrix = " 1 0 0 0 1 0 0 0 1 ";
	const QByteArray Quad = "4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n";
	lcMcpTestWindow Window;

	QVERIFY(Window.Load("0 FILE main.ldr\n0 Main\n1 4 0 0 0" + Matrix + "3005.dat\n1 4 40 0 0" + Matrix + "print.dat\n1 1 80 0 0" + Matrix + "print.dat\n0 STEP\n1 2 0 0 40" + Matrix + "sub.ldr\n1 4 0 0 80" + Matrix + "drawn.ldr\n"
		"1 4 0 0 120" + Matrix + "both.dat\n1 4 0 0 160" + Matrix + "mixed.ldr\n"
		"0 FILE sub.ldr\n0 Sub\n1 16 0 0 0" + Matrix + "print.dat\n1 1 0 0 0" + Matrix + "3005.dat\n"
		"0 FILE print.dat\n0 Tile, with \"Sign\"\n0 Name: print.dat\n0 !LDRAW_ORG Unofficial_Part\n0 BFC CERTIFY CCW\n" + Quad +
		"0 FILE drawn.ldr\n" + Quad +
		"0 FILE both.dat\n0 Both\n" + Quad + "1 16 0 0 0" + Matrix + "3005.dat\n"
		"0 FILE mixed.ldr\n0 Mixed\n" + Quad + "1 16 0 0 0" + Matrix + "3005.dat\n"));

	const auto GetParts = [&Window](const QJsonObject& Arguments)
	{
		QStringList Parts;

		for (const QJsonValue Value : Window.Call("get_parts_list", Arguments).Data.toObject()["parts"].toArray())
		{
			const QJsonObject Part = Value.toObject();

			Parts += QString("%1 %2 x%3 %4%5").arg(Part["part"].toString(), QString::number(Part["color"].toInt()), QString::number(Part["count"].toInt()), Part["description"].toString(), Part["custom"].toBool() ? " custom" : "");
		}

		Parts.sort();

		return Parts;
	};

	QCOMPARE(GetParts({}), (QStringList{ "3005.dat 1 x1 Brick 1 x 1", "3005.dat 4 x2 Brick 1 x 1", "both.dat 4 x1 Both custom", "drawn.ldr 4 x1 drawn.ldr custom",
		"print.dat 1 x1 Tile, with \"Sign\" custom", "print.dat 2 x1 Tile, with \"Sign\" custom", "print.dat 4 x1 Tile, with \"Sign\" custom" }));
	QCOMPARE(Window.Call("get_parts_list").Data.toObject()["total"].toInt(), 8);
	QCOMPARE(GetParts({ { "step", 1 } }), (QStringList{ "3005.dat 4 x1 Brick 1 x 1", "print.dat 1 x1 Tile, with \"Sign\" custom", "print.dat 4 x1 Tile, with \"Sign\" custom" }));
	QCOMPARE(GetParts({ { "step", 2 } }), (QStringList{ "both.dat 4 x1 Both custom", "drawn.ldr 4 x1 drawn.ldr custom", "mixed.ldr 4 x1 mixed.ldr", "sub.ldr 2 x1 sub.ldr" }));

	const QString CsvName = Window.FilePath("parts.csv");
	QVERIFY(gApplication->mProject->ExportCSV(CsvName));

	QFile CsvFile(CsvName);
	QVERIFY(CsvFile.open(QIODevice::ReadOnly | QIODevice::Text));

	QStringList Lines = QString::fromUtf8(CsvFile.readAll()).split('\n');
	Lines.sort();

	QCOMPARE(Lines, (QStringList{ "", "\"Both (custom part)\",\"Red\",1,both.dat,4", "\"Brick 1 x 1\",\"Blue\",1,3005.dat,1", "\"Brick 1 x 1\",\"Red\",2,3005.dat,4", "\"Tile with \"\"Sign\"\" (custom part)\",\"Blue\",1,print.dat,1",
		"\"Tile with \"\"Sign\"\" (custom part)\",\"Green\",1,print.dat,2", "\"Tile with \"\"Sign\"\" (custom part)\",\"Red\",1,print.dat,4", "\"drawn.ldr (custom part)\",\"Red\",1,drawn.ldr,4", "Part Name,Color,Quantity,Part ID,Color Code" }));

	// The table in the properties of the model has the same names, and a row for the total.
	lcPropertiesDialogOptions Options;
	Options.Properties = gApplication->mProject->GetMainModel()->GetProperties();
	Options.BoundingBox = lcBoundingBox{ lcVector3(0.0f, 0.0f, 0.0f), lcVector3(1.0f, 1.0f, 1.0f) };
	gApplication->mProject->GetMainModel()->GetPartsList(gDefaultColor, true, false, Options.PartsList);

	lcPropertiesDialog Dialog(nullptr, &Options);
	const QTableWidget* const Table = Dialog.findChild<QTableWidget*>("PartsTable");
	QStringList Rows;

	for (int Row = 0; Row < Table->rowCount(); Row++)
		Rows += Table->item(Row, 0)->text() + ' ' + Table->item(Row, Table->columnCount() - 1)->text();

	Rows.sort();
	QCOMPARE(Rows, (QStringList{ "Both (custom part) 1", "Brick 1 x 1 3", "Tile, with \"Sign\" (custom part) 3", "Total 8", "drawn.ldr (custom part) 1" }));

	// The check for BrickLink counts the same parts, and also says that something is drawn in a submodel.
	const lcBrickLinkReport Report = lcCheckBrickLink(gApplication->mProject->GetMainModel());
	QStringList Custom;

	for (const lcBrickLinkIssue& Issue : Report.Issues)
		if (Issue.Type == lcBrickLinkIssueType::CustomPart)
			Custom += QString("%1 %2 x%3").arg(Issue.PieceData->mFileName, QString::number(lcGetColorCode(Issue.ColorIndex)), QString::number(Issue.Count));

	Custom.sort();
	QCOMPARE(Custom, (QStringList{ "both.dat 4 x1", "drawn.ldr 4 x1", "mixed.ldr 4 x1", "print.dat 1 x1", "print.dat 2 x1", "print.dat 4 x1" }));
}
