#include "lc_global.h"
#include "lc_testlibrary.h"

QByteArray lcCreateTestArchive(const std::map<QByteArray, QByteArray>& Files)
{
	struct Entry
	{
		QByteArray Name;
		QByteArray Data;
		quint32 Crc;
		quint32 Offset;
	};

	QByteArray Zip;
	QDataStream Stream(&Zip, QIODevice::WriteOnly);
	Stream.setByteOrder(QDataStream::LittleEndian);
	std::vector<Entry> Entries;

	for (const auto& [Name, Data] : Files)
	{
		quint32 Crc = 0xffffffff;
		for (unsigned char Byte : Data)
		{
			Crc ^= Byte;
			for (int Bit = 0; Bit < 8; Bit++)
				Crc = (Crc >> 1) ^ (0xedb88320u & (0u - (Crc & 1u)));
		}
		Crc ^= 0xffffffff;

		const quint32 Offset = static_cast<quint32>(Zip.size());
		Stream << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
			<< Crc << quint32(Data.size()) << quint32(Data.size()) << quint16(Name.size()) << quint16(0);
		Stream.writeRawData(Name.constData(), Name.size());
		Stream.writeRawData(Data.constData(), Data.size());
		Entries.push_back({ Name, Data, Crc, Offset });
	}

	const quint32 CentralOffset = static_cast<quint32>(Zip.size());
	for (const Entry& Item : Entries)
	{
		Stream << quint32(0x02014b50) << quint16(0x0314) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
			<< Item.Crc << quint32(Item.Data.size()) << quint32(Item.Data.size()) << quint16(Item.Name.size())
			<< quint16(0) << quint16(0) << quint16(0) << quint16(0) << (quint32(0100644) << 16) << Item.Offset;
		Stream.writeRawData(Item.Name.constData(), Item.Name.size());
	}

	const quint32 CentralSize = static_cast<quint32>(Zip.size()) - CentralOffset;
	Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(Entries.size()) << quint16(Entries.size())
		<< CentralSize << CentralOffset << quint16(0);
	return Zip;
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
