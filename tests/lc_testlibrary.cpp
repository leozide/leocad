#include "lc_global.h"
#include "lc_testlibrary.h"

static quint32 lcGetTestCrc(const QByteArray& Data, quint32 Crc = 0xffffffff)
{

	for (unsigned char Byte : Data)
	{
		Crc ^= Byte;

		for (int Bit = 0; Bit < 8; Bit++)
			Crc = (Crc >> 1) ^ (0xedb88320u & (0u - (Crc & 1u)));
	}

	return Crc ^ 0xffffffff;
}

// Encrypts data with the traditional method of ZIP archives, with a header that ends with a byte to check the password.
static QByteArray lcEncryptTestData(const QByteArray& Data, const QByteArray& Password, quint8 Check)
{
	quint32 Keys[3] = { 305419896, 591751049, 878082192 };
	QByteArray Encrypted;

	const auto UpdateKeys = [&Keys](char Byte)
	{
		// The checksum function inverts its result, but the encryption doesn't.
		Keys[0] = ~lcGetTestCrc(QByteArray(1, Byte), Keys[0]);
		Keys[1] = (Keys[1] + (Keys[0] & 255)) * 134775813 + 1;
		Keys[2] = ~lcGetTestCrc(QByteArray(1, static_cast<char>(Keys[1] >> 24)), Keys[2]);
	};

	for (const char Byte : Password)
		UpdateKeys(Byte);

	for (const char Byte : QByteArray("random text") + static_cast<char>(Check) + Data)
	{
		const quint16 Key = static_cast<quint16>(Keys[2] | 2);

		Encrypted.append(static_cast<char>(Byte ^ ((quint32(Key) * (Key ^ 1u)) >> 8)));
		UpdateKeys(Byte);
	}

	return Encrypted;
}

QByteArray lcCreateTestArchiveFiles(const std::vector<lcTestArchiveFile>& Files)
{
	QByteArray Zip, Central;
	QDataStream Stream(&Zip, QIODevice::WriteOnly);
	QDataStream CentralStream(&Central, QIODevice::WriteOnly);

	Stream.setByteOrder(QDataStream::LittleEndian);
	CentralStream.setByteOrder(QDataStream::LittleEndian);

	for (const lcTestArchiveFile& File : Files)
	{
		// The size, the header and the checksum of Qt and zlib are not part of the compressed data.
		QByteArray Compressed = File.Deflated ? qCompress(File.Data).mid(6).chopped(4) : File.Data;
		const quint32 Offset = static_cast<quint32>(Zip.size());
		const quint32 Crc = File.Crc.value_or(lcGetTestCrc(File.Data));

		// Programs that write the checksum after the data use the time instead, which is always 0 here.
		if (!File.Password.isEmpty())
			Compressed = lcEncryptTestData(Compressed, File.Password, File.Flags & 8 ? 0 : static_cast<quint8>(Crc >> 24));

		const quint32 CompressedSize = static_cast<quint32>(Compressed.size());
		const quint32 Size = File.Size.value_or(static_cast<quint32>(File.Data.size()));
		const quint16 Method = File.Method.value_or(File.Deflated ? 8 : 0);
		const quint16 NameSize = static_cast<quint16>(File.Name.size());

		Stream << quint32(0x04034b50) << quint16(20) << File.Flags << Method << quint32(0) << Crc << CompressedSize << Size << NameSize << quint16(0);
		Stream.writeRawData(File.Name.constData(), NameSize);
		Stream.writeRawData(Compressed.constData(), Compressed.size());

		CentralStream << quint32(0x02014b50) << quint16(0x0314) << quint16(20) << File.Flags << Method << quint32(0) << Crc << CompressedSize << Size << NameSize
			<< quint16(0) << quint16(0) << quint16(0) << quint16(0) << (quint32(0100644) << 16) << Offset;
		CentralStream.writeRawData(File.Name.constData(), NameSize);
	}

	const quint32 CentralOffset = static_cast<quint32>(Zip.size());

	Stream.writeRawData(Central.constData(), Central.size());
	Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(Files.size()) << quint16(Files.size()) << quint32(Central.size()) << CentralOffset << quint16(0);

	return Zip;
}

QByteArray lcCreateTestArchive(const std::map<QByteArray, QByteArray>& Files)
{
	std::vector<lcTestArchiveFile> ArchiveFiles;

	for (const auto& [Name, Data] : Files)
		ArchiveFiles.push_back(lcTestArchiveFile{ Name, Data });

	return lcCreateTestArchiveFiles(ArchiveFiles);
}

lcTestLibrary::lcTestLibrary()
{
	gApplication->mLibrary = Library.get();
}

lcTestLibrary::~lcTestLibrary()
{
	Library.reset();
	gApplication->mLibrary = PreviousLibrary;
	gCategories = PreviousCategories;
}

bool lcTestLibrary::Load(const std::map<QByteArray, QByteArray>& Files, const std::map<QByteArray, QByteArray>& Connections)
{
	if (!Directory.isValid() || !QDir(Directory.path()).mkpath("parts/s") || !QDir(Directory.path()).mkpath("p"))
		return false;

	std::map<QByteArray, QByteArray> AllFiles = Files;

	if (!Connections.empty())
		AllFiles["shadow.bin"] = lcCreateTestArchive(Connections);

	for (const auto& [Name, Data] : AllFiles)
	{
		QFile File(Directory.filePath(QString::fromLatin1(Name)));

		if (!File.open(QIODevice::WriteOnly) || File.write(Data) != Data.size())
			return false;
	}

	return Library->Load(Directory.path(), false, false);
}
