#include "lc_global.h"
#include "lc_decorate_test.h"
#include "lc_bricklink.h"
#include "lc_colors.h"
#include "lc_context.h"
#include "lc_file.h"
#include "lc_imagereader.h"
#include "lc_partdecorator.h"
#include "lc_mcphelpers.h"
#include "lc_mcptestproject.h"
#include "lc_mesh.h"
#include "lc_piecedata.h"
#include "lc_qpropertiesdialog.h"
#include "lc_rendertestproject.h"
#include "lc_testlibrary.h"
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

// The faces of parts of a complete library that people would print on, and nothing for curved ones.
void lcDecorateTests::DecoratorLibraryParts()
{
	const QByteArray Path = qgetenv("LEOCAD_TEST_LIBRARY");

	if (Path.isEmpty())
		QSKIP("Set LEOCAD_TEST_LIBRARY to the path of a parts library to run this test.");

	lcTestLibrary Library;
	QVERIFY(Library.Library->Load(QFile::decodeName(Path), false, false));

	const std::map<QByteArray, QString> Parts =
	{
		{ "3068b.dat", "top 40x40, front 40x7, back 40x7, left 40x7, right 40x7, bottom 12x12" },
		{ "2431.dat", "top 80x20, front 80x7, back 80x7, left 20x7, right 20x7" },
		{ "98138.dat", "top 20x20" },
		{ "3001.dat", "front 80x24, back 80x24, left 40x24, right 40x24" },
		{ "3010.dat", "front 80x24, back 80x24, left 20x24, right 20x24" },
		{ "30414.dat", "back 80x24, left 20x24, right 20x24" },
		{ "3039.dat", "front 40x28, back 40x24, left 40x24, right 40x24, front2 40x4" },
		{ "85984.dat", "top 40x23, back 40x15, left 20x13, right 20x13, front 40x3" },
		{ "15068.dat", "left 40x16, right 40x16, curved" },
		{ "50950.dat", "left 60x24, right 60x24, back 20x16, curved" },
		{ "4864b.dat", "back 40x48, front 40x36, front2 40x8, front3 40x4" },
		{ "973.dat", "front 38x32, back 38x32, left 20x29, right 20x29, top 12x12, left2 20x3, right2 20x3" },
		{ "3626c.dat", "curved" },
		{ "3062b.dat", "curved" },
		{ "3941.dat", "curved" }
	};

	for (const auto& [Name, Expected] : Parts)
	{
		const lcResult<lcPartDecorator> Decorator = lcPartDecorator::Open(Library.Library.get(), Library.Library->FindPieceData(Name.constData(), nullptr));
		QVERIFY2(Decorator, Name.constData());

		QStringList Faces;

		for (const lcPartFace& Face : Decorator.value().GetFaces().Faces)
			Faces += QString("%1 %2x%3").arg(Face.Id).arg(qRound(Face.Width)).arg(qRound(Face.Height));

		if (Decorator.value().GetFaces().Curved)
			Faces += "curved";

		QVERIFY2(Faces.join(", ") == Expected, qPrintable(QString("%1: %2").arg(QString(Name), Faces.join(", "))));
	}
}

// The faces that are offered for parts of the built-in library, with their size and direction.
void lcDecorateTests::DecoratorFaces_data()
{
	QTest::addColumn<QString>("Part");
	QTest::addColumn<QString>("Faces");
	QTest::addColumn<bool>("Curved");

	QTest::newRow("tile") << "3068b.dat" << "top 40x40 (0.0 -1.0 0.0); bottom 32x32 (0.0 1.0 0.0); front 40x8 (0.0 0.0 -1.0); back 40x8 (0.0 0.0 1.0); left 40x8 (1.0 0.0 0.0); right 40x8 (-1.0 0.0 0.0)" << false;
	QTest::newRow("brick") << "3010.dat" << "front 80x24 (0.0 0.0 -1.0); back 80x24 (0.0 0.0 1.0); left 20x24 (1.0 0.0 0.0); right 20x24 (-1.0 0.0 0.0)" << false;
	QTest::newRow("slope") << "3039.dat" << "back 40x24 (0.0 0.0 1.0); front 40x28 (0.0 -0.7 -0.7); left 40x24 (1.0 0.0 0.0); right 40x24 (-1.0 0.0 0.0); bottom 32x12 (0.0 1.0 0.0); front2 40x4 (0.0 0.0 -1.0)" << false;
	QTest::newRow("low slope") << "85984.dat" << "top 40x23 (0.0 -0.9 -0.5); back 40x16 (0.0 0.0 1.0); bottom 32x12 (0.0 1.0 0.0); left 20x16 (1.0 0.0 0.0); right 20x16 (-1.0 0.0 0.0); front 40x4 (0.0 0.0 -1.0)" << false;
	QTest::newRow("plate") << "3024.dat" << "front 20x8 (0.0 0.0 -1.0); back 20x8 (0.0 0.0 1.0); left 20x8 (1.0 0.0 0.0); right 20x8 (-1.0 0.0 0.0); bottom 12x12 (0.0 1.0 0.0)" << false;
	QTest::newRow("large slope") << "30363.dat" << "bottom 32x63 (0.0 0.9 0.3); top 40x63 (0.0 -0.9 -0.3); left 80x24 (1.0 0.0 0.0); right 80x24 (-1.0 0.0 0.0); back 40x24 (0.0 0.0 1.0); bottom2 32x12 (0.0 1.0 0.0); front 40x4 (0.0 0.0 -1.0)" << false;
}

void lcDecorateTests::DecoratorFaces()
{
	QFETCH(QString, Part);
	QFETCH(QString, Faces);
	QFETCH(bool, Curved);

	lcMcpTestProject Test;
	QVERIFY(Test.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	const lcResult<lcPartDecorator> Decorator = lcPartDecorator::Open(Test.Library.get(), Test.Library->FindPieceData(Part.toLatin1().constData(), nullptr));
	QVERIFY2(Decorator, qPrintable(Decorator ? QString() : Decorator.error()));

	QStringList Text;

	for (const lcPartFace& Face : Decorator.value().GetFaces().Faces)
	{
		Text += QString("%1 %2x%3 (%4 %5 %6)").arg(Face.Id).arg(Face.Width, 0, 'f', 0).arg(Face.Height, 0, 'f', 0).arg(Face.Normal.x, 0, 'f', 1).arg(Face.Normal.y, 0, 'f', 1).arg(Face.Normal.z, 0, 'f', 1).replace("-0.0", "0.0");

		// The picture is not mirrored: seen from the front of the face, right and up make a right-handed system with the direction to the viewer.
		const lcVector3 Cross = lcCross(Face.Right, Face.Up);
		QVERIFY(lcDot(Cross, Face.Normal) > 0.999f);
	}

	QCOMPARE(Text.join("; "), Faces);
	QCOMPARE(Decorator.value().GetFaces().Curved, Curved);
}

static QByteArray lcMakeQuad(std::initializer_list<lcVector3> Points)
{
	QByteArray Line = "4 16";

	for (const lcVector3& Point : Points)
		Line += QByteArray(" ") + QByteArray::number(Point.x, 'f', 4) + ' ' + QByteArray::number(Point.y, 'f', 4) + ' ' + QByteArray::number(Point.z, 'f', 4);

	return Line + "\n";
}

// Faces that a picture can't be printed on are not offered: curves, planes inside of a part, rims and faces with studs.
void lcDecorateTests::DecoratorHiddenFaces()
{
	const QByteArray Header = "0 Part\n0 !LDRAW_ORG Part\n0 BFC CERTIFY CCW\n";
	const QByteArray Matrix = " 1 0 0 0 1 0 0 0 1 ";
	QByteArray Curve = Header;

	// Half of a cylinder with smooth edges between its flat parts, open at the bottom and with a plane inside.
	for (int Segment = 0; Segment < 8; Segment++)
	{
		const auto GetPoint = [](int Index, float x) { return lcVector3(x, -20.0f * sinf(Index * LC_PI / 8.0f), 20.0f * cosf(Index * LC_PI / 8.0f)); };

		Curve += lcMakeQuad({ GetPoint(Segment, -20), GetPoint(Segment + 1, -20), GetPoint(Segment + 1, 20), GetPoint(Segment, 20) });

		for (int Edge = Segment; Edge <= Segment + 1; Edge++)
			Curve += "5 24" + lcMakeQuad({ GetPoint(Edge, -20), GetPoint(Edge, 20), GetPoint(Edge - 1, 20), GetPoint(Edge + 1, 20) }).mid(4);
	}

	Curve += lcMakeQuad({ { -20, -4, 10 }, { 20, -4, 10 }, { 20, -4, -10 }, { -20, -4, -10 } });

	// A frame with a hole that is smaller than the area around it.
	const QByteArray Frame = Header + lcMakeQuad({ { -20, 0, 20 }, { 20, 0, 20 }, { 20, 0, 8 }, { -20, 0, 8 } }) + lcMakeQuad({ { -20, 0, -8 }, { 20, 0, -8 }, { 20, 0, -20 }, { -20, 0, -20 } }) +
		lcMakeQuad({ { -20, 0, 8 }, { -8, 0, 8 }, { -8, 0, -8 }, { -20, 0, -8 } }) + lcMakeQuad({ { 8, 0, 8 }, { 20, 0, 8 }, { 20, 0, -8 }, { 8, 0, -8 } });
	const QByteArray Top = lcMakeQuad({ { -20, 0, 20 }, { 20, 0, 20 }, { 20, 0, -20 }, { -20, 0, -20 } });
	const QByteArray Stud = Header + lcMakeQuad({ { -4, -4, 4 }, { 4, -4, 4 }, { 4, -4, -4 }, { -4, -4, -4 } }) + lcMakeQuad({ { -4, -4, -4 }, { 4, -4, -4 }, { 4, 0, -4 }, { -4, 0, -4 } });

	lcTestLibrary Library;
	QVERIFY(Library.Load({ { "parts/curve.dat", Curve }, { "parts/frame.dat", Frame }, { "parts/flat.dat", Header + Top }, { "p/stud.dat", Stud }, { "parts/studs.dat", Header + Top + "1 16 0 0 0" + Matrix + "stud.dat\n" },
		{ "parts/loop.dat", Header + Top + "1 16 0 0 0" + Matrix + "loop.dat\n" }, { "parts/lines.dat", Header + "2 24 0 0 0 1 1 1\n" } }, {}));

	const auto GetFaces = [&Library](const char* Name)
	{
		const lcResult<lcPartDecorator> Decorator = lcPartDecorator::Open(Library.Library.get(), Library.Library->FindPieceData(Name, nullptr));
		QStringList Ids;

		if (!Decorator)
			return QStringList("error");

		for (const lcPartFace& Face : Decorator.value().GetFaces().Faces)
			Ids += Face.Id;

		if (Decorator.value().GetFaces().Curved)
			Ids += "curved";

		return Ids;
	};

	QCOMPARE(GetFaces("flat.dat"), (QStringList{ "top", "bottom" }));
	QCOMPARE(GetFaces("studs.dat"), QStringList("bottom"));
	QCOMPARE(GetFaces("frame.dat"), QStringList());
	QCOMPARE(GetFaces("lines.dat"), QStringList());
	QCOMPARE(GetFaces("loop.dat"), QStringList("error"));

	const QStringList CurveFaces = GetFaces("curve.dat");
	QVERIFY(CurveFaces.contains("curved"));
	QVERIFY2(!CurveFaces.contains("top"), qPrintable(CurveFaces.join(' ')));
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
