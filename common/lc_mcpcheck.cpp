#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_modelcheck.h"

constexpr int LC_MCP_CHECK_MAX_PART_NAMES = 50;

// Describes a part of the model, also if it's in a submodel.
static QJsonObject lcMcpAddCheckPart(const lcModel* Model, const lcModelCheck& Check, uint32_t Part, QString& Text)
{
	const std::vector<const lcPiece*> Path = Check.GetPath(Part);
	const lcPiece* Piece = Path.back();
	const lcMcpTransform Transform = lcMcpTransformFromMatrix(Check.GetWorldMatrix(Part));
	QString ModelName = Model->GetFileName();
	QJsonArray PathArray;

	Text += ModelName;

	for (size_t Index = 0; Index + 1 < Path.size(); Index++)
	{
		const double Id = static_cast<double>(static_cast<uint32_t>(Path[Index]->GetId()));

		PathArray.append(QJsonObject{ { "id", Id }, { "model", ModelName } });
		ModelName = Path[Index]->GetID();
		Text += QString::fromLatin1(" > %1 (piece %2)").arg(ModelName, QString::number(Id, 'f', 0));
	}

	const double Id = static_cast<double>(static_cast<uint32_t>(Piece->GetId()));

	Text += QString::fromLatin1(" > piece %1, %2 at %3").arg(QString::number(Id, 'f', 0), Piece->GetID(), lcMcpFloatsToText(Transform.Position, 4));

	return QJsonObject{
		{ "id", Id },
		{ "part", Piece->GetID() },
		{ "model", ModelName },
		{ "path", PathArray },
		{ "position", lcMcpFloatsToJson(Transform.Position, 4) }
	};
}

static QJsonArray lcMcpAddCheckParts(const lcModel* Model, const lcModelCheck& Check, const std::vector<uint32_t>& Parts, QString& Text)
{
	QJsonArray Array;

	for (uint32_t Part : Parts)
	{
		Text += QLatin1String("- ");
		Array.append(lcMcpAddCheckPart(Model, Check, Part, Text));
		Text += QLatin1Char('\n');
	}

	return Array;
}

lcMcpToolResult lcMcpCommands::CheckModel(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	const lcModel* Model = ModelResult.value();
	const size_t Limit = static_cast<size_t>(Arguments.value(QLatin1String("limit")).toInt(LC_MCP_CHECK_DEFAULT_LIMIT));
	const QJsonValue GroundValue = Arguments.value(QLatin1String("ground"));
	const std::optional<float> Ground = GroundValue.isDouble() ? std::optional<float>(static_cast<float>(-GroundValue.toDouble())) : std::nullopt;
	const lcModelCheck Check(Model, Limit, Ground);
	const size_t Loose = Check.GetHoldCount(lcModelCheck::lcHold::Loose);
	const size_t UncheckedStuds = Check.GetHoldCount(lcModelCheck::lcHold::UncheckedStud);
	const size_t UncheckedTouches = Check.GetHoldCount(lcModelCheck::lcHold::UncheckedTouch);
	const bool HoldChecked = Check.HasConnectionData();

	QString Text = QString::fromLatin1("Model: %1\nParts that were checked, including the ones in submodels: %2\nOverlapping pairs: %3\n").arg(Model->GetFileName(), QString::number(Check.GetPartCount()), QString::number(Check.GetOverlapCount()));
	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "parts", static_cast<double>(Check.GetPartCount()) },
		{ "not_checked", static_cast<double>(Check.GetSkippedCount()) },
		{ "overlap_count", static_cast<double>(Check.GetOverlapCount()) },
		{ "ground", lcMcpRound(-Check.GetGround(), 4) },
		{ "hold_checked", HoldChecked },
		{ "held", static_cast<double>(Check.GetHoldCount(lcModelCheck::lcHold::Held)) },
		{ "loose_count", static_cast<double>(Loose) },
		{ "loose_group_count", static_cast<double>(Check.GetLooseGroupCount()) },
		{ "hold_not_checked", static_cast<double>(UncheckedStuds + UncheckedTouches) },
		{ "hold_not_checked_with_stud", static_cast<double>(UncheckedStuds) }
	};

	if (HoldChecked)
		Text += QString::fromLatin1("Held by connections: %1\n").arg(Check.GetHoldCount(lcModelCheck::lcHold::Held));
	else
		Text += QLatin1String("Hold not checked: there is no connection data for any of the parts. Only parts that don't touch anything are known to be loose.\n");

	Text += QString::fromLatin1("Loose parts: %1 in %2 groups, with the ground at y = %3\n").arg(QString::number(Loose), QString::number(Check.GetLooseGroupCount()), QString::number(lcMcpRound(-Check.GetGround(), 4)));

	if (UncheckedStuds + UncheckedTouches)
		Text += QString::fromLatin1("Hold not checked: %1 parts, because some parts have no connection data. %2 of them have a stud of another part inside or are held by one of these, %3 only touch other parts.\n").arg(QString::number(UncheckedStuds + UncheckedTouches), QString::number(UncheckedStuds), QString::number(UncheckedTouches));

	QJsonArray Overlaps;

	if (!Check.GetOverlaps().empty())
		Text += QString::fromLatin1("\nOverlapping pairs, %1 of %2:\n").arg(QString::number(Check.GetOverlaps().size()), QString::number(Check.GetOverlapCount()));

	for (const lcModelCheck::lcOverlap& Overlap : Check.GetOverlaps())
	{
		Text += QLatin1String("- ");
		const QJsonObject First = lcMcpAddCheckPart(Model, Check, Overlap.First, Text);
		Text += QLatin1String("\n  with ");
		const QJsonObject Second = lcMcpAddCheckPart(Model, Check, Overlap.Second, Text);
		Text += QLatin1Char('\n');
		Overlaps.append(QJsonArray{ First, Second });
	}

	Data.insert(QLatin1String("overlaps"), Overlaps);

	QJsonArray Groups;

	if (!Check.GetLooseGroups().empty())
		Text += QString::fromLatin1("\nLoose groups, %1 of %2, with one part of each:\n").arg(QString::number(Check.GetLooseGroups().size()), QString::number(Check.GetLooseGroupCount()));

	for (const lcModelCheck::lcLooseGroup& Group : Check.GetLooseGroups())
	{
		Text += QLatin1String("- ");
		QJsonObject Part = lcMcpAddCheckPart(Model, Check, Group.FirstPart, Text);
		Text += QString::fromLatin1(" | %1 parts down to y = %2, %3\n").arg(QString::number(Group.PartCount), QString::number(lcMcpRound(-Group.Bottom, 4)), Group.TouchesOthers ? QLatin1String("touches other parts but isn't connected to them") : QLatin1String("floats"));
		Groups.append(QJsonObject{ { "first_part", Part }, { "parts", static_cast<double>(Group.PartCount) }, { "bottom", lcMcpRound(-Group.Bottom, 4) }, { "floats", !Group.TouchesOthers } });
	}

	Data.insert(QLatin1String("loose_groups"), Groups);

	const std::vector<uint32_t>& TouchingParts = Check.GetUncheckedParts(lcModelCheck::lcHold::UncheckedTouch);

	if (!TouchingParts.empty())
		Text += QString::fromLatin1("\nHold not checked and only touching other parts, %1 of %2:\n").arg(QString::number(TouchingParts.size()), QString::number(UncheckedTouches));

	Data.insert(QLatin1String("only_touching"), lcMcpAddCheckParts(Model, Check, TouchingParts, Text));

	QStringList WithoutData;

	for (const QString& Name : Check.GetPartsWithoutData())
		if (WithoutData.size() < LC_MCP_CHECK_MAX_PART_NAMES)
			WithoutData.append(Name);

	Data.insert(QLatin1String("parts_without_connection_data"), QJsonArray::fromStringList(WithoutData));

	QStringList Warnings;

	if (!WithoutData.isEmpty())
		Warnings.append(QString::fromLatin1("there is no data for the places that studs connect to in %1 types of parts: %2").arg(QString::number(Check.GetPartsWithoutData().size()), WithoutData.join(QLatin1String(", "))));

	if (Check.GetSkippedCount())
		Warnings.append(QString::fromLatin1("%1 parts are missing from the library, failed to load or are flexible and were left out. Parts that are held by them are reported as loose.").arg(Check.GetSkippedCount()));

	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
