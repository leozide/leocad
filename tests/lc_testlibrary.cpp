#include "lc_global.h"
#include "lc_testlibrary.h"

static quint32 lcGetTestCrc(const QByteArray& Data)
{
	quint32 Crc = 0xffffffff;

	for (unsigned char Byte : Data)
	{
		Crc ^= Byte;

		for (int Bit = 0; Bit < 8; Bit++)
			Crc = (Crc >> 1) ^ (0xedb88320u & (0u - (Crc & 1u)));
	}

	return Crc ^ 0xffffffff;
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
		const QByteArray Compressed = File.Deflated ? qCompress(File.Data).mid(6).chopped(4) : File.Data;
		const quint32 Offset = static_cast<quint32>(Zip.size());
		const quint32 Crc = File.Crc.value_or(lcGetTestCrc(File.Data));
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
