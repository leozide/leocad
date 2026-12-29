#include "lc_global.h"
#include "lc_studioimport.h"
#include "lc_application.h"
#include "lc_bricklink.h"
#include "lc_colors.h"
#include "lc_file.h"
#include "lc_library.h"
#include "lc_piecedata.h"
#include "lc_zipfile.h"
#include "project.h"

// Some versions of Studio encrypt all of their files with the same password, which is published at https://wiki.ldraw.org/wiki/IO
// and https://wiki.ldraw.org/wiki/Category:BrickLink_Studio.
constexpr char LC_STUDIO_PASSWORD[] = "soho0909";

namespace
{

class lcStudioReader
{
	Q_DECLARE_TR_FUNCTIONS(lcStudioReader)

public:
	explicit lcStudioReader(std::unique_ptr<lcFile> File)
		: mFile(std::move(File))
	{
	}

	lcResult<lcStudioDocument> Read(const QString& ModelName, bool RenameMainModel);

protected:
	struct Block
	{
		QString Name;
		QByteArray Text; // Uses the memory of the document.
	};

	struct ModelCopy
	{
		QByteArray Text;             // Uses the memory of the file with the copies.
		std::optional<bool> IsShape; // Not known until a part needs it.
		QByteArray PartName;         // The name in the project if it was already added.
	};

	struct PendingPart
	{
		QString Name;
		std::optional<quint32> FileIndex; // Otherwise the part is in the copies.
		QByteArray Text;
	};

	lcResult<QByteArray> ReadEntry(quint32 FileIndex);
	lcResult<std::vector<Block>> SplitModels(const QByteArray& Text, const QString& FirstName, bool ReportData);
	std::optional<quint32> FindCustomPart(const QString& Path) const;
	lcResult<QByteArray> ConvertModel(const QByteArray& Text, bool IsCopy);
	QByteArray ConvertCopyColor(const QByteArray& Token);
	QByteArray AddPart(const QString& Name, std::optional<quint32> FileIndex, const QByteArray& Text, QStringList& Names);
	QByteArray FindPartByNumber(const QString& Name);
	void ReadCopies();
	ModelCopy* FindCopy(const QString& Name);
	void ReadVersion();
	QByteArray ConvertReference(const QByteArray& Reference);
	void AddColor(const QByteArray& Token);
	void AddSkippedEntries();

	static bool GetLine(const QByteArray& Text, int& Position, QByteArray& Line);
	static QByteArray GetCommand(const QByteArray& Line, int Position, int* SecondWord = nullptr);
	static bool GetReference(const QByteArray& Text, int& Position, QByteArray& Place, QByteArray& Name);
	static QString NormalizeName(const QString& Name);
	static QString MakePartId(const QByteArray& Name);
	static bool HasModelExtension(const QString& Name);
	bool AddProjectName(const QString& Name);
	QString MakeProjectName(const QString& Name);
	QByteArray AddUnknownPart(const QByteArray& Reference);
	static QString MakeDisplayName(const QString& Name);
	static void AddName(QStringList& Names, const QString& Name);

	std::unique_ptr<lcFile> mFile;
	lcZipFile mZipFile;
	std::map<QString, quint32> mEntries;
	std::set<quint32> mUsedEntries;
	std::map<QString, QByteArray> mModelNames;      // Names of the models in the file and in the project.
	std::map<QString, QByteArray> mLowerModelNames; // The same in lower case, as Studio uses them.
	std::set<QString> mUsedNames;                   // Names of all models and unknown parts in the project.
	std::map<QString, int> mNameNumbers;            // Numbers that were added to names that are used more than once.
	std::map<QString, QByteArray> mReferences; // Names of the parts that were already found.
	std::map<quint32, QByteArray> mCustomParts; // Names of the parts that were already added.
	std::vector<PendingPart> mParts;
	QByteArray mMainText;
	QString mMainName;
	QByteArray mCopyText;
	std::optional<std::map<QString, ModelCopy>> mCopies; // The main model has no name.
	std::map<QString, QString> mCopyNames;          // Names of the parts of the model in the copy.
	std::optional<std::map<QString, const lcPieceData*>> mNumbers;
	std::map<int, quint32> mCopyColors;
	std::set<QByteArray> mColors;
	quint64 mTextSize = 0;
	quint64 mConvertedSize = 0;
	int mLineCount = 0;
	int mPieceCount = 0;
	int mObjectCount = 0;
	int mUnknownPartCount = 0;
	lcStudioImportReport mReport;
};

QString lcStudioReader::NormalizeName(const QString& Name)
{
	return QString(Name).replace(QLatin1Char('\\'), QLatin1Char('/')).toLower();
}

QString lcStudioReader::MakePartId(const QByteArray& Name)
{
	return NormalizeName(QString::fromUtf8(Name));
}

bool lcStudioReader::HasModelExtension(const QString& Name)
{
	const QString Extension = Name.right(4).toLower();

	return Extension == QLatin1String(".ldr") || Extension == QLatin1String(".mpd") || Extension == QLatin1String(".dat");
}

// Remembers a name in the project, and returns false if it's already used.
bool lcStudioReader::AddProjectName(const QString& Name)
{
	// The project finds parts by their names in Latin-1, where all other characters are the same.
	const QString Latin1Name = QString::fromLatin1(Name.toLatin1());
	const QString Id = Latin1Name.toCaseFolded();

	if (Latin1Name == Name)
		return mUsedNames.insert(Id).second;

	// A saved project is also read with the complete names, without upper and lower case.
	const QString CompleteId = Name.toCaseFolded();

	if (mUsedNames.count(Id) || mUsedNames.count(CompleteId))
		return false;

	mUsedNames.insert(Id);
	mUsedNames.insert(CompleteId);

	return true;
}

// Returns a name for a model that no other one has. The project must not find another file or part with it.
QString lcStudioReader::MakeProjectName(const QString& Name)
{
	constexpr int MaxLength = LC_PIECE_NAME_LEN - 1;
	QString PlainName = Name;

	for (QChar& Character : PlainName)
		if (Character == QLatin1Char('/') || Character == QLatin1Char('\\') || Character == QLatin1Char(':') || (Character.unicode() < 256 && !Character.isPrint()) || Character.category() == QChar::Separator_Line || Character.category() == QChar::Separator_Paragraph)
			Character = QLatin1Char('-');

	PlainName.replace(QLatin1String(".."), QLatin1String("--"));

	if (!HasModelExtension(PlainName))
		PlainName += QLatin1String(".dat");

	const QString Extension = PlainName.right(4);
	const QString BaseName = PlainName.left(PlainName.size() - 4).trimmed();
	const auto MakeName = [&BaseName, &Extension](const QString& Suffix)
	{
		QString Base = BaseName.left(MaxLength - Extension.size() - Suffix.size());

		if (!Base.isEmpty() && Base.at(Base.size() - 1).isHighSurrogate())
			Base.chop(1);

		return Base + Suffix + Extension;
	};

	QString ProjectName = MakeName(QString());
	const QByteArray LibraryName = NormalizeName(ProjectName).toLatin1();
	lcPiecesLibrary* const Library = lcGetPiecesLibrary();

	if (BaseName.isEmpty() || Library->FindPieceData(LibraryName.constData(), nullptr) || Library->FindPrimitive(LibraryName.toUpper().constData()) || !AddProjectName(ProjectName))
	{
		// Many names can become the same one, so don't try all numbers again.
		int& Number = mNameNumbers.emplace(ProjectName.toCaseFolded(), 1).first->second;

		do
			ProjectName = MakeName(QLatin1Char('-') + QString::number(++Number));
		while (!AddProjectName(ProjectName));
	}

	return ProjectName;
}

QString lcStudioReader::MakeDisplayName(const QString& Name)
{
	QString DisplayName = Name.size() < LC_PIECE_NAME_LEN * 2 ? Name : Name.left(LC_PIECE_NAME_LEN) + QLatin1String("...");

	for (QChar& Character : DisplayName)
		if (!Character.isPrint())
			Character = QLatin1Char('?');

	return DisplayName;
}

void lcStudioReader::AddName(QStringList& Names, const QString& Name)
{
	const QString DisplayName = MakeDisplayName(Name);

	if (Names.size() < LC_STUDIO_MAX_LISTED_NAMES && !Names.contains(DisplayName))
		Names.append(DisplayName);
}

lcResult<QByteArray> lcStudioReader::ReadEntry(quint32 FileIndex)
{
	const QString Name = MakeDisplayName(QString::fromUtf8(mZipFile.mFiles[FileIndex].file_name));

	mUsedEntries.insert(FileIndex);

	switch (mZipFile.CheckFile(FileIndex, LC_STUDIO_MAX_ENTRY_SIZE))
	{
	case lcZipFileError::None:
		break;

	case lcZipFileError::Encrypted:
	case lcZipFileError::UnsupportedEncryption:
		return lcUnexpected(tr("The file is encrypted with a method that LeoCAD can't read. Open it in a current version of BrickLink Studio and save it again, or export it as an LDraw file there."));

	case lcZipFileError::Unsupported:
		return lcUnexpected(tr("'%1' in the file uses a compression method that LeoCAD can't read.").arg(Name));

	case lcZipFileError::TooLarge:
		return lcUnexpected(tr("'%1' in the file is larger than the limit of %2 MB.").arg(Name, QString::number(LC_STUDIO_MAX_ENTRY_SIZE >> 20)));

	case lcZipFileError::Damaged:
		return lcUnexpected(tr("'%1' in the file is damaged.").arg(Name));
	}

	mTextSize += mZipFile.mFiles[FileIndex].uncompressed_size;

	if (mTextSize > LC_STUDIO_MAX_TEXT_SIZE)
		return lcUnexpected(tr("The models and parts in the file are larger than the limit of %1 MB.").arg(LC_STUDIO_MAX_TEXT_SIZE >> 20));

	lcMemFile Contents;

	if (!Contents.SetLength(mZipFile.mFiles[FileIndex].uncompressed_size))
		return lcUnexpected(tr("There is not enough memory for '%1' in the file.").arg(Name));

	if (!mZipFile.ExtractFile(FileIndex, Contents))
	{
		if (mZipFile.mFiles[FileIndex].flag & 1)
			return lcUnexpected(tr("'%1' in the file can't be decrypted. The file is damaged, or the version of BrickLink Studio that saved it uses another password. Open it in a current version of Studio and save it again, or export it as an LDraw file there.").arg(Name));

		return lcUnexpected(tr("'%1' in the file is damaged.").arg(Name));
	}

	QByteArray Text(reinterpret_cast<const char*>(Contents.mBuffer), static_cast<int>(Contents.GetLength()));

	if (Text.startsWith("\xef\xbb\xbf"))
		Text.remove(0, 3);

	return Text;
}

// Returns the next line that isn't empty, without the spaces around it. The line uses the memory of the text, because there can be millions of them.
bool lcStudioReader::GetLine(const QByteArray& Text, int& Position, QByteArray& Line)
{
	const char* const Data = Text.constData();
	const int Size = static_cast<int>(Text.size());
	const auto IsSpace = [Data](int Index) { return isspace(static_cast<unsigned char>(Data[Index])) != 0; };

	while (Position < Size && IsSpace(Position))
		Position++;

	if (Position == Size)
		return false;

	const int Begin = Position;
	const int LineEnd = static_cast<int>(Text.indexOf('\n', Begin));
	int End = LineEnd == -1 ? Size : LineEnd;

	Position = End;

	while (IsSpace(End - 1))
		End--;

	Line = QByteArray::fromRawData(Data + Begin, End - Begin);

	return true;
}

// Returns the first words of a line with single spaces between them, and where the second one begins. LeoCAD splits lines at all spaces of Unicode, and there can be any number of them.
QByteArray lcStudioReader::GetCommand(const QByteArray& Line, int Position, int* SecondWord)
{
	constexpr int MaxLength = 64;
	QByteArray Command;
	bool HasSpace = false;

	const auto GetSpaceSize = [&Line](int Index)
	{
		const unsigned char First = static_cast<unsigned char>(Line.at(Index));

		if (First < 128)
			return isspace(First) ? 1 : 0;

		const int Size = First < 0xe0 ? 2 : 3;
		const QString Character = QString::fromUtf8(Line.constData() + Index, std::min(Size, static_cast<int>(Line.size()) - Index));

		return Character.size() == 1 && Character.at(0).isSpace() ? Size : 0;
	};

	while (Position < Line.size() && Command.size() < MaxLength)
	{
		if (const int SpaceSize = GetSpaceSize(Position))
		{
			HasSpace = true;
			Position += SpaceSize;
			continue;
		}

		if (HasSpace && !Command.isEmpty())
		{
			if (SecondWord && !Command.contains(' '))
				*SecondWord = Position;

			Command += ' ';
		}

		HasSpace = false;
		Command += Line.at(Position++);
	}

	return Command;
}

// Returns the models of an LDraw document, without its embedded data. They are only valid as long as the document.
lcResult<std::vector<lcStudioReader::Block>> lcStudioReader::SplitModels(const QByteArray& Text, const QString& FirstName, bool ReportData)
{
	std::vector<Block> Blocks{ Block{ FirstName, QByteArray() } };
	bool InModel = true;
	bool HasName = false;
	bool HasGeometry = false;
	int ModelBegin = 0;
	int LineNumber = 0;
	std::set<QString> Names;

	const auto FinishModel = [&](int End)
	{
		if (InModel)
			Blocks.back().Text = QByteArray::fromRawData(Text.constData() + ModelBegin, End - ModelBegin);
	};

	for (int Begin = 0; Begin < Text.size();)
	{
		const int LineEnd = static_cast<int>(Text.indexOf('\n', Begin));
		const int End = LineEnd == -1 ? static_cast<int>(Text.size()) : LineEnd + 1;
		int First = Begin;

		LineNumber++;

		while (First < End && isspace(static_cast<unsigned char>(Text[First])))
			First++;

		if (First < End && Text[First] >= '1' && Text[First] <= '5')
			HasGeometry = true;

		// Project::LoadLDrawDocument() has the same errors for LDraw files, instead of leaving out pieces.
		if (ReportData && !InModel && First + 1 < End && Text[First] == '1' && isspace(static_cast<unsigned char>(Text[First + 1])))
			return lcUnexpected(Project::tr("Line %1: piece reference outside a model.").arg(LineNumber));

		if (First < End && Text[First] == '0')
		{
			const QByteArray Line = QByteArray::fromRawData(Text.constData() + First + 1, End - First - 1);
			int NameBegin = 0;
			const QByteArray Command = GetCommand(Line, 0, &NameBegin);
			const bool IsFile = Command.startsWith("FILE ");
			const bool IsData = Command.startsWith("!DATA ");

			if (IsFile || IsData || Command == "NOFILE" || Command.startsWith("NOFILE "))
			{
				FinishModel(Begin);

				// Comments before the first model don't belong to it.
				if (IsFile && !HasName && !HasGeometry)
					Blocks.clear();
				else if (IsFile && !HasName)
					Names.insert(FirstName);

				HasName |= IsFile;

				if (IsFile && Blocks.size() == LC_STUDIO_MAX_MODELS)
					return lcUnexpected(tr("The file has more than %1 models.").arg(LC_STUDIO_MAX_MODELS));

				if (IsFile)
				{
					const QString Name = QString::fromUtf8(Line.mid(NameBegin)).trimmed();

					// Names that are only different in upper and lower case are allowed, and changed later.
					if (ReportData && !Name.isEmpty() && !Names.insert(Name).second)
						return lcUnexpected(Project::tr("Line %1: Duplicate model '%2'. Model names are case-insensitive.").arg(QString::number(LineNumber), Name));

					Blocks.push_back(Block{ Name, QByteArray() });
				}

				if (IsData && ReportData)
					AddName(mReport.SkippedBlocks, QString::fromUtf8(Line.mid(NameBegin, LC_PIECE_NAME_LEN * 4)).trimmed());

				InModel = IsFile;
				ModelBegin = End;
			}
		}

		Begin = End;
	}

	FinishModel(static_cast<int>(Text.size()));

	return Blocks;
}

std::optional<quint32> lcStudioReader::FindCustomPart(const QString& Path) const
{
	// These folders have the same structure as an LDraw library.
	for (const char* Folder : { "customparts/parts/", "customparts/p/", "customparts/", "customparts/unofficial/parts/", "customparts/unofficial/p/", "customparts/unofficial/" })
	{
		const auto EntryIt = mEntries.find(QLatin1String(Folder) + Path);

		if (EntryIt != mEntries.end())
			return EntryIt->second;
	}

	return std::nullopt;
}

// Adds a part from the file to the project, and returns its name.
QByteArray lcStudioReader::AddPart(const QString& Name, std::optional<quint32> FileIndex, const QByteArray& Text, QStringList& Names)
{
	// Models have no folders.
	const QString ModelName = MakeProjectName(Name);

	mParts.push_back(PendingPart{ ModelName, FileIndex, Text });
	AddName(Names, ModelName);

	return ModelName.toUtf8();
}

// Returns the name of a placeholder for a part that nothing is known about. When the project is saved and opened again, LeoCAD looks for it in the library and in the folder of the project.
QByteArray lcStudioReader::AddUnknownPart(const QByteArray& Reference)
{
	const QString Name = QString::fromUtf8(Reference);
	const QString ProjectName = MakeProjectName(Name);

	AddName(mReport.UnknownParts, Name);
	mUnknownPartCount++;

	if (ProjectName == Name)
		return Reference;

	AddName(mReport.RenamedModels, Name + QLatin1String(" = ") + ProjectName);

	return ProjectName.toUtf8();
}

// Finds a part of the library with a number of BrickLink. Only numbers of a single part are used.
QByteArray lcStudioReader::FindPartByNumber(const QString& Name)
{
	if (!Name.endsWith(QLatin1String(".dat")) || Name.contains(QLatin1Char('/')))
		return QByteArray();

	if (!mNumbers)
	{
		mNumbers.emplace();

		for (const auto& [Number, PieceData] : lcGetPiecesLibrary()->GetBrickLinkNumbers())
		{
			const auto [NumberIt, Inserted] = mNumbers->emplace(Number.toLower(), PieceData);

			if (!Inserted)
				NumberIt->second = nullptr;
		}
	}

	const auto NumberIt = mNumbers->find(Name.left(Name.size() - 4));

	if (NumberIt != mNumbers->end())
		return NumberIt->second ? QByteArray(NumberIt->second->mFileName) : QByteArray();

	// Parts without a print have the same number in the library.
	static const QRegularExpression PlainNumber(QLatin1String("^[0-9]+[a-z]?\\.dat$"));
	const lcPieceData* const PieceData = PlainNumber.match(Name).hasMatch() ? lcGetPiecesLibrary()->FindPieceData(Name.toLatin1().constData(), nullptr) : nullptr;

	return PieceData && PieceData->IsLibraryPiece() ? QByteArray(PieceData->mFileName) : QByteArray();
}

// Returns the place and the name of the next part in a model.
bool lcStudioReader::GetReference(const QByteArray& Text, int& Position, QByteArray& Place, QByteArray& Name)
{
	QByteArray Line;

	while (GetLine(Text, Position, Line))
	{
		if (!Line.startsWith("1 "))
			continue;

		int NameBegin = 0;

		for (int TokenIndex = 0; TokenIndex < 14 && NameBegin != -1; TokenIndex++)
			NameBegin = static_cast<int>(Line.indexOf(' ', NameBegin + (TokenIndex ? 1 : 0)));

		// The color has another number in the copy.
		const int PlaceBegin = static_cast<int>(Line.indexOf(' ', 2));

		if (NameBegin == -1 || PlaceBegin == -1 || PlaceBegin >= NameBegin)
			continue;

		Place = Line.mid(PlaceBegin, NameBegin - PlaceBegin);
		Name = Line.mid(NameBegin).trimmed();

		return true;
	}

	return false;
}

// The file model2.ldr has a copy of the model with the names of BrickLink and the lines of all parts.
void lcStudioReader::ReadCopies()
{
	mCopies.emplace();

	const auto EntryIt = mEntries.find(QLatin1String("model2.ldr"));

	if (EntryIt == mEntries.end())
		return;

	lcResult<QByteArray> Text = ReadEntry(EntryIt->second);

	if (Text)
		mCopyText = std::move(Text.value());

	const lcResult<std::vector<Block>> Copies = SplitModels(mCopyText, QString(), false);
	const lcResult<std::vector<Block>> Models = SplitModels(mMainText, QString(), false);

	// The model is complete without the copy.
	if (!Text || !Copies || !Models)
	{
		mUsedEntries.erase(EntryIt->second);
		return;
	}

	for (const Block& CopyBlock : Copies.value())
		mCopies->emplace(mCopies->empty() ? QString() : MakePartId(CopyBlock.Name.toUtf8()), ModelCopy{ CopyBlock.Text, std::nullopt, QByteArray() });

	for (const Block& Model : Models.value())
	{
		const QString Id = MakePartId(Model.Name.toUtf8());
		const auto CopyIt = mCopies->find(Id == mMainName ? QString() : Id);

		if (CopyIt == mCopies->end())
			continue;

		QByteArray Place, Name, CopyPlace, CopyName;
		int Position = 0, CopyPosition = 0;

		while (GetReference(Model.Text, Position, Place, Name) && GetReference(CopyIt->second.Text, CopyPosition, CopyPlace, CopyName))
			if (Place == CopyPlace)
				mCopyNames.emplace(MakePartId(Name), MakePartId(CopyName));
	}
}

// Returns the copy with the lines of a part, or null if there is none.
lcStudioReader::ModelCopy* lcStudioReader::FindCopy(const QString& Name)
{
	const auto CopyIt = mCopies->find(Name);

	if (Name.isEmpty() || CopyIt == mCopies->end())
		return nullptr;

	ModelCopy& PartCopy = CopyIt->second;

	if (!PartCopy.IsShape)
	{
		PartCopy.IsShape = false;

		if (!PartCopy.Text.contains("0 IsSubModel True"))
		{
			QByteArray Line;

			for (int Position = 0; !PartCopy.IsShape.value() && GetLine(PartCopy.Text, Position, Line); )
				PartCopy.IsShape = Line.size() > 1 && (Line.at(0) == '1' || Line.at(0) == '3' || Line.at(0) == '4') && isspace(static_cast<unsigned char>(Line.at(1)));
		}
	}

	return PartCopy.IsShape.value() ? &PartCopy : nullptr;
}

// Returns the name that a model or a part has in the project, and remembers parts of the file that have to be read.
QByteArray lcStudioReader::ConvertReference(const QByteArray& Reference)
{
	const auto ModelIt = mModelNames.find(QString::fromUtf8(Reference));

	if (ModelIt != mModelNames.end())
		return ModelIt->second;

	const QString Name = MakePartId(Reference);
	const auto LowerModelIt = mLowerModelNames.find(Name);

	if (LowerModelIt != mLowerModelNames.end())
		return LowerModelIt->second;

	const auto [ReferenceIt, Inserted] = mReferences.emplace(Name, Reference);

	if (!Inserted)
		return ReferenceIt->second;

	const QByteArray LibraryName = Name.toLatin1();
	lcPiecesLibrary* const Library = lcGetPiecesLibrary();
	const lcPieceData* const PieceData = Library->FindPieceData(LibraryName.constData(), nullptr);
	const std::optional<quint32> FileIndex = FindCustomPart(Name);

	if ((PieceData && PieceData->IsLibraryPiece()) || Library->FindPrimitive(LibraryName.toUpper().constData()))
	{
		if (FileIndex)
		{
			mUsedEntries.insert(*FileIndex);
			AddName(mReport.ReplacedCustomParts, Name);
		}

		return Reference;
	}

	if (FileIndex)
	{
		// Other names can mean the same file, because the folder can be a part of the name.
		QByteArray& PartName = mCustomParts[*FileIndex];

		if (PartName.isEmpty())
			PartName = AddPart(Name, FileIndex, QByteArray(), mReport.CustomParts);

		ReferenceIt->second = PartName;
		return PartName;
	}

	if (!mCopies)
		ReadCopies();

	// Studio has the numbers of BrickLink for printed parts, some of them with a prefix.
	QStringList Numbers(Name.startsWith(QLatin1String("bl_")) ? Name.mid(3) : Name);
	const auto CopyNameIt = mCopyNames.find(Name);

	if (CopyNameIt != mCopyNames.end())
		Numbers.append(CopyNameIt->second);

	for (const QString& Number : Numbers)
	{
		const QByteArray Part = FindPartByNumber(Number);

		if (!Part.isEmpty())
		{
			AddName(mReport.MatchedParts, Name + QLatin1String(" = ") + QString::fromLatin1(Part));
			ReferenceIt->second = Part;

			return Part;
		}
	}

	for (const QString& Number : Numbers)
	{
		if (ModelCopy* const PartCopy = FindCopy(Number))
		{
			// Many names can have the same shape.
			if (PartCopy->PartName.isEmpty())
				PartCopy->PartName = AddPart(Name, std::nullopt, PartCopy->Text, mReport.CopiedParts);

			ReferenceIt->second = PartCopy->PartName;
			return PartCopy->PartName;
		}
	}

	ReferenceIt->second = AddUnknownPart(Reference);

	return ReferenceIt->second;
}

// The copies have the color numbers of BrickLink, and negative ones for colors that BrickLink doesn't have.
QByteArray lcStudioReader::ConvertCopyColor(const QByteArray& Token)
{
	if (mCopyColors.empty())
	{
		mCopyColors = { { -1, 16 }, { -2, 24 }, { -10, 493 }, { -11, 494 }, { -12, 495 } };

		const lcBrickLinkMapping Mapping;

		for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
			if (const std::optional<int> Color = Mapping.GetColor(static_cast<int>(ColorIndex)))
				mCopyColors.emplace(*Color, gColorList[ColorIndex].Code);
	}

	bool Ok = false;
	const auto ColorIt = mCopyColors.find(Token.toInt(&Ok));

	if (Ok && ColorIt != mCopyColors.end())
		return QByteArray::number(ColorIt->second);

	AddName(mReport.UnknownColors, QLatin1String("BrickLink ") + QString::fromUtf8(Token));

	return "16";
}

// Only used to tell the user which version it was.
void lcStudioReader::ReadVersion()
{
	const auto EntryIt = mEntries.find(QLatin1String(".info"));

	if (EntryIt == mEntries.end() || mZipFile.mFiles[EntryIt->second].uncompressed_size > 65536)
		return;

	mUsedEntries.insert(EntryIt->second);

	if (const lcResult<QByteArray> Text = ReadEntry(EntryIt->second))
		mReport.StudioVersion = MakeDisplayName(QJsonDocument::fromJson(Text.value()).object().value(QLatin1String("version")).toString().trimmed().left(32));
}

void lcStudioReader::AddColor(const QByteArray& Token)
{
	if (!mColors.insert(Token).second)
		return;

	bool Ok = false;
	const quint32 Code = Token.startsWith("0x") || Token.startsWith("0X") ? Token.toUInt(&Ok, 16) : Token.toUInt(&Ok);

	if (!Ok || !lcIsKnownColor(Code))
		AddName(mReport.UnknownColors, QString::fromUtf8(Token));
}

// Removes the lines that use other files or that only Studio understands, and finds the parts that the model uses.
lcResult<QByteArray> lcStudioReader::ConvertModel(const QByteArray& Text, bool IsCopy)
{
	QByteArray Model;
	QByteArray Line;

	Model.reserve(Text.size());

	for (int LinePosition = 0; GetLine(Text, LinePosition, Line); )
	{
		// Each line needs much more memory in the project than in the file.
		if (++mLineCount > LC_STUDIO_MAX_LINES)
			return lcUnexpected(tr("The file has more than %1 lines.").arg(LC_STUDIO_MAX_LINES));

		if (Line.at(0) == '1' && ++mPieceCount > LC_STUDIO_MAX_PIECES)
			return lcUnexpected(tr("The file has more than %1 parts.").arg(LC_STUDIO_MAX_PIECES));

		if (Line.at(0) == '0')
		{
			int CommandBegin = 1;

			// The library also skips other characters before a command.
			while (CommandBegin < Line.size() && (Line.at(CommandBegin) <= 32 || Line.at(CommandBegin) >= 127))
				CommandBegin++;

			const QByteArray Command = GetCommand(Line, CommandBegin);

			if (Command.startsWith("PE_TEX_"))
			{
				mReport.SkippedTextures += Command.startsWith("PE_TEX_INFO");
				continue;
			}

			// These are the names of files on the computer that wrote the model.
			if (Command.startsWith("!TEXMAP") || Command.startsWith("!:"))
			{
				mReport.SkippedTextureLines += Command.startsWith("!TEXMAP");
				continue;
			}

			if (Command.startsWith("!LEOCAD MODEL ASSET_SOURCE") || Command.startsWith("!LEOCAD POV_RAY HEADER_INCLUDE_FILE") || Command.startsWith("!LEOCAD POV_RAY FOOTER_INCLUDE_FILE"))
				continue;

			// Their names are compared with all others, which takes long for a large number of them.
			if ((Command.startsWith("!LEOCAD CAMERA") || Command.startsWith("!LEOCAD LIGHT") || Command.startsWith("!LEOCAD GROUP BEGIN")) && ++mObjectCount > LC_STUDIO_MAX_OBJECTS)
				return lcUnexpected(tr("The file has more than %1 cameras, lights and groups.").arg(LC_STUDIO_MAX_OBJECTS));

			const QByteArray FileCommand = GetCommand(Line, 1);

			// Without a name these aren't the start of another model, but LeoCAD would ignore the rest of the text.
			if (FileCommand == "FILE" || FileCommand == "NOFILE" || FileCommand == "!DATA")
				continue;
		}
		else if (Line.at(0) >= '1' && Line.at(0) <= '5')
		{
			// Only split what is needed, the name can have spaces.
			const int TokenCount = Line.at(0) == '1' ? 14 : 2;
			int Position = 0;
			int ColorBegin = 0;
			int ColorEnd = 0;

			for (int TokenIndex = 0; TokenIndex < TokenCount; TokenIndex++)
			{
				const int TokenBegin = Position;

				while (Position < Line.size() && !isspace(static_cast<unsigned char>(Line.at(Position))))
					Position++;

				if (TokenIndex == 1)
				{
					ColorBegin = TokenBegin;
					ColorEnd = Position;
				}

				while (Position < Line.size() && isspace(static_cast<unsigned char>(Line.at(Position))))
					Position++;
			}

			QByteArray Color = Line.mid(ColorBegin, ColorEnd - ColorBegin);

			if (IsCopy)
				Color = ConvertCopyColor(Color);
			else
				AddColor(Color);

			Model += Line.left(ColorBegin) + Color;

			if (Line.at(0) == '1' && Position < Line.size())
				Model += Line.mid(ColorEnd, Position - ColorEnd) + ConvertReference(Line.mid(Position)) + "\r\n";
			else
				Model += Line.mid(ColorEnd) + "\r\n";

			if (mUnknownPartCount > LC_STUDIO_MAX_UNKNOWN_PARTS)
				return lcUnexpected(tr("The file has more than %1 different parts that are not in the parts library.").arg(LC_STUDIO_MAX_UNKNOWN_PARTS));

			continue;
		}

		Model += Line + "\r\n";
	}

	mConvertedSize += Model.size();

	if (mConvertedSize > LC_STUDIO_MAX_TEXT_SIZE)
		return lcUnexpected(tr("The models and parts in the file are larger than the limit of %1 MB.").arg(LC_STUDIO_MAX_TEXT_SIZE >> 20));

	// Most of a text can be empty.
	Model.squeeze();

	return Model;
}

void lcStudioReader::AddSkippedEntries()
{
	for (quint32 FileIndex = 0; FileIndex < mZipFile.mFiles.size(); FileIndex++)
	{
		const QString Name = QString::fromUtf8(mZipFile.mFiles[FileIndex].file_name);

		if (mUsedEntries.count(FileIndex) || Name.endsWith(QLatin1Char('/')))
			continue;

		mReport.SkippedEntryCount++;
		AddName(mReport.SkippedEntries, Name);

		// Studio writes these to all files, they only have copies of the model or can be made again.
		static const QRegularExpression Copy(QLatin1String("^(model2|modelv1|modelv2)\\.ldr$|^model\\.lxfml$|^thumbnail\\.png$|^errorpartlist\\.err$|^\\.info$|^customparts/(connectivity|collider)/"));

		if (!Copy.match(NormalizeName(Name)).hasMatch())
			AddName(mReport.LostEntries, Name);
	}
}

lcResult<lcStudioDocument> lcStudioReader::Read(const QString& ModelName, bool RenameMainModel)
{
	if (mFile->GetLength() > LC_STUDIO_MAX_FILE_SIZE)
		return lcUnexpected(tr("The file is larger than the limit of %1 MB.").arg(LC_STUDIO_MAX_FILE_SIZE >> 20));

	if (!mZipFile.OpenRead(std::move(mFile), LC_STUDIO_MAX_ENTRIES))
	{
		if (mZipFile.GetOpenError() == lcZipFileError::TooLarge)
			return lcUnexpected(tr("The file has more than %1 entries.").arg(LC_STUDIO_MAX_ENTRIES));

		return lcUnexpected(tr("The file is damaged, or it isn't a BrickLink Studio file."));
	}

	mZipFile.SetPassword(LC_STUDIO_PASSWORD);

	for (quint32 FileIndex = 0; FileIndex < mZipFile.mFiles.size(); FileIndex++)
	{
		const QString Name = NormalizeName(QString::fromUtf8(mZipFile.mFiles[FileIndex].file_name));

		// Nothing is written to these names, but no program that means well uses them.
		if (!Name.startsWith(QLatin1Char('/')) && !Name.contains(QLatin1Char(':')) && !Name.split(QLatin1Char('/')).contains(QLatin1String("..")))
			mEntries.emplace(Name, FileIndex);
	}

	const auto MainEntry = mEntries.find(QLatin1String("model.ldr"));

	if (MainEntry == mEntries.end())
		return lcUnexpected(tr("This isn't a BrickLink Studio file, because it has no model.ldr."));

	lcResult<QByteArray> MainText = ReadEntry(MainEntry->second);

	if (!MainText)
		return lcUnexpected(MainText.error());

	mMainText = std::move(MainText.value());

	lcResult<std::vector<Block>> MainBlocks = SplitModels(mMainText, ModelName, true);

	if (!MainBlocks)
		return lcUnexpected(MainBlocks.error());

	std::vector<Block> Blocks;
	lcStudioDocument Document;

	for (Block& Model : MainBlocks.value())
	{
		QString Name = RenameMainModel && Blocks.empty() ? ModelName : Model.Name;

		// Studio uses the name of the file for the main model, and names without an extension for the others.
		if (Name.endsWith(QLatin1String(".io"), Qt::CaseInsensitive))
			Name.chop(3);

		if (!HasModelExtension(Name))
			Name += QLatin1String(".ldr");

		if (Model.Name.isEmpty())
		{
			AddName(mReport.SkippedBlocks, Model.Name);
			continue;
		}

		const QString ProjectName = MakeProjectName(Name);
		const QString Id = MakePartId(Model.Name.toUtf8());

		if (ProjectName != Name)
			AddName(mReport.RenamedModels, Model.Name + QLatin1String(" = ") + ProjectName);

		if (Blocks.empty())
			mMainName = Id;

		mModelNames.emplace(Model.Name, ProjectName.toUtf8());
		mLowerModelNames.emplace(Id, ProjectName.toUtf8());
		Model.Name = ProjectName;
		Blocks.push_back(std::move(Model));
	}

	// References can also have the extension that the file doesn't have.
	for (const Block& Model : Blocks)
		mLowerModelNames.emplace(MakePartId(Model.Name.toUtf8()), Model.Name.toUtf8());

	const auto AddModel = [this, &Document](const QString& Name, const QByteArray& Text, bool IsCopy)
	{
		lcResult<QByteArray> Converted = ConvertModel(Text, IsCopy);

		if (!Converted)
			return lcResult<void>(lcUnexpected(Converted.error()));

		Document.Models.emplace_back(Name, std::move(Converted.value()));

		return lcResult<void>();
	};

	for (const Block& Model : Blocks)
		if (const lcResult<void> Added = AddModel(Model.Name, Model.Text, false); !Added)
			return lcUnexpected(Added.error());

	// Parts can use more of them.
	for (size_t PartIndex = 0; PartIndex < mParts.size(); PartIndex++)
	{
		if (PartIndex == LC_STUDIO_MAX_CUSTOM_PARTS)
			return lcUnexpected(tr("The file has more than %1 custom parts.").arg(LC_STUDIO_MAX_CUSTOM_PARTS));

		const PendingPart Part = std::move(mParts[PartIndex]);

		if (!Part.FileIndex)
		{
			if (const lcResult<void> Added = AddModel(Part.Name, Part.Text, true); !Added)
				return lcUnexpected(Added.error());

			continue;
		}

		const lcResult<QByteArray> Text = ReadEntry(*Part.FileIndex);

		if (!Text)
			return lcUnexpected(Text.error());

		const lcResult<std::vector<Block>> PartBlocks = SplitModels(Text.value(), Part.Name, true);

		if (!PartBlocks)
			return lcUnexpected(PartBlocks.error());

		if (const lcResult<void> Added = AddModel(Part.Name, PartBlocks.value().empty() ? QByteArray() : PartBlocks.value().front().Text, false); !Added)
			return lcUnexpected(Added.error());
	}

	if (Document.Models.empty())
		return lcUnexpected(tr("The file has no models."));

	ReadVersion();
	AddSkippedEntries();
	Document.Report = std::move(mReport);

	return Document;
}

}

QStringList lcStudioImportReport::GetWarnings() const
{
	const auto Join = [](const QStringList& Names)
	{
		return Names.join(QLatin1String(", ")) + (Names.size() == LC_STUDIO_MAX_LISTED_NAMES ? QLatin1String(", ...") : QLatin1String());
	};

	QStringList Warnings;

	if (!UnknownParts.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "These parts are not in the parts library and are shown as a placeholder: %1").arg(Join(UnknownParts)));

	if (!UnknownColors.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "LeoCAD doesn't know these colors and shows them as gray: %1").arg(Join(UnknownColors)));

	if (!CustomParts.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "These custom parts are models of the project now: %1").arg(Join(CustomParts)));

	if (!RenamedModels.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "These models and unknown parts have another name in the project, because the one in the file is used twice, is a path or is too long: %1").arg(Join(RenamedModels)));

	if (!CopiedParts.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "These parts are not in the parts library. The shapes that the file has are models of the project now: %1").arg(Join(CopiedParts)));

	if (!MatchedParts.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "These parts were found by their BrickLink number, check that they are in the right place: %1").arg(Join(MatchedParts)));

	if (!ReplacedCustomParts.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "The version of the parts library was used instead of these custom parts: %1").arg(Join(ReplacedCustomParts)));

	if (SkippedTextures)
		Warnings.append(QCoreApplication::translate("lcStudioReader", "Pictures on custom parts that were left out: %1").arg(SkippedTextures));

	if (SkippedTextureLines)
		Warnings.append(QCoreApplication::translate("lcStudioReader", "Lines with textures from other files that were left out: %1").arg(SkippedTextureLines));

	if (!SkippedBlocks.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "Embedded data, and models without a name, that were left out: %1").arg(Join(SkippedBlocks)));

	if (!LostEntries.isEmpty())
		Warnings.append(QCoreApplication::translate("lcStudioReader", "These parts of the file, such as instructions of BrickLink Studio, were left out: %1").arg(Join(LostEntries)));

	return Warnings;
}

lcResult<lcStudioDocument> lcReadStudioFile(std::unique_ptr<lcFile> File, const QString& ModelName, bool RenameMainModel)
{
	return lcStudioReader(std::move(File)).Read(ModelName, RenameMainModel);
}

lcResult<lcStudioDocument> lcReadStudioFile(const QString& FileName, bool RenameMainModel)
{
	std::unique_ptr<lcDiskFile> File = std::make_unique<lcDiskFile>(FileName);

	if (!File->Open(QIODevice::ReadOnly))
		return lcUnexpected(QCoreApplication::translate("lcStudioReader", "The file can't be read."));

	return lcReadStudioFile(std::move(File), QFileInfo(FileName).completeBaseName() + QLatin1String(".ldr"), RenameMainModel);
}
