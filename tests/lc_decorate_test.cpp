#include "lc_global.h"
#include "lc_decorate_test.h"
#include "lc_bricklink.h"
#include "lc_colors.h"
#include "lc_context.h"
#include "lc_decoratedialog.h"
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

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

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

static QByteArray lcMakeOrientedJpeg(const QImage& Image, char Orientation)
{
	const QByteArray Exif = QByteArray("Exif\0\0MM\0\x2a\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0", 25) + Orientation + QByteArray(6, 0);
	QByteArray Data = lcSavePicture(Image, "JPG");

	return Data.insert(2, QByteArray("\xff\xe1\0", 3) + static_cast<char>(Exif.size() + 2) + Exif);
}

// Photos are turned like in other programs when they're taken in. Pictures in files stay as they are.
void lcDecorateTests::ImageReaderOrientation()
{
	QImage Image(32, 16, QImage::Format_RGB32);
	Image.fill(Qt::white);

	for (int y = 0; y < 16; y++)
		for (int x = 0; x < 16; x++)
			Image.setPixel(x, y, qRgb(0, 0, 0));

	for (int Orientation : { 1, 3, 6, 8 })
	{
		const QByteArray Data = lcMakeOrientedJpeg(Image, static_cast<char>(Orientation));
		const lcResult<QImage> Original = lcReadUntrustedImage(Data);
		const lcResult<QImage> Picture = lcReadPicture(Data);

		QVERIFY(Original && Picture);
		QCOMPARE(Original.value().size(), QSize(32, 16));
		QVERIFY(qGray(Original.value().pixel(2, 8)) < 50);
		QCOMPARE(Picture.value().size(), Orientation > 4 ? QSize(16, 32) : QSize(32, 16));

		const QPoint Dark = Orientation == 1 ? QPoint(2, 8) : Orientation == 3 ? QPoint(29, 8) : Orientation == 6 ? QPoint(8, 2) : QPoint(8, 29);
		QVERIFY2(qGray(Picture.value().pixel(Dark)) < 50, qPrintable(QString::number(Orientation)));
	}

	// Damaged data must not be a problem either.
	std::mt19937 Random(1);
	const QByteArray Data = lcMakeOrientedJpeg(Image, 6);

	for (int Round = 0; Round < 3000; Round++)
	{
		QByteArray Damaged = Data;

		for (int Change = 0; Change < 3; Change++)
			Damaged[static_cast<int>(Random() % 60)] = static_cast<char>(Random());

		const lcResult<QImage> Result = lcReadPicture(Damaged);
		QVERIFY(!Result || !Result.value().isNull());
	}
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

	const Project& Current = *lcGetActiveProject();

	for (int PictureIndex = 0; PictureIndex < 8; PictureIndex++)
		QCOMPARE(lcGetPictureError(Current, QString("p%1.png").arg(PictureIndex)), QString());

	QVERIFY(lcGetPictureError(Current, "p8.png").contains("256 megapixels"));
	QCOMPARE(lcGetPictureError(Current, "small.png"), QString());
	QCOMPARE(lcGetPictureError(Current, "text.txt"), QString());

	const QString Saved = Window.FilePath("saved.mpd");
	QVERIFY(lcGetActiveProject()->Save(Saved));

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
	QCOMPARE(lcGetActiveProject()->GetEmbeddedData().size(), size_t(10000));
	lcGetActiveProject()->GetModels()[0]->WaitForAssets();

	// It's about a second, but it was minutes if something went over all pictures for each of them.
	QVERIFY2(Timer.elapsed() < 60000, qPrintable(QString::number(Timer.elapsed())));
}

// Pictures that are refused are in the result of the tool, and in the message of the window.
void lcDecorateTests::EmbeddedPictureWarnings()
{
	const QByteArray Large = lcSavePicture(QImage(8000, 4000, QImage::Format_Mono), "PNG");
	const QByteArray Small = lcSavePicture(lcMakePicture(2, 2), "PNG");
	QByteArray LargeFile = "0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n" + lcMakeData("text.txt", "text") + lcMakeData("damaged.png", "text"), ManyFile = LargeFile;

	for (int PictureIndex = 0; PictureIndex < 9; PictureIndex++)
		LargeFile += lcMakeData("p" + QByteArray::number(PictureIndex) + ".png", Large);

	for (int PictureIndex = 0; PictureIndex < lcImageLimits::MaxProjectPictures + 20; PictureIndex++)
		ManyFile += lcMakeData("p" + QByteArray::number(PictureIndex) + ".png", Small);

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n"));

	const auto GetWarnings = [&Window](const QByteArray& LDraw)
	{
		QFile File(Window.FilePath("pictures.mpd"));

		if (!File.open(QIODevice::WriteOnly) || File.write(LDraw) != LDraw.size())
			return QString();

		File.close();

		return QString::fromUtf8(QJsonDocument(Window.Call("open_project", { { "path", File.fileName() } }).Data.toObject()["warnings"].toArray()).toJson());
	};

	const QString LargeWarnings = GetWarnings(LargeFile);
	QVERIFY2(LargeWarnings.contains("p8.png") && LargeWarnings.contains("256 megapixels") && !LargeWarnings.contains("p7.png"), qPrintable(LargeWarnings));
	QVERIFY2(LargeWarnings.contains("damaged.png") && !LargeWarnings.contains("text.txt"), qPrintable(LargeWarnings));

	const QString ManyWarnings = GetWarnings(ManyFile);
	QVERIFY2(ManyWarnings.contains("(20)") && ManyWarnings.contains(QString("more than %1 pictures").arg(lcImageLimits::MaxProjectPictures)), qPrintable(ManyWarnings));
	QCOMPARE(lcGetActiveProject()->GetEmbeddedData().size(), static_cast<size_t>(lcImageLimits::MaxProjectPictures) + 22);
}

// Every part has the pictures of its project while it's loaded. They were copied for each of them, which needed more than 5 GB for this file.
void lcDecorateTests::EmbeddedPicturesShared()
{
	const QByteArray Picture = lcSavePicture(lcMakePicture(2, 2), "PNG");
	QByteArray LDraw = "0 FILE main.ldr\n", Parts;

	for (int PartIndex = 0; PartIndex < 10000; PartIndex++)
	{
		const QByteArray Name = QByteArray::number(PartIndex);

		LDraw += "1 4 0 0 0 1 0 0 0 1 0 0 0 1 p" + Name + ".dat\n";
		Parts += "0 FILE p" + Name + ".dat\n0 Part\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n" + lcMakeData("t" + Name + ".png", Picture);
	}

	QElapsedTimer Timer;
	Timer.start();

	lcMcpTestWindow Window;
	QVERIFY(Window.Load(LDraw + Parts));
	lcGetActiveProject()->GetModels()[0]->WaitForAssets();
	QCOMPARE(lcGetActiveProject()->GetEmbeddedData().size(), size_t(10000));

#ifdef Q_OS_LINUX
	QFile Status("/proc/self/status");
	QVERIFY(Status.open(QIODevice::ReadOnly));
	const QRegularExpressionMatch Match = QRegularExpression("VmHWM:\\s*(\\d+) kB").match(QString::fromLatin1(Status.readAll()));
	QVERIFY2(Match.hasMatch() && Match.captured(1).toLongLong() < 3 * 1024 * 1024, qPrintable(Match.captured(1)));
#endif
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
				lcGetActiveProject()->GetModels()[0]->WaitForAssets();
		}

		qInstallMessageHandler(Handler);

		return Messages.join('\n');
	};

	QVERIFY(GetWarnings("text").contains("The picture is not a PNG or JPEG file."));
	QVERIFY(GetWarnings(lcSetPngSize(lcSavePicture(lcMakePicture(4, 4), "PNG"), 16000, 16000)).contains("16000 x 16000 pixels"));
}

// Models only get pictures from the folder of the project and its folders for textures, and their own pictures come first.
void lcDecorateTests::TextureFolders()
{
	QTemporaryDir Folder;
	const QDir Directory(Folder.path());
	QVERIFY(Directory.mkpath("project/textures") && Directory.mkpath("project/parts/textures") && Directory.mkpath("project/sub") && Directory.mkpath("secret"));

	const auto Save = [&Directory](const QString& Name, QRgb Color)
	{
		QImage Image(4, 4, QImage::Format_ARGB32);
		Image.fill(Color);

		return Image.save(Directory.filePath(Name), "PNG");
	};

	QVERIFY(Save("secret/top.png", qRgb(1, 0, 0)) && Save("project/sub/below.png", qRgb(2, 0, 0)) && Save("project/own.png", qRgb(3, 0, 0)));
	QVERIFY(Save("project/textures/print.png", qRgb(4, 0, 0)) && Save("project/parts/textures/part.png", qRgb(5, 0, 0)));
	QVERIFY(Save("project/textures/both.png", qRgb(6, 0, 0)) && Save("project/textures/embedded.png", qRgb(7, 0, 0)));
	QVERIFY(Save("project/both.png", qRgb(8, 0, 0)));

	QImage Embedded(4, 4, QImage::Format_ARGB32);
	Embedded.fill(qRgb(9, 0, 0));

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n"));

	const std::vector<QString> Folders{ Directory.filePath("project") };
	lcEmbeddedDataLookup Data;
	const std::shared_ptr<lcEmbeddedData> Picture = std::make_shared<lcEmbeddedData>();
	Picture->FileName = "embedded.png";
	Picture->EncodedData = lcSavePicture(Embedded, "PNG").toBase64();
	Data.emplace("EMBEDDED.PNG", Picture);

	const auto GetSource = [&](const QString& Name)
	{
		lcFileSource Source;
		const lcTextureRef Texture = lcGetPiecesLibrary()->AcquireTexture(Name.toLatin1().constData(), Folders, Data, Source);

		return Source.EmbeddedData ? QString("embedded") : Source.FilePath.isEmpty() ? QString() : Directory.relativeFilePath(Source.FilePath);
	};

	QCOMPARE(GetSource("OWN"), QString("project/own.png"));
	QCOMPARE(GetSource("PRINT"), QString("project/textures/print.png"));
	QCOMPARE(GetSource("PART"), QString("project/parts/textures/part.png"));
	QCOMPARE(GetSource("BOTH"), QString("project/textures/both.png"));
	QCOMPARE(GetSource("EMBEDDED"), QString("embedded"));

	// Folders in the one of the project can be a part of the name.
	QCOMPARE(GetSource("SUB/BELOW"), QString("project/sub/below.png"));
	QCOMPARE(GetSource("TEXTURES/PRINT"), QString("project/textures/print.png"));
	QCOMPARE(GetSource("./OWN"), QString("project/own.png"));
	QCOMPARE(GetSource("SUB/../OWN"), QString("project/own.png"));

	for (const QString& Name : { QString("../secret/top"), QString("..\\secret\\top"), QString("../../secret/top"), QString("SUB/../../SECRET/TOP"), QString("../PROJECT/OWN"), QString("SUB\\BELOW"), QString("SUB/.."), Directory.filePath("secret/top"),
			Directory.filePath("project/own"), QString("//localhost/top"), QString("C:/top"), QString("C:TOP"), QString("file:OWN") })
		QVERIFY2(GetSource(Name).isEmpty(), qPrintable(Name));

#ifndef Q_OS_WIN
	QVERIFY(Directory.mkpath("project/aux") && Save("project/aux/device.png", qRgb(1, 0, 0)));
	QCOMPARE(GetSource("AUX/DEVICE"), QString());

	// Links can only be to files in the same folder, because the ones in a project that was copied from somewhere aren't made by the user.
	QVERIFY(QFile::link(Directory.filePath("secret/top.png"), Directory.filePath("project/link.png")));
	QVERIFY(QFile::link(Directory.filePath("secret"), Directory.filePath("project/folder")));
	QVERIFY(QFile::link(Directory.filePath("project/own.png"), Directory.filePath("project/inside.png")));
	QCOMPARE(GetSource("LINK"), QString());
	QCOMPARE(GetSource("FOLDER/TOP"), QString());
	QCOMPARE(GetSource("INSIDE"), QString("project/own.png"));

	// The folder itself can be a link.
	QVERIFY(QFile::link(Directory.filePath("project"), Directory.filePath("other")));
	lcFileSource OtherSource;
	const lcTextureRef OtherTexture = lcGetPiecesLibrary()->AcquireTexture("OWN", { Directory.filePath("other") }, Data, OtherSource);
	QCOMPARE(Directory.relativeFilePath(OtherSource.FilePath), QString("project/own.png"));
#endif

	// The warning tells what is missing.
	QFile File(Directory.filePath("project/model.ldr"));
	const QByteArray Texture = "0 !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 0 1 ", Quad = "\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n";
	const QByteArray LDraw = "0 FILE main.dat\n0 Main\n" + Texture + "..\\secret\\top.png" + Quad + Texture + "own.png" + Quad + Texture + "sub/below.png" + Quad + Texture + "sub/missing.png" + Quad + Texture + "gone.png" + Quad;
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(LDraw) == LDraw.size());
	File.close();

	const lcMcpToolResult Result = Window.Call("open_project", { { "path", File.fileName() } });
	MCP_VERIFY(Result);
	const QJsonArray Warnings = Result.Data.toObject()["warnings"].toArray();
	QCOMPARE(Warnings.size(), 2);
	QVERIFY2(Warnings[0].toString().endsWith("in its folder 'textures': ../SECRET/TOP"), qPrintable(Warnings[0].toString()));
	QVERIFY2(Warnings[1].toString().endsWith(": SUB/MISSING, GONE"), qPrintable(Warnings[1].toString()));
}

// People have one folder with textures for all of their projects, and a link to it in each one.
void lcDecorateTests::TextureFolderLinks()
{
#ifdef Q_OS_WIN
	QSKIP("There are no links.");
#else
	QTemporaryDir Folder;
	const QDir Directory(Folder.path());

	for (const char* Name : { "one", "two/parts", "three", "four", "shared/sub", "secret/textures" })
		QVERIFY(Directory.mkpath(Name));

	QImage Image(4, 4, QImage::Format_ARGB32);
	Image.fill(qRgb(1, 2, 3));

	for (const char* Name : { "shared/print.png", "shared/sub/below.png", "secret/me.png", "secret/textures/me.png", "one/own.png" })
		QVERIFY(Image.save(Directory.filePath(Name), "PNG"));

	QVERIFY(QFile::link(Directory.filePath("shared"), Directory.filePath("one/textures")));
	QVERIFY(QFile::link(Directory.filePath("shared"), Directory.filePath("two/parts/textures")));
	QVERIFY(QFile::link("../secret", Directory.filePath("three/parts")));
	QVERIFY(QFile::link(Directory.filePath("secret"), Directory.filePath("four/other")));

	// These are in the folder of the link, but the pictures aren't.
	QVERIFY(QFile::link(Directory.filePath("secret/me.png"), Directory.filePath("shared/me.png")));
	QVERIFY(QFile::link(Directory.filePath("secret"), Directory.filePath("shared/folder")));

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n"));

	const auto GetSource = [&Directory](const char* Project, const char* Name)
	{
		lcFileSource Source;
		const lcTextureRef Texture = lcGetPiecesLibrary()->AcquireTexture(Name, { Directory.filePath(Project) }, lcEmbeddedDataLookup(), Source);

		return Source.FilePath.isEmpty() ? QString() : Directory.relativeFilePath(Source.FilePath);
	};

	for (const char* Name : { "PRINT", "TEXTURES/PRINT", "textures/print" })
		QCOMPARE(GetSource("one", Name), QString("shared/print.png"));

	QCOMPARE(GetSource("one", "SUB/BELOW"), QString("shared/sub/below.png"));
	QCOMPARE(GetSource("one", "TEXTURES/../OWN"), QString("one/own.png"));
	QCOMPARE(GetSource("two", "PRINT"), QString("shared/print.png"));

	for (const char* Name : { "ME", "FOLDER/ME", "TEXTURES/ME", "TEXTURES/FOLDER/ME", "../secret/me", "TEXTURES/../../SECRET/ME" })
		QVERIFY2(GetSource("one", Name).isEmpty(), Name);

	// Another folder that is a link doesn't become one for textures by its name.
	for (const char* Name : { "ME", "TEXTURES/ME", "PARTS/ME", "PARTS/TEXTURES/ME" })
		QVERIFY2(GetSource("three", Name).isEmpty(), Name);

	for (const char* Name : { "ME", "OTHER/ME", "OTHER/TEXTURES/ME" })
		QVERIFY2(GetSource("four", Name).isEmpty(), Name);
#endif
}

// Names that LeoCAD can't use have a warning like all other pictures that aren't shown.
void lcDecorateTests::TextureLongNames()
{
	const QByteArray Texture = "0 !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 0 1 ", Quad = "\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n";
	const QByteArray Path = "sub/" + QByteArray("deep/../").repeated(400) + "x.png", Name = QByteArray(300, 'n') + ".png", Quoted = '"' + QByteArray(251, 'q') + ".png\"", Longest = QByteArray(250, 'm') + ".png";

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n"));

	QFile File(Window.FilePath("long.ldr"));
	const QByteArray LDraw = "0 FILE main.dat\n0 Main\n" + Texture + Path + Quad + Texture + Name + Quad + Texture + Name + Quad + Texture + Quoted + Quad + Texture + Longest + Quad;
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(LDraw) == LDraw.size());
	File.close();

	const lcMcpToolResult Result = Window.Call("open_project", { { "path", File.fileName() } });
	MCP_VERIFY(Result);
	const QJsonArray Warnings = Result.Data.toObject()["warnings"].toArray();
	QCOMPARE(Warnings.size(), 2);

	const QString Missing = Warnings[0].toString(), TooLong = Warnings[1].toString();
	QVERIFY2(Missing.contains("not found in the folder") && Missing.count("...") == 2 && Missing.contains("MMM"), qPrintable(Missing));
	QVERIFY2(TooLong.contains("more than 255 characters: sub/deep/..") && TooLong.contains("../x.png, nnn") && TooLong.endsWith("nnn.png"), qPrintable(TooLong));
	QVERIFY2(TooLong.size() < 1000, qPrintable(TooLong));
}

// A picture that is only a link in the folder of the library isn't one of the library.
void lcDecorateTests::TextureLibraryLinks()
{
#ifdef Q_OS_WIN
	QSKIP("There are no links.");
#else
	QTemporaryDir Folder;
	const QDir Directory(Folder.path());
	QVERIFY(Directory.mkpath("library/parts/textures") && Directory.mkpath("library/p") && Directory.mkpath("more/parts/textures"));

	QImage Image(4, 4, QImage::Format_ARGB32);
	Image.fill(qRgb(1, 2, 3));

	QFile Part(Directory.filePath("library/parts/a.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly) && Part.write("0 A\n") == 4);
	Part.close();

	for (const char* Name : { "outside.png", "library/parts/textures/own.png", "more/parts/textures/more.png" })
		QVERIFY(Image.save(Directory.filePath(Name), "PNG"));

	QVERIFY(QFile::link(Directory.filePath("outside.png"), Directory.filePath("library/parts/textures/link.png")));
	QVERIFY(QFile::link(Directory.filePath("library/parts/textures/own.png"), Directory.filePath("library/parts/textures/inside.png")));
	QVERIFY(QFile::link(Directory.filePath("more"), Directory.filePath("library/unofficial"))); // Many have the unofficial parts somewhere else.

	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	QVERIFY(Library.Load(Directory.filePath("library"), false, false));

	const auto GetSource = [&Library, &Directory](const char* Name)
	{
		lcFileSource Source;
		const lcTextureRef Texture = Library.AcquireTexture(Name, {}, lcEmbeddedDataLookup(), Source);

		return Source.FilePath.isEmpty() ? QString() : Directory.relativeFilePath(Source.FilePath);
	};

	QCOMPARE(GetSource("OWN"), QString("library/parts/textures/own.png"));
	QCOMPARE(GetSource("INSIDE"), QString("library/parts/textures/own.png"));
	QCOMPARE(GetSource("MORE"), QString("more/parts/textures/more.png"));
	QCOMPARE(GetSource("LINK"), QString());
#endif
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

// Triangles of the mesh of a part without the ones of its picture, as text that doesn't depend on their order.
static QStringList lcGetMeshTriangles(const lcPieceData* PieceData)
{
	const lcMesh* const Mesh = PieceData->GetMesh();
	QStringList Triangles;

	const auto AddSection = [Mesh, &Triangles](const lcMeshSection& Section, const auto* Vertices, const auto* Indices)
	{
		Indices += Section.DrawOffset / sizeof(*Indices);

		for (int Index = 0; Index + 2 < Section.DrawCount; Index += 3)
		{
			std::array<QString, 3> Points;

			for (int PointIndex = 0; PointIndex < 3; PointIndex++)
			{
				const lcVector3& Position = Vertices[Indices[Index + PointIndex]].Position;

				Points[PointIndex] = QString("%1 %2 %3").arg(qRound(Position.x * 100.0f)).arg(qRound(Position.y * 100.0f)).arg(qRound(Position.z * 100.0f));
			}

			// The order of the points says which side is the outside.
			std::rotate(Points.begin(), std::min_element(Points.begin(), Points.end()), Points.end());
			Triangles += Points[0] + ", " + Points[1] + ", " + Points[2];
		}
	};

	const lcMeshLod& Lod = Mesh->mLods[LC_MESH_LOD_HIGH];

	for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
	{
		const lcMeshSection& Section = Lod.Sections[SectionIndex];

		if (Section.PrimitiveType != LC_MESH_TRIANGLES && Section.PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
			continue;

		if (Section.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES)
		{
			if (Mesh->mIndexType == GL_UNSIGNED_SHORT)
				AddSection(Section, Mesh->GetTexturedVertexData(), static_cast<const GLushort*>(Mesh->mIndexData));
			else
				AddSection(Section, Mesh->GetTexturedVertexData(), static_cast<const GLuint*>(Mesh->mIndexData));
		}
		else if (Mesh->mIndexType == GL_UNSIGNED_SHORT)
			AddSection(Section, Mesh->GetVertexData(), static_cast<const GLushort*>(Mesh->mIndexData));
		else
			AddSection(Section, Mesh->GetVertexData(), static_cast<const GLuint*>(Mesh->mIndexData));
	}

	Triangles.sort();

	return Triangles;
}

// A picture with red, green, blue and white quarters: top left, top right, bottom left and bottom right.
static QImage lcMakeQuarters(int Width, int Height)
{
	QImage Image(Width, Height, QImage::Format_ARGB32);

	for (int y = 0; y < Height; y++)
		for (int x = 0; x < Width; x++)
			Image.setPixelColor(x, y, y < Height / 2 ? (x < Width / 2 ? Qt::red : Qt::green) : (x < Width / 2 ? Qt::blue : Qt::white));

	return Image;
}

static lcResult<lcDecoratedPart> lcDecorate(const char* Part, const QString& Face, const lcDecoration& Decoration)
{
	const lcResult<lcPartDecorator> Decorator = lcPartDecorator::Open(lcGetPiecesLibrary(), lcGetPiecesLibrary()->FindPieceData(Part, nullptr));

	if (!Decorator)
		return lcUnexpected(Decorator.error());

	return Decorator.value().Create(Face, Decoration);
}

// The place of a picture on a face, with the pixels at the middle of its quarters.
void lcDecorateTests::DecoratorPictures()
{
	lcPartFace Face;
	Face.Width = 80.0f;
	Face.Height = 20.0f;

	lcDecoration Decoration;
	Decoration.Image = lcMakeQuarters(100, 100);

	const auto GetColors = [&Face, &Decoration](std::initializer_list<QPointF> Points)
	{
		const lcResult<QImage> Picture = lcPartDecorator::ComposePicture(Face, Decoration);
		QStringList Colors;

		if (!Picture || Picture.value().size() != QSize(1024, 256))
			return QStringList("error");

		for (const QPointF& Point : Points)
		{
			const QColor Color = Picture.value().pixelColor(static_cast<int>(Point.x() * 1024), static_cast<int>(Point.y() * 256));

			Colors += Color.alpha() == 0 ? QString("none") : (Color == Qt::red ? "red" : (Color == Qt::green ? "green" : (Color == Qt::blue ? "blue" : (Color == Qt::white ? "white" : Color.name(QColor::HexArgb)))));
		}

		return Colors;
	};

	// A square is a quarter as wide as the face.
	QCOMPARE(GetColors({ { 0.1, 0.5 }, { 0.42, 0.25 }, { 0.58, 0.25 }, { 0.42, 0.75 }, { 0.58, 0.75 }, { 0.9, 0.5 } }), (QStringList{ "none", "red", "green", "blue", "white", "none" }));

	Decoration.Rotation = 90.0;
	QCOMPARE(GetColors({ { 0.42, 0.25 }, { 0.58, 0.25 }, { 0.42, 0.75 }, { 0.58, 0.75 } }), (QStringList{ "blue", "red", "white", "green" }));

	Decoration.Rotation = 0.0;
	Decoration.Position = QPointF(0.125, 0.5);
	QCOMPARE(GetColors({ { 0.05, 0.25 }, { 0.2, 0.75 }, { 0.3, 0.5 } }), (QStringList{ "red", "white", "none" }));

	Decoration.Position = QPointF(0.5, 0.5);
	Decoration.Scale = 0.5;
	QCOMPARE(GetColors({ { 0.42, 0.25 }, { 0.47, 0.35 }, { 0.53, 0.65 } }), (QStringList{ "none", "red", "white" }));

	Decoration.Scale = 1.0;
	Decoration.Fit = lcDecorationFit::Stretch;
	QCOMPARE(GetColors({ { 0.02, 0.05 }, { 0.98, 0.05 }, { 0.02, 0.95 }, { 0.98, 0.95 } }), (QStringList{ "red", "green", "blue", "white" }));

	Decoration.Image = lcMakeQuarters(200, 100);
	Decoration.Fit = lcDecorationFit::Cover;
	QCOMPARE(GetColors({ { 0.02, 0.05 }, { 0.98, 0.05 }, { 0.02, 0.95 }, { 0.98, 0.95 } }), (QStringList{ "red", "green", "blue", "white" }));

	Decoration.Scale = 0.0;
	QVERIFY(!lcPartDecorator::ComposePicture(Face, Decoration));
	Decoration.Scale = qQNaN();
	QVERIFY(!lcPartDecorator::ComposePicture(Face, Decoration));
	Decoration.Scale = 1.0;
	Decoration.Rotation = qInf();
	QVERIFY(!lcPartDecorator::ComposePicture(Face, Decoration));
	Decoration.Rotation = 0.0;
	Decoration.Position = QPointF(1.5, 0.5);
	QVERIFY(!lcPartDecorator::ComposePicture(Face, Decoration));
	Decoration.Position = QPointF(0.5, 0.5);
	Decoration.Image = QImage();
	QVERIFY(!lcPartDecorator::ComposePicture(Face, Decoration));

	// The colors of transparent pixels don't get into the edges of the print.
	Face.Width = Face.Height = 16.0f;
	Decoration.Image = QImage(64, 64, QImage::Format_ARGB32);
	Decoration.Image.fill(Qt::transparent);

	for (int y = 16; y < 48; y++)
		for (int x = 16; x < 48; x++)
			Decoration.Image.setPixelColor(x, y, Qt::white);

	const lcResult<QImage> Picture = lcPartDecorator::ComposePicture(Face, Decoration);
	QVERIFY(Picture);

	const QRgb Corner = Picture.value().pixel(0, 0);
	QCOMPARE(qAlpha(Corner), 0);
	QVERIFY(qRed(Corner) > 250 && qGreen(Corner) > 250 && qBlue(Corner) > 250);
}

void lcDecorateTests::DecoratorErrors()
{
	lcMcpTestProject Test;
	QVERIFY(Test.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	lcDecoration Decoration;
	Decoration.Image = lcMakeQuarters(64, 64);

	const auto GetError = [&Decoration](const char* Part, const char* Face)
	{
		const lcResult<lcDecoratedPart> Result = lcDecorate(Part, Face, Decoration);

		return Result ? QString() : Result.error();
	};

	QCOMPARE(GetError("3005.dat", "front"), QString());
	QVERIFY(GetError("3005.dat", "top").contains("only: front, "));
	QVERIFY(GetError("3062b.dat", "front").contains("Only parts of the parts library"));
	QVERIFY(GetError("no.dat", "front").contains("Only parts of the parts library"));

	Decoration.Image.fill(Qt::transparent);
	QVERIFY(GetError("3005.dat", "front").contains("transparent"));
}

// Pictures with many details get fewer pixels, others keep the ones that they always had.
void lcDecorateTests::DecoratorPhotos()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 4162.dat\n"));

	std::mt19937 Random(1);
	QImage Noise(1500, 1500, QImage::Format_RGB32);

	for (int y = 0; y < Noise.height(); y++)
		for (int x = 0; x < Noise.width(); x++)
			Noise.setPixel(x, y, 0xff000000 | static_cast<QRgb>(Random()));

	lcDecoration Decoration;
	Decoration.Fit = lcDecorationFit::Stretch;
	Decoration.Image = Noise;

	const lcResult<lcDecoratedPart> Photo = lcDecorate("4162.dat", "top", Decoration);
	QVERIFY(Photo);
	const lcResult<QSize> PhotoSize = lcReadUntrustedImageSize(Photo.value().Picture);
	QVERIFY(PhotoSize);
	QCOMPARE(PhotoSize.value().width(), 512);
	QVERIFY2(Photo.value().Picture.size() < 1024 * 1024, qPrintable(QString::number(Photo.value().Picture.size())));

	Decoration.Image = lcMakeQuarters(1500, 1500);
	const lcResult<lcDecoratedPart> Sign = lcDecorate("4162.dat", "top", Decoration);
	QVERIFY(Sign);
	QCOMPARE(lcReadUntrustedImageSize(Sign.value().Picture).value().width(), 1024);
}

void lcDecorateTests::DecoratorTitles_data()
{
	QTest::addColumn<QString>("Title");
	QTest::addColumn<QString>("Error");

	for (const char* Title : { "Tile 2 x 2 with Stop Sign", "// Sign", "Filed Sign", "Clear Tile with Fish", "Print of a Cat", "Sign !DATA x.png", "Sign 0 FILE a.ldr", "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat", "~Sign", "=Sign" })
		QTest::newRow(Title) << QString(Title) << QString();

	QTest::newRow("other letters") << QString::fromUtf8("Fliese \xc3\xa4\xe4\xb8\xad") << QString();
	QTest::newRow("spaces") << "   " << "empty";
	QTest::newRow("long") << QString(201, 'a') << "200 characters";
	QTest::newRow("control character") << QString("Sign") + QChar(1) << "control characters";
	QTest::newRow("line separator") << QString("Sign") + QChar(0x85) + "0 STEP" << QString();

	for (const char* Title : { "FILE evil.ldr", "File evil.ldr", "NOFILE", " NOFILE ", "STEP", "ROTSTEP 0 90 0", "CLEAR", "PAUSE", "SAVE", "WRITE a", "PRINT a", "BFC CERTIFY CW", "Name: other.dat", "Author: nobody", "!DATA x.png", "!LEOCAD PART BASE 3001.dat",
	                           "!TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1 ../secret/x.png", "!: 4 16 0 0 0 1 0 0 1 1 0 0 1 0", "! a", "\t!DATA x.png", "~Moved to 3001" })
		QTest::newRow(Title) << QString(Title) << "can't start with";
}

// The title is the first line of the part, and must not be a command there.
void lcDecorateTests::DecoratorTitles()
{
	QFETCH(QString, Title);
	QFETCH(QString, Error);

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n"));

	lcDecoration Decoration;
	Decoration.Image = lcMakeQuarters(16, 16);
	Decoration.Title = Title;

	const lcResult<lcDecoratedPart> Part = lcDecorate("3068b.dat", "top", Decoration);

	if (!Error.isNull())
	{
		QVERIFY(!Part);
		QVERIFY2(Part.error().contains(Error), qPrintable(Part.error()));
		return;
	}

	QVERIFY2(Part, qPrintable(Part ? QString() : Part.error()));
	QCOMPARE(Part.value().Title, Title.simplified());

	const lcResult<lcModel*> Model = lcGetActiveProject()->AddDecoratedPart(Part.value(), false);
	QVERIFY2(Model, qPrintable(Model ? QString() : Model.error()));
	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "set" }, { "pieces", Window.GetIds() }, { "part", Part.value().Name } } }));

	const QString FileName = Window.FilePath("saved.mpd");
	QVERIFY(lcGetActiveProject()->Save(FileName));

	Project Reopened;
	QVERIFY(Reopened.Load(FileName));
	QCOMPARE(Reopened.GetModels().size(), size_t(2));
	QCOMPARE(Reopened.GetModels()[1]->GetProperties().mDescription, Part.value().Title);
	QCOMPARE(QString(Reopened.GetModels()[1]->GetBasePart()->mFileName), QString("3068b.dat"));
	QCOMPARE(Reopened.GetEmbeddedData().size(), size_t(1));
}

// A part is only added if it comes back from its text like it was meant, no matter how the text was made.
void lcDecorateTests::DecoratorReadBack()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n"));

	lcDecoration Decoration;
	Decoration.Image = lcMakeQuarters(16, 16);
	Decoration.Title = "Sign";

	const lcResult<lcDecoratedPart> Part = lcDecorate("3068b.dat", "top", Decoration);
	QVERIFY(Part);

	const auto Check = [&Part](const std::function<void(lcDecoratedPart&)>& Change)
	{
		lcDecoratedPart Changed = Part.value();

		Change(Changed);

		return !lcGetActiveProject()->AddDecoratedPart(Changed, false) && lcGetActiveProject()->GetModels().size() == 1 && lcGetActiveProject()->GetEmbeddedData().empty() && !lcGetActiveProject()->IsModified();
	};

	for (const char* Line : { "FILE evil.ldr", "NOFILE", "!DATA x.png", "!LEOCAD PART BASE 3001.dat", "!TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1 ../secret/x.png", "Name: other.dat", "Other" })
		QVERIFY2(Check([Line](lcDecoratedPart& Changed) { Changed.LDraw.replace("0 Sign\r\n", QByteArray("0 ") + Line + "\r\n"); }), Line);

	QVERIFY(Check([](lcDecoratedPart& Changed) { Changed.Name = "a\r\n0 FILE b.dat"; }));
	QVERIFY(Check([](lcDecoratedPart& Changed) { Changed.PictureName = "a.png\r\n0 FILE b.dat"; }));
	QVERIFY(Check([](lcDecoratedPart& Changed) { Changed.PictureName = "other.png"; }));
	QVERIFY(Check([](lcDecoratedPart& Changed) { Changed.Base = "3001.dat"; }));
	QVERIFY(Check([](lcDecoratedPart& Changed) { Changed.LDraw += "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\r\n"; }));
	QVERIFY(lcGetActiveProject()->AddDecoratedPart(Part.value(), false));
}

void lcDecorateTests::DecoratorParts_data()
{
	QTest::addColumn<QByteArray>("Part");

	for (const char* Part : { "3005.dat", "3010.dat", "3039.dat", "3068b.dat", "4162.dat", "85984.dat", "3024.dat", "3245a.dat" })
		QTest::newRow(Part) << QByteArray(Part);
}

// Decorated parts have the same surface as the original ones, with the same outside, and are the same after they are saved.
void lcDecorateTests::DecoratorParts()
{
	QFETCH(QByteArray, Part);

	// The part is drawn without the picture if there is no graphics driver, so this also tests the lines for other programs.
	const bool Native = qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE");
	QVERIFY(!Native || lcContext::InitializeRenderer(true));

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	lcPiecesLibrary* const Library = lcGetPiecesLibrary();
	const lcPieceDataRef Base(Library->FindPieceData(Part.constData(), nullptr));
	QVERIFY(Library->WaitForPieceData(Base));

	const QStringList Triangles = lcGetMeshTriangles(Base.Get());
	const lcResult<lcPartDecorator> Decorator = lcPartDecorator::Open(Library, Base.Get());
	QVERIFY(Decorator);
	QVERIFY(!Triangles.isEmpty() && !Decorator.value().GetFaces().Faces.empty());

	lcDecoration Decoration;
	Decoration.Image = lcMakeQuarters(64, 64);
	QStringList Names;

	for (const lcPartFace& Face : Decorator.value().GetFaces().Faces)
	{
		const lcResult<lcDecoratedPart> Decorated = Decorator.value().Create(Face.Id, Decoration);
		QVERIFY(Decorated);

		const lcResult<lcModel*> Model = lcGetActiveProject()->AddDecoratedPart(Decorated.value(), false);
		QVERIFY2(Model, qPrintable(Model ? QString() : Model.error()));

		// The same part isn't added again.
		QCOMPARE(lcGetActiveProject()->AddDecoratedPart(Decorated.value(), false).value(), Model.value());

		const lcPieceDataRef PieceData(Model.value()->GetPieceData());
		QVERIFY(Library->WaitForPieceData(PieceData));
		QCOMPARE(PieceData->GetBasePart(), Base.Get());
		QCOMPARE(PieceData->GetMesh()->mNumTexturedVertices > 0, Native);
		QCOMPARE(lcGetMeshTriangles(PieceData.Get()), Triangles);
		Names += Model.value()->GetFileName();
	}

	const QString FileName = Window.FilePath("saved.mpd");
	const QString SecondName = Window.FilePath("second.mpd");
	QJsonArray Ops;

	for (const QString& Name : Names)
		Ops += QJsonObject{ { "op", "add" }, { "part", Name }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } };

	MCP_VERIFY(Window.Edit(Ops));
	QVERIFY(lcGetActiveProject()->Save(FileName));

	Project Reopened;
	QVERIFY(Reopened.Load(FileName));
	QCOMPARE(Reopened.GetModels().size(), size_t(Names.size() + 1));

	for (const QString& Name : Names)
	{
		const lcPieceDataRef PieceData(Reopened.FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData())));
		QVERIFY(PieceData);
		QVERIFY(Library->WaitForPieceData(PieceData));
		QCOMPARE(PieceData->GetBasePart(), Base.Get());
		QCOMPARE(lcGetMeshTriangles(PieceData.Get()), Triangles);
	}

	QVERIFY(Reopened.Save(SecondName));

	QFile First(FileName), Second(SecondName);
	QVERIFY(First.open(QIODevice::ReadOnly) && Second.open(QIODevice::ReadOnly));
	QCOMPARE(First.readAll(), Second.readAll());
}

// Replacing a part removes its picture if nothing else uses it.
void lcDecorateTests::DecoratorReplaceParts()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n0 FILE sub.dat\n0 Not decorated\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n"));

	Project* const CurrentProject = lcGetActiveProject();
	lcDecoration Decoration;
	Decoration.Name = "sign.dat";
	Decoration.Image = lcMakeQuarters(64, 64);

	const lcResult<lcDecoratedPart> First = lcDecorate("3068b.dat", "top", Decoration);
	QVERIFY(First);
	Decoration.Rotation = 90.0;
	const lcResult<lcDecoratedPart> Second = lcDecorate("3068b.dat", "top", Decoration);
	QVERIFY(Second);
	QVERIFY(First.value().PictureName != Second.value().PictureName);
	QCOMPARE(First.value().Name, QString("sign.dat"));

	const lcResult<lcModel*> Model = CurrentProject->AddDecoratedPart(First.value(), false);
	QVERIFY(Model);
	QVERIFY(CurrentProject->FindEmbeddedData(First.value().PictureName));

	QVERIFY(!CurrentProject->AddDecoratedPart(Second.value(), false));
	QVERIFY(!CurrentProject->FindEmbeddedData(Second.value().PictureName));

	const lcResult<lcModel*> Replaced = CurrentProject->AddDecoratedPart(Second.value(), true);
	QVERIFY(Replaced);
	QCOMPARE(Replaced.value(), Model.value());
	QVERIFY(!CurrentProject->FindEmbeddedData(First.value().PictureName));
	QVERIFY(CurrentProject->FindEmbeddedData(Second.value().PictureName));

	// Other models can't be replaced.
	Decoration.Name = "sub.dat";
	const lcResult<lcDecoratedPart> Other = lcDecorate("3068b.dat", "top", Decoration);
	QVERIFY(Other);
	const lcResult<lcModel*> Refused = CurrentProject->AddDecoratedPart(Other.value(), true);
	QVERIFY(!Refused);
	QVERIFY(Refused.error().contains("isn't a decorated part"));
	QVERIFY(!CurrentProject->FindEmbeddedData(Other.value().PictureName));
}

static QStringList lcGetSavedFiles(const QString& FileName)
{
	QFile File(FileName);
	QStringList Files;

	if (!lcGetActiveProject()->Save(FileName) || !File.open(QIODevice::ReadOnly))
		return QStringList("not saved");

	for (const QByteArray& Line : File.readAll().split('\n'))
		if (Line.startsWith("0 FILE ") || Line.startsWith("0 !DATA "))
			Files += QString::fromLatin1(Line.trimmed().mid(2));

	return Files;
}

// Parts that aren't placed stay in the project for undo, but they aren't saved. The ones that were in the file are.
void lcDecorateTests::DecoratorUnusedParts()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n0 !DATA own.png\n0 !: AAAA\n"));

	const QStringList Before{ "FILE main.ldr", "FILE sub.ldr", "!DATA own.png" };
	const QString FileName = Window.FilePath("saved.mpd");
	lcDecoration Decoration;

	Decoration.Name = "sign.dat";
	Decoration.Image = lcMakeQuarters(64, 64);

	const lcResult<lcDecoratedPart> Part = lcDecorate("3068b.dat", "top", Decoration);
	QVERIFY(Part);
	QVERIFY(lcGetActiveProject()->AddDecoratedPart(Part.value(), false));
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(3));
	QCOMPARE(lcGetSavedFiles(FileName), Before);

	lcModel* const Model = Window.GetModel();
	const QString DataName = "!DATA " + Part.value().PictureName;
	const QStringList After{ "FILE main.ldr", "FILE sub.ldr", "!DATA own.png", "FILE sign.dat", DataName };

	QVERIFY(Model->DecoratePieces({ Model->GetPieces()[0].get() }, Part.value()));
	QCOMPARE(lcGetSavedFiles(FileName), After);
	Model->UndoAction();
	QCOMPARE(lcGetSavedFiles(FileName), Before);
	Model->RedoAction();
	QCOMPARE(lcGetSavedFiles(FileName), After);

	// A part that uses the picture in its own way also needs it.
	Model->UndoAction();
	MCP_VERIFY(Window.Call("put_model", { { "name", "other.dat" }, { "ldraw", "0 Other\n0 !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 0 1 " + Part.value().PictureName + "\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n" } }));
	QCOMPARE(lcGetSavedFiles(FileName), (QStringList{ "FILE main.ldr", "FILE sub.ldr", "!DATA own.png", "FILE other.dat", DataName }));
	Model->RedoAction();
	QVERIFY(lcGetSavedFiles(FileName).contains("FILE sign.dat"));

	// The part belongs to the file from now on.
	MCP_VERIFY(Window.Call("open_project", { { "path", FileName }, { "discard_changes", true } }));
	const QStringList Opened = lcGetSavedFiles(FileName);
	QVERIFY(Opened.contains("FILE sign.dat") && Opened.contains(DataName));
	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Window.GetIds()[0] } } } }));
	QCOMPARE(lcGetSavedFiles(FileName), Opened);
}

void lcDecorateTests::BasePartLines_data()
{
	QTest::addColumn<QByteArray>("Value");
	QTest::addColumn<QString>("Base");

	QTest::newRow("part") << QByteArray("3005.dat") << "3005.dat";
	QTest::newRow("case") << QByteArray("  3068B.DAT ") << "3068b.dat";
	QTest::newRow("nothing") << QByteArray("") << "";
	QTest::newRow("unknown") << QByteArray("no such part.dat") << "";
	QTest::newRow("itself") << QByteArray("print.dat") << "";
	QTest::newRow("cycle") << QByteArray("other.dat") << "";
	QTest::newRow("path") << QByteArray("../../../../etc/passwd") << "";
	QTest::newRow("absolute path") << QByteArray("/etc/passwd") << "";
	QTest::newRow("windows path") << QByteArray("..\\parts\\3005.dat") << "";
	QTest::newRow("primitive") << QByteArray("stud.dat") << "";
	QTest::newRow("long") << QByteArray(5000, 'a') + ".dat" << "";
	QTest::newRow("not latin-1") << QByteArray("\xe4\xb8\xad.dat") << "";
	QTest::newRow("format") << QByteArray("%s%n%1.dat") << "";
}

// The line for the base part can have anything, and stays in the file as it is.
void lcDecorateTests::BasePartLines()
{
	QFETCH(QByteArray, Value);
	QFETCH(QString, Base);

	const QByteArray Matrix = " 1 0 0 0 1 0 0 0 1 ";
	const QByteArray Line = "0 !LEOCAD PART BASE " + Value + "\r\n";
	const QByteArray Quad = "4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\r\n";
	lcMcpTestWindow Window;

	QVERIFY(Window.Load("0 FILE main.ldr\r\n1 4 0 0 0" + Matrix + "print.dat\r\n1 4 40 0 0" + Matrix + "other.dat\r\n0 FILE print.dat\r\n0 Print\r\n" + Line + Quad +
		"0 FILE other.dat\r\n0 Other\r\n0 !LEOCAD PART BASE print.dat\r\n0 !LEOCAD PART FUTURE a b\r\n" + Quad));

	const lcPieceDataRef PieceData(lcGetActiveProject()->FindPieceData("PRINT.DAT"));
	QVERIFY(PieceData && PieceData->GetInlinePart());
	QCOMPARE(PieceData->GetBasePart() ? QString(PieceData->GetBasePart()->mFileName) : QString(), Base);
	QVERIFY(lcGetPiecesLibrary()->WaitForPieceData(PieceData));

	const QString FileName = Window.FilePath("saved.mpd");
	QVERIFY(lcGetActiveProject()->Save(FileName));

	QFile File(FileName);
	QVERIFY(File.open(QIODevice::ReadOnly));

	const QByteArray Saved = File.readAll();
	QVERIFY(Saved.contains(Line));
	QVERIFY(Saved.contains("0 !LEOCAD PART FUTURE a b\r\n"));

	// It isn't lost if the part is written again.
	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		if (Model->GetPieceData() == PieceData.Get())
			Model->SetDescription("Changed");

	QVERIFY(lcGetActiveProject()->Save(FileName));

	QFile ChangedFile(FileName);
	QVERIFY(ChangedFile.open(QIODevice::ReadOnly));

	const QByteArray Changed = ChangedFile.readAll();
	QVERIFY(Changed.contains("0 Changed\r\n"));
	QCOMPARE(Changed.contains("0 !LEOCAD PART BASE " + Value.trimmed() + "\r\n"), !Value.trimmed().isEmpty());
}

// Decorated parts have the connections of their base.
void lcDecorateTests::BasePartConnections()
{
	const QByteArray Matrix = " 1 0 0 0 1 0 0 0 1 ";
	const QByteArray Quad = "4 16 -20 0 -20 20 0 -20 20 0 20 -20 0 20\n";
	lcTestLibrary Library;

	QVERIFY(Library.Load({ { "parts/plate.dat", "0 Plate\n0 !LDRAW_ORG Part\n0 BFC CERTIFY CCW\n" + Quad } }, { { "parts/plate.dat", "0 Plate\n0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4] [grid=C 2 C 2 20 20]\n" } }));

	QTemporaryDir Directory;
	QFile File(Directory.filePath("model.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE main.ldr\n1 4 0 0 0" + Matrix + "print.dat\n1 4 80 0 0" + Matrix + "plain.dat\n1 4 160 0 0" + Matrix + "plate.dat\n0 FILE print.dat\n0 Print\n0 !LEOCAD PART BASE plate.dat\n" + Quad + "0 FILE plain.dat\n0 Plain\n" + Quad);
	File.close();

	Project Current;
	QVERIFY(Current.Load(File.fileName()));

	const auto GetConnections = [&Library, &Current](const char* Name) -> int
	{
		const lcPieceDataRef PieceData(Library.Library->FindPieceData(Name, &Current));

		return PieceData && Library.Library->WaitForPieceData(PieceData) ? static_cast<int>(PieceData->GetConnections().size()) : -1;
	};

	QCOMPARE(GetConnections("plate.dat"), 4);
	QCOMPARE(GetConnections("print.dat"), 4);
	QCOMPARE(GetConnections("plain.dat"), 0);
}

void lcDecorateTests::McpListPartFaces()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 sub.ldr\n0 FILE sub.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));

	const lcMcpToolResult Result = Window.Call("list_part_faces", { { "part", "3068b.dat" } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QJsonObject Data = Result.Data.toObject();
	QCOMPARE(Data["part"].toString(), QString("3068b.dat"));
	QCOMPARE(Data["has_curved_faces"].toBool(), false);
	QCOMPARE(Data["faces"].toArray().size(), 6);

	const QJsonObject Top = Data["faces"].toArray()[0].toObject();
	QCOMPARE(Top["id"].toString(), QString("top"));
	QCOMPARE(Top["width"].toDouble(), 40.0);
	QCOMPARE(Top["height"].toDouble(), 40.0);
	QCOMPARE(Top["center"].toArray(), (QJsonArray{ 0, 0, 0 }));
	QCOMPARE(Top["normal"].toArray(), (QJsonArray{ 0, -1, 0 }));
	QCOMPARE(Top["up"].toArray(), (QJsonArray{ 0, 0, 1 }));

	MCP_ERROR(Window.Call("list_part_faces", { { "part", "no.dat" } }), "Unknown part");
	MCP_ERROR(Window.Call("list_part_faces", { { "part", "sub.ldr" } }), "not in the parts library");
	MCP_ERROR(Window.Call("list_part_faces", { { "part", "../3005.dat" } }), "Unknown part");
	MCP_ERROR(Window.Call("list_part_faces"), "part");
}

void lcDecorateTests::McpDecoratePart()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n"));

	const QByteArray Png = lcSavePicture(lcMakeQuarters(64, 64), "PNG");
	const QString Base64 = QString::fromLatin1(Png.toBase64());
	const QString Path = Window.FilePath("sign.png");
	QFile File(Path);
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(Png) == Png.size());
	File.close();

	lcMcpToolResult Result = Window.Call("decorate_part", { { "part", "3068b.dat" }, { "face", "top" }, { "image_path", Path }, { "color", "Yellow" } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	const QString Name = Result.Data.toObject()["part"].toString();
	QVERIFY(Name.startsWith("3068b-deco-") && Name.endsWith(".dat"));
	QCOMPARE(Result.Data.toObject()["base_part"].toString(), QString("3068b.dat"));
	QCOMPARE(Result.Data.toObject()["created"].toBool(), true);
	QCOMPARE(Result.Data.toObject()["face"].toObject()["id"].toString(), QString("top"));
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(2));
	QVERIFY(lcGetActiveProject()->IsModified());

	// The same picture from the text gives the same part.
	Result = Window.Call("decorate_part", { { "part", "3068b.dat" }, { "face", "top" }, { "image_base64", Base64 } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["part"].toString(), Name);
	QCOMPARE(Result.Data.toObject()["created"].toBool(), false);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(2));

	// Placing it is one step that can be undone.
	QJsonObject Op = Window.Call("decorate_part", { { "part", "3068b.dat" }, { "face", "top" }, { "image_path", Path }, { "color", 14 } }).Data.toObject()["op"].toObject();
	QCOMPARE(Op["part"].toString(), Name);
	QCOMPARE(Op["color"].toInt(), 14);
	Op["position"] = QJsonArray{ 0, -8, 0 };
	MCP_VERIFY(Window.Edit({ Op }));
	QCOMPARE(Window.GetPieces().size(), 2);
	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "set" }, { "pieces", QJsonArray{ Window.GetIds()[0] } }, { "part", Name } } }));

	const auto GetParts = [&Window]()
	{
		QStringList Parts;

		for (const QJsonValue Value : Window.Call("get_parts_list").Data.toObject()["parts"].toArray())
			Parts += QString("%1 %2 x%3 %4 %5").arg(Value.toObject()["part"].toString(), QString::number(Value.toObject()["color"].toInt()), QString::number(Value.toObject()["count"].toInt()), Value.toObject()["base_part"].toString(), Value.toObject()["custom"].toBool() ? "custom" : "");

		Parts.sort();

		return Parts;
	};

	QCOMPARE(GetParts(), (QStringList{ Name + " 14 x1 3068b.dat custom", Name + " 4 x1 3068b.dat custom" }));

	const QJsonObject WantedList = Window.Call("get_parts_list", { { "check", true } }).Data.toObject()["wanted_list"].toObject();
	QCOMPARE(WantedList["issues"].toArray()[0].toObject()["base_part"].toString(), QString("3068b.dat"));

	// Another picture for a part with a name.
	const QJsonObject Named{ { "part", "3068b.dat" }, { "face", "top" }, { "image_path", Path }, { "name", "sign.dat" }, { "title", "Tile with Sign" } };
	MCP_VERIFY(Window.Call("decorate_part", Named));
	QJsonObject Turned = Named;
	Turned["rotation"] = 90;
	MCP_ERROR(Window.Call("decorate_part", Turned), "already has a model");
	Turned["replace"] = true;
	Result = Window.Call("decorate_part", Turned);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["created"].toBool(), false);
	QCOMPARE(Result.Data.toObject()["description"].toString(), QString("Tile with Sign"));

	// The text comes back without the picture, and is accepted as it is.
	const QString LDraw = Window.GetLDraw({ { "model", "sign.dat" } });
	QVERIFY(LDraw.contains("0 !LEOCAD PART BASE 3068b.dat\n"));
	QVERIFY(LDraw.contains("0 !TEXMAP START PLANAR"));
	QVERIFY(LDraw.contains("\n0 !: 4 16"));
	QVERIFY(!LDraw.contains("!DATA"));
	MCP_VERIFY(Window.Call("put_model", { { "name", "sign.dat" }, { "ldraw", LDraw }, { "replace", true } }));
	QCOMPARE(Window.GetLDraw({ { "model", "sign.dat" } }), LDraw);
	MCP_VERIFY(Window.Call("put_model", { { "name", "copy.dat" }, { "ldraw", LDraw } }));

	MCP_VERIFY(Window.Call("save_project", { { "path", Window.FilePath("saved.mpd") } }));
	const QString Before = Window.GetLDraw();
	MCP_VERIFY(Window.Call("open_project", { { "path", Window.FilePath("saved.mpd") } }));
	QCOMPARE(Window.GetLDraw(), Before);
	QCOMPARE(GetParts(), (QStringList{ Name + " 14 x1 3068b.dat custom", Name + " 4 x1 3068b.dat custom" }));

	MCP_ERROR(Window.Call("list_part_faces", { { "part", Name } }), "decorate 3068b.dat again");
}

void lcDecorateTests::McpDecoratePartErrors_data()
{
	QTest::addColumn<QJsonObject>("Changes");
	QTest::addColumn<QString>("Error");

	QImage Empty(QSize(16, 16), QImage::Format_ARGB32);
	Empty.fill(Qt::transparent);
	const QString Transparent = QString::fromLatin1(lcSavePicture(Empty, "PNG").toBase64());

	QTest::newRow("part") << QJsonObject{ { "part", "no.dat" } } << "Unknown part";
	QTest::newRow("model") << QJsonObject{ { "part", "main.ldr" } } << "not in the parts library";
	QTest::newRow("face") << QJsonObject{ { "face", "inside" } } << "only: top, ";
	QTest::newRow("no picture") << QJsonObject{ { "image_base64", QJsonValue::Null } } << "either image_path or image_base64";
	QTest::newRow("two pictures") << QJsonObject{ { "image_path", "/a.png" } } << "either image_path or image_base64";
	QTest::newRow("not base64") << QJsonObject{ { "image_base64", "a*b" } } << "valid Base64";
	QTest::newRow("empty") << QJsonObject{ { "image_base64", "" } } << "";
	QTest::newRow("not a picture") << QJsonObject{ { "image_base64", "AAAAAAAAAAAAAAAAAAAA" } } << "PNG";
	QTest::newRow("svg") << QJsonObject{ { "image_base64", QString::fromLatin1(QByteArray("<svg xmlns='http://www.w3.org/2000/svg'><image href='/etc/passwd'/></svg>").toBase64()) } } << "PNG";
	QTest::newRow("large text") << QJsonObject{ { "image_base64", QString::fromLatin1(QByteArray(LC_MCP_MAX_PICTURE_SIZE + 1, 'a').toBase64()) } } << "more than 2 MiB";
	QTest::newRow("transparent") << QJsonObject{ { "image_base64", Transparent } } << "transparent";
	QTest::newRow("relative path") << QJsonObject{ { "image_path", "a.png" } } << "absolute path";
	QTest::newRow("resource") << QJsonObject{ { "image_path", ":/a.png" } } << "absolute path";
	QTest::newRow("missing file") << QJsonObject{ { "image_path", "%/no.png" } } << "does not exist";
	QTest::newRow("other type") << QJsonObject{ { "image_path", "%/secret.txt" } } << "extension";
	QTest::newRow("folder") << QJsonObject{ { "image_path", "%/folder.png" } } << "directory";
	QTest::newRow("wrong contents") << QJsonObject{ { "image_path", "%/text.png" } } << "PNG";
#ifndef Q_OS_WIN
	QTest::newRow("link") << QJsonObject{ { "image_path", "%/link.png" } } << "link";
#endif
	QTest::newRow("position") << QJsonObject{ { "position", QJsonArray{ 0.5 } } } << "position";
	QTest::newRow("far position") << QJsonObject{ { "position", QJsonArray{ 0.5, 2 } } } << "position";
	QTest::newRow("scale") << QJsonObject{ { "scale", 0 } } << "scale";
	QTest::newRow("rotation") << QJsonObject{ { "rotation", 1000 } } << "rotation";
	QTest::newRow("fit") << QJsonObject{ { "fit", "tile" } } << "fit";
	QTest::newRow("color") << QJsonObject{ { "color", "Nothing" } } << "color";
	QTest::newRow("library name") << QJsonObject{ { "name", "3001.dat" } } << "part in the library";
	QTest::newRow("path name") << QJsonObject{ { "name", "../a.dat" } } << "path";
	QTest::newRow("name of a model") << QJsonObject{ { "name", "a.ldr" } } << "must end in .dat";
	QTest::newRow("other model") << QJsonObject{ { "name", "drawn.dat" }, { "replace", true } } << "isn't a decorated part";
	QTest::newRow("name with lines") << QJsonObject{ { "name", "a\nb.dat" } } << "Invalid model name";
	QTest::newRow("name of a primitive") << QJsonObject{ { "name", "stud.dat" } } << "parts library";
	QTest::newRow("long name") << QJsonObject{ { "name", QString(300, 'a') + ".dat" } } << "name";
	QTest::newRow("empty title") << QJsonObject{ { "title", "" } } << "empty";
	QTest::newRow("title of spaces") << QJsonObject{ { "title", "  " } } << "empty";
	QTest::newRow("title that is a file") << QJsonObject{ { "title", "FILE evil.ldr" } } << "'FILE'";
	QTest::newRow("title that is a picture") << QJsonObject{ { "title", "!DATA x.png" } } << "'!'";
	QTest::newRow("title that is a base part") << QJsonObject{ { "title", "!LEOCAD PART BASE 3001.dat" } } << "'!'";
	QTest::newRow("title with lines") << QJsonObject{ { "title", "a\n0 !DATA b" } } << "control characters";
}

void lcDecorateTests::McpDecoratePartErrors()
{
	QFETCH(QJsonObject, Changes);
	QFETCH(QString, Error);

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n0 FILE drawn.dat\n0 Drawn\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n"));

	for (const char* Name : { "secret.txt", "text.png" })
	{
		QFile File(Window.FilePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly) && File.write("secret") == 6);
	}

	QVERIFY(QDir().mkdir(Window.FilePath("folder.png")));
	QFile::link(Window.FilePath("secret.txt"), Window.FilePath("link.png"));

	QJsonObject Arguments{ { "part", "3068b.dat" }, { "face", "top" }, { "image_base64", QString::fromLatin1(lcSavePicture(lcMakeQuarters(16, 16), "PNG").toBase64()) } };

	for (auto Change = Changes.constBegin(); Change != Changes.constEnd(); ++Change)
	{
		if (Change.value().isNull() || Change.key() == "image_path")
			Arguments.remove("image_base64");

		if (!Change.value().isNull())
			Arguments[Change.key()] = Change.value().isString() ? QJsonValue(Change.value().toString().replace("%/", Window.FilePath("") + '/')) : Change.value();
	}

	if (QTest::currentDataTag() == QByteArray("two pictures"))
		Arguments["image_base64"] = "AAAA";

	MCP_ERROR(Window.Call("decorate_part", Arguments), Error);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(2));
	QVERIFY(!lcGetActiveProject()->IsModified());
}

// A part with another text than the one that is made from the arguments isn't reported as the same one.
void lcDecorateTests::McpDecoratePartTexts()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n"));

	QJsonObject Arguments{ { "part", "3068b.dat" }, { "face", "top" }, { "name", "sign.dat" }, { "image_base64", QString::fromLatin1(lcSavePicture(lcMakeQuarters(16, 16), "PNG").toBase64()) } };
	MCP_VERIFY(Window.Call("decorate_part", Arguments));
	MCP_VERIFY(Window.Call("decorate_part", Arguments));

	const QString LDraw = Window.GetLDraw({ { "model", "sign.dat" } });
	QString Changed = LDraw;
	Changed.replace("PART BASE 3068b.dat", "PART BASE 3005.dat");
	QVERIFY(Changed != LDraw);
	MCP_VERIFY(Window.Call("put_model", { { "name", "sign.dat" }, { "ldraw", Changed }, { "replace", true } }));
	MCP_ERROR(Window.Call("decorate_part", Arguments), "already has a model");
	QCOMPARE(Window.GetLDraw({ { "model", "sign.dat" } }), Changed);

	Arguments["replace"] = true;
	MCP_VERIFY(Window.Call("decorate_part", Arguments));
	QCOMPARE(Window.GetLDraw({ { "model", "sign.dat" } }), LDraw);

	// The text says if the part is in use.
	lcMcpToolResult Result = Window.Call("decorate_part", Arguments);
	QVERIFY(Result.Text.contains("isn't in a model yet"));
	QCOMPARE(Result.Data.toObject()["used_by"].toInt(), 0);

	QJsonObject Op{ { "op", "add" }, { "part", "sign.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } };
	MCP_VERIFY(Window.Edit({ Op, Op }));
	Arguments["rotation"] = 90;
	Result = Window.Call("decorate_part", Arguments);
	MCP_VERIFY(Result);
	QVERIFY(!Result.Text.contains("isn't in a model yet"));
	QVERIFY2(Result.Text.contains("Pieces that already use it: 2, in main.ldr."), qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["used_by"].toInt(), 2);
}

static QJsonObject lcGetDecorateArguments(double Rotation, const QString& Name = QString())
{
	const QString Picture = QString::fromLatin1(lcSavePicture(lcMakeQuarters(16, 16), "PNG").toBase64());
	QJsonObject Arguments{ { "part", "3068b.dat" }, { "face", "top" }, { "image_base64", Picture }, { "rotation", Rotation } };

	if (!Name.isEmpty())
		Arguments["name"] = Name;

	return Arguments;
}

// Parts can't be removed while they're loading, which goes on between the calls of a client.
static bool lcWaitForParts()
{
	const auto IsUnused = [](const lcModel* Model) { return Model->GetPieceData()->GetRefCount() == 1; };

	return QTest::qWaitFor([&IsUnused]()
	{
		const std::vector<lcModel*> Models = lcGetActiveProject()->GetUnusedDecoratedParts();

		return std::all_of(Models.begin(), Models.end(), IsUnused);
	});
}

// A part that got another text is still one that can be decorated again, and its picture isn't kept in the file.
void lcDecorateTests::McpDecoratePartUnused()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n"));

	const QString FileName = Window.FilePath("saved.mpd");

	MCP_VERIFY(Window.Call("decorate_part", lcGetDecorateArguments(0, "sign.dat")));
	QVERIFY(Window.Call("list_models").Data.toObject()["models"].toArray()[1].toObject()["not_saved"].toBool());

	lcMcpToolResult Result = Window.Call("save_project", { { "path", FileName } });
	MCP_VERIFY(Result);
	QCOMPARE(Result.Data.toObject()["not_saved"].toArray(), QJsonArray{ "sign.dat" });

	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "add" }, { "part", "sign.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } } }));
	QVERIFY(!Window.Call("list_models").Data.toObject()["models"].toArray()[1].toObject().contains("not_saved"));
	QCOMPARE(lcGetSavedFiles(FileName).size(), 3);

	MCP_VERIFY(Window.Call("put_model", { { "name", "sign.dat" }, { "ldraw", "0 Plain\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n" }, { "replace", true } }));
	QCOMPARE(lcGetSavedFiles(FileName), (QStringList{ "FILE main.ldr", "FILE sign.dat" }));

	QJsonObject Again = lcGetDecorateArguments(90, "sign.dat");
	MCP_ERROR(Window.Call("decorate_part", Again), "already has a model");
	Again["replace"] = true;
	MCP_VERIFY(Window.Call("decorate_part", Again));
	QCOMPARE(lcGetSavedFiles(FileName).size(), 3);
	QVERIFY(Window.GetLDraw({ { "model", "sign.dat" } }).contains("0 !LEOCAD PART BASE 3068b.dat\n"));
}

// Trying many pictures doesn't use up the ones that a project can have.
void lcDecorateTests::McpDecoratePartLimit()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n"));

	QStringList Names, Removed;

	for (int PictureIndex = 0; PictureIndex < 80; PictureIndex++)
	{
		const lcMcpToolResult Result = Window.Call("decorate_part", lcGetDecorateArguments(PictureIndex));
		MCP_VERIFY(Result);
		QVERIFY(lcWaitForParts());
		QVERIFY(Result.Data.toObject()["created"].toBool());
		Names += Result.Data.toObject()["part"].toString();

		for (const QJsonValue Name : Result.Data.toObject()["removed_parts"].toArray())
			Removed += Name.toString();
	}

	QCOMPARE(Removed, Names.mid(0, 16));
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(65));
	QCOMPARE(lcGetActiveProject()->GetEmbeddedData().size(), size_t(64));

	// The ones that were removed can be made again.
	MCP_VERIFY(Window.Call("decorate_part", lcGetDecorateArguments(0)));

	QJsonArray Ops;

	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		if (Model->GetFileName() != "main.ldr")
			Ops += QJsonObject{ { "op", "add" }, { "part", Model->GetFileName() }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } };

	QCOMPARE(Ops.size(), 64);
	MCP_VERIFY(Window.Edit(Ops));
	MCP_ERROR(Window.Call("decorate_part", lcGetDecorateArguments(200)), "more than 64 pictures");
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(65));

	Window.GetModel()->UndoAction();
	MCP_VERIFY(Window.Call("decorate_part", lcGetDecorateArguments(200)));
	Window.GetModel()->RedoAction();
	QCOMPARE(Window.GetPieces().size(), 65);

	for (const std::unique_ptr<lcPiece>& Piece : Window.GetModel()->GetPieces())
		QVERIFY(Piece->mPieceData->IsLibraryPiece() || Piece->mPieceData->IsModel());
}

void lcDecorateTests::McpRemoveDecoratedPart()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n0 FILE drawn.dat\n0 Drawn\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n"));

	const QString FileName = Window.FilePath("saved.mpd");
	const QJsonObject Remove{ { "part", "sign.dat" }, { "remove", true } };

	MCP_ERROR(Window.Call("decorate_part", { { "part", "3068b.dat" } }), "face");
	MCP_ERROR(Window.Call("decorate_part", Remove), "no model named");
	MCP_ERROR(Window.Call("decorate_part", { { "part", "drawn.dat" }, { "remove", true } }), "isn't a decorated part");
	MCP_ERROR(Window.Call("decorate_part", { { "part", "main.ldr" }, { "remove", true } }), "isn't a decorated part");
	MCP_ERROR(Window.Call("decorate_part", { { "part", "sign.dat" }, { "remove", true }, { "face", "top" } }), "face can't be used");

	MCP_VERIFY(Window.Call("decorate_part", lcGetDecorateArguments(0, "sign.dat")));
	QVERIFY(lcWaitForParts());

	QObject Receiver;
	size_t NotifiedModels = 0;
	connect(gApplication->GetProjectNotifier(), &lcProjectNotifier::ModelsChanged, &Receiver, [&NotifiedModels](const Project* CurrentProject) { NotifiedModels = CurrentProject->GetModels().size(); });

	lcMcpToolResult Result = Window.Call("decorate_part", Remove);
	MCP_VERIFY(Result);
	QCOMPARE(NotifiedModels, size_t(2));
	QCOMPARE(Result.Data.toObject()["removed"].toBool(), true);
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(2));
	QVERIFY(lcGetActiveProject()->GetEmbeddedData().empty());
	MCP_ERROR(Window.Edit({ QJsonObject{ { "op", "add" }, { "part", "sign.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } } }), "sign.dat");

	// The name can be used again.
	MCP_VERIFY(Window.Call("decorate_part", lcGetDecorateArguments(0, "sign.dat")));
	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "add" }, { "part", "sign.dat" }, { "color", 4 }, { "position", QJsonArray{ 0, 0, 0 } } } }));
	MCP_ERROR(Window.Call("decorate_part", Remove), "pieces in these models use it: main.ldr");
	QCOMPARE(lcGetSavedFiles(FileName).size(), 4);

	// Also for a part that was in the file. Undo still has it.
	MCP_VERIFY(Window.Call("open_project", { { "path", FileName }, { "discard_changes", true } }));
	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "remove" }, { "pieces", QJsonArray{ Window.GetIds()[1] } } } }));
	QCOMPARE(lcGetSavedFiles(FileName).size(), 4);
	Result = Window.Call("decorate_part", Remove);
	MCP_VERIFY(Result);
	QCOMPARE(lcGetSavedFiles(FileName), (QStringList{ "FILE main.ldr", "FILE drawn.dat" }));
	Window.GetModel()->UndoAction();
	QCOMPARE(lcGetSavedFiles(FileName).size(), 4);
}

// A client can only use pictures that are in the project, so its text can't make LeoCAD open a file.
void lcDecorateTests::McpPutModelTextures()
{
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 FILE main.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3068b.dat\n0 FILE print.dat\n0 Print\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n" + lcMakeData("sign.png", lcSavePicture(lcMakeQuarters(16, 16), "PNG"))));

	QFile File(Window.FilePath("secret.png"));
	QVERIFY(File.open(QIODevice::WriteOnly) && File.write(lcSavePicture(lcMakeQuarters(16, 16), "PNG")) > 0);
	File.close();

	const auto Put = [&Window](const QString& Line) { return Window.Call("put_model", { { "name", "new.dat" }, { "ldraw", "0 New\n" + Line + "\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n" }, { "replace", true } }); };

	MCP_VERIFY(Put("0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1 sign.png\n0 !: 4 16 0 0 0 1 0 0 1 1 0 0 1 0\n0 !TEXMAP FALLBACK\n4 16 0 0 0 1 0 0 1 1 0 0 1 0\n0 !TEXMAP END"));
	MCP_VERIFY(Put("0 !TEXMAP NEXT CYLINDRICAL 0 0 0 1 0 0 0 0 1 90 SIGN.PNG"));
	MCP_VERIFY(Put("0 !TEXMAP NEXT SPHERICAL 0 0 0 1 0 0 0 0 1 90 90 sign.png"));

	for (const QString& Name : { QString("secret.png"), Window.FilePath("secret.png"), QString("../secret.png"), QString("sign"), QString("\"sign.png\""), QString("sign.png GLOSSMAP secret.png"), QString::fromUtf8("sign.png\xc2\xa0") })
		MCP_ERROR(Put("0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1 " + Name), "Line 2");

	for (const char* Line : { "0 !TEXMAP", "0 !TEXMAP START", "0 !TEXMAP START sign.png", "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 sign.png", "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 nan sign.png", "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 0 1e30 sign.png",
	                          "0 !TEXMAP START CUBE 0 0 0 1 0 0 0 0 1 sign.png", "0 !TEXMAPX END", "0 !TEXMAP END 1", "0 !DATA sign.png" })
		MCP_ERROR(Put(Line), "Line 2");
}

// The print is the right way up and not mirrored on all sides.
void lcDecorateTests::McpDecoratedPartSnapshots_data()
{
	QTest::addColumn<QByteArray>("Part");
	QTest::addColumn<QByteArray>("Face");
	QTest::addColumn<QByteArray>("Viewpoint");

	QTest::newRow("tile") << QByteArray("3068b.dat") << QByteArray("top") << QByteArray("top");
	QTest::newRow("tile bottom") << QByteArray("3068b.dat") << QByteArray("bottom") << QByteArray("bottom");

	for (const char* Face : { "front", "back", "left", "right" })
		QTest::newRow(Face) << QByteArray("3005.dat") << QByteArray(Face) << QByteArray(Face);

	QTest::newRow("slope") << QByteArray("3039.dat") << QByteArray("front") << QByteArray("front");
}

void lcDecorateTests::McpDecoratedPartSnapshots()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test snapshots.");

	QFETCH(QByteArray, Part);
	QFETCH(QByteArray, Face);
	QFETCH(QByteArray, Viewpoint);

	QVERIFY(lcContext::InitializeRenderer(true));

	lcMcpTestWindow Window;
	QVERIFY(Window.Load("0 Empty\n"));

	const lcMcpToolResult Result = Window.Call("decorate_part", { { "part", QString(Part) }, { "face", QString(Face) }, { "image_base64", QString::fromLatin1(lcSavePicture(lcMakeQuarters(64, 64), "PNG").toBase64()) }, { "fit", "stretch" } });
	QVERIFY2(Result.Ok, qPrintable(Result.Text));

	// Black, so that all other colors are from the picture.
	MCP_VERIFY(Window.Edit({ QJsonObject{ { "op", "add" }, { "part", Result.Data.toObject()["part"].toString() }, { "color", 0 }, { "position", QJsonArray{ 0, 0, 0 } } } }));

	const lcMcpToolResult Snapshot = Window.Call("get_snapshot", { { "viewpoint", QString(Viewpoint) }, { "width", 400 }, { "height", 400 } });
	QVERIFY2(Snapshot.Ok, qPrintable(Snapshot.Text));

	const QImage Image = QImage::fromData(Snapshot.Images.at(0).Bytes);
	std::map<QString, std::pair<QPointF, int>> Colors;

	for (int y = 0; y < Image.height(); y++)
	{
		for (int x = 0; x < Image.width(); x++)
		{
			const QColor Color = Image.pixelColor(x, y);
			const int Limit = 60 + qMin(Color.red(), qMin(Color.green(), Color.blue()));
			const int Count = (Color.red() > Limit) + (Color.green() > Limit) + (Color.blue() > Limit);
			const QString Name = Count == 1 ? (Color.red() > Limit ? "red" : (Color.green() > Limit ? "green" : "blue")) : (Color.lightness() > 120 && Color.saturation() < 30 ? "white" : "");

			Colors[Name].first += QPointF(x, y);
			Colors[Name].second++;
		}
	}

	for (const char* Name : { "red", "green", "blue", "white" })
	{
		QVERIFY2(Colors[Name].second > 200, Name);
		Colors[Name].first /= Colors[Name].second;
	}

	const QPointF Red = Colors["red"].first, Green = Colors["green"].first, Blue = Colors["blue"].first, White = Colors["white"].first;

	QVERIFY(Red.x() < Green.x() - 20 && Blue.x() < White.x() - 20);
	QVERIFY(Red.y() < Blue.y() - 20 && Green.y() < White.y() - 20);
}

void lcDecorateTests::DecorateDialog()
{
	const bool Native = qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE");
	QVERIFY(!Native || lcContext::InitializeRenderer(true));

	const QByteArray Matrix = " 1 0 0 0 1 0 0 0 1 ";
	lcMcpTestWindow Window;
	QVERIFY(Window.Load("1 4 0 0 0" + Matrix + "3068b.dat\n1 1 40 0 0" + Matrix + "3068b.dat\n1 2 80 0 0" + Matrix + "3005.dat\n"));

	const QString FileName = Window.FilePath("sign.png");
	QVERIFY(lcMakeQuarters(64, 64).save(FileName));
	QVERIFY(QFile::copy(FileName, Window.FilePath("damaged.png")));

	QFile Damaged(Window.FilePath("damaged.png"));
	QVERIFY(Damaged.resize(Damaged.size() / 2));

	lcModel* const Model = Window.GetModel();
	const lcPieceData* const Tile = Model->GetPieces()[0]->mPieceData.Get();
	const lcPieceData* const Brick = Model->GetPieces()[2]->mPieceData.Get();
	const QString Before = Window.GetLDraw();
	lcDecoratedPart Part;

	{
		lcDecorateDialog Dialog(nullptr, { { Tile, lcGetColorIndex(4) }, { Brick, lcGetColorIndex(2) } });
		const QPushButton* const Ok = Dialog.findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok);
		QComboBox* const PartBox = Dialog.findChild<QComboBox*>("part");
		QComboBox* const FaceBox = Dialog.findChild<QComboBox*>("face");

		QCOMPARE(PartBox->count(), 2);
		QCOMPARE(FaceBox->count(), 6);
		QCOMPARE(FaceBox->itemData(0).toString(), QString("top"));
		QVERIFY(!Ok->isEnabled());

		QVERIFY(!Dialog.LoadPicture(Window.FilePath("missing.png")));
		QVERIFY(!Dialog.LoadPicture(Window.FilePath("damaged.png")));

#ifdef Q_OS_UNIX
		// Nothing would ever write into this pipe.
		QVERIFY(!mkfifo(QFile::encodeName(Window.FilePath("pipe.png")).constData(), 0600));
		QVERIFY(!Dialog.LoadPicture(Window.FilePath("pipe.png")));
#endif
		QVERIFY(!Ok->isEnabled());
		QVERIFY(Dialog.LoadPicture(FileName));
		QVERIFY(Ok->isEnabled());

		// The other part has other faces.
		PartBox->setCurrentIndex(1);
		QCOMPARE(Dialog.GetPieceData(), Brick);
		QCOMPARE(FaceBox->itemData(0).toString(), QString("front"));
		QVERIFY(Ok->isEnabled());
		PartBox->setCurrentIndex(0);

		// Changes are shown after a moment, with a message if nothing of the picture is left.
		Dialog.findChild<QDoubleSpinBox*>("rotation")->setValue(90.0);
		Dialog.findChild<QLineEdit*>("title")->setText("Tile with Sign");
		QTRY_VERIFY(Ok->isEnabled());

		Dialog.accept();
		QCOMPARE(Dialog.result(), static_cast<int>(QDialog::Accepted));
		Part = Dialog.GetPart();
	}

	QCOMPARE(Part.Base, QString("3068b.dat"));
	QCOMPARE(Part.Title, QString("Tile with Sign"));

	// The dialog itself doesn't change the project.
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(1));
	QCOMPARE(Window.GetLDraw(), Before);

	// Replacing the pieces is one step that can be undone.
	QVERIFY(Model->DecoratePieces({ Model->GetPieces()[0].get(), Model->GetPieces()[1].get() }, Part));
	QCOMPARE(lcGetActiveProject()->GetModels().size(), size_t(2));
	QCOMPARE(QString(Model->GetPieces()[0]->GetID()), Part.Name);
	QCOMPARE(QString(Model->GetPieces()[1]->GetID()), Part.Name);
	QCOMPARE(QString(Model->GetPieces()[2]->GetID()), QString("3005.dat"));
	QCOMPARE(Model->GetPieces()[1]->GetColorCode(), 1);

	Model->UndoAction();
	QCOMPARE(QString(Model->GetPieces()[0]->GetID()), QString("3068b.dat"));
	QCOMPARE(QString(Model->GetPieces()[1]->GetID()), QString("3068b.dat"));
	Model->RedoAction();
	QCOMPARE(QString(Model->GetPieces()[0]->GetID()), Part.Name);
	QCOMPARE(Model->GetPieces()[0]->mPieceData->GetBasePart(), Tile);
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
	QVERIFY(lcGetActiveProject()->ExportCSV(CsvName));

	QFile CsvFile(CsvName);
	QVERIFY(CsvFile.open(QIODevice::ReadOnly | QIODevice::Text));

	QStringList Lines = QString::fromUtf8(CsvFile.readAll()).split('\n');
	Lines.sort();

	QCOMPARE(Lines, (QStringList{ "", "\"Both (custom part)\",\"Red\",1,both.dat,4", "\"Brick 1 x 1\",\"Blue\",1,3005.dat,1", "\"Brick 1 x 1\",\"Red\",2,3005.dat,4", "\"Tile, with \"\"Sign\"\" (custom part)\",\"Blue\",1,print.dat,1",
		"\"Tile, with \"\"Sign\"\" (custom part)\",\"Green\",1,print.dat,2", "\"Tile, with \"\"Sign\"\" (custom part)\",\"Red\",1,print.dat,4", "\"drawn.ldr (custom part)\",\"Red\",1,drawn.ldr,4", "Part Name,Color,Quantity,Part ID,Color Code" }));

	// The table in the properties of the model has the same names, and a row for the total.
	lcPropertiesDialogOptions Options;
	Options.Properties = lcGetActiveProject()->GetMainModel()->GetProperties();
	Options.BoundingBox = lcBoundingBox{ lcVector3(0.0f, 0.0f, 0.0f), lcVector3(1.0f, 1.0f, 1.0f) };
	lcGetActiveProject()->GetMainModel()->GetPartsList(gDefaultColor, true, false, Options.PartsList);

	lcPropertiesDialog Dialog(nullptr, &Options);
	const QTableWidget* const Table = Dialog.findChild<QTableWidget*>("PartsTable");
	QStringList Rows;

	for (int Row = 0; Row < Table->rowCount(); Row++)
		Rows += Table->item(Row, 0)->text() + ' ' + Table->item(Row, Table->columnCount() - 1)->text();

	Rows.sort();
	QCOMPARE(Rows, (QStringList{ "Both (custom part) 1", "Brick 1 x 1 3", "Tile, with \"Sign\" (custom part) 3", "Total 8", "drawn.ldr (custom part) 1" }));

	// The check for BrickLink counts the same parts, and also says that something is drawn in a submodel.
	const lcBrickLinkReport Report = lcCheckBrickLink(lcGetActiveProject()->GetMainModel());
	QStringList Custom;

	for (const lcBrickLinkIssue& Issue : Report.Issues)
		if (Issue.Type == lcBrickLinkIssueType::CustomPart)
			Custom += QString("%1 %2 x%3").arg(Issue.PieceData->mFileName, QString::number(lcGetColorCode(Issue.ColorIndex)), QString::number(Issue.Count));

	Custom.sort();
	QCOMPARE(Custom, (QStringList{ "both.dat 4 x1", "drawn.ldr 4 x1", "mixed.ldr 4 x1", "print.dat 1 x1", "print.dat 2 x1", "print.dat 4 x1" }));
}

// The names in a file can have any characters. They must not become other columns, formulas or HTML.
void lcDecorateTests::PartsListNames()
{
	const QByteArray Matrix = " 0 0 0 1 0 0 0 1 0 0 0 1 ";
	const QByteArray Quad = "4 16 0 0 0 1 0 0 1 1 0 0 1 0\n";
	QByteArray LDraw = "0 FILE main.ldr\n1 4" + Matrix + "a,b.dat\n1 4" + Matrix + "=c.dat\n1 4" + Matrix + "say \"d\".dat\n1 4" + Matrix + "e.dat\n1 4" + Matrix + "f.dat\n1 4" + Matrix + "g.dat\n";

	for (const char* Part : { "a,b.dat\n0 Comma, and more\n", "=c.dat\n0 Formula\n", "say \"d\".dat\n0 Say \"d\"\n", "e.dat\n0 =HYPERLINK(\"http://localhost\")\n", "f.dat\n0 @SUM(1)\n", "g.dat\n0 <img src=\"x.png\"><b>Bold</b>\n" })
		LDraw += QByteArray("0 FILE ") + Part + Quad;

	lcMcpTestWindow Window;
	QVERIFY(Window.Load(LDraw));

	const QString CsvName = Window.FilePath("parts.csv");
	QVERIFY(lcGetActiveProject()->ExportCSV(CsvName));

	QFile CsvFile(CsvName);
	QVERIFY(CsvFile.open(QIODevice::ReadOnly | QIODevice::Text));

	QStringList Lines = QString::fromUtf8(CsvFile.readAll()).split('\n');
	Lines.sort();

	QCOMPARE(Lines, (QStringList{ "", "\"'=HYPERLINK(\"\"http://localhost\"\") (custom part)\",\"Red\",1,e.dat,4", "\"'@SUM(1) (custom part)\",\"Red\",1,f.dat,4",
		"\"<img src=\"\"x.png\"\"><b>Bold</b> (custom part)\",\"Red\",1,g.dat,4", "\"Comma, and more (custom part)\",\"Red\",1,\"a,b.dat\",4", "\"Formula (custom part)\",\"Red\",1,\"'=c.dat\",4",
		"\"Say \"\"d\"\" (custom part)\",\"Red\",1,\"say \"\"d\"\".dat\",4", "Part Name,Color,Quantity,Part ID,Color Code" }));

	lcPropertiesDialogOptions Options;
	Options.Properties = lcGetActiveProject()->GetMainModel()->GetProperties();
	Options.BoundingBox = lcBoundingBox{ lcVector3(0.0f, 0.0f, 0.0f), lcVector3(1.0f, 1.0f, 1.0f) };
	lcGetActiveProject()->GetMainModel()->GetPartsList(gDefaultColor, true, false, Options.PartsList);

	lcPropertiesDialog Dialog(nullptr, &Options);
	const QTableWidget* const Table = Dialog.findChild<QTableWidget*>("PartsTable");
	QStringList Texts, ToolTips;

	for (int Row = 0; Row < Table->rowCount(); Row++)
	{
		Texts += Table->item(Row, 0)->text();
		ToolTips += Qt::mightBeRichText(Table->item(Row, 0)->toolTip()) ? QTextDocumentFragment::fromHtml(Table->item(Row, 0)->toolTip()).toPlainText() : Table->item(Row, 0)->toolTip();
	}

	QVERIFY(Texts.contains("<img src=\"x.png\"><b>Bold</b> (custom part)"));
	QCOMPARE(ToolTips, Texts);
}
