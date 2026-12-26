#include "lc_global.h"
#include "lc_bricklink.h"
#include "lc_library.h"
#include "lc_application.h"
#include "lc_piecedata.h"
#include "lc_colors.h"
#include "lc_model.h"
#include "piece.h"
#include "project.h"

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

		Part = lcGetPiecesLibrary()->FindMovedPart(Part);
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

bool lcIsStickerSheet(const QString& Id)
{
	static const QRegularExpression Sheet(QLatin1String("stk[0-9]+"));

	return Sheet.match(Id).hasMatch();
}

namespace
{

// BrickLink has numbers for the hips with both legs, but not for a single printed leg. The library has a left and a right one, with the same number in their keywords.
class lcBrickLinkLegs
{
public:
	// Must be called for all parts before the other functions.
	void Add(const lcPieceData* PieceData, const lcBrickLinkPart& Part, int Color, int Count)
	{
		if (const std::optional<Side> LegSide = GetSide(PieceData, Part))
			mCounts[{ Part.Id, Color }][*LegSide] += Count;
	}

	// Returns how many legs of a part are the second one of a pair, which is already counted.
	int TakePaired(const lcPieceData* PieceData, const lcBrickLinkPart& Part, int Color, int Count)
	{
		const std::optional<Side> LegSide = GetSide(PieceData, Part);

		return LegSide == Left ? Take(mPaired, { Part.Id, Color }, Count, [](const Counts& Legs) { return std::min(Legs[Left], Legs[Right]); }) : 0;
	}

	// Returns how many legs of a part have no other one.
	int TakeSingle(const lcPieceData* PieceData, const lcBrickLinkPart& Part, int Color, int Count)
	{
		const std::optional<Side> LegSide = GetSide(PieceData, Part);

		if (!LegSide)
			return 0;

		const Side OtherSide = *LegSide == Left ? Right : Left;

		return Take(mSingle, { Part.Id, Color }, Count, [LegSide, OtherSide](const Counts& Legs) { return std::max(Legs[*LegSide] - Legs[OtherSide], 0); });
	}

protected:
	enum Side { Left, Right };
	using Key = std::pair<QString, int>;
	using Counts = std::array<int, 2>;

	static std::optional<Side> GetSide(const lcPieceData* PieceData, const lcBrickLinkPart& Part)
	{
		static const QRegularExpression Leg(QLatin1String("^[~=_]?Minifig Leg (Medium )?(Left|Right)\\b"));

		if (!Part.Id.startsWith(QLatin1String("970c")))
			return std::nullopt;

		const QRegularExpressionMatch Match = Leg.match(QString::fromLatin1(PieceData->m_strDescription));

		if (!Match.hasMatch())
			return std::nullopt;

		return Match.captured(2) == QLatin1String("Left") ? Left : Right;
	}

	// Several parts can be the same leg, so the ones that are taken are not there for the next part.
	template<typename FunctionType>
	int Take(std::map<Key, int>& Taken, const Key& LegKey, int Count, FunctionType GetTotal) const
	{
		int& TakenCount = Taken[LegKey];
		const int Result = std::max(std::min(Count, GetTotal(mCounts.at(LegKey)) - TakenCount), 0);

		TakenCount += Result;

		return Result;
	}

	std::map<Key, Counts> mCounts;
	std::map<Key, int> mPaired;
	std::map<Key, int> mSingle;
};

}

std::vector<lcBrickLinkItem> lcGetBrickLinkItems(const lcPartsList& PartsList, const lcBrickLinkMapping& Mapping)
{
	std::map<std::pair<QString, int>, lcBrickLinkItem> Inventory;
	lcBrickLinkLegs Legs;

	for (const auto& [PieceData, Colors] : PartsList)
		for (const auto& [ColorIndex, Count] : Colors)
			Legs.Add(PieceData, Mapping.GetPart(PieceData), Mapping.GetColor(ColorIndex).value_or(0), Count);

	for (const auto& [PieceData, Colors] : PartsList)
	{
		const lcBrickLinkPart Part = Mapping.GetPart(PieceData);
		const bool StickerSheet = lcIsStickerSheet(Part.Id);
		int StickerCount = 0;

		for (const auto& [ColorIndex, Count] : Colors)
		{
			// The color of a sticker isn't the one of the sheet.
			const std::optional<int> Color = StickerSheet ? std::nullopt : Mapping.GetColor(ColorIndex);
			lcBrickLinkItem& Item = Inventory.emplace(std::make_pair(Part.Id, Color.value_or(0)), lcBrickLinkItem{ Part.Id, Color, 0, false }).first->second;

			Item.Confirmed |= Part.Confirmed;

			// One sheet has all of the different stickers.
			if (StickerSheet)
			{
				StickerCount += Count;
				Item.Count = std::max(Item.Count, StickerCount);
			}
			else
				Item.Count += Count - Legs.TakePaired(PieceData, Part, Color.value_or(0), Count);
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

lcResult<void> lcSaveBrickLinkXml(const QString& FileName, const std::vector<lcBrickLinkItem>& Items)
{
	if (Items.empty())
		return lcUnexpected(QObject::tr("Nothing to export."));

	const QByteArray Xml = lcMakeBrickLinkXml(Items);
	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly) || File.write(Xml) != Xml.size() || !File.commit())
		return lcUnexpected(QObject::tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

	return lcResult<void>();
}

lcBrickLinkIssueLevel lcGetBrickLinkIssueLevel(lcBrickLinkIssueType Type)
{
	switch (Type)
	{
	case lcBrickLinkIssueType::MissingPart:
	case lcBrickLinkIssueType::CustomPart:
		return lcBrickLinkIssueLevel::Error;

	case lcBrickLinkIssueType::NoNumber:
	case lcBrickLinkIssueType::HelperPart:
	case lcBrickLinkIssueType::OtherBrand:
	case lcBrickLinkIssueType::NoColor:
	case lcBrickLinkIssueType::ColorUnknown:
		return lcBrickLinkIssueLevel::Warning;

	case lcBrickLinkIssueType::Sticker:
	case lcBrickLinkIssueType::Count:
		break;
	}

	return lcBrickLinkIssueLevel::Info;
}

bool lcBrickLinkReport::HasWarnings() const
{
	return std::any_of(Issues.begin(), Issues.end(), [](const lcBrickLinkIssue& Issue)
	{
		return lcGetBrickLinkIssueLevel(Issue.Type) != lcBrickLinkIssueLevel::Info;
	});
}

namespace
{

// Counts parts like lcModel::GetPartsList(), but also the ones that are drawn in the project, and each submodel only once.
class lcBrickLinkCounter
{
public:
	using lcPartKey = std::pair<const lcPieceData*, int>; // With the index of the color.
	using lcPartCounts = std::map<lcPartKey, int>;

	lcPartCounts GetPieceParts(const lcPiece* Piece, int DefaultColorIndex)
	{
		const int ColorIndex = Piece->GetColorIndex() == gDefaultColor ? DefaultColorIndex : Piece->GetColorIndex();
		const lcModel* const Submodel = GetSubmodel(Piece->mPieceData.Get());

		return Submodel ? GetModelParts(Submodel, ColorIndex) : lcPartCounts{ { lcPartKey(Piece->mPieceData.Get(), ColorIndex), 1 } };
	}

	const lcPartCounts& GetModelParts(const lcModel* Model, int DefaultColorIndex)
	{
		const std::pair<const lcModel*, int> Key(Model, DefaultColorIndex);
		const auto PartsIt = mModelParts.find(Key);

		if (PartsIt != mModelParts.end())
			return PartsIt->second;

		lcPartCounts Parts;

		if (Model->HasDirectGeometry())
			Parts[lcPartKey(Model->GetPieceData(), DefaultColorIndex)] = 1;

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			if (Piece->IsVisibleInSubModel())
				for (const auto& [Part, Count] : GetPieceParts(Piece.get(), DefaultColorIndex))
					Parts[Part] += Count;

		return mModelParts.emplace(Key, std::move(Parts)).first->second;
	}

	// Returns the model of a piece that is made of other pieces.
	static const lcModel* GetSubmodel(const lcPieceData* PieceData)
	{
		const lcModel* Model = nullptr;

		if (PieceData->IsModel())
			Model = PieceData->GetModel();
		else if (PieceData->IsProject() && !PieceData->IsProjectPiece())
			Model = PieceData->GetProject()->GetMainModel();

		return Model && !Model->IsInlinePart() ? Model : nullptr;
	}

protected:
	std::map<std::pair<const lcModel*, int>, lcPartCounts> mModelParts;
};

}

lcBrickLinkReport lcCheckBrickLink(const lcModel* Model, const lcPartColorCheck& ColorCheck)
{
	const lcBrickLinkMapping Mapping;
	lcBrickLinkCounter Counter;
	lcBrickLinkReport Report;
	lcPartsList PartsList;
	std::map<lcBrickLinkCounter::lcPartKey, std::vector<size_t>> PartIssues;
	const lcBrickLinkCounter::lcPartCounts& ModelParts = Counter.GetModelParts(Model, gDefaultColor);
	lcBrickLinkLegs Legs;

	for (const auto& [Key, Count] : ModelParts)
		if (Key.first->IsLibraryPiece())
			Legs.Add(Key.first, Mapping.GetPart(Key.first), Mapping.GetColor(Key.second).value_or(0), Count);

	for (const auto& [Key, Count] : ModelParts)
	{
		const auto& [PieceData, ColorIndex] = Key;
		const auto AddIssue = [&, PieceData = PieceData, ColorIndex = ColorIndex, Count = Count](lcBrickLinkIssueType Type)
		{
			Report.Issues.push_back(lcBrickLinkIssue{ Type, PieceData, ColorIndex, Count, {}, {} });
		};

		if (!PieceData->IsLibraryPiece())
		{
			AddIssue(PieceData->IsModel() || PieceData->IsProject() ? lcBrickLinkIssueType::CustomPart : lcBrickLinkIssueType::MissingPart);
			continue;
		}

		PartsList[PieceData][ColorIndex] = Count;

		const lcBrickLinkPart Part = Mapping.GetPart(PieceData);
		const bool Moved = lcGetPiecesLibrary()->FindMovedPart(PieceData) != nullptr;
		const bool Sticker = !strncmp(PieceData->m_strDescription, "Sticker", 7);
		const char* const Name = PieceData->mFileName;

		if (!Part.Confirmed)
		{
			// The numbers of these are only used by LDraw. The ones of ordinary parts are nearly always the same.
			const bool LDrawNumber = (Name[0] == 'u' || Name[0] == 'U') && Name[1] >= '0' && Name[1] <= '9';

			if (PieceData->m_strDescription[0] == '|')
				AddIssue(lcBrickLinkIssueType::OtherBrand);
			else if (PieceData->IsSubPiece() && !Moved)
				AddIssue(lcBrickLinkIssueType::HelperPart);
			else if (Sticker || PieceData->IsDecorated() || LDrawNumber)
				AddIssue(lcBrickLinkIssueType::NoNumber);
		}

		if (lcIsStickerSheet(Part.Id))
		{
			AddIssue(lcBrickLinkIssueType::Sticker);
			continue;
		}

		if (!Mapping.GetColor(ColorIndex))
			AddIssue(lcBrickLinkIssueType::NoColor);
		else if (ColorCheck && !ColorCheck(PieceData, ColorIndex).value_or(true))
			AddIssue(lcBrickLinkIssueType::ColorUnknown);
	}

	// Sorted by name, so that the same legs are reported each time.
	std::vector<std::pair<lcBrickLinkCounter::lcPartKey, int>> LegParts;

	for (const auto& [Key, Count] : ModelParts)
		if (Key.first->IsLibraryPiece())
			LegParts.emplace_back(Key, Count);

	std::sort(LegParts.begin(), LegParts.end(), [](const auto& First, const auto& Second)
	{
		const int Compare = strcmp(First.first.first->mFileName, Second.first.first->mFileName);

		return Compare ? Compare < 0 : First.first.second < Second.first.second;
	});

	for (const auto& [Key, Count] : LegParts)
		if (const int SingleCount = Legs.TakeSingle(Key.first, Mapping.GetPart(Key.first), Mapping.GetColor(Key.second).value_or(0), Count))
			Report.Issues.push_back(lcBrickLinkIssue{ lcBrickLinkIssueType::HelperPart, Key.first, Key.second, SingleCount, {}, {} });

	std::sort(Report.Issues.begin(), Report.Issues.end(), [](const lcBrickLinkIssue& First, const lcBrickLinkIssue& Second)
	{
		if (First.Type != Second.Type)
			return First.Type < Second.Type;

		if (const int Compare = strcmp(First.PieceData->m_strDescription, Second.PieceData->m_strDescription))
			return Compare < 0;

		if (const int Compare = strcmp(First.PieceData->mFileName, Second.PieceData->mFileName))
			return Compare < 0;

		return gColorList[First.ColorIndex].Code < gColorList[Second.ColorIndex].Code;
	});

	for (size_t Index = 0; Index < Report.Issues.size(); Index++)
		PartIssues[{ Report.Issues[Index].PieceData, Report.Issues[Index].ColorIndex }].push_back(Index);

	if (!PartIssues.empty())
	{
		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			if (!Piece->IsVisibleInSubModel())
				continue;

			const bool Submodel = lcBrickLinkCounter::GetSubmodel(Piece->mPieceData.Get()) != nullptr;

			for (const auto& [Key, Count] : Counter.GetPieceParts(Piece.get(), gDefaultColor))
			{
				const auto IssuesIt = PartIssues.find(Key);

				if (IssuesIt == PartIssues.end())
					continue;

				for (const size_t Index : IssuesIt->second)
					(Submodel ? Report.Issues[Index].Submodels : Report.Issues[Index].Pieces).push_back(Piece->GetId());
			}
		}
	}

	Report.Items = lcGetBrickLinkItems(PartsList, Mapping);
	Report.Unconfirmed = static_cast<int>(std::count_if(Report.Items.begin(), Report.Items.end(), [](const lcBrickLinkItem& Item) { return !Item.Confirmed; }));

	return Report;
}
