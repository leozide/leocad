#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_bricklink.h"
#include "lc_colors.h"
#include "lc_library.h"
#include "lc_piecedata.h"

static std::pair<QString, QString> lcMcpGetIssueText(lcBrickLinkIssueType Type)
{
	switch (Type)
	{
	case lcBrickLinkIssueType::MissingPart:
		return { QLatin1String("missing_part"), QLatin1String("Not in the list, because the parts library doesn't have this part") };

	case lcBrickLinkIssueType::CustomPart:
		return { QLatin1String("custom_part"), QLatin1String("Not in the list, because this part is drawn in the project") };

	case lcBrickLinkIssueType::NoNumber:
		return { QLatin1String("no_number"), QLatin1String("Probably has another number at BrickLink that LeoCAD doesn't know") };

	case lcBrickLinkIssueType::HelperPart:
		return { QLatin1String("helper_part"), QLatin1String("Only a piece of another part, BrickLink may only have the complete one, or an obsolete part") };

	case lcBrickLinkIssueType::OtherBrand:
		return { QLatin1String("other_brand"), QLatin1String("Not made by LEGO") };

	case lcBrickLinkIssueType::NoColor:
		return { QLatin1String("no_color"), QLatin1String("In the list without a color, because LeoCAD doesn't know its number at BrickLink") };

	case lcBrickLinkIssueType::ColorUnknown:
		return { QLatin1String("color_unknown"), QLatin1String("Not in any known set in this color") };

	case lcBrickLinkIssueType::Sticker:
	case lcBrickLinkIssueType::Count:
		break;
	}

	return { QLatin1String("sticker"), QLatin1String("In the list as the complete sheet of stickers, without a color") };
}

void lcMcpAddWantedList(const lcBrickLinkReport& Report, QString& Text, QJsonObject& Data)
{
	const char* const Levels[] = { "error", "warning", "info" };
	const size_t Count = std::min(Report.Issues.size(), static_cast<size_t>(LC_MCP_MAX_ISSUES));
	QJsonArray Issues;

	Text += QString::fromLatin1("\nBrickLink Wanted List: %1 lots, %2 of them with the LDraw number because nothing says that BrickLink has another one, which is normal for ordinary parts\n")
		.arg(QString::number(Report.Items.size()), QString::number(Report.Unconfirmed));
	Text += Report.Issues.empty() ? QString::fromLatin1("Issues: none\n") : QString::fromLatin1("Issues, %1 of %2:\n").arg(QString::number(Count), QString::number(Report.Issues.size()));

	for (size_t Index = 0; Index < Count; Index++)
	{
		const lcBrickLinkIssue& Issue = Report.Issues[Index];
		const lcColor& Color = gColorList[Issue.ColorIndex];
		const QString Part = QString::fromLatin1(Issue.PieceData->mFileName);
		const QString ColorName = QString::fromLatin1(Color.Name);
		const QString Level = QLatin1String(Levels[static_cast<int>(lcGetBrickLinkIssueLevel(Issue.Type))]);
		const auto [Name, Description] = lcMcpGetIssueText(Issue.Type);

		QJsonObject Object{ { "type", Name }, { "level", Level }, { "part", Part }, { "color", lcMcpColorToJson(Color.Code) }, { "color_name", ColorName }, { "count", Issue.Count } };

		Text += QString::fromLatin1("- %1 %2: %3 | %4 %5 | %6 parts").arg(Level, Name, Part, lcMcpColorToText(Color.Code), ColorName, QString::number(Issue.Count));

		const auto AddIds = [&Text, &Object](const char* Key, const char* Label, const std::vector<lcObjectId>& Ids)
		{
			if (Ids.empty())
				return;

			QJsonArray Array;
			QStringList List;

			for (size_t IdIndex = 0; IdIndex < std::min(Ids.size(), static_cast<size_t>(LC_MCP_MAX_ISSUE_PIECES)); IdIndex++)
			{
				Array.append(static_cast<double>(Ids[IdIndex]));
				List.append(QString::number(static_cast<uint32_t>(Ids[IdIndex])));
			}

			Object.insert(QLatin1String(Key), Array);
			Text += QLatin1String(Label) + List.join(QLatin1String(", "));

			if (static_cast<size_t>(Array.size()) == Ids.size())
				return;

			Object.insert(QLatin1String(Key) + QLatin1String("_count"), static_cast<double>(Ids.size()));
			Text += QString::fromLatin1(" and %1 more").arg(Ids.size() - Array.size());
		};

		AddIds("pieces", " | pieces ", Issue.Pieces);
		AddIds("submodels", " | in the submodels ", Issue.Submodels);

		Text += QLatin1String(" | ") + Description;

		if (const lcPieceData* const BasePart = Issue.PieceData->GetBasePart())
		{
			Text += QString::fromLatin1(". It's a printed version of %1, order the plain part?").arg(QLatin1String(BasePart->mFileName));
			Object.insert(QLatin1String("base_part"), QLatin1String(BasePart->mFileName));
		}

		Text += QLatin1Char('\n');
		Issues.append(Object);
	}

	Data.insert(QLatin1String("wanted_list"), QJsonObject{
		{ "lots", static_cast<double>(Report.Items.size()) },
		{ "unconfirmed_ids", Report.Unconfirmed },
		{ "color_history_checked", false },
		{ "issues", Issues },
		{ "issue_count", static_cast<double>(Report.Issues.size()) }
	});
}

void lcMcpAddStudioReport(const lcStudioImportReport& Report, QJsonObject& Data)
{
	Data.insert(QLatin1String("imported_from"), QLatin1String("studio"));

	if (!Report.StudioVersion.isEmpty())
		Data.insert(QLatin1String("studio_version"), Report.StudioVersion);

	Data.insert(QLatin1String("skipped"), QJsonObject{
		{ "entries", QJsonArray::fromStringList(Report.SkippedEntries) },
		{ "entry_count", Report.SkippedEntryCount },
		{ "textures", Report.SkippedTextures },
		{ "texture_lines", Report.SkippedTextureLines },
		{ "blocks", QJsonArray::fromStringList(Report.SkippedBlocks) }
	});
	Data.insert(QLatin1String("renamed"), QJsonArray::fromStringList(Report.RenamedModels));
	Data.insert(QLatin1String("custom_parts"), QJsonArray::fromStringList(Report.CustomParts));
	Data.insert(QLatin1String("replaced_custom_parts"), QJsonArray::fromStringList(Report.ReplacedCustomParts));
	Data.insert(QLatin1String("matched_parts"), QJsonArray::fromStringList(Report.MatchedParts));
	Data.insert(QLatin1String("copied_parts"), QJsonArray::fromStringList(Report.CopiedParts));
	Data.insert(QLatin1String("unknown_parts"), QJsonArray::fromStringList(Report.UnknownParts));
	Data.insert(QLatin1String("unknown_colors"), QJsonArray::fromStringList(Report.UnknownColors));
}

lcMcpToolResult lcMcpCommands::FindSets(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("part")).toString().trimmed();
	const int Limit = Arguments.value(QLatin1String("limit")).toInt(LC_MCP_SETS_DEFAULT_LIMIT);
	const lcPieceDataRef PieceData(lcMcpFindPieceData(Name, lcGetActiveProject()));

	if (!PieceData)
		return lcMcpToolResult::Error(QString::fromLatin1("Unknown part '%1', use search_parts to find a part.").arg(Name));

	if (!PieceData->IsLibraryPiece())
		return lcMcpToolResult::Error(QString::fromLatin1("'%1' is not in the parts library, so no set has it.").arg(Name));

	const QString Part = QString::fromLatin1(PieceData->mFileName);
	const QStringList Sets = lcGetPiecesLibrary()->FindPartSets(PieceData.Get());
	const int Total = static_cast<int>(Sets.size());
	const double Offset = Arguments.value(QLatin1String("offset")).toDouble();
	const int Begin = static_cast<int>(std::min(Offset, static_cast<double>(Total)));
	const QStringList Results = Sets.mid(Begin, Limit);
	const int End = Begin + static_cast<int>(Results.size());
	QString Text = Part + QLatin1String(" | ") + QString::fromLatin1(PieceData->m_strDescription) + QLatin1Char('\n');
	QJsonArray Array;

	for (const QString& Set : Results)
		Array.append(QJsonObject{ { "set", Set } });

	if (Sets.isEmpty())
		Text += QLatin1String("The parts library has no notes about the sets of this part. This doesn't mean that there are none: it only has them for some parts, mostly for printed ones and stickers, and not for ordinary bricks.\n");
	else if (Results.isEmpty())
		Text += QString::fromLatin1("No sets at this offset, there are %1.\n").arg(Total);
	else
	{
		Text += QString::fromLatin1("Sets, %1 to %2 of %3").arg(QString::number(Begin + 1), QString::number(End), QString::number(Total));

		if (End < Total)
			Text += QString::fromLatin1(", use offset %1 to continue").arg(End);

		Text += QLatin1String(": ") + Results.join(QLatin1String(", ")) + QLatin1Char('\n');
		Text += QLatin1String("These are the notes in the parts library, there can be more sets with this part.\n");
	}

	QJsonObject Data{ { "part", Part }, { "total", Total }, { "offset", Offset }, { "count", End - Begin }, { "complete", false }, { "source", "library_keywords" }, { "catalog_date", QJsonValue() }, { "sets", Array } };

	if (End < Total)
		Data.insert(QLatin1String("next_offset"), End);

	return lcMcpToolResult::Success(Text, Data);
}
