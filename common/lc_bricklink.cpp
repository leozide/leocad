#include "lc_global.h"
#include "lc_bricklink.h"
#include "lc_file.h"
#include "lc_library.h"
#include "lc_application.h"
#include "lc_string.h"
#include "lc_piecedata.h"
#include "lc_colors.h"

lcBrickLinkMapping::lcBrickLinkMapping()
{
	QFile File(lcGetPiecesLibrary()->GetLibraryFilePath(QLatin1String("ldraw2bl.txt")));
	QByteArray Data;

	if (File.open(QIODevice::ReadOnly))
		Data = File.readAll();
	else
	{
		QFile DefaultFile(":/resources/ldraw2bl.txt");

		if (DefaultFile.open(QIODevice::ReadOnly))
			Data = DefaultFile.readAll();
	}

	const QJsonObject Root = QJsonDocument::fromJson(Data).object();

	mParts = Root["Parts"].toObject();
	mColors = Root["Colors"].toObject();
}

std::string lcBrickLinkMapping::GetPart(const lcPieceData* PieceData) const
{
	char FileName[LC_PIECE_NAME_LEN];
	lcstrcpy(FileName, PieceData->mFileName);
	char* Ext = strchr(FileName, '.');
	if (Ext)
		*Ext = 0;

	const QJsonObject::const_iterator PartIt = mParts.find(FileName);

	return (PartIt != mParts.end()) ? PartIt.value().toString().toStdString() : std::string(FileName);
}

int lcBrickLinkMapping::GetColor(int ColorIndex) const
{
	const QJsonObject::const_iterator ColorIt = mColors.find(QString::number(static_cast<int>(gColorList[ColorIndex].Code)));

	return (ColorIt != mColors.end()) ? ColorIt.value().toString().toInt() : 0;
}

std::vector<lcBrickLinkItem> lcGetBrickLinkItems(const lcPartsList& PartsList, const lcBrickLinkMapping& Mapping)
{
	std::map<std::string, lcBrickLinkItem> Inventory;

	for (const auto& [PieceData, Colors] : PartsList)
	{
		const std::string Id = Mapping.GetPart(PieceData);

		for (const auto& [ColorIndex, Count] : Colors)
		{
			const int Color = Mapping.GetColor(ColorIndex);

			Inventory.emplace(Id + "-" + std::to_string(Color), lcBrickLinkItem{ Id, Color, 0 }).first->second.Count += Count;
		}
	}

	std::vector<lcBrickLinkItem> Items;
	Items.reserve(Inventory.size());

	for (auto& [Key, Item] : Inventory)
		Items.push_back(std::move(Item));

	return Items;
}

QByteArray lcMakeBrickLinkXml(const std::vector<lcBrickLinkItem>& Items)
{
	QByteArray Xml = "<INVENTORY>\n";

	for (const lcBrickLinkItem& Item : Items)
	{
		Xml += "  <ITEM>\n";
		Xml += "    <ITEMTYPE>P</ITEMTYPE>\n";
		Xml += "    <ITEMID>" + QByteArray::fromStdString(Item.Id) + "</ITEMID>\n";
		Xml += "    <MINQTY>" + QByteArray::number(Item.Count) + "</MINQTY>\n";

		if (Item.Color)
			Xml += "    <COLOR>" + QByteArray::number(Item.Color) + "</COLOR>\n";

		Xml += "  </ITEM>\n";
	}

	return Xml + "</INVENTORY>\n";
}

lcResult<void> lcExportBrickLink(const QString& FileName, const lcPartsList& PartsList)
{
	lcDiskFile BrickLinkFile(FileName);

	if (!BrickLinkFile.Open(QIODevice::WriteOnly))
		return lcUnexpected(QObject::tr("Could not open file '%1' for writing.").arg(FileName));

	const QByteArray Xml = lcMakeBrickLinkXml(lcGetBrickLinkItems(PartsList, lcBrickLinkMapping()));

	BrickLinkFile.WriteBuffer(Xml.constData(), Xml.size());

	return lcResult<void>();
}
