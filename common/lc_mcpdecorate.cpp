#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "lc_imagereader.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_partdecorator.h"
#include "lc_piecedata.h"
#include "project.h"

static lcResult<lcPartDecorator> lcMcpOpenDecorator(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("part")).toString().trimmed();
	const lcPieceDataRef PieceData(lcMcpFindPieceData(Name, lcGetActiveProject()));

	if (!PieceData)
		return lcUnexpected(QString::fromLatin1("Unknown part '%1', use search_parts to find a part.").arg(Name));

	if (!PieceData->IsLibraryPiece())
	{
		if (const lcPieceData* BasePart = PieceData->GetBasePart())
			return lcUnexpected(QString::fromLatin1("'%1' is decorated already, decorate %2 again instead.").arg(Name, QLatin1String(BasePart->mFileName)));

		return lcUnexpected(QString::fromLatin1("'%1' is not in the parts library, only parts of the library can be decorated.").arg(Name));
	}

	return lcPartDecorator::Open(lcGetPiecesLibrary(), PieceData.Get());
}

static QJsonObject lcMcpFaceToJson(const lcPartFace& Face)
{
	const auto ToJson = [](const lcVector3& Vector) { return lcMcpFloatsToJson(std::array<float, 3>{ Vector.x, Vector.y, Vector.z }, 4); };

	return QJsonObject{ { "id", Face.Id }, { "width", lcMcpFloatsToJson(std::array<float, 1>{ Face.Width }, 2)[0] }, { "height", lcMcpFloatsToJson(std::array<float, 1>{ Face.Height }, 2)[0] },
		{ "center", ToJson(Face.Center) }, { "normal", ToJson(Face.Normal) }, { "up", ToJson(Face.Up) } };
}

lcMcpToolResult lcMcpCommands::ListPartFaces(const QJsonObject& Arguments)
{
	const lcResult<lcPartDecorator> Decorator = lcMcpOpenDecorator(Arguments);

	if (!Decorator)
		return lcMcpToolResult::Error(Decorator.error());

	const lcPartFaces& Faces = Decorator.value().GetFaces();
	const QString Part = Decorator.value().GetBase();
	QString Text = Part + QLatin1String(" | ") + Decorator.value().GetDescription() + QLatin1Char('\n');
	QJsonArray Array;

	for (const lcPartFace& Face : Faces.Faces)
	{
		const std::array<float, 2> Size{ Face.Width, Face.Height };
		const std::array<float, 3> Center{ Face.Center.x, Face.Center.y, Face.Center.z };
		const std::array<float, 3> Normal{ Face.Normal.x, Face.Normal.y, Face.Normal.z };

		Text += QString::fromLatin1("%1 | width and height %2 | center %3 | normal %4\n").arg(Face.Id, lcMcpFloatsToText(Size, 2), lcMcpFloatsToText(Center, 4), lcMcpFloatsToText(Normal, 4));
		Array.append(lcMcpFaceToJson(Face));
	}

	if (Faces.Faces.empty())
		Text += QLatin1String("No flat face for a picture.\n");

	if (Faces.Curved)
		Text += QLatin1String("The curved faces of the part are left out, they can't be decorated.\n");

	return lcMcpToolResult::Success(Text, QJsonObject{ { "part", Part }, { "description", Decorator.value().GetDescription() }, { "faces", Array }, { "has_curved_faces", Faces.Curved } });
}

static lcResult<QImage> lcMcpReadPicture(const QJsonObject& Arguments)
{
	const QJsonValue PathValue = Arguments.value(QLatin1String("image_path"));
	const QJsonValue Base64Value = Arguments.value(QLatin1String("image_base64"));

	if (PathValue.isUndefined() == Base64Value.isUndefined())
		return lcUnexpected(QLatin1String("Use either image_path or image_base64."));

	if (!Base64Value.isUndefined())
	{
		const QByteArray Text = Base64Value.toString().toLatin1();
		lcEmbeddedData Data;

		Data.EncodedData = Text.simplified().replace(' ', QByteArray());

		if (!Data.HasValidEncoding())
			return lcUnexpected(QLatin1String("image_base64 isn't valid Base64 text."));

		const QByteArray Bytes = QByteArray::fromBase64(Data.EncodedData);

		if (Bytes.size() > LC_MCP_MAX_PICTURE_SIZE)
			return lcUnexpected(QString::fromLatin1("image_base64 has more than %1 MiB, use image_path for larger files.").arg(LC_MCP_MAX_PICTURE_SIZE / (1024 * 1024)));

		return lcReadUntrustedImage(Bytes);
	}

	const QString Path = QDir::cleanPath(PathValue.toString());
	const QString PathError = lcMcpCheckPath(Path, { QLatin1String("png"), QLatin1String("jpg"), QLatin1String("jpeg") });

	if (!PathError.isEmpty())
		return lcUnexpected(PathError);

	QFile File(lcMcpResolveLinks(Path));

	if (!QFileInfo(File).isFile())
		return lcUnexpected(QString::fromLatin1("The file '%1' does not exist.").arg(Path));

	if (!File.open(QIODevice::ReadOnly))
		return lcUnexpected(QString::fromLatin1("The file '%1' can't be read.").arg(Path));

	return lcReadUntrustedImage(File);
}

lcMcpToolResult lcMcpCommands::DecoratePart(const QJsonObject& Arguments)
{
	const lcResult<lcPartDecorator> Decorator = lcMcpOpenDecorator(Arguments);

	if (!Decorator)
		return lcMcpToolResult::Error(Decorator.error());

	lcDecoration Decoration;
	const QString Fit = Arguments.value(QLatin1String("fit")).toString();
	const QJsonValue Position = Arguments.value(QLatin1String("position"));
	const QJsonValue Color = Arguments.value(QLatin1String("color"));

	Decoration.Name = Arguments.value(QLatin1String("name")).toString();
	Decoration.Title = Arguments.value(QLatin1String("title")).toString();
	Decoration.Fit = Fit == QLatin1String("cover") ? lcDecorationFit::Cover : (Fit == QLatin1String("stretch") ? lcDecorationFit::Stretch : lcDecorationFit::Contain);
	Decoration.Scale = Arguments.value(QLatin1String("scale")).toDouble(1.0);
	Decoration.Rotation = Arguments.value(QLatin1String("rotation")).toDouble(0.0);

	if (!Position.isUndefined())
	{
		if (Position.toArray().size() != 2)
			return lcMcpToolResult::Error(QLatin1String("position must have two numbers from 0 to 1."));

		Decoration.Position = QPointF(Position.toArray()[0].toDouble(), Position.toArray()[1].toDouble());
	}

	if (!Decoration.Name.isEmpty())
	{
		const QString NameError = lcMcpCheckModelName(Decoration.Name);

		if (!NameError.isEmpty())
			return lcMcpToolResult::Error(NameError);

		if (!Decoration.Name.endsWith(QLatin1String(".dat"), Qt::CaseInsensitive))
			return lcMcpToolResult::Error(QLatin1String("The name of a part must end in .dat."));
	}

	if (lcMcpHasControlCharacters(Decoration.Title))
		return lcMcpToolResult::Error(QLatin1String("title can't contain control characters."));

	// Without a title the part gets a default one, but not if there is something wrong with the title.
	if (Arguments.contains(QLatin1String("title")))
		if (const lcResult<void> Result = lcPartDecorator::CheckTitle(Decoration.Title); !Result)
			return lcMcpToolResult::Error(QLatin1String("Invalid title: ") + Result.error());

	int ColorIndex = -1;

	if (!Color.isUndefined())
	{
		const lcResult<int> ColorResult = lcMcpParseColor(Color);

		if (!ColorResult)
			return lcMcpToolResult::Error(ColorResult.error());

		ColorIndex = ColorResult.value();
	}

	lcResult<QImage> Picture = lcMcpReadPicture(Arguments);

	if (!Picture)
		return lcMcpToolResult::Error(Picture.error());

	Decoration.Image = std::move(Picture.value());

	const lcResult<lcDecoratedPart> Part = Decorator.value().Create(Arguments.value(QLatin1String("face")).toString(), Decoration);

	if (!Part)
		return lcMcpToolResult::Error(Part.error());

	const size_t ModelCount = lcGetActiveProject()->GetModels().size();
	const lcResult<std::vector<lcModel*>> Models = lcMcpApplyModelChange([&Part, &Arguments]() -> lcResult<std::vector<lcModel*>>
	{
		const lcResult<lcModel*> Model = lcGetActiveProject()->AddDecoratedPart(Part.value(), Arguments.value(QLatin1String("replace")).toBool());

		if (!Model)
			return lcUnexpected(Model.error());

		return std::vector<lcModel*>{ Model.value() };
	});

	if (!Models)
		return lcMcpToolResult::Error(Models.error());

	const QString Name = Models.value().front()->GetFileName();
	const bool Created = lcGetActiveProject()->GetModels().size() != ModelCount;
	QJsonObject Op{ { "op", "add" }, { "part", Name } };

	if (ColorIndex != -1)
		Op.insert(QLatin1String("color"), lcMcpColorToJson(gColorList[ColorIndex].Code));

	const QJsonObject Data{ { "part", Name }, { "base_part", Part.value().Base }, { "description", Part.value().Title }, { "created", Created }, { "face", lcMcpFaceToJson(Part.value().Face) }, { "op", Op } };
	const QString OpText = QString::fromUtf8(QJsonDocument(Op).toJson(QJsonDocument::Compact));

	return lcMcpToolResult::Success(QString::fromLatin1("The part %1 is %2 with the picture on the face %3. It isn't in a model yet: place it with edit_model, for example with the op %4 and a position, or use op set to change the part of pieces. Look at it with get_snapshot.\n")
		.arg(Name, Part.value().Base, Part.value().Face.Id, OpText), Data);
}
