#include "lc_global.h"
#include "lc_instructionsdata.h"
#include "lc_piecedata.h"
#include "lc_qutils.h"

// Reads a number, and returns nothing if it's missing, broken or outside of the limits.
static std::optional<float> lcReadNumber(QTextStream& Stream, float Min, float Max)
{
	QString Token;
	bool Ok = false;

	Stream >> Token;

	const float Value = Token.toFloat(&Ok);

	return Ok && Value >= Min && Value <= Max ? std::optional<float>(Value) : std::nullopt;
}

static std::optional<int> lcReadCount(QTextStream& Stream)
{
	QString Token;
	bool Ok = false;

	Stream >> Token;

	const int Value = Token.toInt(&Ok);

	return Ok && Value >= 1 && Value <= lcInstructionsMaxRows ? std::optional<int>(Value) : std::nullopt;
}

void lcInstructionsStepData::SetCallout(const QString& Model, bool Callout)
{
	const auto Existing = std::find_if(Callouts.begin(), Callouts.end(), [&Model](const QString& Name) { return Name.compare(Model, Qt::CaseInsensitive) == 0; });

	if (Callout && Existing == Callouts.end())
		Callouts.append(Model);
	else if (!Callout && Existing != Callouts.end())
	{
		Rects.erase(lcInstructionsElementId{ lcInstructionsElementType::Callout, *Existing });
		Callouts.erase(Existing);
	}
}

void lcInstructionsStepData::SetRect(const lcInstructionsElementId& Element, const std::optional<lcInstructionsRect>& Rect)
{
	lcInstructionsElementId Id = Element;

	for (const QString& Callout : Callouts)
		if (Id.Type == lcInstructionsElementType::Callout && Callout.compare(Id.Model, Qt::CaseInsensitive) == 0)
			Id.Model = Callout;

	if (!Rect)
	{
		Rects.erase(Id);
		return;
	}

	// It can be the callout of a hidden step, that is shown with this one.
	if (Id.Type == lcInstructionsElementType::Callout)
		SetCallout(Id.Model, true);

	// Otherwise the data isn't the same after the file is opened again.
	const auto Round = [](float Value)
	{
		return lcFormatValue(Value, 4).toFloat();
	};

	Rects[Id] = lcInstructionsRect{ Round(Rect->Left), Round(Rect->Top), Round(Rect->Width), Round(Rect->Height) };
}

// The words for the elements in files, the ones with the name of a callout have it at the end of the line.
static const std::array<std::pair<const char*, lcInstructionsElementType>, 4> gInstructionsElementNames =
{{
	{ "STEP_IMAGE", lcInstructionsElementType::StepImage },
	{ "STEP_NUMBER", lcInstructionsElementType::StepNumber },
	{ "PARTS_LIST", lcInstructionsElementType::PartsList },
	{ "CALLOUT", lcInstructionsElementType::Callout }
}};

QString lcInstructionsSettings::GetError() const
{
	const auto IsSize = [](float Size)
	{
		return Size >= lcInstructionsMinPageSize && Size <= lcInstructionsMaxPageSize;
	};

	if (!IsSize(Width) || !IsSize(Height))
		return QCoreApplication::translate("lcInstructions", "The width and height of a page must be from %1 to %2 mm.").arg(lcInstructionsMinPageSize).arg(lcInstructionsMaxPageSize);

	if (Rows < 1 || Rows > lcInstructionsMaxRows || Columns < 1 || Columns > lcInstructionsMaxRows)
		return QCoreApplication::translate("lcInstructions", "A page can have 1 to %1 rows and columns.").arg(lcInstructionsMaxRows);

	if (!(MarginLeft >= 0.0f && MarginTop >= 0.0f && MarginRight >= 0.0f && MarginBottom >= 0.0f))
		return QCoreApplication::translate("lcInstructions", "Margins can't be negative.");

	const float CellWidth = (Width - MarginLeft - MarginRight) / Columns;
	const float CellHeight = (Height - MarginTop - MarginBottom) / Rows;

	if (!(CellWidth >= lcInstructionsMinCellSize && CellHeight >= lcInstructionsMinCellSize))
		return QCoreApplication::translate("lcInstructions", "There must be at least %1 mm for each step between the margins.").arg(lcInstructionsMinCellSize);

	return QString();
}

lcInstructionsStepData lcInstructionsModelData::GetStep(lcStep Step) const
{
	const auto Entry = mSteps->find(Step);

	return Entry != mSteps->end() ? Entry->second : lcInstructionsStepData();
}

void lcInstructionsModelData::SetStep(lcStep Step, const lcInstructionsStepData& Data)
{
	if (Step > lcInstructionsMaxStep || Data == GetStep(Step))
		return;

	if (Data == lcInstructionsStepData())
		EditSteps().erase(Step);
	else
		EditSteps()[Step] = Data;
}

lcInstructionsStepData::lcStepView lcInstructionsModelData::GetView(lcStep Step) const
{
	lcInstructionsStepData::lcStepView View;

	for (const auto& [ViewStep, Data] : GetSteps())
	{
		if (ViewStep > Step)
			break;

		if (Data.View && (ViewStep == Step || !Data.View->ThisStepOnly))
			View = *Data.View;
	}

	return View;
}

void lcInstructionsModelData::ClearSteps()
{
	mSteps = std::make_shared<lcStepMap>();
}

lcInstructionsRemovedData lcInstructionsModelData::ReplaceSteps(lcStep OldLastStep, lcStep NewLastStep)
{
	lcInstructionsRemovedData Removed;
	lcStepMap Steps;

	for (const auto& [Step, Data] : *mSteps)
	{
		// The model lost these before, and they aren't saved.
		if (Step > OldLastStep)
			break;

		Removed.Callouts += static_cast<int>(Data.Callouts.size());
		Removed.Rects += static_cast<int>(Data.Rects.size());
		Removed.Views += Data.View.has_value();
		Removed.PageBreaks += Data.PageBreak;
		Removed.HiddenSteps += Data.Hidden;

		if (Data.UnknownLines.isEmpty())
			continue;

		if (Step <= NewLastStep)
			Steps[Step].UnknownLines = Data.UnknownLines;
		else
			Removed.UnknownLines += static_cast<int>(Data.UnknownLines.size());
	}

	mSteps = std::make_shared<lcStepMap>(std::move(Steps));

	return Removed;
}

bool lcInstructionsModelData::HasCallouts() const
{
	return std::any_of(mSteps->begin(), mSteps->end(), [](const std::pair<const lcStep, lcInstructionsStepData>& Step) { return !Step.second.Callouts.isEmpty(); });
}

QStringList lcInstructionsModelData::RenameCallouts(const std::vector<lcInstructionsRename>& Renames)
{
	QStringList Removed;

	if (Renames.empty() || !HasCallouts())
		return Removed;

	for (const auto& [Step, OldData] : lcStepMap(*mSteps))
	{
		lcInstructionsStepData Data = OldData;

		for (const QString& Callout : OldData.Callouts)
			Data.SetCallout(Callout, false);

		for (const QString& Callout : OldData.Callouts)
		{
			QString Name = Callout;
			const auto Rename = std::find_if(Renames.begin(), Renames.end(), [&Callout](const lcInstructionsRename& Candidate) { return Candidate.OldName.compare(Callout, Qt::CaseInsensitive) == 0; });

			if (Rename != Renames.end())
				Name = Rename->NewName;

			if (Name.isEmpty())
			{
				if (!Removed.contains(Callout))
					Removed.append(Callout);

				continue;
			}

			Data.SetCallout(Name, true);

			if (const auto Rect = OldData.Rects.find(lcInstructionsElementId{ lcInstructionsElementType::Callout, Callout }); Rect != OldData.Rects.end())
				Data.SetRect(lcInstructionsElementId{ lcInstructionsElementType::Callout, Name }, Rect->second);
		}

		SetStep(Step, Data);
	}

	return Removed;
}

void lcInstructionsModelData::InsertStep(lcStep Step)
{
	lcStepMap Steps;

	for (const auto& [OldStep, Data] : *mSteps)
	{
		if (OldStep < Step)
			Steps.emplace(OldStep, Data);
		else if (OldStep < lcInstructionsMaxStep)
			Steps.emplace(OldStep + 1, Data);
	}

	mSteps = std::make_shared<lcStepMap>(std::move(Steps));
}

void lcInstructionsModelData::RemoveStep(lcStep Step, lcStep LastStep)
{
	const std::optional<lcInstructionsStepData::lcStepView> View = GetStep(Step).View;

	if (View && !View->ThisStepOnly)
	{
		// The steps that have a view of their own go back to this one afterwards.
		for (lcStep NextStep = Step + 1; NextStep > Step && NextStep <= LastStep; NextStep++)
		{
			lcInstructionsStepData Data = GetStep(NextStep);

			if (Data.View && Data.View->ThisStepOnly)
				continue;

			if (!Data.View)
			{
				Data.View = View;
				SetStep(NextStep, Data);
			}

			break;
		}
	}

	if (const QStringList Callouts = GetStep(Step).Callouts; Step <= LastStep && !Callouts.isEmpty())
	{
		// The pieces join the step before, or the next one if there is none.
		const lcStep OtherStep = Step > 1 ? Step - 1 : Step + 1;
		lcInstructionsStepData Data = GetStep(OtherStep);

		for (const QString& Callout : Callouts)
			Data.SetCallout(Callout, true);

		SetStep(OtherStep, Data);
	}

	lcStepMap Steps;

	for (const auto& [OldStep, Data] : *mSteps)
	{
		if (OldStep < Step)
			Steps.emplace(OldStep, Data);
		else if (OldStep > Step)
			Steps.emplace(OldStep - 1, Data);
	}

	mSteps = std::make_shared<lcStepMap>(std::move(Steps));
}

void lcInstructionsModelData::Mirror(int Axis)
{
	const auto GetAngle = [](float Angle)
	{
		const float Result = std::remainder(Angle, 360.0f);

		return Result == 0.0f ? 0.0f : Result; // Not -0.
	};

	for (auto& [Step, Data] : EditSteps())
	{
		if (!Data.View)
			continue;

		// The camera looks at a mirrored picture from the mirrored place.
		if (Axis == 2)
		{
			Data.View->Latitude = GetAngle(-Data.View->Latitude);
			Data.View->Roll = GetAngle(180.0f - Data.View->Roll);
		}
		else
		{
			Data.View->Longitude = GetAngle(Axis ? 180.0f - Data.View->Longitude : -Data.View->Longitude);
			Data.View->Roll = GetAngle(-Data.View->Roll);
		}
	}
}

void lcInstructionsModelData::SaveSettings(QTextStream& Stream) const
{
	const lcInstructionsSettings Defaults;

	if (!mSettings.IsPageEqual(Defaults))
	{
		Stream << QLatin1String("0 !LEOCAD INSTRUCTIONS PAGE SIZE ") << lcFormatValue(mSettings.Width, 4) << ' ' << lcFormatValue(mSettings.Height, 4);
		Stream << QLatin1String(" MARGINS ") << lcFormatValue(mSettings.MarginLeft, 4) << ' ' << lcFormatValue(mSettings.MarginTop, 4) << ' ' << lcFormatValue(mSettings.MarginRight, 4) << ' ' << lcFormatValue(mSettings.MarginBottom, 4);
		Stream << QLatin1String(" ROWS ") << mSettings.Rows << QLatin1String(" COLUMNS ") << mSettings.Columns << QLatin1String(" DIRECTION ") << QLatin1String(mSettings.Vertical ? "VERTICAL" : "HORIZONTAL") << QLatin1String("\r\n");
	}

	if (!mSettings.IsShowEqual(Defaults))
	{
		Stream << QLatin1String("0 !LEOCAD INSTRUCTIONS SHOW STEP_NUMBER ") << (mSettings.StepNumber ? 1 : 0) << QLatin1String(" PARTS_LIST ") << (mSettings.PartsList ? 1 : 0);
		Stream << QLatin1String(" BOM ") << (mSettings.BillOfMaterials ? 1 : 0) << QLatin1String(" HIGHLIGHT ") << (mSettings.Highlight ? 1 : 0) << QLatin1String("\r\n");
	}

	for (const QString& Line : mUnknownLines)
		Stream << QLatin1String("0 !LEOCAD INSTRUCTIONS ") << Line << QLatin1String("\r\n");
}

void lcInstructionsModelData::SaveSteps(QTextStream& Stream, lcStep LastStep) const
{
	for (const auto& [Step, Data] : *mSteps)
	{
		if (Step > LastStep)
			break;

		const QString Prefix = QString::fromLatin1("0 !LEOCAD INSTRUCTIONS STEP %1 ").arg(Step);

		if (Data.View)
		{
			Stream << Prefix << QLatin1String("VIEW ") << lcFormatValue(Data.View->Latitude, 4) << ' ' << lcFormatValue(Data.View->Longitude, 4) << ' ' << lcFormatValue(Data.View->Roll, 4);
			Stream << QLatin1String(" ZOOM ") << lcFormatValue(Data.View->Zoom, 4) << QLatin1String(Data.View->ThisStepOnly ? " ONLY\r\n" : "\r\n");
		}

		if (Data.PageBreak)
			Stream << Prefix << QLatin1String("PAGE_BREAK\r\n");

		if (Data.Hidden)
			Stream << Prefix << QLatin1String("HIDDEN\r\n");

		for (const QString& Callout : Data.Callouts)
			Stream << Prefix << QLatin1String("CALLOUT ") << Callout << QLatin1String("\r\n");

		for (const auto& [Element, Rect] : Data.Rects)
		{
			for (const auto& [Name, Type] : gInstructionsElementNames)
				if (Type == Element.Type)
					Stream << Prefix << QLatin1String("RECT ") << QLatin1String(Name);

			for (const float Value : { Rect.Left, Rect.Top, Rect.Width, Rect.Height })
				Stream << ' ' << lcFormatValue(Value, 4);

			if (Element.Type == lcInstructionsElementType::Callout)
				Stream << ' ' << Element.Model;

			Stream << QLatin1String("\r\n");
		}

		for (const QString& Line : Data.UnknownLines)
			Stream << Prefix << Line << QLatin1String("\r\n");
	}
}

lcInstructionsLineResult lcInstructionsModelData::ParseLDrawLine(QTextStream& Stream)
{
	QString Token;

	Stream >> Token;

	if (Token == QLatin1String("PAGE"))
		return ParsePageLine(Stream);
	else if (Token == QLatin1String("SHOW"))
		return ParseShowLine(Stream);
	else if (Token == QLatin1String("STEP"))
		return ParseStepLine(Stream);
	else if (!Token.isEmpty())
		return AddUnknownLine(mUnknownLines, Token, Stream);

	return lcInstructionsLineResult::Read;
}

// Keeps a line that starts with this word.
lcInstructionsLineResult lcInstructionsModelData::AddUnknownLine(QStringList& Lines, const QString& Token, QTextStream& Stream)
{
	if (mUnknownLineCount >= lcInstructionsMaxUnknownLines)
		return lcInstructionsLineResult::TooMuch;

	mUnknownLineCount++;
	Lines.append((Token + Stream.readLine()).trimmed());

	return lcInstructionsLineResult::Read;
}

lcInstructionsLineResult lcInstructionsModelData::ParsePageLine(QTextStream& Stream)
{
	lcInstructionsSettings Settings = mSettings;
	bool Valid = true;

	const auto ReadCount = [&Stream, &Valid](int& Count)
	{
		if (const std::optional<int> Value = lcReadCount(Stream))
			Count = *Value;
		else
			Valid = false;
	};

	while (!Stream.atEnd())
	{
		QString Token;

		Stream >> Token;

		if (Token == QLatin1String("SIZE"))
		{
			const std::optional<float> Width = lcReadNumber(Stream, lcInstructionsMinPageSize, lcInstructionsMaxPageSize);
			const std::optional<float> Height = lcReadNumber(Stream, lcInstructionsMinPageSize, lcInstructionsMaxPageSize);

			if (Width && Height)
			{
				Settings.Width = *Width;
				Settings.Height = *Height;
			}
			else
				Valid = false;
		}
		else if (Token == QLatin1String("MARGINS"))
		{
			std::array<std::optional<float>, 4> Margins;

			for (std::optional<float>& Margin : Margins)
				Margin = lcReadNumber(Stream, 0.0f, lcInstructionsMaxPageSize);

			if (std::all_of(Margins.begin(), Margins.end(), [](const std::optional<float>& Margin) { return Margin.has_value(); }))
			{
				Settings.MarginLeft = *Margins[0];
				Settings.MarginTop = *Margins[1];
				Settings.MarginRight = *Margins[2];
				Settings.MarginBottom = *Margins[3];
			}
			else
				Valid = false;
		}
		else if (Token == QLatin1String("ROWS"))
			ReadCount(Settings.Rows);
		else if (Token == QLatin1String("COLUMNS"))
			ReadCount(Settings.Columns);
		else if (Token == QLatin1String("DIRECTION"))
		{
			Stream >> Token;
			Settings.Vertical = Token == QLatin1String("VERTICAL");
			Valid &= Settings.Vertical || Token == QLatin1String("HORIZONTAL");
		}
	}

	// There must be something left of the page.
	if (Settings.MarginLeft + Settings.MarginRight > Settings.Width - lcInstructionsMinPageSize / 2.0f || Settings.MarginTop + Settings.MarginBottom > Settings.Height - lcInstructionsMinPageSize / 2.0f)
		return lcInstructionsLineResult::Invalid;

	mSettings = Settings;

	return Valid ? lcInstructionsLineResult::Read : lcInstructionsLineResult::Invalid;
}

lcInstructionsLineResult lcInstructionsModelData::ParseShowLine(QTextStream& Stream)
{
	lcInstructionsLineResult Result = lcInstructionsLineResult::Read;

	while (!Stream.atEnd())
	{
		QString Token, Value;
		bool* Show = nullptr;

		Stream >> Token >> Value;

		if (Token == QLatin1String("STEP_NUMBER"))
			Show = &mSettings.StepNumber;
		else if (Token == QLatin1String("PARTS_LIST"))
			Show = &mSettings.PartsList;
		else if (Token == QLatin1String("BOM"))
			Show = &mSettings.BillOfMaterials;
		else if (Token == QLatin1String("HIGHLIGHT"))
			Show = &mSettings.Highlight;

		if (!Show)
			continue;

		if (Value == QLatin1String("0") || Value == QLatin1String("1"))
			*Show = Value == QLatin1String("1");
		else
			Result = lcInstructionsLineResult::Invalid;
	}

	return Result;
}

lcInstructionsLineResult lcInstructionsModelData::ParseRect(lcInstructionsStepData& Data, QTextStream& Stream)
{
	QString Token;

	Stream >> Token;

	const auto Name = std::find_if(gInstructionsElementNames.begin(), gInstructionsElementNames.end(), [&Token](const std::pair<const char*, lcInstructionsElementType>& Candidate) { return Token == QLatin1String(Candidate.first); });

	// Something that only a later version can move.
	if (Name == gInstructionsElementNames.end())
		return AddUnknownLine(Data.UnknownLines, QLatin1String("RECT ") + Token, Stream);

	const std::optional<float> Left = lcReadNumber(Stream, -lcInstructionsMaxRect, lcInstructionsMaxRect);
	const std::optional<float> Top = lcReadNumber(Stream, -lcInstructionsMaxRect, lcInstructionsMaxRect);
	const std::optional<float> Width = lcReadNumber(Stream, 0.0f, lcInstructionsMaxRect);
	const std::optional<float> Height = lcReadNumber(Stream, 0.0f, lcInstructionsMaxRect);
	const QString Model = Stream.readLine().trimmed();
	const lcInstructionsElementId Element{ Name->second, Name->second == lcInstructionsElementType::Callout ? Model : QString() };

	// The callout comes first, so that a callout that was removed leaves nothing.
	if (!Left || !Top || !Width || !Height || (Element.Type == lcInstructionsElementType::Callout && !Data.HasCallout(Model)))
		return lcInstructionsLineResult::Invalid;

	Data.SetRect(Element, lcInstructionsRect{ *Left, *Top, *Width, *Height });

	return lcInstructionsLineResult::Read;
}

lcInstructionsLineResult lcInstructionsModelData::ParseStepLine(QTextStream& Stream)
{
	QString Token;
	bool Ok = false;

	Stream >> Token;

	const lcStep Step = Token.toUInt(&Ok);

	if (Token.isEmpty())
		return lcInstructionsLineResult::Read;

	if (!Ok || Step < 1)
		return lcInstructionsLineResult::Invalid;

	if (Step > lcInstructionsMaxStep)
		return lcInstructionsLineResult::TooMuch;

	lcInstructionsLineResult Result = lcInstructionsLineResult::Read;

	lcInstructionsStepData Data = GetStep(Step);

	Stream >> Token;

	if (Token == QLatin1String("VIEW"))
	{
		const std::optional<float> Latitude = lcReadNumber(Stream, -lcInstructionsMaxLatitude, lcInstructionsMaxLatitude);
		const std::optional<float> Longitude = lcReadNumber(Stream, -lcInstructionsMaxAngle, lcInstructionsMaxAngle);
		const std::optional<float> Roll = lcReadNumber(Stream, -lcInstructionsMaxAngle, lcInstructionsMaxAngle);

		if (!Latitude || !Longitude || !Roll)
			return lcInstructionsLineResult::Invalid;

		lcInstructionsStepData::lcStepView View;

		View.Latitude = *Latitude;
		View.Longitude = *Longitude;
		View.Roll = *Roll;

		while (!Stream.atEnd())
		{
			Stream >> Token;

			if (Token == QLatin1String("ZOOM"))
			{
				if (const std::optional<float> Zoom = lcReadNumber(Stream, lcInstructionsMinZoom, lcInstructionsMaxZoom))
					View.Zoom = *Zoom;
				else
					Result = lcInstructionsLineResult::Invalid;
			}
			else if (Token == QLatin1String("ONLY"))
				View.ThisStepOnly = true;
		}

		Data.View = View;
	}
	else if (Token == QLatin1String("PAGE_BREAK"))
		Data.PageBreak = true;
	else if (Token == QLatin1String("HIDDEN"))
		Data.Hidden = true;
	else if (Token == QLatin1String("CALLOUT"))
	{
		// Names can have spaces.
		const QString Callout = Stream.readLine().trimmed();

		if (Callout.isEmpty() || Callout.size() >= LC_PIECE_NAME_LEN)
			return lcInstructionsLineResult::Invalid;

		if (Data.Callouts.size() >= lcInstructionsMaxCallouts && !Data.HasCallout(Callout))
			return lcInstructionsLineResult::TooMuch;

		Data.SetCallout(Callout, true);
	}
	else if (Token == QLatin1String("RECT"))
		Result = ParseRect(Data, Stream);
	else if (!Token.isEmpty())
		Result = AddUnknownLine(Data.UnknownLines, Token, Stream);

	SetStep(Step, Data);

	return Result;
}
