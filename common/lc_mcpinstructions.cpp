#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_mcptask.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "lc_exportfolder.h"
#include "lc_instructions.h"
#include "lc_instructionsrenderer.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "project.h"

static QString lcMcpGetNoPagesError()
{
	return QLatin1String("There are no pages, because the main model has no visible pieces.");
}

static QJsonObject lcMcpGetPageSetup(const lcInstructionsSettings& Settings)
{
	return QJsonObject{
		{ "size", lcMcpFloatsToJson(std::array<float, 2>{ Settings.Width, Settings.Height }, 4) },
		{ "margins", lcMcpFloatsToJson(std::array<float, 4>{ Settings.MarginLeft, Settings.MarginTop, Settings.MarginRight, Settings.MarginBottom }, 4) },
		{ "rows", Settings.Rows },
		{ "columns", Settings.Columns },
		{ "vertical", Settings.Vertical },
		{ "step_numbers", Settings.StepNumber },
		{ "parts_list", Settings.PartsList },
		{ "bom", Settings.BillOfMaterials },
		{ "highlight", Settings.Highlight }
	};
}

static QString lcMcpPageSetupToText(const lcInstructionsSettings& Settings)
{
	const auto OnOff = [](bool On)
	{
		return QLatin1String(On ? "on" : "off");
	};

	return QString::fromLatin1("%1 mm, margins %2 mm, %3 rows and %4 columns %5, step numbers %6, parts lists %7, list of all parts %8, outline of new pieces %9").arg(
		lcMcpFloatsToText(std::array<float, 2>{ Settings.Width, Settings.Height }, 4).replace(QLatin1Char(' '), QLatin1String(" x ")),
		lcMcpFloatsToText(std::array<float, 4>{ Settings.MarginLeft, Settings.MarginTop, Settings.MarginRight, Settings.MarginBottom }, 4),
		QString::number(Settings.Rows), QString::number(Settings.Columns), QLatin1String(Settings.Vertical ? "(down first)" : "(across first)"),
		OnOff(Settings.StepNumber), OnOff(Settings.PartsList), OnOff(Settings.BillOfMaterials), OnOff(Settings.Highlight));
}

static QJsonObject lcMcpGetView(const lcInstructionsStepData::lcStepView& View, bool Own)
{
	QJsonObject Data{
		{ "latitude", lcMcpRound(View.Latitude, 4) },
		{ "longitude", lcMcpRound(View.Longitude, 4) },
		{ "roll", lcMcpRound(View.Roll, 4) },
		{ "zoom", lcMcpRound(View.Zoom, 4) },
		{ "own", Own }
	};

	if (Own && View.ThisStepOnly)
		Data.insert(QLatin1String("this_step_only"), true);

	return Data;
}

static const std::array<std::pair<const char*, lcInstructionsElementType>, 4> gMcpInstructionsItems =
{{
	{ "picture", lcInstructionsElementType::StepImage },
	{ "step_number", lcInstructionsElementType::StepNumber },
	{ "parts_list", lcInstructionsElementType::PartsList },
	{ "callout", lcInstructionsElementType::Callout }
}};

// Returns the places of the things that can be moved, or only of the ones that were.
static QJsonArray lcMcpGetInstructionsItems(const lcInstructionsPage& Page, size_t StepIndex, bool MovedOnly, const QString& Indent, QString& Text)
{
	QJsonArray Items;

	for (const lcInstructionsElement& Element : Page.Elements)
	{
		if (Element.StepIndex != StepIndex || (MovedOnly && !Element.Moved))
			continue;

		const QRectF Rect = lcGetInstructionsRelativeRect(Element.Rect, Page.Steps[StepIndex].Rect);
		QJsonObject Item{ { "moved", Element.Moved } };
		QJsonArray Numbers;
		QStringList NumberTexts;
		QString Name;

		for (const auto& [ItemName, Type] : gMcpInstructionsItems)
			if (Type == Element.Id.Type)
				Name = QLatin1String(ItemName);

		for (const double Number : { Rect.left(), Rect.top(), Rect.width(), Rect.height() })
		{
			Numbers.append(lcMcpRound(Number, 4));
			NumberTexts.append(QString::number(lcMcpRound(Number, 4)));
		}

		Item.insert(QLatin1String("item"), Name);
		Item.insert(QLatin1String("rect"), Numbers);

		if (Element.Id.Type == lcInstructionsElementType::Callout)
		{
			Item.insert(QLatin1String("submodel"), Element.Id.Model);
			Name += QLatin1Char(' ') + Element.Id.Model;
		}

		Items.append(Item);
		Text += QString::fromLatin1("%1  %2 at %3%4\n").arg(Indent, Name, NumberTexts.join(QLatin1Char(' ')), QLatin1String(Element.Moved ? " (moved)" : ""));
	}

	return Items;
}

static QJsonObject lcMcpGetInstructionsStep(const lcInstructionsPage& Page, size_t StepIndex, bool AllItems, const QString& Indent, QString& Text)
{
	const lcInstructionsStep& Step = Page.Steps[StepIndex];
	const lcInstructionsStepData StepData = Step.Model->GetInstructionsData().GetStep(Step.Step);
	QJsonArray Parts;
	QStringList PartTexts;

	for (const lcInstructionsPart& Part : Step.Parts)
	{
		const quint32 ColorCode = lcGetColorCode(Part.ColorIndex);
		const QString Name = QString::fromLatin1(Part.PieceData->mFileName);

		Parts.append(QJsonObject{ { "part", Name }, { "color", lcMcpColorToJson(ColorCode) }, { "count", Part.Count } });
		PartTexts.append(QString::fromLatin1("%1 x %2 color %3").arg(QString::number(Part.Count), Name, lcMcpColorToText(ColorCode)));
	}

	QJsonObject StepObject{
		{ "model", Step.Model->GetFileName() },
		{ "step", static_cast<double>(Step.Step) },
		{ "number", Step.Number },
		{ "view", lcMcpGetView(Step.View, StepData.View.has_value()) },
		{ "page_break", StepData.PageBreak },
		{ "parts", Parts }
	};

	Text += QString::fromLatin1("%1%2 step %3").arg(Indent, Step.Model->GetFileName(), QString::number(Step.Step));

	if (Step.FirstStep < Step.Step)
	{
		StepObject.insert(QLatin1String("first_step"), static_cast<double>(Step.FirstStep));
		Text += QString::fromLatin1(" with the pieces since step %1").arg(Step.FirstStep);
	}

	if (Step.Number != static_cast<int>(Step.Step))
		Text += QString::fromLatin1(", shown as number %1").arg(Step.Number);

	if (Step.FirstOfModel && !Step.Parent && Step.Multiplier > 1)
	{
		StepObject.insert(QLatin1String("multiplier"), Step.Multiplier);
		Text += QString::fromLatin1(", build the model %1 times").arg(Step.Multiplier);
	}

	Text += QString::fromLatin1(", view %1 %2 roll %3 zoom %4%5").arg(QString::number(lcMcpRound(Step.View.Latitude, 4)), QString::number(lcMcpRound(Step.View.Longitude, 4)),
		QString::number(lcMcpRound(Step.View.Roll, 4)), QString::number(lcMcpRound(Step.View.Zoom, 4)), QLatin1String(StepData.View ? " (own)" : ""));

	if (StepData.PageBreak)
		Text += QLatin1String(", page break");

	Text += QString::fromLatin1(", new: %1\n").arg(PartTexts.isEmpty() ? QLatin1String("nothing") : PartTexts.join(QLatin1String(", ")));

	if (const QJsonArray Items = lcMcpGetInstructionsItems(Page, StepIndex, !AllItems, Indent, Text); !Items.isEmpty())
		StepObject.insert(QLatin1String("items"), Items);

	QJsonArray Callouts;

	for (const lcInstructionsCallout& Callout : Step.Callouts)
	{
		QJsonArray CalloutSteps;

		const QString Count = Callout.Count == 1 ? QLatin1String("once") : QString::fromLatin1("%1 times").arg(Callout.Count);

		Text += QString::fromLatin1("%1  callout %2, build it %3:\n").arg(Indent, Callout.Model->GetFileName(), Count);

		for (const size_t CalloutStepIndex : Callout.StepIndices)
			CalloutSteps.append(lcMcpGetInstructionsStep(Page, CalloutStepIndex, AllItems, Indent + QLatin1String("    "), Text));

		Callouts.append(QJsonObject{ { "submodel", Callout.Model->GetFileName() }, { "multiplier", Callout.Count }, { "steps", CalloutSteps } });
	}

	if (!Callouts.isEmpty())
		StepObject.insert(QLatin1String("callouts"), Callouts);

	return StepObject;
}

static void lcMcpAddPage(const lcInstructions& Instructions, size_t PageIndex, bool AllItems, QString& Text, QJsonObject& Data)
{
	const lcInstructionsPage& Page = Instructions.GetPages()[PageIndex];

	Data.insert(QLatin1String("page"), static_cast<double>(PageIndex + 1));
	Text += QString::fromLatin1("Page %1:").arg(PageIndex + 1);

	if (Page.Steps.empty())
	{
		const int PartCount = static_cast<int>(std::count_if(Page.Items.begin(), Page.Items.end(), [](const lcInstructionsItem& Item) { return Item.Type == lcInstructionsItemType::Part; }));

		Data.insert(QLatin1String("title"), Page.Title);
		Data.insert(QLatin1String("kinds_of_parts"), PartCount);
		Text += QString::fromLatin1(" %1 with %2 kinds of parts\n").arg(Page.Title, QString::number(PartCount));
		return;
	}

	QJsonArray Steps;

	Text += QLatin1Char('\n');

	for (size_t StepIndex = 0; StepIndex < Page.Steps.size(); StepIndex++)
		if (!Page.Steps[StepIndex].Parent)
			Steps.append(lcMcpGetInstructionsStep(Page, StepIndex, AllItems, QLatin1String("  "), Text));

	Data.insert(QLatin1String("steps"), Steps);
}

static QStringList lcMcpGetInstructionsWarnings(const lcInstructions& Instructions)
{
	QStringList Warnings, SingleStepModels, HiddenLastSteps;
	std::map<const lcModel*, std::set<lcStep>> ModelSteps; // A callout can be there more than once.
	std::vector<const lcModel*> Models;

	for (const lcInstructionsPage& Page : Instructions.GetPages())
	{
		for (const lcInstructionsStep& Step : Page.Steps)
		{
			std::set<lcStep>& Steps = ModelSteps[Step.Model];

			if (Steps.empty())
				Models.push_back(Step.Model);

			Steps.insert(Step.Step);
		}
	}

	for (const lcModel* const Model : Models)
	{
		if (ModelSteps[Model].size() == 1 && Model->GetPieces().size() > LC_MCP_INSTRUCTIONS_MAX_STEP_PIECES)
			SingleStepModels.append(Model->GetFileName());

		if (Model->GetInstructionsData().GetStep(Model->GetLastStep()).Hidden)
			HiddenLastSteps.append(Model->GetFileName());
	}

	if (!SingleStepModels.isEmpty())
		Warnings.append(QString::fromLatin1("these models have many pieces in a single step, use suggest_steps for them: %1").arg(SingleStepModels.join(QLatin1String(", "))));

	if (!HiddenLastSteps.isEmpty())
		Warnings.append(QString::fromLatin1("the last step can't be hidden, it's shown for these models: %1").arg(HiddenLastSteps.join(QLatin1String(", "))));

	if (Instructions.GetEmptyStepCount())
		Warnings.append(QString::fromLatin1("%1 steps without new pieces are left out").arg(Instructions.GetEmptyStepCount()));

	const std::vector<lcInstructionsIssue>& Issues = Instructions.GetIssues();

	for (size_t IssueIndex = 0; IssueIndex < qMin(Issues.size(), LC_MCP_INSTRUCTIONS_MAX_ISSUES); IssueIndex++)
		Warnings.append(QString::fromLatin1("%1 step %2: %3").arg(Issues[IssueIndex].Model->GetFileName(), QString::number(Issues[IssueIndex].Step), Issues[IssueIndex].Text));

	if (Issues.size() > LC_MCP_INSTRUCTIONS_MAX_ISSUES)
		Warnings.append(QString::fromLatin1("%1 more like these").arg(Issues.size() - LC_MCP_INSTRUCTIONS_MAX_ISSUES));

	return Warnings;
}

lcMcpToolResult lcMcpCommands::GetInstructionsPages(const QJsonObject& Arguments)
{
	const lcInstructions Instructions(lcGetActiveProject());
	const size_t PageCount = Instructions.GetPages().size();
	const size_t FirstPage = static_cast<size_t>(Arguments.value(QLatin1String("first_page")).toDouble(1));
	const size_t Limit = static_cast<size_t>(Arguments.value(QLatin1String("limit")).toInt(LC_MCP_INSTRUCTIONS_DEFAULT_LIMIT));

	if (PageCount && FirstPage > PageCount)
		return lcMcpToolResult::Error(QString::fromLatin1("There is no page %1, the last page is %2.").arg(QString::number(FirstPage), QString::number(PageCount)));

	const lcInstructionsSettings& Settings = Instructions.GetSettings();
	QString Text = QString::fromLatin1("%1 pages, %2\n").arg(QString::number(PageCount), lcMcpPageSetupToText(Settings));
	QJsonArray Pages;
	const size_t LastPage = std::min(PageCount, FirstPage - 1 + Limit);

	for (size_t PageIndex = FirstPage - 1; PageIndex < LastPage; PageIndex++)
	{
		QJsonObject Page;

		lcMcpAddPage(Instructions, PageIndex, false, Text, Page);
		Pages.append(Page);
	}

	QJsonObject Data{ { "page_count", static_cast<double>(PageCount) }, { "page_setup", lcMcpGetPageSetup(Settings) }, { "pages", Pages } };

	if (LastPage < PageCount)
	{
		Data.insert(QLatin1String("next_page"), static_cast<double>(LastPage + 1));
		Text += QString::fromLatin1("There are more pages, use first_page %1 to list them.\n").arg(LastPage + 1);
	}

	QStringList Warnings = lcMcpGetInstructionsWarnings(Instructions);

	if (!PageCount)
		Warnings.append(QLatin1String("there are no pages, because the main model has no visible pieces"));

	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpToolResult lcMcpCommands::GetInstructionsPage(const QJsonObject& Arguments)
{
	const lcInstructions Instructions(lcGetActiveProject());
	const size_t PageCount = Instructions.GetPages().size();
	const size_t Page = static_cast<size_t>(Arguments.value(QLatin1String("page")).toDouble());
	int Width = Arguments.value(QLatin1String("width")).toInt(LC_MCP_INSTRUCTIONS_DEFAULT_WIDTH);

	if (!PageCount)
		return lcMcpToolResult::Error(lcMcpGetNoPagesError());

	if (Page > PageCount)
		return lcMcpToolResult::Error(QString::fromLatin1("There is no page %1, the last page is %2.").arg(QString::number(Page), QString::number(PageCount)));

	// Neither side of a picture is larger than the ones of get_snapshot can be.
	const QSizeF PageSize = Instructions.GetPageSize();
	Width = qBound(1, qMin(Width, static_cast<int>(LC_MCP_INSTRUCTIONS_MAX_WIDTH * PageSize.width() / PageSize.height())), LC_MCP_INSTRUCTIONS_MAX_WIDTH);

	const lcResult<QImage> Image = lcInstructionsRenderer(Instructions).RenderPage(Page - 1, Width);

	if (!Image)
		return lcMcpToolResult::Error(QLatin1String("Could not draw the page: ") + Image.error());

	QByteArray Bytes;
	QBuffer Buffer(&Bytes);

	if (!Buffer.open(QIODevice::WriteOnly) || !Image.value().save(&Buffer, "PNG"))
		return lcMcpToolResult::Error(QLatin1String("Could not create the PNG image."));

	QString Text = QString::fromLatin1("Page %1 of %2, %3x%4 pixels\n").arg(QString::number(Page), QString::number(PageCount), QString::number(Image.value().width()), QString::number(Image.value().height()));
	QJsonObject Data;

	lcMcpAddPage(Instructions, Page - 1, true, Text, Data);

	lcMcpToolResult Result = lcMcpToolResult::Success(Text);

	Result.Images.push_back(lcMcpImage{ QLatin1String("image/png"), Bytes });

	return Result;
}

static void lcMcpSetBool(const QJsonObject& Op, const char* Name, bool& Value)
{
	if (const QJsonValue NewValue = Op.value(QLatin1String(Name)); NewValue.isBool())
		Value = NewValue.toBool();
}

static bool lcMcpSetFloat(const QJsonObject& Op, const char* Name, float& Value)
{
	const QJsonValue NewValue = Op.value(QLatin1String(Name));

	if (!NewValue.isDouble())
		return false;

	Value = static_cast<float>(NewValue.toDouble());

	return true;
}

static QString lcMcpSetupPages(const QJsonObject& Op, lcInstructionsSettings& Settings)
{
	const QJsonArray Size = Op.value(QLatin1String("size")).toArray();
	const QString Paper = Op.value(QLatin1String("paper")).toString();

	if (!Size.isEmpty() && !Paper.isEmpty())
		return QLatin1String("use either paper or size");

	if (Op.contains(QLatin1String("size")) && Size.size() != 2)
		return QLatin1String("size must have 2 numbers");

	if (Op.contains(QLatin1String("margins")) && Op.value(QLatin1String("margins")).toArray().size() != 4)
		return QLatin1String("margins must have 4 numbers");

	if (!Size.isEmpty())
	{
		Settings.Width = static_cast<float>(Size[0].toDouble());
		Settings.Height = static_cast<float>(Size[1].toDouble());
	}

	bool Landscape = Settings.Width > Settings.Height;

	if (!Paper.isEmpty())
	{
		Settings.Width = Paper == QLatin1String("a4") ? 210.0f : Paper == QLatin1String("a5") ? 148.0f : 215.9f;
		Settings.Height = Paper == QLatin1String("a4") ? 297.0f : Paper == QLatin1String("a5") ? 210.0f : 279.4f;
	}

	lcMcpSetBool(Op, "landscape", Landscape);

	if (Landscape != (Settings.Width > Settings.Height))
		std::swap(Settings.Width, Settings.Height);

	if (const QJsonArray Margins = Op.value(QLatin1String("margins")).toArray(); !Margins.isEmpty())
	{
		Settings.MarginLeft = static_cast<float>(Margins[0].toDouble());
		Settings.MarginTop = static_cast<float>(Margins[1].toDouble());
		Settings.MarginRight = static_cast<float>(Margins[2].toDouble());
		Settings.MarginBottom = static_cast<float>(Margins[3].toDouble());
	}

	Settings.Rows = Op.value(QLatin1String("rows")).toInt(Settings.Rows);
	Settings.Columns = Op.value(QLatin1String("columns")).toInt(Settings.Columns);
	lcMcpSetBool(Op, "vertical", Settings.Vertical);
	lcMcpSetBool(Op, "step_numbers", Settings.StepNumber);
	lcMcpSetBool(Op, "parts_list", Settings.PartsList);
	lcMcpSetBool(Op, "bom", Settings.BillOfMaterials);
	lcMcpSetBool(Op, "highlight", Settings.Highlight);

	return QString();
}

static QString lcMcpEditInstructionsStep(const QJsonObject& Op, const lcModel* Model, lcInstructionsModelData& Data)
{
	const QJsonValue StepValue = Op.value(QLatin1String("step"));

	if (!StepValue.isDouble())
		return QLatin1String("step is required");

	const lcStep Step = static_cast<lcStep>(StepValue.toDouble());

	if (Step > Model->GetLastStep())
		return QString::fromLatin1("there is no step %1 in %2, the last step is %3").arg(QString::number(Step), Model->GetFileName(), QString::number(Model->GetLastStep()));

	lcInstructionsStepData StepData = Data.GetStep(Step);
	const QJsonValue ViewValue = Op.value(QLatin1String("view"));
	const bool ResetView = Op.value(QLatin1String("reset_view")).toBool();

	if (ResetView && ViewValue.isObject())
		return QLatin1String("use either view or reset_view");

	if (ResetView)
		StepData.View.reset();

	if (ViewValue.isObject())
	{
		const QJsonObject NewView = ViewValue.toObject();
		lcInstructionsStepData::lcStepView View = Data.GetView(Step);

		if (!StepData.View)
			View.ThisStepOnly = false;

		lcMcpSetFloat(NewView, "latitude", View.Latitude);
		lcMcpSetFloat(NewView, "longitude", View.Longitude);
		lcMcpSetFloat(NewView, "roll", View.Roll);
		lcMcpSetFloat(NewView, "zoom", View.Zoom);
		lcMcpSetBool(NewView, "this_step_only", View.ThisStepOnly);

		StepData.View = View;
	}

	lcMcpSetBool(Op, "page_break", StepData.PageBreak);
	lcMcpSetBool(Op, "hidden", StepData.Hidden);
	Data.SetStep(Step, StepData);

	return QString();
}

// Marks a submodel as a callout in one step, or in all steps that use it. Returns these steps.
static QString lcMcpEditCallout(const QJsonObject& Op, const lcModel* Model, lcInstructionsModelData& Data, std::vector<lcStep>& Steps)
{
	const QString Name = Op.value(QLatin1String("submodel")).toString();
	const QJsonValue StepValue = Op.value(QLatin1String("step"));
	const bool Callout = Op.value(QLatin1String("callout")).toBool(true);

	if (Name.isEmpty())
		return QLatin1String("submodel is required");

	const lcModel* SubModel = nullptr;

	for (const std::unique_ptr<lcModel>& ProjectModel : Model->GetProject()->GetModels())
		if (ProjectModel->GetFileName().compare(Name, Qt::CaseInsensitive) == 0)
			SubModel = ProjectModel.get();

	if (SubModel)
		Steps = lcInstructions::GetSubModelSteps(Model, SubModel);

	// What is left of a submodel that isn't used any more can be removed.
	if (!Callout)
		for (const auto& [Step, StepData] : Data.GetSteps())
			if (StepData.HasCallout(Name) && std::find(Steps.begin(), Steps.end(), Step) == Steps.end())
				Steps.push_back(Step);

	if (!SubModel && Steps.empty())
		return QString::fromLatin1("there is no model '%1' in the project").arg(Name);

	if (Steps.empty())
		return QString::fromLatin1("%1 doesn't use '%2'").arg(Model->GetFileName(), Name);

	if (StepValue.isDouble())
	{
		const lcStep Step = static_cast<lcStep>(StepValue.toDouble());

		if (std::find(Steps.begin(), Steps.end(), Step) == Steps.end())
			return QString::fromLatin1("step %1 of %2 doesn't use '%3'").arg(QString::number(Step), Model->GetFileName(), Name);

		Steps = { Step };
	}

	for (const lcStep Step : Steps)
	{
		if (Step > lcInstructionsMaxStep)
			return QString::fromLatin1("steps after %1 can't have callouts").arg(lcInstructionsMaxStep);

		lcInstructionsStepData StepData = Data.GetStep(Step);

		StepData.SetCallout(SubModel ? SubModel->GetFileName() : Name, Callout);

		if (StepData.Callouts.size() > lcInstructionsMaxCallouts)
			return QString::fromLatin1("a step can't have more than %1 callouts").arg(lcInstructionsMaxCallouts);

		Data.SetStep(Step, StepData);
	}

	return QString();
}

// Finds the item of an op, and checks if the step has it.
static QString lcMcpGetItem(const QJsonObject& Op, const lcInstructionsModelData& Data, lcStep Step, lcInstructionsElementId& Id)
{
	const QString Name = Op.value(QLatin1String("item")).toString();
	const QString SubModel = Op.value(QLatin1String("submodel")).toString();
	const auto Item = std::find_if(gMcpInstructionsItems.begin(), gMcpInstructionsItems.end(), [&Name](const std::pair<const char*, lcInstructionsElementType>& Candidate) { return Name == QLatin1String(Candidate.first); });

	if (Item == gMcpInstructionsItems.end())
		return QLatin1String("item is required");

	Id = lcInstructionsElementId{ Item->second, SubModel };

	if (Id.Type != lcInstructionsElementType::Callout)
		return SubModel.isEmpty() ? QString() : QLatin1String("submodel is only for callouts");

	if (SubModel.isEmpty())
		return QLatin1String("submodel is required for a callout");

	// The callouts of hidden steps are shown with the next step.
	bool Callout = Data.GetStep(Step).HasCallout(SubModel);

	for (lcStep Hidden = Step - 1; Hidden > 0 && Data.GetStep(Hidden).Hidden; Hidden--)
		Callout |= Data.GetStep(Hidden).HasCallout(SubModel);

	return Callout ? QString() : QString::fromLatin1("'%1' is not a callout of step %2, use op callout first").arg(SubModel, QString::number(Step));
}

// Gives an item a place, or all items of a step their automatic ones.
static QString lcMcpMoveItems(const QJsonObject& Op, const lcModel* Model, lcInstructionsModelData& Data)
{
	const QJsonValue StepValue = Op.value(QLatin1String("step"));
	const bool Move = Op.value(QLatin1String("op")).toString() == QLatin1String("move_item");

	if (!StepValue.isDouble())
		return QLatin1String("step is required");

	const lcStep Step = static_cast<lcStep>(StepValue.toDouble());

	if (Step > Model->GetLastStep())
		return QString::fromLatin1("there is no step %1 in %2, the last step is %3").arg(QString::number(Step), Model->GetFileName(), QString::number(Model->GetLastStep()));

	lcInstructionsStepData StepData = Data.GetStep(Step);

	if (!Move && !Op.contains(QLatin1String("item")))
	{
		StepData.Rects.clear();
		Data.SetStep(Step, StepData);

		return QString();
	}

	lcInstructionsElementId Id{ lcInstructionsElementType::StepImage, QString() };
	const QString Error = lcMcpGetItem(Op, Data, Step, Id);

	if (!Error.isEmpty())
		return Error;

	std::optional<lcInstructionsRect> Rect;

	if (Move)
	{
		const QJsonArray Numbers = Op.value(QLatin1String("rect")).toArray();

		if (Numbers.size() != 4)
			return QLatin1String("rect must have 4 numbers");

		if (StepData.Hidden)
			return QString::fromLatin1("step %1 is hidden, use the next one").arg(Step);

		Rect = lcInstructionsRect{ static_cast<float>(Numbers[0].toDouble()), static_cast<float>(Numbers[1].toDouble()), static_cast<float>(Numbers[2].toDouble()), static_cast<float>(Numbers[3].toDouble()) };

		if (Rect->Width <= 0.0f || Rect->Height <= 0.0f)
			return QLatin1String("the width and height of rect must be larger than 0");
	}

	StepData.SetRect(Id, Rect);
	Data.SetStep(Step, StepData);

	return QString();
}

static QString lcMcpCheckOpArguments(const QJsonObject& Op)
{
	const QString Type = Op.value(QLatin1String("op")).toString();
	QStringList Allowed{ "op", "model" };

	if (Type == QLatin1String("page_setup"))
		Allowed += { "paper", "landscape", "size", "margins", "rows", "columns", "vertical", "step_numbers", "parts_list", "bom", "highlight" };
	else if (Type == QLatin1String("step"))
		Allowed += { "step", "view", "reset_view", "page_break", "hidden" };
	else if (Type == QLatin1String("callout"))
		Allowed += { "step", "submodel", "callout" };
	else if (Type == QLatin1String("move_item"))
		Allowed += { "step", "item", "submodel", "rect" };
	else if (Type == QLatin1String("reset_items"))
		Allowed += { "step", "item", "submodel" };

	for (const QString& Name : Op.keys())
		if (!Allowed.contains(Name))
			return QString::fromLatin1("%1 can't be used with this op").arg(Name);

	return QString();
}

lcMcpToolResult lcMcpCommands::EditInstructions(const QJsonObject& Arguments)
{
	const Project* const CurrentProject = lcGetActiveProject();
	const QJsonArray Ops = Arguments.value(QLatin1String("ops")).toArray();
	lcModel* Model = nullptr;
	lcInstructionsModelData Data;
	std::set<lcStep> ChangedSteps;

	if (Ops.isEmpty())
		return lcMcpToolResult::Error(QLatin1String("There are no ops, so nothing was changed."));

	for (int OpIndex = 0; OpIndex < Ops.size(); OpIndex++)
	{
		const QJsonObject Op = Ops[OpIndex].toObject();
		const QString Type = Op.value(QLatin1String("op")).toString();
		const bool PageSetup = Type == QLatin1String("page_setup");
		const auto MakeError = [OpIndex](const QString& Error)
		{
			return lcMcpToolResult::Error(QString::fromLatin1("Nothing was changed. Op %1: %2.").arg(QString::number(OpIndex), Error));
		};

		lcModel* OpModel = CurrentProject->GetMainModel();

		if (!PageSetup || Op.contains(QLatin1String("model")))
		{
			const lcResult<lcModel*> ModelResult = GetModelArgument(Op);

			if (!ModelResult)
				return lcMcpToolResult::Error(ModelResult.error());

			if (PageSetup && ModelResult.value() != OpModel)
				return MakeError(QString::fromLatin1("the page setup belongs to the main model '%1'").arg(OpModel->GetFileName()));

			OpModel = ModelResult.value();
		}

		if (!Model)
		{
			Model = OpModel;
			Data = Model->GetInstructionsData();
		}
		else if (Model != OpModel)
			return MakeError(QString::fromLatin1("it changes '%1', but an earlier op changes '%2'. Each model has its own undo history, so use one call for each model").arg(OpModel->GetFileName(), Model->GetFileName()));

		QString Error = lcMcpCheckOpArguments(Op);

		if (Error.isEmpty() && PageSetup)
			Error = lcMcpSetupPages(Op, Data.mSettings);
		else if (Error.isEmpty() && Type == QLatin1String("step"))
			Error = lcMcpEditInstructionsStep(Op, Model, Data);
		else if (Error.isEmpty() && Type == QLatin1String("callout"))
		{
			std::vector<lcStep> Steps;

			Error = lcMcpEditCallout(Op, Model, Data, Steps);
			ChangedSteps.insert(Steps.begin(), Steps.end());
		}
		else if (Error.isEmpty() && Type == QLatin1String("clear"))
			Data.ClearSteps();
		else if (Error.isEmpty())
			Error = lcMcpMoveItems(Op, Model, Data);

		if (Error.isEmpty() && PageSetup)
		{
			Error = Data.mSettings.GetError();

			if (Error.endsWith(QLatin1Char('.')))
				Error.chop(1);
		}

		if (!Error.isEmpty())
			return MakeError(Error);

		if (const QJsonValue Step = Op.value(QLatin1String("step")); Step.isDouble())
			ChangedSteps.insert(static_cast<lcStep>(Step.toDouble()));
	}

	const bool Changed = !(Data == Model->GetInstructionsData());

	if (Changed)
	{
		Model->SetInstructionsDataAction(Data, lcInstructions::tr("Edit Instructions"));
		lcMcpModelChanged(Model);
	}

	const lcInstructions Instructions(lcGetActiveProject());
	std::set<int> Pages;
	QString Text = QString::fromLatin1(Changed ? "Changed the instructions of %1, as one undo step of this model." : "The instructions of %1 already are like this, nothing was changed.").arg(Model->GetFileName());
	QJsonObject Result{ { "changed", Changed }, { "model", Model->GetFileName() }, { "page_count", static_cast<double>(Instructions.GetPages().size()) } };

	if (!Instructions.GetPages().empty())
		for (const lcStep Step : ChangedSteps)
			Pages.insert(static_cast<int>(Instructions.FindPage(Model, Step)) + 1);

	Text += QString::fromLatin1(" There are %1 pages now.").arg(Instructions.GetPages().size());

	QJsonArray PageArray;
	QStringList PageTexts;

	for (const int Page : Pages)
	{
		PageArray.append(Page);
		PageTexts.append(QString::number(Page));
	}

	Result.insert(QLatin1String("pages"), PageArray);

	if (!PageTexts.isEmpty())
		Text += QString::fromLatin1(" The steps are on these pages: %1.").arg(PageTexts.join(QLatin1String(", ")));

	Text += QLatin1Char('\n');
	lcMcpAddWarnings(lcMcpGetInstructionsWarnings(Instructions), Text, Result);

	return lcMcpToolResult::Success(Text, Result);
}

// Draws one page each time the event loop runs. The window and the tools that read can work in between, because the pictures of a page set everything that they
// need from OpenGL, restore the step of the model, and the renderer isn't shared. The models and the pages must stay the same, so any change ends the tool.
class lcMcpExportTask : public lcMcpTask
{
public:
	using lcGuard = std::function<lcMcpToolResult(const std::function<lcMcpToolResult()>& Function)>;

	lcMcpExportTask(std::unique_ptr<const lcInstructions> Instructions, lcInstructionsExport::lcFormat Format, const QString& FileName, const lcInstructionsExportOptions& Options)
		: mInstructions(std::move(Instructions)), mRenderer(*mInstructions), mExport(std::make_unique<lcInstructionsExport>(mRenderer, Format, FileName, Options))
	{
		const lcProjectNotifier* const Notifier = gApplication->GetProjectNotifier();

		mTimer.setSingleShot(true);
		connect(&mTimer, &QTimer::timeout, this, &lcMcpExportTask::Continue);
		connect(Notifier, &lcProjectNotifier::ModelChanged, this, &lcMcpExportTask::ProjectChanged);
		connect(Notifier, &lcProjectNotifier::ModelsChanged, this, &lcMcpExportTask::ProjectChanged);
		connect(Notifier, &lcProjectNotifier::AppearanceChanged, this, &lcMcpExportTask::ProjectChanged);
		connect(Notifier, &lcProjectNotifier::ProjectClosing, this, [this]() { StopChanged(); });
	}

	// Each function uses the project, the first one runs all of the others.
	void Start(const lcGuard& Guard, const std::function<bool()>& IsProjectInUse, const std::function<lcMcpToolResult(const QStringList& Files)>& GetResult)
	{
		mGuard = Guard;
		mIsProjectInUse = IsProjectInUse;
		mGetResult = GetResult;
		mTimer.start(0);
	}

	lcMcpToolResult Run() override
	{
		mTimer.stop();

		return mGuard([this]()
		{
			const lcResult<void> Result = mExport->Run();
			const QStringList Files = mExport->GetFileNames();

			mExport.reset();

			return Result ? mGetResult(Files) : lcMcpToolResult::Error(Result.error());
		});
	}

	std::optional<lcProgress> GetProgress() const override
	{
		return mExport ? std::optional<lcProgress>({ mExport->GetDoneCount(), mExport->GetPageCount() }) : std::nullopt;
	}

protected:
	void Cancel() override
	{
		// Also deletes what was written.
		mTimer.stop();
		mExport.reset();
	}

	void Continue()
	{
		// Answering a message takes several turns of the event loop. They all fit in this pause, so a client waits for one page and not for one page each turn.
		// If the pause was much longer then something else needed the time, such as drawing the window, and there is another one.
		constexpr int PauseTime = 10;
		constexpr int MaxPauses = 10;
		constexpr int WaitTime = 50;

		if (mChanged)
		{
			StopChanged();
			return;
		}

		if (mIsProjectInUse())
		{
			mTimer.start(WaitTime);
			return;
		}

		if (mStarted && mPauseTimer.elapsed() > PauseTime * 2 && mPauseCount < MaxPauses)
		{
			mPauseCount++;
			mPauseTimer.start();
			mTimer.start(PauseTime);
			return;
		}

		const lcMcpToolResult Result = mGuard([this]()
		{
			const lcResult<void> Step = mStarted ? mExport->Continue() : mExport->Start();

			mStarted = true;

			if (!Step)
				return lcMcpToolResult::Error(Step.error());

			return mExport->IsFinished() ? mGetResult(mExport->GetFileNames()) : lcMcpToolResult::Success(QString());
		});

		if (Result.Ok && !mExport->IsFinished())
		{
			mPauseCount = 0;
			mPauseTimer.start();
			mTimer.start(PauseTime);
			return;
		}

		Cancel();
		Finish(Result);
	}

	// The signals are sent in the middle of a change.
	void ProjectChanged()
	{
		mChanged = true;
		mTimer.start(0);
	}

	void StopChanged()
	{
		Stop(QLatin1String("The project was changed in LeoCAD before export_instructions was done, so the pages wouldn't fit together. There is no file, try again."));
	}

	std::unique_ptr<const lcInstructions> mInstructions;
	lcInstructionsRenderer mRenderer;
	std::unique_ptr<lcInstructionsExport> mExport; // Null after it ended.
	lcGuard mGuard;
	std::function<bool()> mIsProjectInUse;
	std::function<lcMcpToolResult(const QStringList& Files)> mGetResult;
	QTimer mTimer;
	QElapsedTimer mPauseTimer;
	int mPauseCount = 0;
	bool mStarted = false;
	bool mChanged = false;
};

static lcMcpToolResult lcMcpMakeExportResult(const QStringList& Files, const QStringList& Warnings, const lcInstructionsExportOptions& Options)
{
	double Bytes = 0.0;

	for (const QString& File : Files)
		Bytes += static_cast<double>(QFileInfo(File).size());

	const int Count = Options.LastPage - Options.FirstPage + 1;
	QString Text = QString::fromLatin1("Exported %1 pages with %2 dpi to %3, %4 bytes\n").arg(QString::number(Count), QString::number(Options.Dpi),
		Files.size() > 1 ? QString::fromLatin1("%1 to %2").arg(Files.front(), QFileInfo(Files.back()).fileName()) : Files.front(), QString::number(Bytes, 'f', 0));

	QJsonObject Data{ { "files", QJsonArray::fromStringList(Files) }, { "pages", Count }, { "bytes", Bytes } };

	if (!Warnings.isEmpty())
		lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpStartedTool lcMcpCommands::ExportInstructions(const QJsonObject& Arguments)
{
	const QString Format = Arguments.value(QLatin1String("format")).toString();
	const bool Pdf = Format == QLatin1String("pdf");
	const QString Path = QDir::cleanPath(Arguments.value(QLatin1String("path")).toString());
	std::unique_ptr<const lcInstructions> Instructions = std::make_unique<const lcInstructions>(lcGetActiveProject());
	const int PageCount = static_cast<int>(Instructions->GetPages().size());
	lcInstructionsExportOptions Options;
	const auto MakeError = [](const QString& Error)
	{
		return lcMcpStartedTool{ lcMcpToolResult::Error(Error), nullptr };
	};

	// The names of the pictures have a number, the file without one can exist.
	QString PathError = lcMcpCheckOutputPath(Path, { Format }, Arguments.value(QLatin1String("overwrite")).toBool() || !Pdf);

	if (!PathError.isEmpty())
		return MakeError(PathError);

	if (!PageCount)
		return MakeError(lcMcpGetNoPagesError());

	const double FirstPage = Arguments.value(QLatin1String("first_page")).toDouble(1);
	const double LastPage = Arguments.value(QLatin1String("last_page")).toDouble(PageCount);

	if (FirstPage > PageCount || LastPage > PageCount || FirstPage > LastPage)
		return MakeError(QString::fromLatin1("There are no pages from %1 to %2, the last page is %3.").arg(QString::number(FirstPage), QString::number(LastPage), QString::number(PageCount)));

	Options.FirstPage = static_cast<int>(FirstPage);
	Options.LastPage = static_cast<int>(LastPage);
	Options.Dpi = Arguments.value(QLatin1String("dpi")).toInt(Pdf ? 300 : 150);
	Options.MaxTime = mMaxInstructionsTime;
	Options.Overwrite = Arguments.value(QLatin1String("overwrite")).toBool();

	const QString ExportPath = lcMcpResolveLinks(Path);
	QStringList Warnings;

	if (!Pdf)
	{
		Warnings = lcExportFolder::RestoreFiles(QFileInfo(ExportPath).dir()).GetMessages();

		for (const QString& File : lcInstructionsRenderer::GetPngFileNames(ExportPath, Options.FirstPage, Options.LastPage))
		{
			PathError = lcMcpCheckOutputPath(File, { Format }, Options.Overwrite);

			if (!PathError.isEmpty())
				return MakeError((QStringList(PathError) + Warnings).join(QLatin1Char('\n')));
		}
	}

	std::unique_ptr<lcMcpExportTask> Task = std::make_unique<lcMcpExportTask>(std::move(Instructions), Pdf ? lcInstructionsExport::lcFormat::Pdf : lcInstructionsExport::lcFormat::Png, ExportPath, Options);

	const auto Guard = [this, Warnings](const std::function<lcMcpToolResult()>& Function)
	{
		lcMcpToolResult Result = RunGuarded(QLatin1String("export_instructions"), lcMcpAccess::WriteFiles, Function);

		// The files that were brought back are there in any case.
		if (!Result.Ok)
			Result.Text = (QStringList(Result.Text) + Warnings).join(QLatin1Char('\n'));

		return Result;
	};

	Task->Start(Guard, &lcMcpCommands::IsProjectInUse, [Warnings, Options](const QStringList& Files) { return lcMcpMakeExportResult(Files, Warnings, Options); });

	return lcMcpStartedTool{ lcMcpToolResult(), std::move(Task) };
}
