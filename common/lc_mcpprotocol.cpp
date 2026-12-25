#include "lc_global.h"
#include "lc_mcpprotocol.h"

// Most recent version first.
static const char* const gSupportedProtocolVersions[] = { "2025-06-18", "2025-03-26", "2024-11-05" };

lcMcpToolResult lcMcpToolResult::Success(const QString& Text, const QJsonValue& Data)
{
	lcMcpToolResult Result;

	Result.Ok = true;
	Result.Text = Text;
	Result.Data = Data;

	return Result;
}

lcMcpToolResult lcMcpToolResult::Error(const QString& Text)
{
	lcMcpToolResult Result;

	Result.Text = Text;

	return Result;
}

static QString lcMcpFormatNumber(double Number)
{
	return QString::number(Number, 'g', 15);
}

static bool lcMcpMatchesType(const QJsonValue& Value, const QString& Type)
{
	if (Type == QLatin1String("object"))
		return Value.isObject();

	if (Type == QLatin1String("array"))
		return Value.isArray();

	if (Type == QLatin1String("string"))
		return Value.isString();

	if (Type == QLatin1String("boolean"))
		return Value.isBool();

	if (Type == QLatin1String("number"))
		return Value.isDouble();

	if (Type == QLatin1String("integer"))
	{
		// JSON numbers are doubles, larger integers can't be represented exactly.
		constexpr double MaxInteger = 9007199254740991.0;
		const double Number = Value.toDouble();

		return Value.isDouble() && std::floor(Number) == Number && std::abs(Number) <= MaxInteger;
	}

	return false;
}

static QString lcMcpFormatError(const QString& Path, const QString& Error)
{
	return (Path.isEmpty() ? QLatin1String("arguments") : Path) + QLatin1String(": ") + Error;
}

static QString lcMcpValidateObject(const QJsonObject& Object, const QJsonObject& Schema, const QString& Path)
{
	const QJsonObject Properties = Schema.value(QLatin1String("properties")).toObject();
	const QString Prefix = Path.isEmpty() ? QString() : Path + QLatin1Char('.');

	for (const QJsonValue Required : Schema.value(QLatin1String("required")).toArray())
		if (!Object.contains(Required.toString()))
			return lcMcpFormatError(Prefix + Required.toString(), QLatin1String("is required"));

	const QJsonValue AdditionalProperties = Schema.value(QLatin1String("additionalProperties"));
	const bool AllowUnknown = !AdditionalProperties.isBool() || AdditionalProperties.toBool();

	for (QJsonObject::const_iterator It = Object.constBegin(); It != Object.constEnd(); ++It)
	{
		const QJsonObject::const_iterator Property = Properties.constFind(It.key());

		if (Property == Properties.constEnd())
		{
			if (AllowUnknown)
				continue;

			if (Properties.isEmpty())
				return lcMcpFormatError(Prefix + It.key(), QLatin1String("is not a known property, none are accepted here"));

			return lcMcpFormatError(Prefix + It.key(), QLatin1String("is not a known property, expected one of: ") + QStringList(Properties.keys()).join(QLatin1String(", ")));
		}

		const QString Error = lcMcpValidateSchema(It.value(), Property.value().toObject(), Prefix + It.key());

		if (!Error.isEmpty())
			return Error;
	}

	return QString();
}

static QString lcMcpValidateArray(const QJsonArray& Array, const QJsonObject& Schema, const QString& Path)
{
	const QJsonValue MaxItems = Schema.value(QLatin1String("maxItems"));

	if (MaxItems.isDouble() && Array.size() > MaxItems.toInt())
		return lcMcpFormatError(Path, QString::fromLatin1("must have at most %1 items").arg(MaxItems.toInt()));

	const QJsonValue Items = Schema.value(QLatin1String("items"));

	if (Items.isObject())
	{
		const QJsonObject ItemSchema = Items.toObject();

		for (int ItemIndex = 0; ItemIndex < Array.size(); ItemIndex++)
		{
			const QString Error = lcMcpValidateSchema(Array.at(ItemIndex), ItemSchema, Path + QString::fromLatin1("[%1]").arg(ItemIndex));

			if (!Error.isEmpty())
				return Error;
		}
	}

	return QString();
}

QString lcMcpValidateSchema(const QJsonValue& Value, const QJsonObject& Schema, const QString& Path)
{
	const QJsonValue Type = Schema.value(QLatin1String("type"));

	if (!Type.isUndefined())
	{
		QStringList Types;

		if (Type.isArray())
		{
			for (const QJsonValue TypeName : Type.toArray())
				Types.append(TypeName.toString());
		}
		else
			Types.append(Type.toString());

		if (std::none_of(Types.constBegin(), Types.constEnd(), [&Value](const QString& TypeName) { return lcMcpMatchesType(Value, TypeName); }))
			return lcMcpFormatError(Path, QLatin1String("must be of type ") + Types.join(QLatin1String(" or ")));
	}

	const QJsonValue Enum = Schema.value(QLatin1String("enum"));

	if (Enum.isArray() && !Enum.toArray().contains(Value))
	{
		QStringList Choices;

		for (const QJsonValue Choice : Enum.toArray())
			Choices.append(Choice.isString() ? QLatin1Char('"') + Choice.toString() + QLatin1Char('"') : Choice.toVariant().toString());

		return lcMcpFormatError(Path, QLatin1String("must be one of ") + Choices.join(QLatin1String(", ")));
	}

	if (Value.isDouble())
	{
		const QJsonValue Minimum = Schema.value(QLatin1String("minimum"));
		const QJsonValue Maximum = Schema.value(QLatin1String("maximum"));

		if (Minimum.isDouble() && Value.toDouble() < Minimum.toDouble())
			return lcMcpFormatError(Path, QLatin1String("must be at least ") + lcMcpFormatNumber(Minimum.toDouble()));

		if (Maximum.isDouble() && Value.toDouble() > Maximum.toDouble())
			return lcMcpFormatError(Path, QLatin1String("must be at most ") + lcMcpFormatNumber(Maximum.toDouble()));
	}
	else if (Value.isString())
	{
		const QJsonValue MaxLength = Schema.value(QLatin1String("maxLength"));

		if (MaxLength.isDouble() && Value.toString().size() > MaxLength.toInt())
			return lcMcpFormatError(Path, QString::fromLatin1("must have at most %1 characters").arg(MaxLength.toInt()));
	}
	else if (Value.isObject())
		return lcMcpValidateObject(Value.toObject(), Schema, Path);
	else if (Value.isArray())
		return lcMcpValidateArray(Value.toArray(), Schema, Path);

	return QString();
}

lcMcpProtocol::lcMcpProtocol(lcMcpToolProvider* ToolProvider, const QString& ServerVersion, const QString& Instructions)
	: mToolProvider(ToolProvider), mServerVersion(ServerVersion), mInstructions(Instructions)
{
}

bool lcMcpProtocol::IsSupportedProtocolVersion(const QString& ProtocolVersion)
{
	return std::any_of(std::begin(gSupportedProtocolVersions), std::end(gSupportedProtocolVersions), [&ProtocolVersion](const char* Version)
	{
		return ProtocolVersion == QLatin1String(Version);
	});
}

QJsonObject lcMcpProtocol::MakeResult(const QJsonValue& Id, const QJsonObject& Result)
{
	return QJsonObject{ { "jsonrpc", "2.0" }, { "id", Id }, { "result", Result } };
}

QJsonObject lcMcpProtocol::MakeError(const QJsonValue& Id, lcJsonRpcError Code, const QString& Message)
{
	const QJsonObject Error{ { "code", static_cast<int>(Code) }, { "message", Message } };

	return QJsonObject{ { "jsonrpc", "2.0" }, { "id", Id }, { "error", Error } };
}

QByteArray lcMcpProtocol::MakeErrorReply(const QByteArray& Json, lcJsonRpcError Code, const QString& Message)
{
	const auto IsRequest = [](const QJsonObject& Object)
	{
		return Object.contains(QLatin1String("method")) && Object.contains(QLatin1String("id"));
	};

	const QJsonDocument Document = QJsonDocument::fromJson(Json);

	if (Document.isArray())
	{
		QJsonArray Errors;

		for (const QJsonValue Request : Document.array())
			if (IsRequest(Request.toObject()))
				Errors.append(MakeError(Request.toObject().value(QLatin1String("id")), Code, Message));

		return Errors.isEmpty() ? QByteArray() : QJsonDocument(Errors).toJson(QJsonDocument::Compact);
	}

	if (Document.isObject() && !IsRequest(Document.object()))
		return QByteArray();

	const QJsonValue Id = Document.isObject() ? Document.object().value(QLatin1String("id")) : QJsonValue(QJsonValue::Null);

	return QJsonDocument(MakeError(Id, Code, Message)).toJson(QJsonDocument::Compact);
}

QByteArray lcMcpProtocol::HandleBytes(const QByteArray& Json)
{
	Q_ASSERT(!mBusy);

	mBusy = true;
	const QByteArray Reply = HandleJson(Json);
	mBusy = false;

	emit Idle();

	return Reply;
}

QByteArray lcMcpProtocol::HandleJson(const QByteArray& Json)
{
	const auto ToBytes = [](const QJsonObject& Response)
	{
		return QJsonDocument(Response).toJson(QJsonDocument::Compact);
	};

	QJsonParseError ParseError;
	const QJsonDocument Document = QJsonDocument::fromJson(Json, &ParseError);

	if (ParseError.error != QJsonParseError::NoError)
		return ToBytes(MakeError(QJsonValue::Null, lcJsonRpcError::ParseError, QLatin1String("Parse error: ") + ParseError.errorString()));

	if (Document.isObject())
	{
		const std::optional<QJsonObject> Response = HandleMessage(Document.object());

		return Response ? ToBytes(*Response) : QByteArray();
	}

	const QJsonArray Batch = Document.array();

	if (Batch.isEmpty())
		return ToBytes(MakeError(QJsonValue::Null, lcJsonRpcError::InvalidRequest, QLatin1String("Invalid request: expected an object or a batch that is not empty")));

	QJsonArray Responses;

	for (const QJsonValue Message : Batch)
	{
		if (!Message.isObject())
			Responses.append(MakeError(QJsonValue::Null, lcJsonRpcError::InvalidRequest, QLatin1String("Invalid request: expected an object")));
		else if (const std::optional<QJsonObject> Response = HandleMessage(Message.toObject()))
			Responses.append(*Response);
	}

	return Responses.isEmpty() ? QByteArray() : QJsonDocument(Responses).toJson(QJsonDocument::Compact);
}

std::optional<QJsonObject> lcMcpProtocol::HandleMessage(const QJsonObject& Message)
{
	// Numbers are stored as double by Qt 5, so ids above 2^53 are not returned exactly there. Clients count from a small number or use strings.
	const QJsonValue Id = Message.value(QLatin1String("id"));
	const bool ValidId = Id.isString() || Id.isDouble();
	const QJsonValue ResponseId = ValidId ? Id : QJsonValue(QJsonValue::Null);

	if (Message.value(QLatin1String("jsonrpc")).toString() != QLatin1String("2.0"))
		return MakeError(ResponseId, lcJsonRpcError::InvalidRequest, QLatin1String("Invalid request: jsonrpc must be \"2.0\""));

	const QJsonValue Method = Message.value(QLatin1String("method"));

	if (!Method.isString())
	{
		// The server never sends requests, so there is nothing to match a response to.
		if (Method.isUndefined() && (Message.contains(QLatin1String("result")) || Message.contains(QLatin1String("error"))))
			return std::nullopt;

		return MakeError(ResponseId, lcJsonRpcError::InvalidRequest, QLatin1String("Invalid request: method must be a string"));
	}

	if (Id.isUndefined())
		return std::nullopt;

	if (!ValidId)
		return MakeError(ResponseId, lcJsonRpcError::InvalidRequest, QLatin1String("Invalid request: id must be a string or a number"));

	const QJsonValue ParamsValue = Message.value(QLatin1String("params"));

	if (!ParamsValue.isUndefined() && !ParamsValue.isObject())
		return MakeError(Id, lcJsonRpcError::InvalidParams, QLatin1String("Invalid params: params must be an object"));

	const QString MethodName = Method.toString();
	const QJsonObject Params = ParamsValue.toObject();

	if (MethodName == QLatin1String("initialize"))
		return Initialize(Id, Params);

	if (MethodName == QLatin1String("ping"))
		return MakeResult(Id, QJsonObject());

	if (MethodName == QLatin1String("tools/list"))
		return MakeResult(Id, QJsonObject{ { "tools", mToolProvider->ListTools() } });

	if (MethodName == QLatin1String("tools/call"))
		return CallTool(Id, Params);

	return MakeError(Id, lcJsonRpcError::MethodNotFound, QLatin1String("Method not found: ") + MethodName);
}

QJsonObject lcMcpProtocol::Initialize(const QJsonValue& Id, const QJsonObject& Params) const
{
	const QJsonValue ClientVersion = Params.value(QLatin1String("protocolVersion"));

	if (!ClientVersion.isString())
		return MakeError(Id, lcJsonRpcError::InvalidParams, QLatin1String("Invalid params: protocolVersion must be a string"));

	const QString ProtocolVersion = IsSupportedProtocolVersion(ClientVersion.toString()) ? ClientVersion.toString() : QString::fromLatin1(gSupportedProtocolVersions[0]);

	return MakeResult(Id, QJsonObject{
		{ "protocolVersion", ProtocolVersion },
		{ "capabilities", QJsonObject{ { "tools", QJsonObject() } } },
		{ "serverInfo", QJsonObject{ { "name", "leocad" }, { "version", mServerVersion } } },
		{ "instructions", mInstructions }
	});
}

QJsonObject lcMcpProtocol::CallTool(const QJsonValue& Id, const QJsonObject& Params)
{
	const QJsonValue Name = Params.value(QLatin1String("name"));
	const QJsonValue Arguments = Params.value(QLatin1String("arguments"));

	if (!Name.isString())
		return MakeError(Id, lcJsonRpcError::InvalidParams, QLatin1String("Invalid params: name must be a string"));

	if (!Arguments.isUndefined() && !Arguments.isObject())
		return MakeError(Id, lcJsonRpcError::InvalidParams, QLatin1String("Invalid params: arguments must be an object"));

	if (!mToolProvider->HasTool(Name.toString()))
		return MakeError(Id, lcJsonRpcError::InvalidParams, QLatin1String("Unknown tool: ") + Name.toString());

	const lcMcpToolResult ToolResult = mToolProvider->CallTool(Name.toString(), Arguments.toObject());

	QJsonArray Content;

	Content.append(QJsonObject{ { "type", "text" }, { "text", ToolResult.Text } });

	for (const lcMcpImage& Image : ToolResult.Images)
		Content.append(QJsonObject{ { "type", "image" }, { "data", QString::fromLatin1(Image.Bytes.toBase64()) }, { "mimeType", Image.MimeType } });

	QJsonObject Result{ { "content", Content }, { "isError", !ToolResult.Ok } };

	if (ToolResult.Ok && ToolResult.Data.isObject())
		Result.insert(QLatin1String("structuredContent"), ToolResult.Data);

	return MakeResult(Id, Result);
}
