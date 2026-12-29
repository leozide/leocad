#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_view.h"
#include "camera.h"
#include "group.h"
#include "piece.h"
#include "project.h"

constexpr int LC_MCP_MAX_TREE_ENTRIES = 1000;
constexpr qsizetype LC_MCP_MAX_LDRAW_SIZE = 4 * 1024 * 1024;

// Returns a value that is accepted by lcMcpParseColor().
QJsonValue lcMcpColorToJson(quint32 Code)
{
	if (!lcIsDirectColor(Code))
		return static_cast<double>(Code);

	return QString::fromLatin1("#%1").arg(QString::number(Code & 0x00ffffff, 16).toUpper(), 6, QLatin1Char('0'));
}

QString lcMcpColorToText(quint32 Code)
{
	return lcIsDirectColor(Code) ? lcMcpColorToJson(Code).toString() : QString::number(Code);
}

static void lcMcpAddParts(const lcPartsList& PartsList, QString& Text, QJsonObject& Data)
{
	struct PartsEntry
	{
		const lcPieceData* PieceData;
		int ColorIndex;
		int Count;
	};

	std::vector<PartsEntry> Entries;

	for (const auto& [PieceData, Colors] : PartsList)
		for (const auto& [ColorIndex, Count] : Colors)
			Entries.push_back(PartsEntry{ PieceData, ColorIndex, Count });

	std::sort(Entries.begin(), Entries.end(), [](const PartsEntry& First, const PartsEntry& Second)
	{
		if (const int Compare = strcmp(First.PieceData->m_strDescription, Second.PieceData->m_strDescription))
			return Compare < 0;

		if (const int Compare = strcmp(First.PieceData->mFileName, Second.PieceData->mFileName))
			return Compare < 0;

		return gColorList[First.ColorIndex].Code < gColorList[Second.ColorIndex].Code;
	});

	QJsonArray Parts;

	Text += QLatin1String("Count | part | description | color\n");

	for (const PartsEntry& Entry : Entries)
	{
		const lcColor& Color = gColorList[Entry.ColorIndex];
		const QString Part = QString::fromLatin1(Entry.PieceData->mFileName);
		const QString Description = Entry.PieceData->GetDescription();
		const QString ColorName = QString::fromLatin1(Color.Name);
		const bool Custom = Entry.PieceData->GetInlinePart() != nullptr;
		const lcPieceData* const BasePart = Entry.PieceData->GetBasePart();

		Text += QString::number(Entry.Count) + QLatin1String(" | ") + Part + QLatin1String(" | ") + Description + QLatin1String(" | ") + lcMcpColorToText(Color.Code) + QLatin1Char(' ') + ColorName;
		Text += BasePart ? QString::fromLatin1(" | custom print of %1").arg(QLatin1String(BasePart->mFileName)) : (Custom ? QLatin1String(" | custom part, drawn in the project") : QLatin1String(""));
		Text += QLatin1Char('\n');

		QJsonObject PartObject{ { "part", Part }, { "description", Description }, { "color", lcMcpColorToJson(Color.Code) }, { "color_name", ColorName }, { "count", Entry.Count } };

		if (Custom)
			PartObject.insert(QLatin1String("custom"), true);

		if (BasePart)
			PartObject.insert(QLatin1String("base_part"), QLatin1String(BasePart->mFileName));

		Parts.append(PartObject);
	}

	Data.insert(QLatin1String("parts"), Parts);
}

// Describes the models referenced by a list of pieces. Models that are used more than once are only expanded the first time.
class lcMcpModelTree
{
public:
	using Counts = std::map<const lcModel*, int>;

	static void CountModel(const lcPiece* Piece, Counts& ModelCounts)
	{
		if (const lcModel* Model = lcMcpGetPieceDataModel(Piece->mPieceData.Get()))
			ModelCounts[Model]++;
	}

	// Number of parts in a model including its submodels.
	double GetPartCount(const lcModel* Model)
	{
		const auto Existing = mPartCounts.find(Model);

		if (Existing != mPartCounts.end())
			return Existing->second;

		double PartCount = 0.0;

		if (Model->IsInlinePart())
			PartCount = 1.0;
		else
		{
			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				const lcModel* Child = lcMcpGetPieceDataModel(Piece->mPieceData.Get());

				PartCount += Child ? GetPartCount(Child) : 1.0;
			}
		}

		mPartCounts.emplace(Model, PartCount);

		return PartCount;
	}

	QJsonArray AddModels(const Counts& ModelCounts, int Depth, QString& Text)
	{
		std::vector<std::pair<const lcModel*, int>> Models(ModelCounts.begin(), ModelCounts.end());

		std::sort(Models.begin(), Models.end(), [](const std::pair<const lcModel*, int>& First, const std::pair<const lcModel*, int>& Second)
		{
			return First.first->GetFileName() < Second.first->GetFileName();
		});

		QJsonArray Entries;

		for (const auto& [Model, Count] : Models)
		{
			if (mEntryCount == LC_MCP_MAX_TREE_ENTRIES)
			{
				mTruncated = true;
				break;
			}

			mEntryCount++;

			const bool Repeated = !mExpanded.insert(Model).second;
			const double PartCount = GetPartCount(Model);
			QJsonObject Entry{ { "model", Model->GetFileName() }, { "count", Count }, { "pieces", static_cast<double>(Model->GetPieces().size()) }, { "total_parts", PartCount } };

			Text += QString(Depth * 2, QLatin1Char(' ')) + QString::fromLatin1("%1 x ").arg(Count) + Model->GetFileName();
			Text += QString::fromLatin1(": %1 pieces, %2 parts with submodels").arg(QString::number(Model->GetPieces().size()), QString::number(PartCount, 'f', 0));

			if (Model->IsInlinePart())
			{
				Text += QLatin1String(" (drawn part)\n");
				Entry.insert(QLatin1String("inline_part"), true);
			}
			else if (Repeated)
			{
				Text += QLatin1String(" (see above)\n");
				Entry.insert(QLatin1String("repeated"), true);
			}
			else
			{
				Text += QLatin1Char('\n');

				Counts ChildCounts;

				for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
					CountModel(Piece.get(), ChildCounts);

				Entry.insert(QLatin1String("submodels"), AddModels(ChildCounts, Depth + 1, Text));
			}

			Entries.append(Entry);
		}

		return Entries;
	}

	bool IsTruncated() const
	{
		return mTruncated;
	}

protected:
	std::unordered_map<const lcModel*, double> mPartCounts;
	std::unordered_set<const lcModel*> mExpanded;
	int mEntryCount = 0;
	bool mTruncated = false;
};

static void lcMcpAddModelSummary(const lcModel* Model, const std::vector<std::pair<const lcPiece*, lcMatrix44>>& Pieces, QString& Text, QJsonObject& Data)
{
	// Bounding boxes are only known after the parts are loaded.
	Model->WaitForAssets();

	lcPartsList PartsList;
	lcMcpModelTree::Counts ModelCounts;
	std::set<QString> MissingParts;
	lcMcpModelTree Tree;
	double PartCount = 0.0;

	lcBoundingBox Box;
	Box.Min = lcVector3(FLT_MAX, FLT_MAX, FLT_MAX);
	Box.Max = lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	for (const auto& [Piece, Matrix] : Pieces)
	{
		const lcPieceData* PieceData = Piece->mPieceData.Get();
		const lcModel* PieceModel = lcMcpGetPieceDataModel(PieceData);

		PartsList[PieceData][Piece->GetColorIndex()]++;
		lcMcpModelTree::CountModel(Piece, ModelCounts);
		PartCount += PieceModel ? Tree.GetPartCount(PieceModel) : 1.0;

		if (PieceModel)
		{
			PieceData->CompareBoundingBox(Matrix, Box.Min, Box.Max);
			continue;
		}

		if (PieceData->GetAssetState() == lcAssetState::Failed)
			MissingParts.insert(Piece->GetID());

		lcVector3 Corners[8];
		lcGetBoxCorners(Piece->GetBoundingBox(), Corners);

		for (const lcVector3& Corner : Corners)
		{
			const lcVector3 Point = lcMul31(Corner, Matrix);

			Box.Min = lcMin(Box.Min, Point);
			Box.Max = lcMax(Box.Max, Point);
		}
	}

	if (Model->IsInlinePart())
	{
		PartCount = 1.0;
		Box.Min = lcMin(Box.Min, Model->GetPieceData()->GetBoundingBox().Min);
		Box.Max = lcMax(Box.Max, Model->GetPieceData()->GetBoundingBox().Max);
		Text += QLatin1String("This model is a drawn part.\n");
		Data.insert(QLatin1String("inline_part"), true);
	}

	Text += QString::fromLatin1("Parts including the contents of submodels: %1\n").arg(PartCount, 0, 'f', 0);
	Data.insert(QLatin1String("total_parts"), PartCount);

	lcMcpAddBoundingBox(Box, Text, Data);

	if (!MissingParts.empty())
	{
		QStringList Missing;

		for (const QString& MissingPart : MissingParts)
			Missing.append(MissingPart);

		Text += QLatin1String("Parts that are missing from the library or failed to load, shown as a placeholder: ") + Missing.join(QLatin1String(", ")) + QLatin1Char('\n');
		Data.insert(QLatin1String("missing_parts"), QJsonArray::fromStringList(Missing));
	}

	Text += QLatin1String("\nPieces placed directly in this model:\n");
	lcMcpAddParts(PartsList, Text, Data);

	if (!ModelCounts.empty())
		Text += QLatin1String("\nSubmodels:\n");

	Data.insert(QLatin1String("submodels"), Tree.AddModels(ModelCounts, 0, Text));

	if (Tree.IsTruncated())
	{
		Text += QString::fromLatin1("The list of submodels was cut after %1 entries, use the model argument to look at a part of it.\n").arg(LC_MCP_MAX_TREE_ENTRIES);
		Data.insert(QLatin1String("submodels_truncated"), true);
	}
}

static void lcMcpAddPieces(const std::vector<std::pair<const lcPiece*, lcMatrix44>>& Pieces, size_t Offset, size_t Limit, QString& Text, QJsonObject& Data)
{
	const std::array<float, 9> Identity = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
	const size_t Begin = std::min(Offset, Pieces.size());
	const size_t End = Begin + std::min(Limit, Pieces.size() - Begin);
	QJsonArray PieceArray;

	Data.insert(QLatin1String("offset"), static_cast<double>(Offset));
	Data.insert(QLatin1String("count"), static_cast<double>(End - Begin));

	if (Begin == End)
		Text += Pieces.empty() ? QLatin1String("No pieces.\n") : QLatin1String("No pieces at this offset.\n");
	else
	{
		Text += QString::fromLatin1("Showing pieces %1 to %2 of %3").arg(QString::number(Begin + 1), QString::number(End), QString::number(Pieces.size()));

		if (End < Pieces.size())
		{
			Text += QString::fromLatin1(", use offset %1 to continue").arg(End);
			Data.insert(QLatin1String("next_offset"), static_cast<double>(End));
		}

		Text += QLatin1String(".\nid | part | color | step | x y z | rotation matrix a b c d e f g h i, omitted if not rotated | flags\n");
	}

	for (size_t PieceIndex = Begin; PieceIndex < End; PieceIndex++)
	{
		const lcPiece* Piece = Pieces[PieceIndex].first;
		const lcMcpTransform Transform = lcMcpTransformFromMatrix(Pieces[PieceIndex].second);
		const QJsonArray Rotation = lcMcpFloatsToJson(Transform.Rotation, 6);
		const uint32_t Id = static_cast<uint32_t>(Piece->GetId());

		QJsonObject PieceObject{
			{ "id", static_cast<double>(Id) },
			{ "part", Piece->GetID() },
			{ "color", lcMcpColorToJson(Piece->GetColorCode()) },
			{ "step", static_cast<double>(Piece->GetStepShow()) },
			{ "position", lcMcpFloatsToJson(Transform.Position, 4) },
			{ "rotation", Rotation },
			{ "hidden", Piece->IsHidden() }
		};

		Text += QString::number(Id) + QLatin1String(" | ") + Piece->GetID() + QLatin1String(" | ") + lcMcpColorToText(Piece->GetColorCode()) + QLatin1String(" | ") + QString::number(Piece->GetStepShow()) + QLatin1String(" | ") + lcMcpFloatsToText(Transform.Position, 4);

		if (Rotation != lcMcpFloatsToJson(Identity, 6))
			Text += QLatin1String(" | ") + lcMcpFloatsToText(Transform.Rotation, 6);

		if (Piece->GetStepHide() != LC_STEP_MAX)
		{
			Text += QString::fromLatin1(" | hidden from step %1").arg(Piece->GetStepHide());
			PieceObject.insert(QLatin1String("step_hide"), static_cast<double>(Piece->GetStepHide()));
		}

		if (Piece->IsHidden())
			Text += QLatin1String(" | hidden");

		if (const lcGroup* Group = Piece->GetGroup())
		{
			Text += QLatin1String(" | group ") + Group->mName;
			PieceObject.insert(QLatin1String("group"), Group->mName);
		}

		Text += QLatin1Char('\n');
		PieceArray.append(PieceObject);
	}

	Data.insert(QLatin1String("pieces"), PieceArray);
}

lcMcpToolResult lcMcpCommands::ListModels(const QJsonObject& Arguments)
{
	Q_UNUSED(Arguments);

	const lcResult<lcModel*> ActiveModel = GetModelArgument(QJsonObject());

	if (!ActiveModel)
		return lcMcpToolResult::Error(ActiveModel.error());

	QString Text;
	const QJsonArray Models = lcMcpAddModels(lcGetActiveProject(), Text);

	return lcMcpToolResult::Success(Text, QJsonObject{ { "models", Models } });
}

lcMcpToolResult lcMcpCommands::GetModel(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	const lcModel* Model = ModelResult.value();
	const QJsonValue StepValue = Arguments.value(QLatin1String("step"));
	const lcStep Step = static_cast<lcStep>(StepValue.toDouble(0.0));
	const QString StepError = lcMcpCheckStep(Model, Step);

	if (!StepError.isEmpty())
		return lcMcpToolResult::Error(StepError);

	std::vector<std::pair<const lcPiece*, lcMatrix44>> Pieces;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		if (!Step)
			Pieces.emplace_back(Piece.get(), Piece->mModelWorld);
		else if (Piece->GetStepShow() <= Step && Piece->GetStepHide() > Step)
			Pieces.emplace_back(Piece.get(), Piece->GetWorldMatrixAtStep(Step));
	}

	QString Text = QLatin1String("Model: ") + Model->GetFileName() + QLatin1Char('\n');
	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "total", static_cast<double>(Pieces.size()) },
		{ "current_step", static_cast<double>(Model->GetCurrentStep()) },
		{ "steps", static_cast<double>(Model->GetStepCount()) }
	};

	Text += QString::fromLatin1("Current step: %1 of %2\n").arg(QString::number(Model->GetCurrentStep()), QString::number(Model->GetStepCount()));

	if (Step)
	{
		Text += QString::fromLatin1("Pieces at step %1: %2\n").arg(QString::number(Step), QString::number(Pieces.size()));
		Data.insert(QLatin1String("step"), static_cast<double>(Step));
	}
	else
		Text += QString::fromLatin1("Pieces: %1\n").arg(Pieces.size());

	if (Arguments.value(QLatin1String("summary")).toBool())
		lcMcpAddModelSummary(Model, Pieces, Text, Data);
	else
	{
		const size_t Offset = static_cast<size_t>(Arguments.value(QLatin1String("offset")).toDouble(0.0));
		const size_t Limit = static_cast<size_t>(Arguments.value(QLatin1String("limit")).toInt(LC_MCP_PIECES_DEFAULT_LIMIT));

		lcMcpAddPieces(Pieces, Offset, Limit, Text, Data);
	}

	return lcMcpToolResult::Success(Text, Data);
}

// Embedded pictures would be most of the text, and put_model doesn't accept them.
static QByteArray lcMcpRemovePictures(const QByteArray& LDraw)
{
	QByteArray Text;
	bool InPicture = false;

	Text.reserve(LDraw.size());

	for (int Begin = 0; Begin < LDraw.size();)
	{
		const int LineEnd = static_cast<int>(LDraw.indexOf('\n', Begin));
		const int End = LineEnd == -1 ? static_cast<int>(LDraw.size()) : LineEnd + 1;
		const QByteArray Line = QByteArray::fromRawData(LDraw.constData() + Begin, End - Begin);

		if (Line.startsWith("0 !DATA"))
			InPicture = true;
		else if (!Line.startsWith("0 !:"))
			InPicture = false;

		if (!InPicture)
			Text += Line;

		Begin = End;
	}

	return Text;
}

lcMcpToolResult lcMcpCommands::GetLDraw(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> Model = GetModelArgument(Arguments);

	if (!Model)
		return lcMcpToolResult::Error(Model.error());

	const lcResult<QByteArray> LDraw = lcGetActiveProject()->SerializeModel(Model.value(), false, 0, lcModelSaveMode::Document, false);

	if (!LDraw)
		return lcMcpToolResult::Error(LDraw.error());

	QByteArray Text = lcMcpRemovePictures(LDraw.value());

	if (Text.size() > LC_MCP_MAX_LDRAW_SIZE)
		return lcMcpToolResult::Error(QString::fromLatin1("The model is too large to return as text (%1 bytes, the limit is %2). Use get_model with summary, or with offset and limit.").arg(QString::number(Text.size()), QString::number(LC_MCP_MAX_LDRAW_SIZE)));

	Text.replace("\r\n", "\n");

	// No structured data because it would only repeat the text.
	return lcMcpToolResult::Success(QString::fromUtf8(Text));
}

lcMcpToolResult lcMcpCommands::GetPartsList(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	const lcModel* Model = ModelResult.value();
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble(0.0));
	const bool Check = Arguments.value(QLatin1String("check")).toBool();
	const QString StepError = lcMcpCheckStep(Model, Step);

	if (!StepError.isEmpty())
		return lcMcpToolResult::Error(StepError);

	if (Step && Check)
		return lcMcpToolResult::Error(QLatin1String("check only works for a complete model, leave out step."));

	const lcResult<void> PartCount = Step ? lcResult<void>() : Project::CheckPartCount(Model);

	if (!PartCount)
		return lcMcpToolResult::Error(PartCount.error());

	lcPartsList PartsList;

	if (Step)
		Model->GetPartsListForStep(Step, gDefaultColor, PartsList, false);
	else
		Model->GetPartsList(gDefaultColor, true, false, PartsList);

	double Total = 0.0;

	for (const auto& [PieceData, Colors] : PartsList)
		for (const auto& [ColorIndex, Count] : Colors)
			Total += Count;

	QString Text = QLatin1String("Model: ") + Model->GetFileName() + QLatin1Char('\n');
	QJsonObject Data{ { "model", Model->GetFileName() }, { "total", Total } };

	if (Step)
	{
		Text += QString::fromLatin1("Parts added in step %1: %2\n").arg(QString::number(Step), QString::number(Total, 'f', 0));
		Data.insert(QLatin1String("step"), static_cast<double>(Step));
	}
	else
		Text += QString::fromLatin1("Parts: %1\n").arg(QString::number(Total, 'f', 0));

	lcMcpAddParts(PartsList, Text, Data);

	if (Check)
		lcMcpAddWantedList(lcCheckBrickLink(Model), Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpToolResult lcMcpCommands::GetSnapshot(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	lcModel* Model = ModelResult.value();

	const int Width = Arguments.value(QLatin1String("width")).toInt(LC_MCP_SNAPSHOT_DEFAULT_WIDTH);
	const int Height = Arguments.value(QLatin1String("height")).toInt(LC_MCP_SNAPSHOT_DEFAULT_HEIGHT);
	const lcStep Step = static_cast<lcStep>(Arguments.value(QLatin1String("step")).toDouble(Model->GetCurrentStep()));
	const QString StepError = lcMcpCheckStep(Model, Step);

	if (!StepError.isEmpty())
		return lcMcpToolResult::Error(StepError);

	const QJsonValue ViewpointName = Arguments.value(QLatin1String("viewpoint"));
	const lcView* View = gMainWindow ? gMainWindow->GetActiveView() : nullptr;
	bool Zoom = Arguments.value(QLatin1String("zoom_extents")).toBool(true);
	lcCamera Camera(true);

	if (!ViewpointName.isUndefined())
		Camera.SetViewpoint(lcCamera::GetViewpoint(ViewpointName.toString()));
	else if (View && View->GetModel() == Model)
		View->CopyCameraPosition(&Camera);
	else
	{
		Camera.SetViewpoint(lcViewpoint::Home);
		Zoom = true;
	}

	lcBackgroundOptions Background;
	Background.Mode = lcBackgroundMode::Opaque;

	size_t VisibleCount = 0;
	double PartCount = 0.0;
	lcMcpModelTree Tree;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		if (!Piece->IsVisible(Step))
			continue;

		const lcModel* PieceModel = lcMcpGetPieceDataModel(Piece->mPieceData.Get());

		VisibleCount++;
		PartCount += PieceModel ? Tree.GetPartCount(PieceModel) : 1.0;
	}

	const QJsonValue Edges = Arguments.value(QLatin1String("edges"));
	const bool PartsTooSmall = Zoom && static_cast<double>(Width) * Height < PartCount * LC_MCP_SNAPSHOT_EDGE_PIXELS;
	lcRenderOptions Options;

	if (Edges.isBool())
		Options.DrawEdgeLines = Edges.toBool();
	else if (PartsTooSmall)
		Options.DrawEdgeLines = false;

	const bool Exact = Arguments.value(QLatin1String("detail")).toString() == QLatin1String("exact");
	lcRenderInfo Info;

	Options.Simplify = !Exact;
	Options.LimitCost = true;

	const lcResult<QImage> Image = Model->RenderStepImage(Zoom, Width, Height, Step, &Camera, Background, Options, &Info);

	if (!Image && Info.LeftOutCount)
		return lcMcpToolResult::Error(QLatin1String("The model has too many parts for a picture with all details. Leave out detail, or use another model of the project."));

	if (!Image)
		return lcMcpToolResult::Error(QLatin1String("Could not render the model: ") + Image.error());

	QByteArray Bytes;
	QBuffer Buffer(&Bytes);

	if (!Buffer.open(QIODevice::WriteOnly) || !Image.value().save(&Buffer, "PNG"))
		return lcMcpToolResult::Error(QLatin1String("Could not create the PNG image."));

	QString Text = QString::fromLatin1("%1 at step %2 of %3, %4 visible pieces, %5x%6 pixels").arg(Model->GetFileName(), QString::number(Step), QString::number(Model->GetStepCount()), QString::number(VisibleCount), QString::number(Width), QString::number(Height));

	if (!ViewpointName.isUndefined())
		Text += QLatin1String(", viewpoint ") + ViewpointName.toString();

	if (!Edges.isBool() && PartsTooSmall)
		Text += QString::fromLatin1(", without edge lines because the image is small for %1 parts").arg(QString::number(PartCount, 'f', 0));

	if (Info.LimitLevel > 1)
		Text += QLatin1String(", simplified because there is too much to draw: many parts have no studs and lines, and can have the average color of several parts");
	else if (Info.Simplified)
		Text += QLatin1String(", simplified because the model is large: parts that are only a few pixels large have no studs and lines, and can have the average color of several parts");

	if (Info.Simplified && !Info.LeftOutCount)
		Text += QLatin1String(". Use detail \"exact\" for a picture with all details");

	if (Info.SkippedCopies)
		Text += QLatin1String(". Copies in the same place were drawn once, which looks the same");

	QJsonObject Data
	{
		{ QLatin1String("simplified"), Info.Simplified },
		{ QLatin1String("limit_level"), Info.LimitLevel },
		{ QLatin1String("copies_drawn_once"), Info.SkippedCopies },
		{ QLatin1String("left_out_pieces"), Info.LeftOutCount }
	};

	if (Info.LeftOutCount)
	{
		const std::optional<double> Seconds = lcView::GetExactImageSeconds(*Model, Camera, QSize(Width, Height), Step, Options);

		Text += QString::fromLatin1(". %1 pieces are missing in this picture, the smallest ones first. ").arg(Info.LeftOutCount);

		if (Seconds)
		{
			const int RoundedSeconds = qMax(qRound(Seconds.value()), 1);

			Text += QString::fromLatin1("Use detail \"exact\" for all of them, which may take about %1 seconds").arg(RoundedSeconds);
			Data.insert(QLatin1String("exact_seconds"), RoundedSeconds);
		}
		else
			Text += QLatin1String("There are too many of them for detail \"exact\", use another model of the project to see them");
	}

	// Nothing needs to be said about pictures with everything in them.
	const bool Reduced = Info.Simplified || Info.LimitLevel;
	lcMcpToolResult Result = lcMcpToolResult::Success(Text + QLatin1Char('\n'), Reduced ? QJsonValue(Data) : QJsonValue());

	Result.Images.push_back(lcMcpImage{ QLatin1String("image/png"), Bytes });

	return Result;
}
