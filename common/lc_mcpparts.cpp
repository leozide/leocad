#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_category.h"
#include "lc_colors.h"
#include "lc_filter.h"
#include "lc_library.h"
#include "lc_piecedata.h"

lcMcpToolResult lcMcpCommands::SearchParts(const QJsonObject& Arguments)
{
	const lcPiecesLibrary* Library = lcGetPiecesLibrary();

	if (!Library)
		return lcMcpToolResult::Error(QLatin1String("The parts library is not loaded."));

	const QByteArray CategoryName = Arguments.value(QLatin1String("category")).toString().trimmed().toUtf8();
	const lcLibraryCategory* Category = nullptr;

	if (!CategoryName.isEmpty())
	{
		QStringList Names;

		for (const lcLibraryCategory& Existing : gCategories)
		{
			Names.append(Existing.Name);

			if (!Existing.Name.compare(QString::fromUtf8(CategoryName), Qt::CaseInsensitive))
				Category = &Existing;
		}

		if (!Category)
			return lcMcpToolResult::Error(QString::fromLatin1("Unknown category '%1', expected one of: %2.").arg(QString::fromUtf8(CategoryName), Names.join(QLatin1String(", "))));
	}

	struct SearchMatch
	{
		const lcPieceData* PieceData;
		int Rank;
		size_t Length;
	};

	const QString Query = Arguments.value(QLatin1String("query")).toString().simplified();
	const lcFilter Filter(Query.toStdString());
	std::vector<SearchMatch> Matches;

	for (lcPieceData* PieceData : Library->GetParts())
	{
		const QString FileName = QString::fromLatin1(PieceData->mFileName);
		const bool SameFile = !FileName.compare(Query, Qt::CaseInsensitive) || !FileName.compare(Query + QLatin1String(".dat"), Qt::CaseInsensitive);

		// Aliases and helper parts are only useful if they were asked for.
		if (!SameFile && (PieceData->IsAlias() || PieceData->IsSubPiece()))
			continue;

		if (Category && !Library->PieceDataInCategory(PieceData, Category->Keywords.constData()))
			continue;

		if (!SameFile && !Filter.Match(PieceData->m_strDescription) && !Filter.Match(PieceData->mFileName))
			continue;

		// Descriptions are padded with spaces to align their numbers.
		const QString Description = QString::fromLatin1(PieceData->m_strDescription).simplified();
		int Rank = 4;

		if (SameFile)
			Rank = 0;
		else if (!Description.compare(Query, Qt::CaseInsensitive))
			Rank = 1;
		else if (Description.startsWith(Query + QLatin1Char(' '), Qt::CaseInsensitive))
			Rank = 2;
		else if (Description.contains(Query, Qt::CaseInsensitive))
			Rank = 3;

		if (Rank > 1 && PieceData->IsDecorated())
			Rank += 4;

		Matches.push_back(SearchMatch{ PieceData, Rank, static_cast<size_t>(Description.size()) });
	}

	std::sort(Matches.begin(), Matches.end(), [](const SearchMatch& First, const SearchMatch& Second)
	{
		if (First.Rank != Second.Rank)
			return First.Rank < Second.Rank;

		if (First.Length != Second.Length)
			return First.Length < Second.Length;

		if (const int Compare = strcmp(First.PieceData->m_strDescription, Second.PieceData->m_strDescription))
			return Compare < 0;

		return strcmp(First.PieceData->mFileName, Second.PieceData->mFileName) < 0;
	});

	const size_t Limit = Arguments.value(QLatin1String("limit")).toInt(LC_MCP_SEARCH_DEFAULT_LIMIT);
	const size_t Count = std::min(Matches.size(), Limit);
	QString Text = QString::fromLatin1("%1 parts found").arg(Matches.size());
	QJsonArray Parts;

	if (Count < Matches.size())
		Text += QString::fromLatin1(", showing the best %1").arg(Count);

	Text += QLatin1String(".\n");

	for (size_t MatchIndex = 0; MatchIndex < Count; MatchIndex++)
	{
		const lcPieceData* PieceData = Matches[MatchIndex].PieceData;
		const QString FileName = QString::fromLatin1(PieceData->mFileName);
		const QString Description = QString::fromLatin1(PieceData->m_strDescription);

		Text += FileName + QLatin1String(" | ") + Description + QLatin1Char('\n');
		Parts.append(QJsonObject{ { "part", FileName }, { "description", Description } });
	}

	return lcMcpToolResult::Success(Text, QJsonObject{ { "total", static_cast<double>(Matches.size()) }, { "parts", Parts } });
}

lcMcpToolResult lcMcpCommands::GetPart(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("part")).toString().trimmed();
	const lcPieceDataRef PieceData(lcMcpFindPieceData(Name, lcGetActiveProject()));

	if (!PieceData)
		return lcMcpToolResult::Error(QString::fromLatin1("Unknown part '%1', use search_parts to find a part.").arg(Name));

	const bool IsSubmodel = PieceData->IsModel();

	// The size of a submodel is still useful if some of its parts are missing.
	if (!lcGetPiecesLibrary()->EnsurePieceDataAssetsReady(PieceData) && !IsSubmodel)
		return lcMcpToolResult::Error(QString::fromLatin1("Could not load part '%1': %2").arg(Name, lcGetPiecesLibrary()->GetPieceDataLoadError(PieceData.Get())));

	const QString FileName = QString::fromLatin1(PieceData->mFileName);
	const QString Description = QString::fromLatin1(PieceData->m_strDescription);
	QString Text = FileName + QLatin1String(" | ") + Description + QLatin1Char('\n');
	QJsonObject Data{ { "part", FileName }, { "description", Description }, { "submodel", IsSubmodel } };

	lcMcpAddBoundingBox(PieceData->GetBoundingBox(), Text, Data);

	if (!IsSubmodel)
		Text += QLatin1String("The box is relative to the origin of the part and includes any studs on top, which are 4 high.\n");

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpToolResult lcMcpCommands::ListColors(const QJsonObject& Arguments)
{
	const QString Query = lcMcpNormalizeColorName(Arguments.value(QLatin1String("query")).toString());
	QString Text;
	QJsonArray Colors;

	for (const lcColorGroup& Group : gColorGroups)
	{
		for (int ColorIndex : Group.Colors)
		{
			const lcColor& Color = gColorList[ColorIndex];
			const QString Name = QString::fromLatin1(Color.Name);

			if (!Query.isEmpty() && QString::number(Color.Code) != Query && !lcMcpNormalizeColorName(Name).contains(Query))
				continue;

			const QString Value = QColor::fromRgbF(Color.Value[0], Color.Value[1], Color.Value[2]).name().toUpper();

			Text += QString::number(Color.Code) + QLatin1String(" | ") + Name + QLatin1String(" | ") + Value + (Color.Translucent ? QLatin1String(" | translucent\n") : QLatin1String("\n"));
			Colors.append(QJsonObject{ { "code", static_cast<double>(Color.Code) }, { "name", Name }, { "rgb", Value }, { "translucent", Color.Translucent } });
		}
	}

	return lcMcpToolResult::Success(QString::fromLatin1("%1 colors found.\n").arg(Colors.size()) + Text, QJsonObject{ { "colors", Colors } });
}
