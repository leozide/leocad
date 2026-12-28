#include "lc_global.h"
#include "lc_application.h"
#include "lc_library.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_mcptask.h"
#include "lc_modelcheck.h"

constexpr int LC_MCP_CHECK_MAX_PART_NAMES = 50;

// Describes a part of the model, also if it's in a submodel.
static QJsonObject lcMcpAddCheckPart(const lcModel* Model, const lcModelCheck& Check, uint32_t Part, QString& Text)
{
	const std::vector<const lcPiece*> Path = lcModelCheckSnapshot::FindPieces(Model, Check.GetPath(Part));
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

lcMcpStartedTool lcMcpCommands::CheckModel(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpStartedTool{ lcMcpToolResult::Error(ModelResult.error()), nullptr };

	const lcModel* Model = ModelResult.value();
	const size_t Limit = static_cast<size_t>(Arguments.value(QLatin1String("limit")).toInt(LC_MCP_CHECK_DEFAULT_LIMIT));
	const QJsonValue GroundValue = Arguments.value(QLatin1String("ground"));
	const std::optional<float> Ground = GroundValue.isDouble() ? std::optional<float>(static_cast<float>(-GroundValue.toDouble())) : std::nullopt;
	const double PartCount = lcModelCheckSnapshot::CountParts(Model);

	if (PartCount > lcModelCheck::MaxParts)
		return lcMcpStartedTool{ lcMcpToolResult::Error(QString::fromLatin1("%1 has %2 parts with the ones in its submodels, and check_model can only look at %3 at a time because it needs memory for each of them. Check the submodels one by one with the model argument.").arg(Model->GetFileName(), QString::number(PartCount, 'f', 0), QString::number(lcModelCheck::MaxParts, 'f', 0))), nullptr };

	const std::shared_ptr<std::unique_ptr<const lcModelCheck>> Check = std::make_shared<std::unique_ptr<const lcModelCheck>>();
	const qint64 MaxTime = mMaxCheckTime;
	lcMcpModelWork Work;

	Work.Read = [Model, Limit, Ground, MaxTime, Check](const std::shared_ptr<const std::atomic<bool>>& Cancel) -> std::function<void()>
	{
		const std::shared_ptr<const lcModelCheckSnapshot> Snapshot = std::make_shared<lcModelCheckSnapshot>(Model, nullptr, MaxTime);
		const lcModelCheckOptions Options{ Limit, Ground, MaxTime, Cancel, false };

		return [Snapshot, Options, Check]() { *Check = std::make_unique<lcModelCheck>(Snapshot, Options); };
	};

	Work.GetResult = [Model, MaxTime, Check]() { return MakeCheckResult(Model, **Check, MaxTime); };

	return lcMcpStartedTool{ lcMcpToolResult(), StartModelTask(QLatin1String("check_model"), lcMcpAccess::Read, Model, std::move(Work)) };
}

lcMcpToolResult lcMcpCommands::MakeCheckResult(const lcModel* Model, const lcModelCheck& Check, qint64 MaxTime)
{
	const size_t Loose = Check.GetHoldCount(lcModelCheck::lcHold::Loose);
	const size_t UncheckedStuds = Check.GetHoldCount(lcModelCheck::lcHold::UncheckedStud);
	const size_t UncheckedTouches = Check.GetHoldCount(lcModelCheck::lcHold::UncheckedTouch);
	const bool HoldChecked = Check.HasConnectionData() && !Check.IsStopped();
	const bool Complete = !Check.IsStopped() && !Check.GetCrowdedCount();

	QString Text;
	QStringList IncompleteWarnings;
	QJsonObject CrowdedPart;

	if (Check.IsStopped())
		IncompleteWarnings.append(QString::fromLatin1("the check is not complete, it was stopped after %1 seconds. There can be more overlapping pairs, and it isn't known which parts are loose. Check the submodels one by one with the model argument.").arg(MaxTime / 1000));

	if (Check.GetCrowdedCount())
	{
		QString Part;

		CrowdedPart = lcMcpAddCheckPart(Model, Check, Check.GetCrowdedPart(), Part);
		IncompleteWarnings.append(QString::fromLatin1("the check is not complete, there are too many parts in one place. Not all overlapping pairs of %1 parts were counted, and which of these parts are loose can be wrong. One of them is %2").arg(QString::number(Check.GetCrowdedCount()), Part));
	}

	// The counts can't be trusted without these, so they come first.
	for (const QString& Warning : IncompleteWarnings)
		Text += QLatin1String("Warning: ") + Warning + QLatin1Char('\n');

	Text += QString::fromLatin1("Model: %1\nParts that were checked, including the ones in submodels: %2\nOverlapping pairs: %3\n").arg(Model->GetFileName(), QString::number(Check.GetPartCount()), QString::number(Check.GetOverlapCount()));
	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "complete", Complete },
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

	if (Check.GetCrowdedCount())
		Data.insert(QLatin1String("crowded_part"), CrowdedPart);

	if (HoldChecked)
		Text += QString::fromLatin1("Held by connections: %1\n").arg(Check.GetHoldCount(lcModelCheck::lcHold::Held));
	else if (!Check.IsStopped())
		Text += QLatin1String("Hold not checked: there is no connection data for any of the parts. Only parts that don't touch anything are known to be loose.\n");

	if (!Check.IsStopped())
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
	const bool HasConnectionLibrary = lcGetPiecesLibrary()->HasConnectionLibrary();

	Data.insert(QLatin1String("connection_library"), HasConnectionLibrary);

	if (!HasConnectionLibrary && Check.GetHoldCount(lcModelCheck::lcHold::Held) != Check.GetPartCount())
		Warnings.append(QLatin1String("the connection library (shadow.bin) isn't installed next to the parts library, so LeoCAD doesn't know what most parts connect to. Tell the user that it's needed to find out if parts are held, it comes with the LeoCAD packages."));

	if (!WithoutData.isEmpty())
		Warnings.append(QString::fromLatin1("there is no data for the places that studs connect to in %1 types of parts: %2").arg(QString::number(Check.GetPartsWithoutData().size()), WithoutData.join(QLatin1String(", "))));

	if (Check.GetSkippedCount())
		Warnings.append(QString::fromLatin1("%1 parts are missing from the library, failed to load or are flexible and were left out. Parts that are held by them are reported as loose.").arg(Check.GetSkippedCount()));

	lcMcpAddWarnings(Warnings, Text, Data);
	Data.insert(QLatin1String("warnings"), QJsonArray::fromStringList(IncompleteWarnings + Warnings));

	return lcMcpToolResult::Success(Text, Data);
}
