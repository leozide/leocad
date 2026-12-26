#include "lc_global.h"
#include "lc_bricklink.h"
#include "lc_library.h"
#include "lc_application.h"
#include "lc_piecedata.h"
#include "lc_colors.h"

lcBrickLinkMapping::lcBrickLinkMapping()
	: mUserTable(LoadTable(lcGetPiecesLibrary()->GetLibraryFilePath(QLatin1String("ldraw2bl.txt")))), mTable(LoadTable(QLatin1String(":/resources/ldraw2bl.txt")))
{
}

lcBrickLinkMapping::Table lcBrickLinkMapping::LoadTable(const QString& FileName)
{
	QFile File(FileName);

	if (!File.open(QIODevice::ReadOnly))
		return Table();

	const QJsonObject Root = QJsonDocument::fromJson(File.readAll()).object();

	return Table{ Root["Parts"].toObject(), Root["Colors"].toObject() };
}

static QString lcGetPartNumber(const lcPieceData* PieceData)
{
	const QString FileName = QString::fromLatin1(PieceData->mFileName);

	return FileName.left(FileName.lastIndexOf(QLatin1Char('.')));
}

// Returns the part that has the shape of a part that was moved, or null.
static const lcPieceData* lcGetMovedPart(const lcPieceData* PieceData)
{
	static const QRegularExpression Moved(QLatin1String("^~Moved to (\\S+)$"), QRegularExpression::CaseInsensitiveOption);
	const QRegularExpressionMatch Match = Moved.match(QString::fromLatin1(PieceData->m_strDescription).simplified());

	if (!PieceData->IsLibraryPiece() || !Match.hasMatch())
		return nullptr;

	return lcGetPiecesLibrary()->FindPieceData((Match.captured(1) + QLatin1String(".dat")).toLatin1().constData(), nullptr);
}

QString lcBrickLinkMapping::FindPart(const lcPieceData* PieceData) const
{
	const QString Number = lcGetPartNumber(PieceData);
	const QString UserId = mUserTable.Parts.value(Number).toString();

	if (!UserId.isEmpty())
		return UserId;

	const QStringList& Ids = lcGetPiecesLibrary()->GetPartKeywords(PieceData).BrickLink;

	return !Ids.isEmpty() ? Ids.front() : mTable.Parts.value(Number).toString();
}

lcBrickLinkPart lcBrickLinkMapping::GetPart(const lcPieceData* PieceData) const
{
	const lcPieceData* Part = PieceData;

	// The new part can also be moved.
	for (int Count = 0; Part && Count < 5; Count++)
	{
		const QString Id = FindPart(Part);

		if (!Id.isEmpty())
			return lcBrickLinkPart{ Id, true };

		Part = lcGetMovedPart(Part);
	}

	return lcBrickLinkPart{ lcGetPartNumber(PieceData), false };
}

std::optional<int> lcBrickLinkMapping::GetColor(int ColorIndex) const
{
	const QString Code = QString::number(gColorList[ColorIndex].Code);

	for (const Table* ColorTable : { &mUserTable, &mTable })
	{
		const QJsonObject::const_iterator ColorIt = ColorTable->Colors.find(Code);

		if (ColorIt == ColorTable->Colors.end())
			continue;

		// The table also has negative numbers, for colors that are not at BrickLink.
		const int Color = ColorIt.value().toString().toInt();

		return Color > 0 ? std::optional<int>(Color) : std::nullopt;
	}

	return std::nullopt;
}

// Single stickers have the number of the sheet that they are on.
static bool lcIsStickerSheet(const QString& Id)
{
	static const QRegularExpression Sheet(QLatin1String("stk[0-9]+"));

	return Sheet.match(Id).hasMatch();
}

std::vector<lcBrickLinkItem> lcGetBrickLinkItems(const lcPartsList& PartsList, const lcBrickLinkMapping& Mapping)
{
	std::map<std::pair<QString, int>, lcBrickLinkItem> Inventory;

	for (const auto& [PieceData, Colors] : PartsList)
	{
		const QString Id = Mapping.GetPart(PieceData).Id;
		const bool StickerSheet = lcIsStickerSheet(Id);
		int StickerCount = 0;

		for (const auto& [ColorIndex, Count] : Colors)
		{
			// The color of a sticker isn't the one of the sheet.
			const std::optional<int> Color = StickerSheet ? std::nullopt : Mapping.GetColor(ColorIndex);
			lcBrickLinkItem& Item = Inventory.emplace(std::make_pair(Id, Color.value_or(0)), lcBrickLinkItem{ Id, Color, 0 }).first->second;

			// One sheet has all of the different stickers.
			if (StickerSheet)
			{
				StickerCount += Count;
				Item.Count = std::max(Item.Count, StickerCount);
			}
			else
				Item.Count += Count;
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
		Xml += "    <ITEMID>" + Item.Id.toHtmlEscaped().toUtf8() + "</ITEMID>\n";
		Xml += "    <MINQTY>" + QByteArray::number(Item.Count) + "</MINQTY>\n";

		if (Item.Color)
			Xml += "    <COLOR>" + QByteArray::number(Item.Color.value()) + "</COLOR>\n";

		Xml += "  </ITEM>\n";
	}

	return Xml + "</INVENTORY>\n";
}

lcResult<void> lcExportBrickLink(const QString& FileName, const lcPartsList& PartsList)
{
	const QByteArray Xml = lcMakeBrickLinkXml(lcGetBrickLinkItems(PartsList, lcBrickLinkMapping()));
	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly) || File.write(Xml) != Xml.size() || !File.commit())
		return lcUnexpected(QObject::tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

	return lcResult<void>();
}
