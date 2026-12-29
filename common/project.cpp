#include "lc_global.h"
#include "lc_math.h"
#include "lc_mesh.h"
#include "lc_meshloader.h"
#include "lc_texture.h"
#include "lc_previewwidget.h"
#include "piece.h"
#include "lc_piecedata.h"
#include "camera.h"
#include "project.h"
#include "light.h"
#include "lc_mainwindow.h"
#include "lc_view.h"
#include "lc_library.h"
#include "lc_thumbnailmanager.h"
#include "lc_application.h"
#include "lc_profile.h"
#include "lc_exportfolder.h"
#include "lc_file.h"
#include "lc_imagereader.h"
#include "lc_studioimport.h"
#include "lc_zipfile.h"
#include "lc_modelcheck.h"
#include "lc_modellistdialog.h"
#include "lc_partdecorator.h"
#include "lc_povrayexport.h"
#include "lc_bricklink.h"
#include "lc_string.h"
#include "lc_colors.h"
#include "lc_qutils.h"

lcHTMLExportOptions::lcHTMLExportOptions(const Project* Project)
{
	QString FileName = Project->GetFileName();

	if (!FileName.isEmpty())
		PathName = QFileInfo(FileName).canonicalPath();

	int ImageOptions = lcGetProfileInt(LC_PROFILE_HTML_IMAGE_OPTIONS);
	int HTMLOptions = lcGetProfileInt(LC_PROFILE_HTML_OPTIONS);

	TransparentImages = (ImageOptions & LC_IMAGE_TRANSPARENT) != 0;
	SubModels = (HTMLOptions & (LC_HTML_SUBMODELS)) != 0;
	CurrentOnly = (HTMLOptions & LC_HTML_CURRENT_ONLY) != 0;
	SinglePage = (HTMLOptions & LC_HTML_SINGLEPAGE) != 0;
	IndexPage = (HTMLOptions & LC_HTML_INDEX) != 0;
	StepImagesWidth = lcGetProfileInt(LC_PROFILE_HTML_IMAGE_WIDTH);
	StepImagesHeight = lcGetProfileInt(LC_PROFILE_HTML_IMAGE_HEIGHT);
	PartsListStep = (HTMLOptions & LC_HTML_LISTSTEP) != 0;
	PartsListEnd = (HTMLOptions & LC_HTML_LISTEND) != 0;
}

void lcHTMLExportOptions::SaveDefaults()
{
	int HTMLOptions = 0;

	if (SubModels)
		HTMLOptions |= LC_HTML_SUBMODELS;
	if (CurrentOnly)
		HTMLOptions |= LC_HTML_CURRENT_ONLY;
	if (SinglePage)
		HTMLOptions |= LC_HTML_SINGLEPAGE;
	if (IndexPage)
		HTMLOptions |= LC_HTML_INDEX;
	if (PartsListStep)
		HTMLOptions |= LC_HTML_LISTSTEP;
	if (PartsListEnd)
		HTMLOptions |= LC_HTML_LISTEND;

	lcSetProfileInt(LC_PROFILE_HTML_IMAGE_OPTIONS, TransparentImages ? LC_IMAGE_TRANSPARENT : 0);
	lcSetProfileInt(LC_PROFILE_HTML_OPTIONS, HTMLOptions);
	lcSetProfileInt(LC_PROFILE_HTML_IMAGE_WIDTH, StepImagesWidth);
	lcSetProfileInt(LC_PROFILE_HTML_IMAGE_HEIGHT, StepImagesHeight);
}

Project::Project(bool IsPreview)
	: mIsPreview(IsPreview)
{
	mModified = false;
	mActiveModel = new lcModel(tr(mIsPreview ? "Preview.ldr" : "New Model.ldr"), this, mIsPreview);
	mActiveModel->CreatePieceData(this);
	mActiveModel->SetSaved();
	mModels.emplace_back(mActiveModel);

	if (!mIsPreview)
	{
		mFileCheckTimer.setSingleShot(true);
		mFileCheckTimer.setInterval(150);
		QObject::connect(&mFileWatcher, &QFileSystemWatcher::fileChanged, &mFileWatcher, [this]() { mFileCheckTimer.start(); });
		QObject::connect(&mFileWatcher, &QFileSystemWatcher::directoryChanged, &mFileWatcher, [this]() { mFileCheckTimer.start(); });
		QObject::connect(&mFileCheckTimer, &QTimer::timeout, &mFileWatcher, [this]() { CheckForFileChanges(); });
	}
}

Project::~Project()
{
	if (!mClosed)
		ReleaseContents();
}

void Project::ReleaseContents()
{
	mFileCheckTimer.stop();
	ClearModels();
	lcGetPiecesLibrary()->ReleaseProjectPieceData(this);
}

lcResult<void> Project::Close()
{
	Q_ASSERT(QThread::currentThread() == qApp->thread());

	if (HasActiveBatchEdit())
		return lcUnexpected(tr("The project has an active edit group."));

	if (this == lcGetActiveProject())
		return lcUnexpected(tr("Activate another project before closing this one."));

	if (mClosed)
		return lcResult<void>();

	mClosed = true;
	mFileRevision++;
	ReleaseContents();
	mDocumentBlocks.clear();
	mLoadWarnings.clear();
	mEmbeddedData.clear();
	mEmbeddedDataIndex.Edit().clear();
	mDecorationPictures.clear();
	mTabLayout.clear();
	return lcResult<void>();
}

// The candidate has finished loading and the window has detached its views.
// Keep this project's layout and Qt connections, replacing only file contents.
void Project::ReplaceContents(Project& Candidate)
{
	Q_ASSERT(!mClosed && !mIsPreview && !Candidate.mIsPreview && this != &Candidate);

	ReleaseContents();
	mFileRevision++;

	mClipboardIdentity = Candidate.mClipboardIdentity;
	mModified = Candidate.mModified;
	mFileOutdated = Candidate.mFileOutdated;
	mFileName = std::move(Candidate.mFileName);
	mFileHash = std::move(Candidate.mFileHash);
	mFileExists = Candidate.mFileExists;
	mFileReadable = Candidate.mFileReadable;
	mFileReadAttempts = 0;
	mFileChangePending = Candidate.mFileChangePending;
	mDocumentBlocks = std::move(Candidate.mDocumentBlocks);
	mLoadWarnings = std::move(Candidate.mLoadWarnings);
	mStudioImportReport = std::move(Candidate.mStudioImportReport);
	mEmbeddedData = std::move(Candidate.mEmbeddedData);
	mEmbeddedDataIndex = Candidate.mEmbeddedDataIndex;
	mDecorationPictures = std::move(Candidate.mDecorationPictures);
	mBlockedFiles = std::move(Candidate.mBlockedFiles);
	mModels = std::move(Candidate.mModels);
	mActiveModel = Candidate.mActiveModel;
	Candidate.mActiveModel = nullptr;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Model->SetProject(this, false);

	lcGetPiecesLibrary()->TransferProjectPieceData(&Candidate, this);
}

void Project::ClearModels()
{
	mActiveModel = nullptr;
	mModels.clear();
}

lcPieceData* Project::FindPieceData(const std::string& Name) const
{
	const std::map<std::string, lcPieceData*>::const_iterator It = mPieceIndex.find(Name);

	return It == mPieceIndex.end() ? nullptr : It->second;
}

void Project::RegisterPieceData(const std::string& Name, lcPieceData* PieceData)
{
	lcPieceData*& Entry = mPieceIndex[Name];

	if (Entry == PieceData)
		return;

	Entry = PieceData;
	mPieceNames[PieceData].push_back(Name);
}

void Project::UnregisterPieceData(lcPieceData* PieceData)
{
	const auto Names = mPieceNames.find(PieceData);

	if (Names == mPieceNames.end())
		return;

	for (const std::string& Name : Names->second)
	{
		const auto Entry = mPieceIndex.find(Name);

		if (Entry != mPieceIndex.end() && Entry->second == PieceData)
			mPieceIndex.erase(Entry);
	}

	mPieceNames.erase(Names);
}

void Project::ClearPieceDataIndex()
{
	mPieceIndex.clear();
	mPieceNames.clear();
}

void Project::TransferPieceDataIndexTo(Project* Destination)
{
	for (const std::map<std::string, lcPieceData*>::value_type& Entry : mPieceIndex)
	{
		if (!Destination->FindPieceData(Entry.first))
			Destination->RegisterPieceData(Entry.first, Entry.second);
	}

	ClearPieceDataIndex();
}

bool Project::CanShareMergePieceData(const lcPieceData* Existing, const lcPieceData* Incoming)
{
	if (Existing == Incoming)
		return true;

	if (Existing->IsLibraryPiece() || Incoming->IsLibraryPiece() || Existing->IsModel() || Incoming->IsModel())
		return false;

	// The callers have already matched filenames. Two missing part references
	// can share an identity, while failed library parts and models cannot.
	if (!Existing->IsProject() && !Incoming->IsProject())
		return Existing->GetAssetState() == lcAssetState::Failed && Incoming->GetAssetState() == lcAssetState::Failed;

	if (!Existing->IsProject() || !Incoming->IsProject())
		return false;

	const QString ExistingPath = QFileInfo(Existing->GetProject()->GetFileName()).canonicalFilePath();
	const QString IncomingPath = QFileInfo(Incoming->GetProject()->GetFileName()).canonicalFilePath();

	return !ExistingPath.isEmpty() && ExistingPath == IncomingPath;
}

lcModel* Project::GetModel(const QString& FileName) const
{
	for (const std::unique_ptr<lcModel>& Model : mModels)
		if (Model->GetProperties().mFileName == FileName)
			return Model.get();

	return nullptr;
}

bool Project::HasActiveBatchEdit() const
{
	return std::any_of(mModels.begin(), mModels.end(), [](const std::unique_ptr<lcModel>& Model)
	{
		return Model->IsBatchEditActive();
	});
}

bool Project::IsModified() const
{
	return mFileOutdated || HasEdits();
}

bool Project::HasEdits() const
{
	if (mModified)
		return true;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		if (Model->IsModified())
			return true;

	return false;
}

QString Project::GetTitle() const
{
	if (!mFileName.isEmpty())
		return QFileInfo(mFileName).fileName();

	return mModels.size() == 1 ? tr("New Model.ldr") : tr("New Model.mpd");
}

QString Project::GetImageFileName(bool AllowCurrentFolder) const
{
	QString FileName = GetFileName();

	if (!FileName.isEmpty())
	{
		QString Extension = QFileInfo(FileName).suffix();
		if (!Extension.isEmpty())
			FileName = FileName.left(FileName.length() - Extension.length() - 1);
	}
	else
	{
		if (AllowCurrentFolder)
			FileName = QLatin1String("image");
		else
		{
			QStringList CachePathList = QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation);
			FileName = CachePathList.first();
			FileName = QDir(FileName).absoluteFilePath(QLatin1String("image"));
		}
	}

	return QDir::toNativeSeparators(FileName) + lcGetProfileString(LC_PROFILE_IMAGE_EXTENSION);
}

void Project::SetActiveModel(lcModel* ActiveModel, bool UpdateInterface)
{
	if (mClosed || !ActiveModel || ActiveModel->GetProject() != this)
		return;

	mActiveModel = ActiveModel;

	if (!mIsPreview && this == lcGetActiveProject() && gMainWindow && UpdateInterface)
	{
		gMainWindow->SetCurrentModelTab(mActiveModel, true);

		lcView* EditingView = gMainWindow->GetActiveView();

		if (EditingView)
		{
			EditingView->UpdateActiveSubmodelTransform();
			EditingView->GetActiveModel()->UpdateInterface();
		}
	}
}

void Project::SetActiveModel(int ModelIndex, bool UpdateInterface)
{
	if (ModelIndex < 0 || ModelIndex >= static_cast<int>(mModels.size()))
		return;

	SetActiveModel(mModels[ModelIndex].get(), UpdateInterface);
}

void Project::SetActiveModel(const QString& FileName, bool UpdateInterface)
{
	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		if (FileName.compare(Model->GetFileName(), Qt::CaseInsensitive) == 0)
		{
			SetActiveModel(Model.get(), UpdateInterface);
			return;
		}
	}
}

QString Project::GetNewModelName(QWidget* ParentWidget, const QString& DialogTitle, const QString& SuggestedName, const QString& CurrentName, const QStringList& ExistingModels) const
{
	QString Name = SuggestedName.isEmpty() ? CurrentName : SuggestedName;

	if (Name.isEmpty())
	{
		const QString Prefix = tr("Submodel #");
		int Max = 0;

		for (int ModelIdx = 0; ModelIdx < ExistingModels.size(); ModelIdx++)
		{
			const QString& ExistingName = ExistingModels[ModelIdx];

			if (ExistingName.startsWith(Prefix))
			{
				QString NumberString = ExistingName.mid(Prefix.length());
				QTextStream Stream(&NumberString);
				int Number;
				Stream >> Number;
				Max = qMax(Max, Number);
			}
		}

		Name = Prefix + QString::number(Max + 1) + ".ldr";
	}

	for (;;)
	{
		bool Ok = false;

		Name = QInputDialog::getText(ParentWidget, DialogTitle, tr("Submodel Name:"), QLineEdit::Normal, Name, &Ok);

		if (!Ok)
			return QString();

		const lcResult<QString> Result = ValidateModelName(Name, CurrentName, ExistingModels);

		if (Result)
			return Result.value();

		QMessageBox::information(ParentWidget, DialogTitle, Result.error());
	}
}

lcResult<QString> Project::ValidateModelName(QString Name, const QString& CurrentName, const QStringList& ExistingModels) const
{
	// Files don't have the spaces around a name, so it could be the same as another one after loading them.
	if (Name != CurrentName)
		Name = Name.trimmed();

	if (Name.isEmpty())
		return lcUnexpected(tr("The submodel name cannot be empty."));

	const QString Extension = Name.right(4).toLower();

	if (Name.length() < 5 || (Extension != ".dat" && Extension != ".ldr" && Extension != ".mpd"))
		Name += ".ldr";

	if (ExistingModels.contains(Name, Qt::CaseInsensitive) && Name != CurrentName)
		return lcUnexpected(tr("A submodel named '%1' already exists. Please enter a unique name.").arg(Name));

	if (Name == CurrentName)
		return Name;

	if (Name.size() >= LC_PIECE_NAME_LEN)
		return lcUnexpected(tr("The submodel name is too long."));

	const lcPieceData* Existing = FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()));

	if (Existing && Existing->IsModel())
	{
		// The dialog can reuse the name of a model being removed or renamed.
		const lcModel* Model = Existing->GetModel();

		if (Model != GetModel(CurrentName) && ExistingModels.contains(Model->GetFileName(), Qt::CaseInsensitive))
			return lcUnexpected(tr("A submodel named '%1' already exists. Please enter a unique name.").arg(Name));
	}
	else if (Existing && (Existing->IsProject() || !CurrentName.isEmpty()))
		return lcUnexpected(tr("A piece named '%1' already exists in this model. Please enter a unique name.").arg(Name));

	return Name;
}

lcResult<void> Project::ValidateModelReferences(const std::map<std::string, const lcModel*>& Changes) const
{
	for (const auto& [Name, Model] : Changes)
		if (Model && Model->ReferencesModel(Model, Changes))
			return lcUnexpected(tr("The change to '%1' would create a circular reference.").arg(QString::fromLatin1(Name.c_str())));

	return lcResult<void>();
}

lcResult<std::unique_ptr<lcModel>> Project::CreateModel(const QString& Name, const lcModel* DuplicateSource)
{
	std::unique_ptr<lcModel> Model = std::make_unique<lcModel>(DuplicateSource ? DuplicateSource->GetFileName() : Name, this, false);

	if (DuplicateSource)
	{
		QBuffer Buffer;
		Buffer.setData(SerializeModelText(DuplicateSource, false, 0, lcModelSaveMode::Document));
		Buffer.open(QIODevice::ReadOnly);

		const lcResult<void> Loaded = Model->LoadLDraw(Buffer, this);

		if (!Loaded)
			return lcUnexpected(Loaded.error());

		Model->RestoreAssetSourceState(DuplicateSource->GetAssetSourceState());
	}

	Model->SetFileName(Name);
	Model->CreatePieceData(this);
	Model->SetSaved();
	mModified = true;
	return Model;
}

lcResult<lcModel*> Project::AddModel(const QString& Name, const lcModel* DuplicateSource)
{
	if (DuplicateSource && DuplicateSource->GetProject() != this)
		return lcUnexpected(tr("The model does not belong to this project."));

	QStringList Names;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Names.append(Model->GetFileName());

	const lcResult<QString> Validated = ValidateModelName(Name, QString(), Names);

	if (!Validated)
		return lcUnexpected(Validated.error());

	if (DuplicateSource)
	{
		const std::string Key = lcPiecesLibrary::NormalizePieceDataName(Validated.value().toLatin1().constData());
		const lcResult<void> Result = ValidateModelReferences({ { Key, DuplicateSource } });

		if (!Result)
			return lcUnexpected(Result.error());
	}

	lcResult<std::unique_ptr<lcModel>> Created = CreateModel(Validated.value(), DuplicateSource);

	if (!Created)
		return lcUnexpected(Created.error());

	mModels.emplace_back(std::move(Created.value()));
	NotifyModelsChanged();

	if (gMainWindow && this == lcGetActiveProject())
	{
		gMainWindow->UpdateTitle();
		gMainWindow->UpdateModels();
	}

	return mModels.back().get();
}

void Project::PrepareModelRemoval(const lcModel* Model)
{
	// Trim editing paths while the model and its cameras are still valid.
	lcView::RemoveEditingPathsFor(nullptr, Model);

	// Switching tabs redraws all open views, including inactive ones.
	if (gMainWindow && this == lcGetActiveProject())
		gMainWindow->RemoveModelTab(Model);

	// A later model can reuse this address but must not inherit its saved MPD blocks.
	mDocumentBlocks.erase(std::remove_if(mDocumentBlocks.begin(), mDocumentBlocks.end(), [Model](const DocumentBlock& Block)
	{
		return Block.Model == Model;
	}), mDocumentBlocks.end());
}

lcResult<void> Project::RemoveModel(lcModel& Model)
{
	const auto It = std::find_if(mModels.begin(), mModels.end(), [&Model](const std::unique_ptr<lcModel>& Entry)
	{
		return Entry.get() == &Model;
	});

	if (It == mModels.end())
		return lcUnexpected(tr("The model does not belong to this project."));

	if (mModels.size() == 1)
		return lcUnexpected(tr("The model cannot be empty."));

	PrepareModelRemoval(&Model);

	if (mActiveModel == &Model)
		mActiveModel = nullptr;

	const lcInstructionsRename Removed{ Model.GetFileName(), QString() };

	mModels.erase(It);
	mModified = true;

	for (const std::unique_ptr<lcModel>& Other : mModels)
		Other->RenameCallouts({ Removed });

	NotifyModelsChanged();
	UpdateModelList(mActiveModel ? mActiveModel : GetMainModel());
	return lcResult<void>();
}

lcModel* Project::CreateNewModel(bool ShowModel)
{
	QStringList ModelNames;

	for (const std::unique_ptr<lcModel> &Model : mModels)
		ModelNames.append(Model->GetProperties().mFileName);

	QString Name = GetNewModelName(gMainWindow, tr("New Submodel"), QString(), QString(), ModelNames);

	if (Name.isEmpty())
		return nullptr;

	return AddEmptyModel(Name, ShowModel);
}

void Project::NotifyModelsChanged() const
{
	if (!mIsPreview)
		emit gApplication->GetProjectNotifier()->ModelsChanged(this);
}

lcModel* Project::AppendEmptyModel(const QString& Name)
{
	mModels.emplace_back(std::move(CreateModel(Name, nullptr).value()));
	NotifyModelsChanged();

	return mModels.back().get();
}

lcModel* Project::AddEmptyModel(const QString& Name, bool ShowModel)
{
	lcModel* Model = AppendEmptyModel(Name);

	if (ShowModel)
	{
		SetActiveModel(mModels.back().get(), true);

		lcView* ActiveView = gMainWindow ? gMainWindow->GetActiveView() : nullptr;

		if (ActiveView)
			ActiveView->GetCamera()->SetViewpoint(lcViewpoint::Home);

		if (gMainWindow)
			gMainWindow->UpdateTitle();
	}
	else
		SetActiveModel(mActiveModel, true);

	return Model;
}

bool Project::CanLoadProjectFile(const std::string& Name)
{
	if (mBlockFiles)
		mBlockedFiles.insert(Name);

	return mBlockedFiles.find(Name) == mBlockedFiles.end();
}

void Project::AllowProjectFile(const std::string& Name)
{
	mBlockedFiles.erase(Name);
}

// Counts the levels of submodels, without recursion because there can be any number of them. It also counts the submodels that a model has with all
// levels below it, where each one counts again for each copy of the models that use it.
class lcModelLevels
{
public:
	// The replacements are used instead of the current models of these pieces.
	explicit lcModelLevels(std::unordered_map<const lcPieceData*, const lcModel*> Replacements = {})
		: mReplacements(std::move(Replacements))
	{
	}

	// Counts at least this number of levels for a model, even if it has less.
	void SetMinLevels(const lcModel* Model, int Levels)
	{
		mMinLevelsModel = Model;
		mMinLevels = Levels;
	}

	// Counts as if a model had more submodels than it has now, or less if the number is negative.
	void SetAddedSubmodels(const lcModel* Model, qint64 Count)
	{
		mAddedSubmodelsModel = Model;
		mAddedSubmodels = Count;
	}

	qint64 GetSubmodelCount(const lcModel* Model)
	{
		GetLevels(Model);

		return mSubmodelCounts[Model];
	}

	// The number can double with each level, so it would overflow without a limit.
	static qint64 AddSubmodelCount(qint64 Count, qint64 Added)
	{
		return std::min(Count + Added, Q_INT64_C(1) << 40);
	}

	lcResult<void> CheckSubmodelCount(const lcModel* Model)
	{
		if (GetSubmodelCount(Model) <= Project::MaxPlacedSubmodels)
			return lcResult<void>();

		return lcUnexpected(Project::tr("Model '%1' would have more than %2 submodels. A submodel counts again for each copy of the models that use it.").arg(Model->GetFileName(), QString::number(Project::MaxPlacedSubmodels)));
	}

	// Returns 1 for a model without submodels, or 0 if a model contains itself. Placeholders and files count as models, because they can become one.
	int GetLevels(const lcModel* Model)
	{
		struct lcEntry
		{
			const lcModel* Model;
			size_t PieceIndex;
			int Levels;
			qint64 SubmodelCount;
		};

		const auto Existing = mLevels.find(Model);

		if (Existing != mLevels.end())
			return Existing->second;

		// Models have 0 levels while they are in this list.
		std::vector<lcEntry> Entries = { { Model, 0, GetMinLevels(Model), GetAddedSubmodels(Model) } };
		mLevels.emplace(Model, 0);

		while (!Entries.empty())
		{
			lcEntry& Entry = Entries.back();
			const std::vector<std::unique_ptr<lcPiece>>& Pieces = Entry.Model->GetPieces();
			const lcModel* NextModel = nullptr;

			for (; Entry.PieceIndex < Pieces.size(); Entry.PieceIndex++)
			{
				const lcPieceData* PieceData = Pieces[Entry.PieceIndex]->mPieceData.Get();

				if (PieceData->IsLibraryPiece())
					continue;

				const auto Replacement = mReplacements.find(PieceData);
				const lcModel* Submodel = Replacement != mReplacements.end() ? Replacement->second : PieceData->IsModel() ? PieceData->GetModel() : nullptr;
				int Levels = 1;

				if (Submodel)
				{
					const auto SubmodelLevels = mLevels.find(Submodel);

					// This piece is looked at again after the submodel.
					if (SubmodelLevels == mLevels.end())
					{
						NextModel = Submodel;
						break;
					}

					Levels = SubmodelLevels->second;

					if (!Levels)
						return 0;

					Entry.SubmodelCount = AddSubmodelCount(Entry.SubmodelCount, mSubmodelCounts[Submodel] + 1);
				}

				Entry.Levels = std::max(Entry.Levels, Levels + 1);
			}

			if (NextModel)
			{
				mLevels.emplace(NextModel, 0);
				Entries.push_back({ NextModel, 0, GetMinLevels(NextModel), GetAddedSubmodels(NextModel) });
				continue;
			}

			mLevels[Entry.Model] = Entry.Levels;
			mSubmodelCounts[Entry.Model] = Entry.SubmodelCount;
			Entries.pop_back();
		}

		return mLevels[Model];
	}

protected:
	int GetMinLevels(const lcModel* Model) const
	{
		return Model == mMinLevelsModel ? mMinLevels : 1;
	}

	qint64 GetAddedSubmodels(const lcModel* Model) const
	{
		return Model == mAddedSubmodelsModel ? mAddedSubmodels : 0;
	}

	std::unordered_map<const lcPieceData*, const lcModel*> mReplacements;
	std::unordered_map<const lcModel*, int> mLevels;
	std::unordered_map<const lcModel*, qint64> mSubmodelCounts;
	const lcModel* mMinLevelsModel = nullptr;
	int mMinLevels = 1;
	const lcModel* mAddedSubmodelsModel = nullptr;
	qint64 mAddedSubmodels = 0;
};

// Returns the number of levels that a submodel of a model can have.
int Project::GetMaxSubmodelLevels(const lcModel* Model) const
{
	// The models that contain this one have more levels than any other, so the difference is the number of levels above it.
	constexpr int MinLevels = 1 << 24;
	lcModelLevels ModelLevels;

	ModelLevels.SetMinLevels(Model, MinLevels);

	int Levels = ModelLevels.GetLevels(Model);

	for (const std::unique_ptr<lcModel>& ProjectModel : mModels)
		Levels = std::max(Levels, ModelLevels.GetLevels(ProjectModel.get()));

	return MaxModelLevels - (Levels - MinLevels + 1);
}

lcResult<void> Project::CheckSubmodelLevels(const lcPieceData* PieceData, int MaxSubmodelLevels)
{
	if (PieceData->IsLibraryPiece())
		return lcResult<void>();

	const int Levels = PieceData->IsModel() ? lcModelLevels().GetLevels(PieceData->GetModel()) : 1;

	if (Levels <= MaxSubmodelLevels)
		return lcResult<void>();

	return lcUnexpected(tr("'%1' can't be placed in this model because there would be more than %2 levels of submodels.").arg(QString::fromLatin1(PieceData->mFileName), QString::number(MaxModelLevels)));
}

lcResult<void> Project::CheckSubmodelLevels(const lcModel* Model, const std::vector<const lcPieceData*>& PieceData) const
{
	std::set<const lcPieceData*> Submodels;

	for (const lcPieceData* Submodel : PieceData)
		if (Submodel && !Submodel->IsLibraryPiece())
			Submodels.insert(Submodel);

	if (Submodels.empty())
		return lcResult<void>();

	const int MaxSubmodelLevels = GetMaxSubmodelLevels(Model);

	for (const lcPieceData* Submodel : Submodels)
	{
		const lcResult<void> Result = CheckSubmodelLevels(Submodel, MaxSubmodelLevels);

		if (!Result)
			return Result;
	}

	return CheckSubmodelCount(Model, PieceData, {});
}

lcResult<void> Project::CheckSubmodelCount(const lcModel* Model, const std::vector<const lcPieceData*>& Added, const std::vector<const lcPieceData*>& Removed) const
{
	lcModelLevels CurrentLevels;
	const auto GetCount = [&CurrentLevels](const std::vector<const lcPieceData*>& PieceData)
	{
		qint64 Count = 0;

		for (const lcPieceData* Submodel : PieceData)
			if (Submodel && Submodel->IsModel())
				Count = lcModelLevels::AddSubmodelCount(Count, CurrentLevels.GetSubmodelCount(Submodel->GetModel()) + 1);

		return Count;
	};

	const qint64 AddedCount = GetCount(Added) - GetCount(Removed);

	if (AddedCount <= 0)
		return lcResult<void>();

	lcModelLevels NewLevels;

	NewLevels.SetAddedSubmodels(Model, AddedCount);

	for (const std::unique_ptr<lcModel>& ProjectModel : mModels)
	{
		const lcResult<void> Result = NewLevels.CheckSubmodelCount(ProjectModel.get());

		if (!Result)
			return Result;
	}

	return lcResult<void>();
}

std::pair<const lcModel*, qint64> Project::GetLargestSubmodel(const std::vector<const lcPieceData*>& PieceData)
{
	lcModelLevels ModelLevels;
	std::unordered_map<const lcModel*, qint64> Counts;
	const lcModel* Largest = nullptr;

	for (const lcPieceData* Submodel : PieceData)
	{
		if (!Submodel || !Submodel->IsModel())
			continue;

		const lcModel* const Model = Submodel->GetModel();
		qint64& Count = Counts[Model];

		Count = lcModelLevels::AddSubmodelCount(Count, ModelLevels.GetSubmodelCount(Model) + 1);

		if (!Largest || Count > Counts[Largest])
			Largest = Model;
	}

	return { Largest, Largest ? ModelLevels.GetSubmodelCount(Largest) : 0 };
}

// Returns an error if new models, which are not in the project yet, contain themselves or add too many levels or submodels.
lcResult<void> Project::CheckNewModels(const std::vector<std::unique_ptr<lcModel>>& Models) const
{
	std::unordered_map<const lcPieceData*, const lcModel*> Replacements;

	// New models don't have a piece data yet, so look for the ones that references to their names use.
	for (const std::unique_ptr<lcModel>& Model : Models)
		if (const lcPieceData* PieceData = FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData())))
			Replacements.emplace(PieceData, Model.get());

	lcModelLevels ModelLevels(Replacements);
	bool HasSubmodels = false;
	const auto MakeLevelsError = [](const QString& Name, int Levels)
	{
		return lcUnexpected(tr("Model '%1' would have %2 levels of submodels, there can't be more than %3.").arg(Name, QString::number(Levels), QString::number(MaxModelLevels)));
	};

	for (const std::unique_ptr<lcModel>& Model : Models)
	{
		const int Levels = ModelLevels.GetLevels(Model.get());

		if (!Levels)
			return lcUnexpected(tr("Model '%1' can't contain itself, directly or in one of its submodels.").arg(Model->GetFileName()));

		if (Levels > MaxModelLevels)
			return MakeLevelsError(Model->GetFileName(), Levels);

		const lcResult<void> SubmodelCount = ModelLevels.CheckSubmodelCount(Model.get());

		if (!SubmodelCount)
			return SubmodelCount;

		HasSubmodels |= Levels > 1;
	}

	// The models that use the new ones only get more levels and submodels if these have submodels.
	if (!HasSubmodels || Replacements.empty())
		return lcResult<void>();

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		if (Replacements.find(Model->GetPieceData()) != Replacements.end())
			continue;

		const int Levels = ModelLevels.GetLevels(Model.get());

		if (Levels > MaxModelLevels)
			return MakeLevelsError(Model->GetFileName(), Levels);

		const lcResult<void> SubmodelCount = ModelLevels.CheckSubmodelCount(Model.get());

		if (!SubmodelCount)
			return SubmodelCount;
	}

	return lcResult<void>();
}

lcResult<lcModel*> Project::SetModelLDraw(const QString& Name, const QByteArray& LDraw)
{
	QStringList Warnings;
	const lcResult<std::vector<lcModel*>> Models = SetModelsLDraw({ { Name, LDraw } }, Warnings, nullptr);

	if (!Models)
		return lcUnexpected(Models.error());

	return Models.value().front();
}

std::vector<std::string> Project::GetModelTextures(const lcModel* Model)
{
	QByteArray Text;

	// Most models have many lines but no textures.
	for (const QString& Line : Model->GetFileLines())
		if (Line.contains(QLatin1String("!TEXMAP")))
			Text += Line.trimmed().toUtf8() + "\n1\n";

	std::vector<std::string> LongNames;
	std::vector<std::string> Names = lcMeshLoader::GetTextureReferences(Text, LongNames);

	Names.insert(Names.end(), LongNames.begin(), LongNames.end());

	return Names;
}

QStringList Project::GetMissingPictures(bool CheckContents) const
{
	constexpr int MaxNames = 100; // Each one is looked for in several folders.
	QStringList Names;
	std::set<QString> Found;

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		const std::vector<QString> Directories = Model->GetAssetSearchDirectories();

		for (const std::string& Reference : GetModelTextures(Model.get()))
		{
			const QString Name = QString::fromLatin1(Reference.c_str());

			if (Names.contains(Name) || Found.find(Name) != Found.end())
				continue;

			if (Names.size() == MaxNames)
				return Names;

			if (lcGetPiecesLibrary()->HasTexture(Name, Directories, mEmbeddedDataIndex.Get(), CheckContents))
				Found.insert(Name);
			else
				Names += Name;
		}
	}

	return Names;
}

QString Project::GetNameList(const QStringList& Names)
{
	constexpr int MaxNames = 10;
	constexpr int MaxLength = 100;
	QStringList ShortNames;

	for (const QString& Name : Names.mid(0, MaxNames))
		ShortNames += Name.size() > MaxLength ? Name.left(MaxLength / 2) + QLatin1String("...") + Name.right(MaxLength / 2) : Name;

	const QString NameList = ShortNames.join(QLatin1String(", "));

	return Names.size() > MaxNames ? tr("%1 and other ones").arg(NameList) : NameList;
}

void Project::AddTextureWarnings()
{
	QStringList Refused;
	QStringList Missing;
	QStringList TooLong;

	for (const QString& Name : GetMissingPictures(false))
	{
		if (Name.size() >= LC_TEXTURE_NAME_LEN)
			TooLong += Name;
		else if (lcGetPiecesLibrary()->IsTextureNameRefused(Name, mEmbeddedDataIndex.Get()))
			Refused += Name;
		else
			Missing += Name;
	}

	if (!Refused.isEmpty())
		AddLoadWarning(tr("Pictures in other folders are not shown, put them in the folder of the file or in its folder 'textures': %1").arg(GetNameList(Refused)));

	if (!Missing.isEmpty())
		AddLoadWarning(tr("These pictures were not found in the folder of the file or in the parts library, links to other folders are not followed: %1").arg(GetNameList(Missing)));

	if (!TooLong.isEmpty())
		AddLoadWarning(tr("These pictures are not shown because their names have more than %1 characters: %2").arg(QString::number(LC_TEXTURE_NAME_LEN - 1), GetNameList(TooLong)));
}

std::set<QString> Project::GetUsedPictures(const lcModel* Model) const
{
	std::set<QString> Names;

	for (const std::string& Reference : GetModelTextures(Model))
	{
		const QString Name = QString::fromStdString(Reference);

		for (const QString& FileName : { Name, Name + QLatin1String(".png"), QLatin1String("textures/") + Name + QLatin1String(".png") })
			if (FindEmbeddedData(FileName))
				Names.insert(NormalizeEmbeddedDataName(FileName));
	}

	return Names;
}

QStringList Project::GetDrawnPartLines(const lcModel* Model)
{
	const lcPieceData* const BasePart = Model->GetBasePart();
	QStringList Lines{ BasePart ? QString::fromLatin1(BasePart->mFileName) : QString(), Model->GetProperties().mDescription, QString::number(Model->GetPieces().size()) };

	for (const QString& Line : Model->GetFileLines())
		Lines += Line.trimmed();

	return Lines;
}

std::vector<lcModel*> Project::GetUnusedDecoratedParts() const
{
	std::vector<lcModel*> Unused;

	// Parts that somebody else changed are models like all other ones.
	for (const std::unique_ptr<lcModel>& Model : mModels)
		if (Model != mModels.front() && !Model->GetDecoratedPartLines().isEmpty() && Model->GetDecoratedPartLines() == GetDrawnPartLines(Model.get()))
			Unused.push_back(Model.get());

	if (Unused.empty())
		return Unused;

	std::unordered_set<const lcModel*> Used;

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			if (Piece->mPieceData && Piece->mPieceData->IsModel())
				Used.insert(Piece->mPieceData->GetModel());

		// Lines inside of a texture aren't pieces.
		for (const QString& Line : Model->GetFileLines())
		{
			if (!Line.contains(QLatin1String("!:")))
				continue;

			const QString Name = Line.trimmed().section(QRegularExpression(QLatin1String("\\s+")), 16);
			const lcPieceData* const PieceData = Name.isEmpty() ? nullptr : FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()));

			if (PieceData && PieceData->IsModel())
				Used.insert(PieceData->GetModel());
		}
	}

	Unused.erase(std::remove_if(Unused.begin(), Unused.end(), [&Used](const lcModel* Model) { return Used.find(Model) != Used.end(); }), Unused.end());

	return Unused;
}

std::vector<const lcModel*> Project::GetSavedModels() const
{
	const std::vector<lcModel*> Unused = GetUnusedDecoratedParts();
	std::vector<const lcModel*> Models;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		if (std::find(Unused.begin(), Unused.end(), Model.get()) == Unused.end())
			Models.push_back(Model.get());

	return Models;
}

std::set<QString> Project::GetUnsavedPictures(const std::vector<const lcModel*>& SavedModels) const
{
	std::set<QString> Pictures = mDecorationPictures;

	for (const lcModel* Model : SavedModels)
	{
		if (Pictures.empty())
			break;

		for (const QString& Name : GetUsedPictures(Model))
			Pictures.erase(Name);
	}

	return Pictures;
}

std::set<std::string> Project::GetHistoryPieceNames() const
{
	std::set<std::string> Names;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Model->AddHistoryPieceNames(Names);

	return Names;
}

// Undo, views and other places can still need a part that has no pieces. The model has one reference itself.
bool Project::CanDeleteDecoratedPart(const lcModel* Model, const std::set<std::string>& HistoryPieceNames) const
{
	return Model != mActiveModel && Model->GetPieceData()->GetRefCount() == 1 && (!gMainWindow || !gMainWindow->HasTabForModel(Model)) &&
		HistoryPieceNames.find(lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData())) == HistoryPieceNames.end();
}

// Pictures of decorated parts that are replaced or removed.
void Project::RemoveUnusedPictures()
{
	std::vector<const lcModel*> Models;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Models.push_back(Model.get());

	for (const QString& Name : GetUnsavedPictures(Models))
		RemoveEmbeddedData(Name);
}

void Project::DeleteDecoratedPart(const lcModel* Model)
{
	mDocumentBlocks.erase(std::remove_if(mDocumentBlocks.begin(), mDocumentBlocks.end(), [Model](const DocumentBlock& Block) { return Block.Model == Model; }), mDocumentBlocks.end());
	mModels.erase(std::remove_if(mModels.begin(), mModels.end(), [Model](const std::unique_ptr<lcModel>& Entry) { return Entry.get() == Model; }), mModels.end());
	NotifyModelsChanged();
}

// Returns the number of pictures in the project, with the ones that aren't saved, and the size of their text.
std::pair<qint64, qint64> Project::GetEmbeddedDataSize() const
{
	qint64 Size = 0;

	for (const std::shared_ptr<const lcEmbeddedData>& Picture : mEmbeddedData)
		Size += Picture->EncodedData.size();

	return { static_cast<qint64>(mEmbeddedData.size()), Size };
}

// Returns false if there are still more pictures, because something other than a piece uses them.
bool Project::RemoveOldDecoratedParts(qint64 MaxCount, qint64 MaxSize, const lcModel* KeepModel, QStringList* RemovedParts)
{
	const auto IsBelowLimit = [this, MaxCount, MaxSize]()
	{
		const auto [Count, Size] = GetEmbeddedDataSize();

		return Count <= MaxCount && Size <= MaxSize;
	};

	if (IsBelowLimit())
		return true;

	RemoveUnusedPictures();

	const std::set<std::string> HistoryPieceNames = GetHistoryPieceNames();

	for (const lcModel* Model : GetUnusedDecoratedParts())
	{
		if (IsBelowLimit())
			break;

		if (Model == KeepModel || !CanDeleteDecoratedPart(Model, HistoryPieceNames))
			continue;

		if (RemovedParts)
			RemovedParts->append(Model->GetFileName());

		DeleteDecoratedPart(Model);
		RemoveUnusedPictures();
	}

	return IsBelowLimit();
}

lcResult<void> Project::RemoveDecoratedPart(lcModel* Model)
{
	const QString Name = Model->GetFileName();

	if (!Model->IsDecoratedPart() || !Model->GetPieces().empty())
		return lcUnexpected(tr("'%1' can't be removed, because it isn't a decorated part.").arg(Name));

	if (Model == GetMainModel())
		return lcUnexpected(tr("'%1' can't be removed, because it's the main model.").arg(Name));

	const QStringList PreviousLines = Model->GetDecoratedPartLines();

	Model->SetDecoratedPartLines(GetDrawnPartLines(Model));

	const std::vector<lcModel*> Unused = GetUnusedDecoratedParts();

	if (std::find(Unused.begin(), Unused.end(), Model) == Unused.end())
	{
		QStringList Users;

		Model->SetDecoratedPartLines(PreviousLines);

		for (const std::unique_ptr<lcModel>& User : mModels)
			if (std::any_of(User->GetPieces().begin(), User->GetPieces().end(), [Model](const std::unique_ptr<lcPiece>& Piece) { return Piece->mPieceData == Model->GetPieceData(); }))
				Users += User->GetFileName();

		return lcUnexpected(tr("'%1' can't be removed, because pieces in these models use it: %2").arg(Name, Users.join(QLatin1String(", "))));
	}

	const std::set<QString> Pictures = GetUsedPictures(Model);

	mDecorationPictures.insert(Pictures.begin(), Pictures.end());

	if (CanDeleteDecoratedPart(Model, GetHistoryPieceNames()))
	{
		DeleteDecoratedPart(Model);
		RemoveUnusedPictures();
	}

	mModified = true;

	return lcResult<void>();
}

void Project::RemoveEmbeddedData(const QString& FileName)
{
	const std::shared_ptr<const lcEmbeddedData> Data = FindEmbeddedData(FileName);

	mDecorationPictures.erase(NormalizeEmbeddedDataName(FileName));
	mEmbeddedDataIndex.Edit().erase(NormalizeEmbeddedDataName(FileName));
	mEmbeddedData.erase(std::remove(mEmbeddedData.begin(), mEmbeddedData.end(), Data), mEmbeddedData.end());
	mDocumentBlocks.erase(std::remove_if(mDocumentBlocks.begin(), mDocumentBlocks.end(), [&Data](const DocumentBlock& Block) { return Block.Data && Block.Data == Data; }), mDocumentBlocks.end());
}

std::shared_ptr<const lcEmbeddedData> Project::MakeEmbeddedData(const QString& FileName, const QByteArray& Bytes)
{
	std::shared_ptr<lcEmbeddedData> Data = std::make_shared<lcEmbeddedData>();

	Data->FileName = FileName;
	Data->EncodedData = Bytes.toBase64();
	Data->RawBlock = "0 !DATA " + FileName.toUtf8() + "\r\n";

	for (int Position = 0; Position < Data->EncodedData.size(); Position += 80)
		Data->RawBlock += "0 !: " + Data->EncodedData.mid(Position, 80) + "\r\n";

	return Data;
}

// Reads the part like it will be read from the saved file, and only returns it if nothing in it is read as something else.
lcResult<std::unique_ptr<Project>> Project::ReadDecoratedPart(const lcDecoratedPart& Part, const lcEmbeddedData& Picture)
{
	std::unique_ptr<Project> Result = std::make_unique<Project>(true);

	Result->ClearModels();
	lcGetPiecesLibrary()->ReleaseProjectPieceData(Result.get());
	Result->mBlockFiles = true;

	const QByteArray Text = "0 FILE " + Part.Name.toUtf8() + "\r\n" + Part.LDraw;
	const lcResult<void> LoadResult = Result->LoadLDrawDocument(Text + Picture.RawBlock, nullptr, false);
	const lcModel* const Model = LoadResult && Result->mModels.size() == 1 ? Result->mModels.front().get() : nullptr;
	const lcPieceData* const BasePart = Model ? Model->GetBasePart() : nullptr;
	const std::vector<std::string> References = lcMeshLoader::GetTextureReferences(Text);
	QStringList Lines, ExpectedLines;

	if (Model)
		for (const QString& Line : Model->GetFileLines())
			Lines += Line.trimmed();

	// The title, the name, the author and the original part are properties of the model.
	const QList<QByteArray> TextLines = Part.LDraw.split('\n');

	for (int LineIndex = 1; LineIndex < TextLines.size(); LineIndex++)
	{
		const QByteArray Line = TextLines[LineIndex].trimmed();

		if (!Line.isEmpty() && !Line.startsWith("0 Name:") && !Line.startsWith("0 Author:") && !Line.startsWith("0 !LEOCAD PART BASE "))
			ExpectedLines += QString::fromUtf8(Line);
	}

	const bool SameModel = Model && Model->GetFileName() == Part.Name && Model->GetProperties().mDescription == Part.Title && Model->GetPieces().empty() && Lines == ExpectedLines;
	const bool SameBase = BasePart && QLatin1String(BasePart->mFileName) == Part.Base;
	const bool SamePicture = Result->mEmbeddedData.size() == 1 && Result->mEmbeddedData.front()->Error.isEmpty() && Result->mEmbeddedData.front()->FileName == Part.PictureName &&
		QByteArray::fromBase64(Result->mEmbeddedData.front()->EncodedData) == Part.Picture && References.size() == 1 && !QString::compare(QString::fromStdString(References.front()) + QLatin1String(".png"), Part.PictureName, Qt::CaseInsensitive);

	if (!SameModel || !SameBase || !SamePicture)
		return lcUnexpected(tr("The part '%1' can't be saved, because its text would be read as something else.").arg(Part.Name));

	return Result;
}

lcResult<lcModel*> Project::AddDecoratedPart(const lcDecoratedPart& Part, bool Replace, QStringList* RemovedParts)
{
	const std::shared_ptr<const lcEmbeddedData> Data = MakeEmbeddedData(Part.PictureName, Part.Picture);
	const lcResult<std::unique_ptr<Project>> NewPart = ReadDecoratedPart(Part, *Data);

	if (!NewPart)
		return lcUnexpected(NewPart.error());

	const lcPieceData* const ExistingPieceData = FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Part.Name.toLatin1().constData()));
	lcModel* const Existing = ExistingPieceData && ExistingPieceData->IsModel() ? ExistingPieceData->GetModel() : nullptr;
	std::set<QString> PreviousPictures;

	if (Existing)
	{
		PreviousPictures = GetUsedPictures(Existing);

		// The name of the picture depends on everything that the part was made from, but the text can be changed since then.
		if (PreviousPictures.count(NormalizeEmbeddedDataName(Part.PictureName)) && GetDrawnPartLines(Existing) == GetDrawnPartLines(NewPart.value()->mModels.front().get()))
			return Existing;

		if (!Replace)
			return lcUnexpected(tr("The project already has a model with the name '%1'.").arg(Existing->GetFileName()));

		if (!Existing->IsDecoratedPart())
			return lcUnexpected(tr("'%1' can't be replaced, because it isn't a decorated part.").arg(Existing->GetFileName()));
	}

	const bool AddPicture = !FindEmbeddedData(Part.PictureName);

	if (AddPicture)
	{
		const std::set<QString> UnsavedPictures = GetUnsavedPictures(GetSavedModels());
		const auto GetPixels = [](const QByteArray& Picture)
		{
			const lcResult<QSize> Size = lcReadUntrustedImageSize(Picture);

			return Size ? static_cast<qint64>(Size.value().width()) * Size.value().height() : 0;
		};

		qint64 Count = 1;
		qint64 Size = Data->EncodedData.size();
		qint64 Pixels = GetPixels(Part.Picture);

		for (const std::shared_ptr<const lcEmbeddedData>& Picture : mEmbeddedData)
		{
			if (UnsavedPictures.count(NormalizeEmbeddedDataName(Picture->FileName)))
				continue;

			Count++;
			Size += Picture->EncodedData.size();
			Pixels += GetPixels(QByteArray::fromBase64(Picture->EncodedData));
		}

		if (Count > LC_DECORATOR_MAX_PICTURES || Size > LC_DECORATOR_MAX_PICTURES_SIZE || Pixels > lcImageLimits::MaxProjectPixels)
			return lcUnexpected(tr("The project can't have more than %1 pictures, with %2 MiB and %3 megapixels together. Pictures of parts that no piece uses are not counted.")
				.arg(QString::number(LC_DECORATOR_MAX_PICTURES), QString::number(LC_DECORATOR_MAX_PICTURES_SIZE / (1024 * 1024)), QString::number(lcImageLimits::MaxProjectPixels / (1024 * 1024))));

		// Parts that aren't used can be placed later, but they must not add up without end. Undo can still need some of them.
		if (!RemoveOldDecoratedParts(LC_DECORATOR_MAX_PICTURES - 1, LC_DECORATOR_MAX_PICTURES_SIZE - Data->EncodedData.size(), Existing, RemovedParts))
		{
			constexpr int UndoFactor = 4;
			const auto [SessionCount, SessionSize] = GetEmbeddedDataSize();

			if (SessionCount >= UndoFactor * LC_DECORATOR_MAX_PICTURES || SessionSize + Data->EncodedData.size() > UndoFactor * static_cast<qint64>(LC_DECORATOR_MAX_PICTURES_SIZE))
				return lcUnexpected(tr("There are too many pictures of parts that no piece uses, which undo or a view still needs. Save the project and open it again to remove them."));
		}

		mEmbeddedData.push_back(Data);
		mEmbeddedDataIndex.Edit().emplace(NormalizeEmbeddedDataName(Data->FileName), Data);
		mDecorationPictures.insert(NormalizeEmbeddedDataName(Data->FileName));
	}

	QStringList Warnings;
	const lcResult<std::vector<lcModel*>> Models = SetModelsLDraw({ { Part.Name, Part.LDraw } }, Warnings, nullptr);

	if (!Models)
	{
		if (AddPicture)
			RemoveEmbeddedData(Part.PictureName);

		return lcUnexpected(Models.error());
	}

	// Other parts can still use the previous picture.
	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		if (PreviousPictures.empty())
			break;

		for (const QString& Name : GetUsedPictures(Model.get()))
			PreviousPictures.erase(Name);
	}

	for (const QString& Name : PreviousPictures)
		RemoveEmbeddedData(Name);

	lcModel* const Model = Models.value().front();

	Model->SetDecoratedPart();

	// A part that came with the file is still saved if nothing uses it.
	if (!Existing || !Existing->GetDecoratedPartLines().isEmpty())
		Model->SetDecoratedPartLines(GetDrawnPartLines(Model));

	return Model;
}

lcResult<std::vector<lcModel*>> Project::SetModelsLDraw(std::vector<std::pair<QString, QByteArray>> Models, QStringList& Warnings, const std::function<bool()>& Progress)
{
	const QScopedValueRollback<std::function<bool()>> LoadProgress(mLoadProgress, Progress);
	const QScopedValueRollback<bool> LoadStopped(mLoadStopped, false);

	// The caller reports the messages for these models, the other ones belong to the file of the project.
	std::vector<LoadWarning> ProjectWarnings = std::move(mLoadWarnings);

	mLoadWarnings.clear();

	std::vector<std::unique_ptr<lcModel>> NewModels;
	std::vector<lcModel*> Results;

	// Read all of them before the first change.
	for (auto& [Name, LDraw] : Models)
	{
		const lcPieceData* PieceData = FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()));
		lcModel* Existing = PieceData && PieceData->IsModel() ? PieceData->GetModel() : nullptr;
		std::unique_ptr<lcModel> Model = std::make_unique<lcModel>(Existing ? Existing->GetFileName() : Name, this, mIsPreview);
		QBuffer Buffer;

		Buffer.setData(LDraw);
		Buffer.open(QIODevice::ReadOnly);

		{
			const QScopedValueRollback<bool> BlockFiles(mBlockFiles, true);
			const lcResult<void> Loaded = Model->LoadLDraw(Buffer, this);

			if (!Loaded)
			{
				mLoadWarnings = std::move(ProjectWarnings);
				return lcUnexpected(Loaded.error());
			}
		}

		if (!ContinueLoad())
		{
			mLoadWarnings = std::move(ProjectWarnings);

			return lcUnexpected(GetLoadStoppedError());
		}

		Buffer.close();
		Buffer.setData(QByteArray());
		LDraw.clear();

		// These settings are the names of other files, so they don't come from the text.
		Model->RestoreAssetSourceState(Existing ? Existing->GetAssetSourceState() : lcModelAssetSourceState{ {}, true });
		Model->SetPOVRayIncludeFiles(Existing ? Existing->GetPOVRayOptions().HeaderIncludeFile : QString(), Existing ? Existing->GetPOVRayOptions().FooterIncludeFile : QString());

		NewModels.push_back(std::move(Model));
		Results.push_back(Existing);
	}

	for (const LoadWarning& Warning : mLoadWarnings)
		Warnings.append(Warning.Message);

	mLoadWarnings = std::move(ProjectWarnings);

	const lcResult<void> CheckResult = CheckNewModels(NewModels);

	if (!CheckResult)
		return lcUnexpected(CheckResult.error());

	// The pictures of decorated parts that get another text aren't needed anymore.
	for (const lcModel* Existing : Results)
	{
		if (!Existing || !Existing->IsDecoratedPart())
			continue;

		const std::set<QString> Pictures = GetUsedPictures(Existing);

		mDecorationPictures.insert(Pictures.begin(), Pictures.end());
	}

	for (lcModel* Existing : Results)
		if (Existing && Existing->GetBasePart())
			Existing->SetDecoratedPart();

	// Models can contain themselves until all of them are replaced, so don't do anything else in between.
	for (size_t Index = 0; Index < NewModels.size(); Index++)
		if (Results[Index])
			Results[Index]->ReplaceContents(*NewModels[Index]);

	for (size_t Index = 0; Index < NewModels.size(); Index++)
	{
		if (Results[Index])
			continue;

		const QScopedValueRollback<bool> DeferModelMeshRequests(mDeferModelMeshRequests, true);
		std::unique_ptr<lcModel>& Model = NewModels[Index];

		Model->CreatePieceData(this);
		Model->SetSaved();
		Results[Index] = Model.get();
		mModels.emplace_back(std::move(Model));
	}

	for (lcModel* Model : Results)
		Model->QueueMeshBuild();

	mModified = true;
	NotifyModelsChanged();

	return Results;
}

lcPieceDataRef Project::CreateModelPlaceholder(const QString& Name)
{
	mBlockFiles = true;
	lcPieceDataRef PieceData = lcGetPiecesLibrary()->AcquirePieceData(Name.toLatin1().constData(), this, { lcAcquirePieceDataFlag::CreateMissing, lcAcquirePieceDataFlag::SearchProjectFolder });
	mBlockFiles = false;

	return PieceData;
}

lcResult<void> Project::RenameModel(lcModel& Model, const QString& Name)
{
	if (Model.GetProject() != this || !Model.GetPieceData())
		return lcUnexpected(tr("The model does not belong to this project."));

	if (Name == Model.GetFileName())
		return lcResult<void>();

	QStringList Names;

	for (const std::unique_ptr<lcModel>& Other : mModels)
		Names.append(Other->GetFileName());

	const lcResult<QString> Validated = ValidateModelName(Name, Model.GetFileName(), Names);

	if (!Validated)
		return lcUnexpected(Validated.error());

	if (Validated.value() == Model.GetFileName())
		return lcResult<void>();

	const std::string Key = lcPiecesLibrary::NormalizePieceDataName(Validated.value().toLatin1().constData());
	const lcResult<void> References = ValidateModelReferences({ { Key, &Model } });

	if (!References)
		return References;

	const lcResult<void> Result = RenameModels({ { Model.GetPieceData(), Model.GetFileName(), Validated.value() } }, {});

	if (Result && this == lcGetActiveProject() && gMainWindow)
	{
		gMainWindow->UpdateTitle();
		gMainWindow->UpdateModels();
		gMainWindow->GetPreviewWidget()->RefreshDescription();
		gMainWindow->UpdateTimeline(true, false);
		gMainWindow->UpdateSelectedObjects(false);
	}

	return Result;
}

lcResult<void> Project::RenameModels(const std::vector<lcModelPieceRename>& Renames, const std::set<lcPieceData*>& Removed)
{
	if (Renames.empty())
		return lcResult<void>();

	if (const lcModelPieceRename* Failed = lcGetPiecesLibrary()->RenameModelPieceDataBatch(this, Renames, Removed))
		return lcUnexpected(tr("Cannot rename the model to '%1'.").arg(Failed->NewName));

	for (const lcModelPieceRename& Rename : Renames)
		Rename.PieceData->GetModel()->SetFileName(Rename.NewName);

	mModified = true;

	// Apply original-to-final names together so a later rename cannot rewrite
	// an earlier rename's history snapshots a second time.
	for (const std::unique_ptr<lcModel>& Model : mModels)
		Model->RenamePieces(Renames);

	NotifyModelsChanged();

	return lcResult<void>();
}

void Project::ShowModelListDialog()
{
	lcModelListDialog Dialog(gMainWindow, mModels);

	if (Dialog.exec() != QDialog::Accepted)
		return;

	std::vector<std::unique_ptr<lcModel>> NewModels;
	std::vector<lcModelListDialogEntry> Results = Dialog.GetResults();
	std::vector<std::pair<lcPieceData*, lcPieceData*>> Replacements;
	std::vector<lcModel*> ChangedModels;
	std::vector<lcModelPieceRename> Renames;
	std::vector<lcInstructionsRename> RemovedModels;
	std::set<lcPieceData*> Removed;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Removed.insert(Model->GetPieceData());

	std::set<std::string> FinalNames;
	int ModelIndex = Dialog.GetActiveModelIndex();

	if (ModelIndex == -1)
	{
		for (size_t Index = 0; Index < Results.size(); Index++)
		{
			if (Results[Index].ExistingModel != mActiveModel)
				continue;

			ModelIndex = static_cast<int>(Index);
			break;
		}

		if (ModelIndex == -1)
			ModelIndex = 0;
	}

	// Validate the final names before changing any model or index entry.
	for (const lcModelListDialogEntry& Entry : Results)
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Entry.Name.toLatin1().constData());

		if (!FinalNames.insert(Name).second)
		{
			QMessageBox::information(gMainWindow, tr("Submodels"), tr("A piece named '%1' already exists in this model.").arg(Entry.Name));
			return;
		}

		if (!Entry.ExistingModel)
			continue;

		lcPieceData* PieceData = Entry.ExistingModel->GetPieceData();
		Removed.erase(PieceData);

		if (Entry.ExistingModel->GetFileName() != Entry.Name)
			Renames.push_back({ PieceData, Entry.ExistingModel->GetFileName(), Entry.Name });
	}

	std::map<std::string, const lcModel*> Changes;
	std::unordered_map<const lcPieceData*, const lcModel*> ReplacedModels;

	for (const lcPieceData* Data : Removed)
		Changes.emplace(lcPiecesLibrary::NormalizePieceDataName(Data->mFileName), nullptr);

	for (const lcModelListDialogEntry& Entry : Results)
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Entry.Name.toLatin1().constData());
		const lcPieceData* Data = FindPieceData(Name);

		// References to retained models follow their identities through name swaps.
		if (!Data || !Data->IsModel() || Changes.count(Name))
		{
			const lcModel* Model = Entry.ExistingModel ? Entry.ExistingModel : Entry.DuplicateSource;
			Changes[Name] = Model;

			if (Data && Model)
				ReplacedModels.emplace(Data, Model);
		}
	}

	const lcResult<void> References = ValidateModelReferences(Changes);

	if (!References)
	{
		QMessageBox::information(gMainWindow, tr("Submodels"), References.error());
		return;
	}

	// The pieces that use the previous model with this name get the levels of the new one.
	if (!ReplacedModels.empty())
	{
		lcModelLevels ModelLevels(ReplacedModels);

		for (const lcModelListDialogEntry& Entry : Results)
		{
			if (Entry.ExistingModel && ModelLevels.GetLevels(Entry.ExistingModel) > MaxModelLevels)
			{
				QMessageBox::information(gMainWindow, tr("Submodels"), tr("There are more than %1 levels of submodels.").arg(MaxModelLevels));
				return;
			}

			const lcResult<void> SubmodelCount = Entry.ExistingModel ? ModelLevels.CheckSubmodelCount(Entry.ExistingModel) : lcResult<void>();

			if (!SubmodelCount)
			{
				QMessageBox::information(gMainWindow, tr("Submodels"), SubmodelCount.error());
				return;
			}
		}
	}

	// Reserve all destinations before detaching deleted models or changing views.
	const lcResult<void> RenameResult = RenameModels(Renames, Removed);

	if (!RenameResult)
	{
		QMessageBox::information(gMainWindow, tr("Submodels"), RenameResult.error());
		return;
	}

	for (const std::unique_ptr<lcModel>& OldModel : mModels)
	{
		const lcModel* Model = OldModel.get();

		if (!Removed.count(Model->GetPieceData()))
			continue;

		PrepareModelRemoval(Model);

		const std::string OldName = lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData());

		if (FinalNames.find(OldName) == FinalNames.end())
			RemovedModels.push_back(lcInstructionsRename{ Model->GetFileName(), QString() });

		for (const lcModelListDialogEntry& Entry : Results)
		{
			if (lcPiecesLibrary::NormalizePieceDataName(Entry.Name.toLatin1().constData()) != OldName)
				continue;

			// A new model can reuse this lcPieceData. A renamed model keeps its own
			// lcPieceData, so references to the deleted model are rebound below.
			lcGetPiecesLibrary()->InvalidatePieceDataLoad(OldModel->GetPieceData());
			OldModel->GetPieceData()->DetachContainer();
			OldModel->GetPieceData()->SetFailed(tr("Model '%1' was deleted.").arg(Model->GetFileName()));

			if (Entry.ExistingModel)
			{
				UnregisterPieceData(OldModel->GetPieceData());
				Replacements.emplace_back(OldModel->GetPieceData(), Entry.ExistingModel->GetPieceData());
			}

			break;
		}
	}

	for (const lcModelListDialogEntry& Entry : Results)
	{
		if (Entry.ExistingModel)
		{
			// Model order is part of the document. The first entry is the main model.
			if (NewModels.size() >= mModels.size() || mModels[NewModels.size()].get() != Entry.ExistingModel)
				mModified = true;

			NewModels.emplace_back(Entry.ExistingModel);
		}
		else
		{
			lcResult<std::unique_ptr<lcModel>> Created = CreateModel(Entry.Name, Entry.DuplicateSource);

			if (!Created)
			{
				QMessageBox::warning(gMainWindow, tr("Submodels"), Created.error());

				if (ModelIndex > static_cast<int>(NewModels.size()))
					ModelIndex--;

				continue;
			}

			NewModels.emplace_back(std::move(Created.value()));
		}
	}

	for (const std::pair<lcPieceData*, lcPieceData*>& Replacement : Replacements)
	{
		for (const std::unique_ptr<lcModel>& Model : NewModels)
		{
			if (Model->RebindPieceData(Replacement.first, Replacement.second) && std::find(ChangedModels.begin(), ChangedModels.end(), Model.get()) == ChangedModels.end())
				ChangedModels.push_back(Model.get());
		}

		if (gMainWindow->GetInsertPieceData() == Replacement.first)
			gMainWindow->SetInsertPieceData(Replacement.second);

		gMainWindow->GetPreviewWidget()->RebindPieceData(Replacement.first, Replacement.second);
	}

	for (std::unique_ptr<lcModel>& Model : mModels)
	{
		if (std::find(NewModels.begin(), NewModels.end(), Model) != NewModels.end())
			Model.release();
		else
			mModified = true;
	}

	QStringList RemovedCallouts;

	for (const std::unique_ptr<lcModel>& Model : NewModels)
		RemovedCallouts += Model->RenameCallouts(RemovedModels);

	mActiveModel = nullptr;
	mModels = std::move(NewModels);
	NotifyModelsChanged();

	UpdateModelList(ModelIndex < static_cast<int>(mModels.size()) ? mModels[ModelIndex].get() : GetMainModel());

	if (!Renames.empty())
		gMainWindow->GetPreviewWidget()->RefreshDescription();

	for (lcModel* Model : ChangedModels)
		Model->UpdateReferencedModels();

	RemovedCallouts.removeDuplicates();

	if (!RemovedCallouts.isEmpty())
		QMessageBox::information(gMainWindow, tr("Submodels"), tr("These submodels were deleted, so the building instructions don't show them as callouts any more: %1").arg(RemovedCallouts.join(QLatin1String(", "))));
}

void Project::UpdateModelList(lcModel* ActiveModel)
{
	// Removing or replacing a model can change the bounds of its existing placements.
	std::vector<lcModel*> UpdatedModels;
	UpdatedModels.reserve(mModels.size());
	for (const std::unique_ptr<lcModel>& Model : mModels)
		Model->UpdatePieceData(UpdatedModels);

	SetActiveModel(ActiveModel, true);

	if (gMainWindow && this == lcGetActiveProject())
	{
		gMainWindow->UpdateTitle();
		gMainWindow->UpdateModels();
	}
}

std::vector<const Project*> Project::GetDependencies() const
{
	std::vector<const Project*> Projects{ this };
	std::unordered_set<const Project*> Visited{ this };

	for (size_t ProjectIndex = 0; ProjectIndex < Projects.size(); ProjectIndex++)
	{
		const Project* Current = Projects[ProjectIndex];

		for (const std::unique_ptr<lcModel>& Model : Current->GetModels())
			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
				if (Piece->mPieceData && Piece->mPieceData->IsProject())
				{
					const Project* Dependency = Piece->mPieceData->GetProject();

					if (Visited.insert(Dependency).second)
						Projects.push_back(Dependency);
				}
	}

	return Projects;
}

bool Project::ReferencesFile(const QString& FileName) const
{
	const QString TargetPath = QFileInfo(FileName).canonicalFilePath();

	if (TargetPath.isEmpty())
		return false;

	for (const Project* Current : GetDependencies())
		if (QFileInfo(Current->GetFileName()).canonicalFilePath() == TargetPath)
			return true;

	return false;
}

Project::FileState Project::ReadFileState(const QString& FileName)
{
	FileState State;
	State.Exists = QFileInfo(FileName).isFile();

	if (!State.Exists)
		return State;

	QFile File(FileName);
	QCryptographicHash Hash(QCryptographicHash::Sha256);
	State.Readable = File.open(QIODevice::ReadOnly) && Hash.addData(&File);

	if (State.Readable)
		State.Hash = Hash.result();

	return State;
}

bool Project::HasFileChangedOnDisk() const
{
	const FileState State = ReadFileState(mFileName);

	return mFileChangePending || State.Hash != mFileHash || State.Exists != mFileExists || State.Readable != mFileReadable;
}

void Project::CheckForFileChanges()
{
	if (!gMainWindow || this != lcGetActiveProject() || mFileName.isEmpty())
		return;

	UpdateFileWatcher();
	const FileState State = ReadFileState(mFileName);

	if (State.Exists && !State.Readable && ++mFileReadAttempts < 3)
	{
		mFileCheckTimer.start();
		return;
	}

	mFileReadAttempts = 0;

	// The question is closed without an answer when another project is activated.
	if (!mFileChangePending && State.Hash == mFileHash && State.Exists == mFileExists && State.Readable == mFileReadable)
		return;

	// Remember the observed contents so duplicate events do not prompt again.
	mFileHash = State.Hash;
	mFileExists = State.Exists;
	mFileReadable = State.Readable;
	mFileChangePending = true;

	gMainWindow->ProjectFileChanged(gApplication->GetProject());
}

void Project::UpdateFileWatcher()
{
	QStringList Files;
	QStringList Directories;
	const bool Active = !mClosed && !mIsPreview && this == lcGetActiveProject() && !mFileName.isEmpty();
	const bool WasWatching = IsWatchingFile();

	if (Active)
	{
		if (QFileInfo(mFileName).isFile())
			Files.push_back(mFileName);

		QDir Directory(QFileInfo(mFileName).absolutePath());

		while (!Directory.exists())
		{
			const QString Parent = QFileInfo(Directory.absolutePath()).absolutePath();

			if (Parent == Directory.absolutePath())
				break;

			Directory.setPath(Parent);
		}

		if (Directory.exists())
			Directories.push_back(Directory.absolutePath());
	}

	for (const QString& Path : mFileWatcher.files())
		if (!Files.contains(Path))
			mFileWatcher.removePath(Path);

	for (const QString& Path : mFileWatcher.directories())
		if (!Directories.contains(Path))
			mFileWatcher.removePath(Path);

	for (const QString& Path : Files)
		if (!mFileWatcher.files().contains(Path))
			mFileWatcher.addPath(Path);

	for (const QString& Path : Directories)
		if (!mFileWatcher.directories().contains(Path))
			mFileWatcher.addPath(Path);

	if (!Active)
		mFileCheckTimer.stop();
	else if (!WasWatching)
		mFileCheckTimer.start();
}

void Project::DetachFile()
{
	SetFileName(QString());
	MarkAsModified();
}

void Project::SetFileName(const QString& FileName)
{
	if (mFileName == FileName)
		return;

	mFileName = FileName;
	UpdateFileWatcher();
}

bool lcEmbeddedData::HasValidEncoding() const
{
	const QByteArray& Encoded = EncodedData;
	int Padding = 0;
	bool Valid = !Encoded.isEmpty();

	for (const unsigned char Character : Encoded)
	{
		if (Character == '=')
			Padding++;
		else if (Padding || !((Character >= 'A' && Character <= 'Z') || (Character >= 'a' && Character <= 'z') ||
			(Character >= '0' && Character <= '9') || Character == '+' || Character == '/'))
		{
			Valid = false;
			break;
		}
	}

	return Valid && Padding <= 2 && Encoded.size() % 4 != 1 && (!Padding || Encoded.size() % 4 == 0);
}

QString Project::NormalizeEmbeddedDataName(const QString& FileName)
{
	QString Name = FileName;
	Name.replace(QLatin1Char('\\'), QLatin1Char('/'));

	return QDir::cleanPath(Name).toUpper();
}

std::shared_ptr<const lcEmbeddedData> Project::FindEmbeddedData(const QString& FileName) const
{
	if (FileName.isEmpty())
		return std::shared_ptr<const lcEmbeddedData>();

	const lcEmbeddedDataLookup& Entries = mEmbeddedDataIndex.Get();
	const auto Entry = Entries.find(NormalizeEmbeddedDataName(FileName));

	if (Entry == Entries.end())
		return std::shared_ptr<const lcEmbeddedData>();

	return Entry->second;
}

QString Project::GetLoadStoppedError()
{
	return tr("Loading was canceled.");
}

lcResult<void> Project::LoadLDrawDocument(const QByteArray& FileData, const Project* ReferenceProject, bool ReuseExistingModels)
{
	enum class BlockType { ImplicitModel, Model, Data, Ignore };
	struct ModelBlock
	{
		QString FileName;
		size_t LayoutIndex;
		int LineNumber;
	};

	std::vector<ModelBlock> ModelBlocks;
	BlockType Type = BlockType::ImplicitModel;
	qint64 BlockBegin = 0;
	QString ModelName;
	int ModelLineNumber = 1;
	bool HasImplicitContent = false;
	bool HasImplicitGeometry = false;
	int LineNumber = 0;
	std::shared_ptr<lcEmbeddedData> Data;
	qint64 PixelCount = 0;
	int PictureCount = 0;
	std::map<QString, QStringList> RefusedPictures;

	// The files themselves are small, but the pictures in them can need more memory than there is. The ones that are too large alone are refused when they're used.
	const auto CheckPicture = [&PixelCount, &PictureCount](lcEmbeddedData& Picture) -> QString
	{
		if (!Picture.Error.isEmpty())
			return Picture.Error;

		if (!Picture.HasValidEncoding())
			return tr("The data of the picture is damaged.");

		const lcResult<QSize> Size = lcReadUntrustedImageSize(QByteArray::fromBase64(Picture.EncodedData));

		if (!Size)
			return Size.error();

		const qint64 Pixels = static_cast<qint64>(Size.value().width()) * Size.value().height();

		if (PictureCount >= lcImageLimits::MaxProjectPictures)
			Picture.Error = tr("The file has more than %1 pictures.").arg(lcImageLimits::MaxProjectPictures);
		else if (PixelCount + Pixels > lcImageLimits::MaxProjectPixels)
			Picture.Error = tr("The pictures in the file have more than %1 megapixels together.").arg(lcImageLimits::MaxProjectPixels / (1024 * 1024));
		else
		{
			PictureCount++;
			PixelCount += Pixels;
		}

		return Picture.Error;
	};

	const auto FinishBlock = [&](qint64 End, bool KeepImplicit)
	{
		DocumentBlock Block;
		Block.Raw = FileData.mid(BlockBegin, End - BlockBegin);

		if (Type == BlockType::Model)
		{
			ModelBlocks.push_back({ ModelName, mDocumentBlocks.size(), ModelLineNumber });
			Block.ExplicitModel = true;
			Block.OriginalName = ModelName;
		}
		else if (Type == BlockType::ImplicitModel && KeepImplicit && HasImplicitContent)
		{
			const QString Name = QFileInfo(mFileName).fileName();
			ModelBlocks.push_back({ Name, mDocumentBlocks.size(), ModelLineNumber });
			Block.OriginalName = Name;
		}
		else if (Type == BlockType::Data)
		{
			Data->RawBlock = Block.Raw;

			const QString PictureError = CheckPicture(*Data);

			// Other files can also be embedded, and nothing is wrong with them.
			if (!PictureError.isEmpty() && QStringList{ QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg") }.contains(QFileInfo(Data->FileName).suffix(), Qt::CaseInsensitive))
				RefusedPictures[PictureError] += Data->FileName;

			if (Data->FileName.isEmpty())
				Data->Error = tr("Embedded data has no filename.");
			else
				mEmbeddedDataIndex.Edit().emplace(NormalizeEmbeddedDataName(Data->FileName), Data);

			Block.Data = Data;
			mEmbeddedData.push_back(Data);
			Data.reset();
		}

		mDocumentBlocks.push_back(std::move(Block));
	};

	QBuffer Buffer;
	Buffer.setData(FileData);
	Buffer.open(QIODevice::ReadOnly);

	while (!Buffer.atEnd())
	{
		const qint64 Pos = Buffer.pos();
		const QByteArray OriginalLine = Buffer.readLine();
		QString Line = QString::fromUtf8(OriginalLine).trimmed();
		QTextStream LineStream(&Line, QIODevice::ReadOnly);
		QString LineType;
		QString Meta;
		LineStream >> LineType >> Meta;
		LineNumber++;

		if ((Type == BlockType::Ignore || Type == BlockType::Data) && LineType == QLatin1String("1"))
			return lcUnexpected(tr("Line %1: piece reference outside a model.").arg(LineNumber));

		if (LineType == QLatin1String("0") && Meta == QLatin1String("FILE"))
		{
			if (Type == BlockType::ImplicitModel && HasImplicitGeometry)
				return lcUnexpected(tr("Line %1: geometry before the first FILE statement.").arg(LineNumber));

			// Preamble before an explicit first FILE is not part of that model.
			FinishBlock(Pos, false);
			Type = BlockType::Model;
			BlockBegin = Pos;
			ModelName = LineStream.readAll().trimmed();
			ModelLineNumber = LineNumber;
		}
		else if (LineType == QLatin1String("0") && Meta == QLatin1String("!DATA"))
		{
			// Also accept a plain LDR model followed by embedded data.
			FinishBlock(Pos, HasImplicitGeometry);
			Type = BlockType::Data;
			BlockBegin = Pos;
			Data = std::make_shared<lcEmbeddedData>();
			Data->FileName = LineStream.readAll().trimmed();
		}
		else if (LineType == QLatin1String("0") && Meta == QLatin1String("NOFILE"))
		{
			FinishBlock(Pos, true);
			// Keep the terminator with its model when models are reordered or deleted.
			if (Type == BlockType::Model || (Type == BlockType::ImplicitModel && HasImplicitContent))
			{
				mDocumentBlocks.back().Terminator = OriginalLine;
				BlockBegin = Buffer.pos();
			}
			else
				BlockBegin = Pos;

			Type = BlockType::Ignore;
		}
		else if (Type == BlockType::Data)
		{
			if (LineType == QLatin1String("0") && Meta == QLatin1String("!:"))
				Data->EncodedData += LineStream.readAll().trimmed().toLatin1();
			else if (!Line.isEmpty() && Data->Error.isEmpty())
				Data->Error = tr("Unexpected statement in embedded data '%1'.").arg(Data->FileName);
		}
		else if (Type == BlockType::ImplicitModel && !Line.isEmpty())
		{
			HasImplicitContent = true;
			int GeometryType = LineType.toInt();

			if (LineType == QLatin1String("0") && Meta == QLatin1String("!:"))
			{
				QString Token;
				LineStream >> Token;
				GeometryType = Token.toInt();
			}

			HasImplicitGeometry |= GeometryType >= 1 && GeometryType <= 5;
		}
	}

	FinishBlock(Buffer.pos(), true);

	for (const auto& [PictureError, Names] : RefusedPictures)
	{
		constexpr int MaxNames = 10;
		const QString NameList = QStringList(Names.mid(0, MaxNames)).join(QLatin1String(", "));

		AddLoadWarning(tr("These pictures of the file can't be shown (%1): %2. %3").arg(QString::number(Names.size()), Names.size() > MaxNames ? tr("%1 and other ones").arg(NameList) : NameList, PictureError));
	}

	// Before !DATA, a header without geometry is a preamble only if a FILE follows.
	if (ModelBlocks.empty() && (mEmbeddedData.empty() || HasImplicitContent))
	{
		ModelBlocks.push_back({ QFileInfo(mFileName).fileName(), 0, ModelLineNumber });
		mDocumentBlocks.front().HeaderBeforeData = !mEmbeddedData.empty();
	}

	std::vector<std::pair<const ModelBlock*, lcModel*>> Models;
	for (const ModelBlock& Block : ModelBlocks)
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Block.FileName.toLatin1().constData());

		if (FindPieceData(Name))
			return lcUnexpected(tr("Line %1: Duplicate model '%2'. Model names are case-insensitive.").arg(QString::number(Block.LineNumber), Block.FileName));

		if (ReuseExistingModels && ReferenceProject && !Models.empty())
		{
			lcPieceData* ExistingPieceData = ReferenceProject->FindPieceData(Name);

			if (ExistingPieceData && (ExistingPieceData->IsModel() || ExistingPieceData->IsProject()))
			{
				RegisterPieceData(Name, ExistingPieceData);
				continue;
			}
		}

		std::unique_ptr<lcModel> Model(new lcModel(Block.FileName, this, mIsPreview));
		Models.emplace_back(&Block, Model.get());
		mModels.emplace_back(std::move(Model));
		mModels.back()->CreatePieceData(this);
		mDocumentBlocks[Block.LayoutIndex].Model = mModels.back().get();
	}

	// Legacy clipboard references can use destination pieces when no definition was copied.
	if (ReferenceProject)
		for (const auto& [Name, PieceData] : ReferenceProject->mPieceIndex)
			if (!FindPieceData(Name))
				RegisterPieceData(Name, PieceData);

	const auto MakeLevelsError = []() { return lcUnexpected(tr("There are more than %1 levels of submodels.").arg(MaxModelLevels)); };
	std::unordered_map<const lcModel*, int> LoadedLevels;

	// Every model and asset is registered before geometry resolves references.
	for (const std::pair<const ModelBlock*, lcModel*>& Entry : Models)
	{
		QBuffer ModelBuffer;
		ModelBuffer.setData(mDocumentBlocks[Entry.first->LayoutIndex].Raw);
		ModelBuffer.open(QIODevice::ReadOnly);
		const lcResult<void> Loaded = Entry.second->LoadLDraw(ModelBuffer, this, Entry.first->LineNumber);

		if (!Loaded)
			return Loaded;

		mDocumentBlocks[Entry.first->LayoutIndex].OriginalName = Entry.second->GetFileName();
		Entry.second->SetSaved();

		if (!ContinueLoad())
			return lcUnexpected(GetLoadStoppedError());

		// Each reference is compared with everything below it, so don't wait until all models are loaded if the ones that it uses came first.
		int Levels = 1;

		for (const std::unique_ptr<lcPiece>& Piece : Entry.second->GetPieces())
		{
			const auto Submodel = Piece->mPieceData->IsModel() ? LoadedLevels.find(Piece->mPieceData->GetModel()) : LoadedLevels.end();

			if (Submodel != LoadedLevels.end())
				Levels = std::max(Levels, Submodel->second + 1);
		}

		if (Levels > MaxModelLevels)
			return MakeLevelsError();

		LoadedLevels.emplace(Entry.second, Levels);
	}

	lcModelLevels ModelLevels;

	for (const std::pair<const ModelBlock*, lcModel*>& Entry : Models)
	{
		if (ModelLevels.GetLevels(Entry.second) > MaxModelLevels)
			return MakeLevelsError();

		const lcResult<void> SubmodelCount = ModelLevels.CheckSubmodelCount(Entry.second);

		if (!SubmodelCount)
			return SubmodelCount;
	}

	AddTextureWarnings();

	for (DocumentBlock& Block : mDocumentBlocks)
	{
		if (!Block.Model)
			continue;

		if (!ContinueLoad())
			return lcUnexpected(GetLoadStoppedError());

		Block.Baseline = SerializeModelText(Block.Model, false, 0, lcModelSaveMode::Document);
	}

	return lcResult<void>();
}

QByteArray Project::SerializeModelText(const lcModel* Model, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode)
{
	QByteArray Bytes;
	QTextStream Stream(&Bytes, QIODevice::WriteOnly);
	Model->SaveLDraw(Stream, SelectedOnly, LastStep, SaveMode);
	Stream.flush();

	return Bytes;
}

QByteArray Project::TerminateModelBlock(QByteArray Text, const DocumentBlock* Original)
{
	const QByteArray LineEnding = Text.contains('\n') && !Text.contains("\r\n") ? "\n" : "\r\n";
	if (!Text.endsWith('\n') && !Text.endsWith('\r'))
		Text += LineEnding;

	if (Original && !Original->Terminator.isEmpty())
		Text += Original->Terminator;
	else
		Text += "0 NOFILE" + LineEnding;

	return Text;
}

QByteArray Project::SerializeStoredModel(const lcModel* Model, const QString& Name, const DocumentBlock* Original, bool NeedsHeader, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode)
{
	const QByteArray Current = SerializeModelText(Model, SelectedOnly, LastStep, SaveMode);
	const bool Preserve = Original && SaveMode == lcModelSaveMode::Document && !SelectedOnly && !LastStep && Current == Original->Baseline;
	if (Preserve && Original->ExplicitModel && Original->OriginalName == Name)
		return TerminateModelBlock(Original->Raw, Original);

	QByteArray LineEnding("\r\n");

	if (Original && Original->Raw.contains('\n') && !Original->Raw.contains("\r\n"))
		LineEnding = "\n";

	QByteArray Text;
	const bool Explicit = Original && Original->ExplicitModel;
	const bool Renamed = Original && Original->OriginalName != Name;
	const bool WriteHeader = NeedsHeader || Explicit || Renamed;

	if (WriteHeader)
	{
		const int HeaderEnd = Original ? Original->Raw.indexOf('\n') : -1;

		if (Explicit && !Renamed && HeaderEnd != -1)
			Text = Original->Raw.left(HeaderEnd + 1);
		else
			Text = "0 FILE " + Name.toUtf8() + LineEnding;
	}

	if (Preserve)
	{
		if (Explicit)
		{
			const int HeaderEnd = Original->Raw.indexOf('\n');
			Text += Original->Raw.mid(HeaderEnd == -1 ? Original->Raw.size() : HeaderEnd + 1);
		}
		else
			Text += Original->Raw;
	}
	else
	{
		QByteArray Body = Current;

		if (LineEnding == "\n")
			Body.replace("\r\n", "\n");

		if (Original && !Original->Raw.endsWith('\n') && !Original->Raw.endsWith('\r') && Body.endsWith(LineEnding))
			Body.chop(LineEnding.size());

		Text += Body;
	}

	if (WriteHeader || (Original && !Original->Terminator.isEmpty()))
		return TerminateModelBlock(std::move(Text), Original);

	return Text;
}

bool Project::WriteRaw(QTextStream& Stream, const QByteArray& Bytes)
{
	Stream.flush();

	if (Stream.status() != QTextStream::Ok)
		return false;

	if (QIODevice* Device = Stream.device())
		return Device->write(Bytes) == Bytes.size();

	Stream << QString::fromUtf8(Bytes);
	return Stream.status() == QTextStream::Ok;
}

bool Project::SameEmbeddedData(const lcEmbeddedData& First, const lcEmbeddedData& Second)
{
	if (First.Error != Second.Error)
		return false;

	if (First.EncodedData == Second.EncodedData)
		return true;

	if (!First.Error.isEmpty() || !First.HasValidEncoding() || !Second.HasValidEncoding())
		return false;

	int FirstSize = First.EncodedData.size();
	int SecondSize = Second.EncodedData.size();

	while (FirstSize && First.EncodedData[FirstSize - 1] == '=')
		FirstSize--;

	while (SecondSize && Second.EncodedData[SecondSize - 1] == '=')
		SecondSize--;

	return FirstSize == SecondSize && !memcmp(First.EncodedData.constData(), Second.EncodedData.constData(), FirstSize);
}

void Project::AddLoadWarning(const QString& Warning)
{
	AddLoadWarning(LoadWarning{ mFileName.isEmpty() ? GetTitle() : mFileName, Warning });
}

void Project::AddLoadWarning(const LoadWarning& Warning)
{
	const auto Existing = std::find_if(mLoadWarnings.begin(), mLoadWarnings.end(), [&Warning](const LoadWarning& Current)
	{
		return Current.FileName == Warning.FileName && Current.Message == Warning.Message;
	});

	if (Existing == mLoadWarnings.end())
		mLoadWarnings.push_back(Warning);
}

std::vector<QString> Project::GetLoadWarningDetails() const
{
	std::vector<QString> Details;
	std::set<QString> SeenWarnings;
	std::vector<const Project*> Projects{ this };
	std::unordered_set<const Project*> SeenProjects{ this };

	for (size_t ProjectIndex = 0; ProjectIndex < Projects.size(); ProjectIndex++)
	{
		const Project* Current = Projects[ProjectIndex];

		for (const LoadWarning& Warning : Current->mLoadWarnings)
		{
			const QString Detail = QStringLiteral("'%1': %2").arg(QDir::toNativeSeparators(Warning.FileName), Warning.Message);

			if (SeenWarnings.insert(Detail).second)
				Details.push_back(Detail);
		}

		for (const std::unique_ptr<lcModel>& Model : Current->mModels)
			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				const lcPieceData* PieceData = Piece->mPieceData.Get();

				if (!PieceData || !PieceData->IsProject())
					continue;

				const Project* Referenced = PieceData->GetProject();

				if (Referenced && SeenProjects.insert(Referenced).second)
					Projects.push_back(Referenced);
			}
	}

	return Details;
}

lcResult<void> Project::Load(const QString& FileName)
{
	if (mClosed)
		return lcUnexpected(tr("The project is closed."));

	if (!QFileInfo(FileName).suffix().compare(QLatin1String("io"), Qt::CaseInsensitive))
		return ImportStudio(FileName);

	try
	{
		return ReadLDrawFile(FileName);
	}
	catch (const std::bad_alloc&)
	{
		// The caller doesn't use this project then, and still has the previous one.
		return lcUnexpected(tr("Error loading file '%1':\n%2").arg(FileName, tr("There is not enough memory for this file.")));
	}
}

lcResult<void> Project::ReadLDrawFile(const QString& FileName)
{
	QFile File(FileName);

	if (!File.open(QIODevice::ReadOnly))
		return lcUnexpected(tr("Error reading file '%1':\n%2").arg(FileName, File.errorString()));

	QByteArray FileData = File.readAll();

	if (File.error() != QFileDevice::NoError)
		return lcUnexpected(tr("Error reading file '%1':\n%2").arg(FileName, File.errorString()));

	QFileInfo FileInfo(FileName);
	const QString Extension = FileInfo.suffix().toLower();

	if (Extension == QLatin1String("lcd") || Extension == QLatin1String("leocad") || FileData.startsWith("LeoCAD "))
		return lcUnexpected(tr("Error loading file '%1':\nThe legacy LeoCAD format is no longer supported. Open this file in an older version of LeoCAD and save it in LDraw format (.ldr or .mpd).").arg(FileName));

	mFileRevision++;
	ClearModels();
	mDocumentBlocks.clear();
	mLoadWarnings.clear();
	mEmbeddedData.clear();
	mEmbeddedDataIndex.Edit().clear();
	mDecorationPictures.clear();

	lcGetPiecesLibrary()->ReleaseProjectPieceData(this);
	SetFileName(FileName);

	mFileHash = QCryptographicHash::hash(FileData, QCryptographicHash::Sha256);
	mFileExists = true;
	mFileReadable = true;
	mFileReadAttempts = 0;
	mFileChangePending = false;

	const lcResult<void> Loaded = LoadLDrawDocument(FileData, nullptr, false);

	if (!Loaded)
		return lcUnexpected(tr("Error loading file '%1':\n%2").arg(FileName, Loaded.error()));

	if (mModels.empty())
		return lcUnexpected(tr("Error loading file '%1':\nFile format is not recognized.").arg(FileName));

	mActiveModel = GetMainModel();

	if (mModels.size() == 1)
	{
		lcModel* Model = mModels.front().get();

		if (Model->GetProperties().mFileName.isEmpty())
		{
			QString ModelName = FileInfo.fileName();
			int Suffix = 2;

			while (!lcGetPiecesLibrary()->RenameModelPieceData(Model->GetPieceData(), ModelName.toLatin1().constData()))
			{
				const QString FileExtension = FileInfo.suffix().isEmpty() ? QString() : QLatin1Char('.') + FileInfo.suffix();
				const QString NameSuffix = QLatin1Char(' ') + QString::number(Suffix++) + FileExtension;
				const int BaseLength = LC_PIECE_NAME_LEN - 1 - NameSuffix.length();
				ModelName = FileInfo.completeBaseName().left(BaseLength) + NameSuffix;
			}

			Model->SetFileName(ModelName);
		}
	}

	std::vector<lcModel*> UpdatedModels;
	UpdatedModels.reserve(mModels.size());

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		if (mIsPreview)
		{
			lcPieceData* PieceData = Model->GetPieceData();

			PieceData->ReleaseMesh();
			lcGetPiecesLibrary()->InvalidatePieceDataLoad(PieceData);
		}
		else
		{
			if (mDeferModelMeshRequests)
				lcGetPiecesLibrary()->InvalidatePieceDataLoad(Model->GetPieceData());

			Model->QueueMeshBuild();
		}
	}

	if (!mIsPreview)
	{
		// This looks at each submodel in a model again for each of its copies.
		for (const std::unique_ptr<lcModel>& Model : mModels)
		{
			if (!ContinueLoad())
				return lcUnexpected(GetLoadStoppedError());

			Model->UpdatePieceData(UpdatedModels);
		}
	}

	mModified = false;
	mFileOutdated = false;

	return lcResult<void>();
}

lcResult<void> Project::Save(const QString& FileName)
{
	if (HasActiveBatchEdit())
		return lcUnexpected(tr("The project has an active edit group."));

	if (mClosed)
		return lcUnexpected(tr("The project is closed."));

	const bool Displayed = this == lcGetActiveProject();

	const QFileInfo Destination(FileName);
	const QString DestinationPath = Destination.canonicalFilePath();

	if (!DestinationPath.isEmpty())
	{
		for (const Project* Dependency : GetDependencies())
			if (Dependency != this && QFileInfo(Dependency->GetFileName()).canonicalFilePath() == DestinationPath)
				return lcUnexpected(tr("Cannot overwrite '%1' because this project references it. Choose a different file name.").arg(FileName));
	}

	// An implicit model takes its name from the file on reload. Its name then
	// takes precedence over library parts and external files during lookup.
	bool Implicit = false;

	if (mModels.size() == 1)
	{
		const lcModel* Model = mModels.front().get();
		Implicit = (mDocumentBlocks.empty() && mEmbeddedData.empty() && !Model->HasExplicitFileName()) ||
			std::any_of(mDocumentBlocks.begin(), mDocumentBlocks.end(), [Model](const DocumentBlock& Block)
			{
				return Block.Model == Model && !Block.ExplicitModel && Block.OriginalName == Model->GetFileName();
			});
	}

	const bool SavingOriginal = Destination == QFileInfo(mFileName);
	const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Destination.fileName().toLatin1().constData());

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			// External references resolve relative to the destination even in an explicit MPD.
			const bool External = !Piece->mPieceData->IsModel() && !Piece->mPieceData->IsLibraryPiece();

			if (!External && (!Implicit || SavingOriginal))
				continue;

			const QString Reference = External ? QDir::cleanPath(Piece->GetID()) : Piece->GetID();

			if (lcPiecesLibrary::NormalizePieceDataName(Reference.toLatin1().constData()) == Name)
				return lcUnexpected(tr("Saving as '%1' would make the model reference itself. Choose a different file name.").arg(FileName));
		}
	}

	std::vector<std::pair<lcModel*, lcModelAssetSourceState>> PreviousAssetSources;
	const QString SourceDirectory = mFileName.isEmpty() ? QString() : QFileInfo(mFileName).absolutePath();
	const QString DestinationDirectory = QFileInfo(FileName).absolutePath();
	const bool DirectoryChanged = SourceDirectory.isEmpty() ||
		(SourceDirectory != DestinationDirectory && QDir(SourceDirectory).canonicalPath() != QDir(DestinationDirectory).canonicalPath());

	if (DirectoryChanged && !SourceDirectory.isEmpty())
	{
		for (const std::unique_ptr<lcModel>& Model : mModels)
		{
			PreviousAssetSources.emplace_back(Model.get(), Model->GetAssetSourceState());
			Model->PreserveAssetSourceDirectory(SourceDirectory, true);
		}
	}

	const auto RestoreAssetSources = [&PreviousAssetSources]()
	{
		for (const std::pair<lcModel*, lcModelAssetSourceState>& Entry : PreviousAssetSources)
			Entry.first->RestoreAssetSourceState(Entry.second);
	};

	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly))
	{
		RestoreAssetSources();
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));
	}

	{
		QTextStream Stream(&File);
		const bool Serialized = Save(Stream);
		Stream.flush();

		if (!Serialized || Stream.status() != QTextStream::Ok)
		{
			File.cancelWriting();
			RestoreAssetSources();
			return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, tr("Could not write all model data.")));
		}
	}

	const QString PreviousFileName = mFileName;
	SetFileName(QString());

	if (!File.commit())
	{
		SetFileName(PreviousFileName);
		RestoreAssetSources();
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));
	}

	if (!mIsPreview)
	{
		const FileState State = ReadFileState(FileName);
		mFileHash = State.Hash;
		mFileExists = State.Exists;
		mFileReadable = State.Readable;
		mFileReadAttempts = 0;
		mFileChangePending = false;
	}

	mFileRevision++;
	SetFileName(FileName);

	if (DirectoryChanged)
	{
		lcPiecesLibrary* Library = lcGetPiecesLibrary();
		std::vector<lcPieceDataRef> LocalPieceData;
		std::vector<lcPieceData*> ChangedPieces;

		for (const std::map<std::string, lcPieceData*>::value_type& Entry : mPieceIndex)
		{
			lcPieceData* PieceData = Entry.second;

			if (PieceData->IsModel())
				continue;

			if (!PieceData->IsProject() && !CanLoadProjectFile(Entry.first))
				continue;

			LocalPieceData.push_back(lcPieceDataRef(PieceData));
		}

		for (const lcPieceDataRef& LocalData : LocalPieceData)
			if (Library->RemapProjectPieceData(LocalData.Get(), DestinationDirectory, mIsPreview))
				ChangedPieces.push_back(LocalData.Get());

		for (const std::unique_ptr<lcModel>& Model : mModels)
		{
			if (!Model->HasDirectGeometry())
				continue;

			Library->InvalidatePieceDataLoad(Model->GetPieceData());
			Model->QueueMeshBuild();
			ChangedPieces.push_back(Model->GetPieceData());
		}

		if (!ChangedPieces.empty())
		{
			std::vector<lcModel*> UpdatedModels;

			for (const std::unique_ptr<lcModel>& Model : mModels)
			{
				Model->UpdatePieceData(UpdatedModels);
				ChangedPieces.push_back(Model->GetPieceData());
			}

			if (Displayed && gMainWindow)
			{
				gMainWindow->ScheduleAssetUpdate();
				Library->GetThumbnailManager()->RefreshPieces(ChangedPieces);
				lcView::UpdateProjectViews(this);

				if (gMainWindow->GetPreviewWidget())
					gMainWindow->GetPreviewWidget()->RefreshAfterAssetChange(ChangedPieces);
			}
		}

	}

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Model->SetSaved();

	mModified = false;
	mFileOutdated = false;

	return lcResult<void>();
}

bool Project::Save(QTextStream& Stream) const
{
	const std::vector<const lcModel*> Models = GetSavedModels();
	const std::set<QString> UnsavedPictures = GetUnsavedPictures(Models);
	const auto IsSaved = [&UnsavedPictures](const std::shared_ptr<const lcEmbeddedData>& Data) { return UnsavedPictures.find(NormalizeEmbeddedDataName(Data->FileName)) == UnsavedPictures.end(); };
	const bool HasData = std::any_of(mEmbeddedData.begin(), mEmbeddedData.end(), IsSaved);
	const bool MPD = Models.size() > 1 || HasData;
	std::set<const lcModel*> WrittenModels;
	std::set<const lcEmbeddedData*> WrittenData;
	std::vector<const lcModel*> OriginalOrder;

	const auto IsPresent = [&Models](const lcModel* Model)
	{
		return std::find(Models.begin(), Models.end(), Model) != Models.end();
	};

	for (const DocumentBlock& Block : mDocumentBlocks)
		if (Block.Model && IsPresent(Block.Model))
			OriginalOrder.push_back(Block.Model);

	bool Reordered = false;

	for (size_t Index = 0; Index < OriginalOrder.size(); Index++)
		Reordered |= OriginalOrder[Index] != Models[Index];

	const auto OriginalFor = [this](const lcModel* Model) -> const DocumentBlock*
	{
		for (const DocumentBlock& Block : mDocumentBlocks)
			if (Block.Model == Model)
				return &Block;

		return nullptr;
	};

	QByteArray Output;
	const auto Append = [&Output](const QByteArray& Bytes)
	{
		if (Bytes.isEmpty())
			return;

		if (!Output.isEmpty() && !Output.endsWith('\n') && !Output.endsWith('\r'))
			Output += "\r\n";

		Output += Bytes;
	};

	size_t NextModel = 0;

	for (const DocumentBlock& Block : mDocumentBlocks)
	{
		if (Block.Model)
		{
			if (!IsPresent(Block.Model))
				continue;

			const lcModel* Model = Reordered ? Models[NextModel++] : Block.Model;
			const bool NeedsHeader = Models.size() > 1 || (!Block.HeaderBeforeData && HasData && Model->GetPieces().empty() && !Model->HasDirectGeometry());
			Append(SerializeStoredModel(Model, Model->GetFileName(), OriginalFor(Model), NeedsHeader, false, 0, lcModelSaveMode::Document));
			WrittenModels.insert(Model);
		}
		else if (Block.Data)
		{
			if (IsSaved(Block.Data))
				Append(Block.Raw);

			WrittenData.insert(Block.Data.get());
		}
		else
			Append(Block.Raw);
	}

	for (const lcModel* Model : Models)
	{
		if (WrittenModels.find(Model) != WrittenModels.end())
			continue;

		// Without a FILE header, reloading replaces an assigned model name with the disk filename.
		const bool NeedsHeader = MPD || !mDocumentBlocks.empty() || Model->HasExplicitFileName();
		Append(SerializeStoredModel(Model, Model->GetFileName(), OriginalFor(Model), NeedsHeader, false, 0, lcModelSaveMode::Document));
	}

	for (const std::shared_ptr<const lcEmbeddedData>& Data : mEmbeddedData)
		if (WrittenData.find(Data.get()) == WrittenData.end() && IsSaved(Data))
			Append(Data->RawBlock);

	return WriteRaw(Stream, Output);
}

std::vector<QString> Project::GetMergedAssetDirectories(const lcModel* Model) const
{
	if (Model->GetProject() == this)
		return Model->GetAssetSearchDirectories();

	lcModelAssetSourceState State = Model->GetAssetSourceState();
	const QString SourceFile = Model->GetProject()->GetFileName();
	const QString SourceDirectory = SourceFile.isEmpty() ? QString() : QFileInfo(SourceFile).absolutePath();

	if (!SourceDirectory.isEmpty())
	{
		State.Directories.erase(std::remove(State.Directories.begin(), State.Directories.end(), SourceDirectory), State.Directories.end());

		if (State.PreferCurrentDirectory)
			State.Directories.insert(State.Directories.begin(), SourceDirectory);
		else
			State.Directories.push_back(SourceDirectory);
	}

	const QString DestinationDirectory = mFileName.isEmpty() ? QString() : QFileInfo(mFileName).absolutePath();

	if (!DestinationDirectory.isEmpty() && std::find(State.Directories.begin(), State.Directories.end(), DestinationDirectory) == State.Directories.end())
		State.Directories.push_back(DestinationDirectory);

	return State.Directories;
}

lcResult<void> Project::ValidateMergedTextureBindings(const Project& Source, const lcEmbeddedDataLookup& MergedData, const lcModel* ClipboardRoot) const
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	for (const std::unique_ptr<lcModel>& Model : Source.mModels)
	{
		if (Model.get() == ClipboardRoot)
			continue;

		std::vector<std::string> References = lcMeshLoader::GetTextureReferences(SerializeModelText(Model.get(), false, 0, lcModelSaveMode::Document));

		if (const lcMesh* Mesh = Model->GetPieceData()->GetMesh())
			for (const lcMeshLod& Lod : Mesh->mLods)
				for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
					if (!Lod.Sections[SectionIndex].TextureName.isEmpty())
						References.push_back(Lod.Sections[SectionIndex].TextureName.toLatin1().constData());

		const std::vector<QString> BeforeDirectories = Model->GetAssetSearchDirectories();
		const std::vector<QString> AfterDirectories = GetMergedAssetDirectories(Model.get());

		for (const std::string& Name : References)
		{
			lcFileSource BeforeSource;
			lcTextureRef Before = Library->AcquireTexture(Name.c_str(), BeforeDirectories, Source.mEmbeddedDataIndex.Get(), BeforeSource);

			if (!Before)
				continue;

			lcFileSource AfterSource;
			lcTextureRef After = Library->AcquireTexture(Name.c_str(), AfterDirectories, MergedData, AfterSource);
			bool Same = bool(After);

			if (Same && BeforeSource.EmbeddedData && AfterSource.EmbeddedData)
				Same = SameEmbeddedData(*BeforeSource.EmbeddedData, *AfterSource.EmbeddedData);
			else if (Same)
				Same = BeforeSource == AfterSource;

			if (!Same)
				return lcUnexpected(tr("Merging would change texture '%1' used by model '%2'. Rename the conflicting texture before merging.").arg(QString::fromLatin1(Name.c_str()), Model->GetFileName()));
		}
	}

	return lcResult<void>();
}

lcResult<void> Project::Merge(const std::vector<Project*>& Sources)
{
	return MergeInternal(Sources, nullptr);
}

lcResult<void> Project::MergeInternal(const std::vector<Project*>& Sources, const lcModel* ClipboardRoot)
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	std::map<std::string, lcPieceData*> NonModelPieces;
	std::set<std::string> DestinationModelNames;
	std::set<std::string> OriginalModelNames;
	std::set<std::string> PlannedModelNames;
	QString ConflictName;

	struct ModelPlan
	{
		lcModel* Model;
		QString FinalName;
	};

	std::vector<ModelPlan> PlannedModels;
	lcEmbeddedDataLookup MergedData = mEmbeddedDataIndex.Get();
	std::unordered_set<const lcEmbeddedData*> ReusedData;
	const size_t OriginalDataCount = mEmbeddedData.size();

	// Validate every incoming asset before reserving names or moving models.
	for (const Project* Source : Sources)
	{
		for (const auto& [Name, Data] : Source->mEmbeddedDataIndex.Get())
		{
			const auto [Existing, Inserted] = MergedData.emplace(Name, Data);

			if (Inserted)
				continue;

			if (!SameEmbeddedData(*Existing->second, *Data))
				return lcUnexpected(tr("Both models contain different embedded data named '%1'. Rename one before merging.").arg(Data->FileName));

			// Preserve malformed blocks and any unindexed duplicates from the source document.
			if (Data->Error.isEmpty() && Data->HasValidEncoding())
				ReusedData.insert(Data.get());
		}
	}

	const lcResult<void> DestinationBindings = ValidateMergedTextureBindings(*this, MergedData, ClipboardRoot);

	if (!DestinationBindings)
		return DestinationBindings;

	for (const Project* Source : Sources)
	{
		const lcResult<void> SourceBindings = ValidateMergedTextureBindings(*Source, MergedData, ClipboardRoot);

		if (!SourceBindings)
			return SourceBindings;
	}

	const QString DestinationDirectory = mFileName.isEmpty() ? QString() : QFileInfo(mFileName).absolutePath();

	for (const Project* Source : Sources)
		for (const std::unique_ptr<lcModel>& Model : Source->mModels)
			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				const lcPieceData* PieceData = Piece->mPieceData.Get();

				if (!PieceData || !PieceData->IsProject())
					continue;

				const Project* ExternalProject = PieceData->GetProject();

				if (ExternalProject->ReferencesFile(mFileName))
					return lcUnexpected(tr("Cannot merge external piece '%1': its project references the destination project '%2'.").arg(Piece->GetID(), mFileName));

				const QString SourcePath = QFileInfo(ExternalProject->GetFileName()).canonicalFilePath();
				const QString DestinationPath = DestinationDirectory.isEmpty() ? QString() : QFileInfo(QDir(DestinationDirectory).filePath(Piece->GetID())).canonicalFilePath();

				if (SourcePath.isEmpty() || DestinationPath != SourcePath)
					return lcUnexpected(tr("Cannot merge external piece '%1': the destination folder does not contain the same file as '%2'.").arg(Piece->GetID(), ExternalProject->GetFileName()));
			}


	for (const std::map<std::string, lcPieceData*>::value_type& Entry : mPieceIndex)
	{
		if (Entry.second->IsModel())
			DestinationModelNames.insert(Entry.first);
		else
			NonModelPieces.emplace(Entry.first, Entry.second);
	}

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		DestinationModelNames.insert(lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData()));

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			if (Piece->mPieceData && !Piece->mPieceData->IsModel())
				NonModelPieces.emplace(lcPiecesLibrary::NormalizePieceDataName(Piece->GetID().toLatin1().constData()), Piece->mPieceData.Get());
		}
	}

	const auto RegisterSourcePiece = [&NonModelPieces, &DestinationModelNames, &ConflictName](const std::string& Name, lcPieceData* PieceData)
	{
		if (!PieceData || PieceData->IsModel())
			return true;

		if (DestinationModelNames.find(Name) != DestinationModelNames.end())
		{
			ConflictName = QString::fromStdString(Name);
			return false;
		}

		const std::map<std::string, lcPieceData*>::const_iterator Existing = NonModelPieces.find(Name);

		if (Existing != NonModelPieces.end() && !CanShareMergePieceData(Existing->second, PieceData))
		{
			ConflictName = QString::fromStdString(Name);
			return false;
		}

		NonModelPieces.emplace(Name, PieceData);
		return true;
	};

	// Validate the identities behind every piece name before changing any project.
	for (Project* Source : Sources)
	{
		for (const std::map<std::string, lcPieceData*>::value_type& Entry : Source->mPieceIndex)
		{
			if (!RegisterSourcePiece(Entry.first, Entry.second))
				return lcUnexpected(tr("Both models contain different pieces named '%1'. Rename one before merging.").arg(ConflictName));
		}

		for (const std::unique_ptr<lcModel>& Model : Source->mModels)
		{
			OriginalModelNames.insert(lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData()));

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Piece->GetID().toLatin1().constData());

				if (!RegisterSourcePiece(Name, Piece->mPieceData.Get()))
					return lcUnexpected(tr("Both models contain different pieces named '%1'. Rename one before merging.").arg(ConflictName));
			}
		}
	}

	// Pick final model names against the complete set of incoming piece names.
	for (Project* Source : Sources)
	{
		for (const std::unique_ptr<lcModel>& Model : Source->mModels)
		{
			const QString OriginalName = Model->GetFileName();
			QString FinalName = OriginalName;
			int RenameIndex = 0;

			for (;;)
			{
				const std::string Name = lcPiecesLibrary::NormalizePieceDataName(FinalName.toLatin1().constData());
				const bool ReservedOriginal = FinalName != OriginalName && OriginalModelNames.find(Name) != OriginalModelNames.end();
				const bool Duplicate = DestinationModelNames.find(Name) != DestinationModelNames.end() || NonModelPieces.find(Name) != NonModelPieces.end() ||
					PlannedModelNames.find(Name) != PlannedModelNames.end() || ReservedOriginal ||
					Library->FindPieceData(FinalName.toLatin1().constData(), nullptr) != nullptr;

				if (!Duplicate)
				{
					PlannedModelNames.insert(Name);
					PlannedModels.push_back({ Model.get(), FinalName });
					break;
				}

				RenameIndex++;
				const QString Prefix = RenameIndex == 1 ? tr("Merged ") : tr("Merged %1 ").arg(RenameIndex);
				FinalName = QString::fromLatin1((Prefix + OriginalName).toLatin1().left(LC_PIECE_NAME_LEN - 1));
			}
		}
	}

	// Reserve all planned names before moving models, so a failed reservation
	// can be rolled back without leaving either project partly merged.
	std::vector<const ModelPlan*> AppliedRenames;

	for (const ModelPlan& Planned : PlannedModels)
	{
		if (Planned.FinalName == Planned.Model->GetFileName())
			continue;

		if (!Library->RenameModelPieceData(Planned.Model->GetPieceData(), Planned.FinalName.toLatin1().constData()))
		{
			for (std::vector<const ModelPlan*>::reverse_iterator It = AppliedRenames.rbegin(); It != AppliedRenames.rend(); It++)
				Library->RenameModelPieceData((*It)->Model->GetPieceData(), (*It)->Model->GetFileName().toLatin1().constData());

			return lcUnexpected(tr("Could not reserve submodel name '%1'.").arg(Planned.FinalName));
		}

		AppliedRenames.push_back(&Planned);
	}

	mEmbeddedDataIndex.Edit() = std::move(MergedData);

	size_t PlanIndex = 0;

	for (Project* Source : Sources)
	{
		std::vector<lcModelPieceRename> Renames;
		std::vector<lcModel*> ImportedModels;

		for (const std::unique_ptr<lcModel>& Model : Source->mModels)
		{
			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			{
				lcPieceData* Incoming = Piece->mPieceData.Get();

				if (!Incoming || Incoming->IsModel())
					continue;

				const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Piece->GetID().toLatin1().constData());
				lcPieceData* Existing = FindPieceData(Name);

				if (!Existing || Existing == Incoming || !CanShareMergePieceData(Existing, Incoming))
					continue;

				const QString PieceId = Piece->GetID();
				Piece->SetPieceData(lcPieceDataRef(Existing), PieceId, false, false);
			}
		}

		for (std::unique_ptr<lcModel>& Model : Source->mModels)
		{
			const ModelPlan& Planned = PlannedModels[PlanIndex++];

			if (Planned.FinalName != Model->GetFileName())
			{
				Renames.push_back({ Model->GetPieceData(), Model->GetFileName(), Planned.FinalName });
				Model->SetFileName(Planned.FinalName);
			}

			Model->SetProject(this, true);
			ImportedModels.push_back(Model.get());
			mModels.emplace_back(std::move(Model));
		}

		// Only incoming histories used these original names for the incoming models.
		for (lcModel* Model : ImportedModels)
			Model->RenamePieces(Renames);

		Library->TransferProjectPieceData(Source, this);
		Source->ClearModels();

		for (const std::shared_ptr<const lcEmbeddedData>& Data : Source->mEmbeddedData)
			if (!ReusedData.count(Data.get()))
				mEmbeddedData.push_back(Data);

		for (const DocumentBlock& Block : Source->mDocumentBlocks)
			if (!ReusedData.count(Block.Data.get()))
				mDocumentBlocks.push_back(Block);

		for (const LoadWarning& Warning : Source->mLoadWarnings)
			AddLoadWarning(Warning);

		mDecorationPictures.insert(Source->mDecorationPictures.begin(), Source->mDecorationPictures.end());

		Source->mEmbeddedData.clear();
		Source->mEmbeddedDataIndex.Edit().clear();
		Source->mDocumentBlocks.clear();
	}

	if (!Sources.empty())
	{
		std::vector<lcModel*> UpdatedModels;
		UpdatedModels.reserve(PlannedModels.size());
		for (const ModelPlan& Planned : PlannedModels)
			Planned.Model->UpdatePieceData(UpdatedModels);

		// The temporary clipboard root is discarded. Its placements belong to model undo.
		if (!ClipboardRoot || PlannedModels.size() > 1 || mEmbeddedData.size() != OriginalDataCount)
			mModified = true;

		NotifyModelsChanged();
	}

	return lcResult<void>();
}

bool Project::ImportLDD(const QString& FileName)
{
	lcZipFile ZipFile;

	if (!ZipFile.OpenRead(FileName))
		return false;

	constexpr quint64 MaxXMLSize = 256 * 1024 * 1024;
	const std::optional<quint32> FileIndex = ZipFile.FindFileIndex("IMAGE100.LXFML");
	lcMemFile XMLFile;

	if (!FileIndex || ZipFile.CheckFile(*FileIndex, MaxXMLSize) != lcZipFileError::None || !ZipFile.ExtractFile(*FileIndex, XMLFile))
		return false;

	QString ModelName = QFileInfo(FileName).completeBaseName();
	std::unique_ptr<lcModel> NewModel(new lcModel(ModelName, this, false));

	if (!NewModel->LoadLDD(QString::fromUtf8((const char*)XMLFile.mBuffer, static_cast<qsizetype>(XMLFile.GetLength()))))
		return false;

	NewModel->SetSaved();

	mFileRevision++;
	ClearModels();
	mDocumentBlocks.clear();
	mEmbeddedData.clear();
	mEmbeddedDataIndex.Edit().clear();
	mDecorationPictures.clear();
	mModels.emplace_back(std::move(NewModel));
	mActiveModel = GetMainModel();

	lcModel* Model = mModels.front().get();
	Model->CreatePieceData(this);

	if (DefersModelMeshRequests())
	{
		std::vector<lcModel*> UpdatedModels;
		Model->UpdatePieceData(UpdatedModels);
	}

	mModified = false;
	mFileOutdated = false;

	return true;
}

lcResult<void> Project::ImportStudio(const QString& FileName)
{
	try
	{
		return ReadStudioFile(FileName);
	}
	catch (const std::bad_alloc&)
	{
		// Everything that was needed to read the file is free again, and the caller doesn't use this project.
		return lcUnexpected(tr("Error loading file '%1':\n%2").arg(FileName, tr("There is not enough memory for this file.")));
	}
}

// The project has no file name, so that it can't be saved as an LDraw file with the name of the original.
lcResult<void> Project::ReadStudioFile(const QString& FileName)
{
	lcResult<lcStudioDocument> Document = lcReadStudioFile(FileName);

	if (!Document)
		return lcUnexpected(tr("Error loading file '%1':\n%2").arg(FileName, Document.error()));

	mFileRevision++;
	ClearModels();
	mDocumentBlocks.clear();
	mLoadWarnings.clear();
	mEmbeddedData.clear();
	mEmbeddedDataIndex.Edit().clear();
	mDecorationPictures.clear();

	lcGetPiecesLibrary()->ReleaseProjectPieceData(this);
	SetFileName(QString());

	QStringList Warnings;
	const lcResult<std::vector<lcModel*>> Models = SetModelsLDraw(std::move(Document.value().Models), Warnings, mLoadProgress);

	if (!Models)
		return lcUnexpected(tr("Error loading file '%1':\n%2").arg(FileName, Models.error()));

	std::vector<lcModel*> UpdatedModels;
	UpdatedModels.reserve(mModels.size());

	for (const std::unique_ptr<lcModel>& Model : mModels)
		Model->UpdatePieceData(UpdatedModels);

	mActiveModel = GetMainModel();
	mStudioImportReport = std::make_shared<const lcStudioImportReport>(std::move(Document.value().Report));

	for (const QString& Warning : mStudioImportReport->GetWarnings() + Warnings)
		AddLoadWarning(LoadWarning{ FileName, Warning });

	mModified = true;

	return lcResult<void>();
}

bool Project::ImportInventory(const std::vector<lcSetInventoryItem>& SetInventory, const QString& Name, const QString& Description)
{
	if (SetInventory.empty())
		return false;

	std::unique_ptr<lcModel> NewModel(new lcModel(Name, this, false));

	if (!NewModel->LoadInventory(SetInventory))
		return false;

	NewModel->SetSaved();
	NewModel->SetDescription(Description);

	mFileRevision++;
	ClearModels();
	mDocumentBlocks.clear();
	mEmbeddedData.clear();
	mEmbeddedDataIndex.Edit().clear();
	mDecorationPictures.clear();
	mModels.emplace_back(std::move(NewModel));
	mActiveModel = GetMainModel();

	lcModel* Model = mModels.front().get();
	Model->CreatePieceData(this);

	if (DefersModelMeshRequests())
	{
		std::vector<lcModel*> UpdatedModels;
		Model->UpdatePieceData(UpdatedModels);
	}

	mModified = false;
	mFileOutdated = false;

	return true;
}

// Returns an error if a model has more parts than can be looked at one by one, with the ones in its submodels.
lcResult<void> Project::CheckPartCount(const lcModel* Model)
{
	const double PartCount = lcModelCheckSnapshot::CountParts(Model);

	if (PartCount <= lcModelCheck::MaxParts)
		return lcResult<void>();

	return lcUnexpected(tr("%1 has %2 parts with the ones in its submodels, there can't be more than %3 for this.").arg(Model->GetFileName(), QString::number(PartCount, 'f', 0), QString::number(lcModelCheck::MaxParts, 'f', 0)));
}

std::vector<lcModelPartsEntry> Project::GetModelParts()
{
	std::vector<lcModelPartsEntry> ModelParts;

	if (mModels.empty())
		return ModelParts;

	mModels[0]->WaitForAssets();

	mModels[0]->GetModelParts(lcMatrix44Identity(), gDefaultColor, ModelParts);

	ModelParts.erase(std::remove_if(ModelParts.begin(), ModelParts.end(), [](const lcModelPartsEntry& ModelPart)
	{
		return ModelPart.PieceData->GetAssetState() != lcAssetState::Loaded ||
			(ModelPart.PieceData->GetSynthInfo() && !ModelPart.Mesh) ||
			(!ModelPart.Mesh && !ModelPart.PieceData->GetMesh());
	}), ModelParts.end());

	return ModelParts;
}

std::vector<lcPieceDataRef> Project::GetRequiredPieceData() const
{
	std::vector<lcPieceDataRef> RequiredPieceData;

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		std::vector<lcPieceDataRef> ModelPieceData = Model->GetRequiredPieceData();
		RequiredPieceData.insert(RequiredPieceData.end(), ModelPieceData.begin(), ModelPieceData.end());
	}

	std::sort(RequiredPieceData.begin(), RequiredPieceData.end());
	RequiredPieceData.erase(std::unique(RequiredPieceData.begin(), RequiredPieceData.end()), RequiredPieceData.end());

	return RequiredPieceData;
}

std::vector<lcPiece*> Project::GetRequiredSynthPieces() const
{
	std::vector<lcPiece*> Required;
	std::unordered_set<lcPiece*> Seen;

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		const std::vector<lcPiece*> ModelRequired = Model->GetRequiredSynthPieces();

		for (lcPiece* Piece : ModelRequired)
			if (Seen.insert(Piece).second)
				Required.push_back(Piece);
	}

	return Required;
}

lcResult<void> Project::EnsureAssetsReady() const
{
	const lcModel* Model = GetMainModel();

	return Model ? Model->EnsureAssetsReady() : lcResult<void>();
}

lcResult<QByteArray> Project::SerializeModel(const lcModel* Root, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode, bool IncludeExternalModels) const
{
	struct ExportEntry
	{
		const lcModel* Model;
		QString Name;
		bool SelectedOnly;
	};

	std::vector<ExportEntry> Models;
	std::map<QString, const lcModel*> Names;
	std::vector<std::shared_ptr<const lcEmbeddedData>> Assets;
	lcEmbeddedDataLookup AssetLookup;

	std::function<lcResult<void>(const lcModel*, const QString&, bool)> Collect = [&](const lcModel* Model, const QString& Name, bool FilterSelection) -> lcResult<void>
	{
		const QString Key = NormalizeEmbeddedDataName(Name);
		const auto Existing = Names.find(Key);

		if (Existing != Names.end())
		{
			if (Existing->second != Model)
				return lcUnexpected(tr("Cannot export different submodels named '%1'.").arg(Name));

			return lcResult<void>();
		}

		Names.emplace(Key, Model);
		Models.push_back({ Model, Name, FilterSelection });

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			if ((FilterSelection && !Piece->IsSelected()) || (LastStep && Piece->GetStepShow() > LastStep))
				continue;

			if (SaveMode == lcModelSaveMode::CompletedModel && !Piece->IsVisibleInSubModel())
				continue;

			const lcPieceData* PieceData = Piece->mPieceData.Get();
			const lcModel* Child = nullptr;

			if (PieceData && PieceData->IsModel())
				Child = PieceData->GetModel();
			else if (IncludeExternalModels && PieceData && PieceData->IsProject())
				Child = PieceData->GetProject()->GetMainModel();

			if (Child)
			{
				const lcResult<void> Result = Collect(Child, Piece->GetID(), false);

				if (!Result)
					return Result;
			}
		}

		return lcResult<void>();
	};

	const lcResult<void> Collected = Collect(Root, Root->GetFileName(), SelectedOnly);

	if (!Collected)
		return lcUnexpected(Collected.error());

	// A complete model export can retain the original document layout too.
	bool WholeProject = SaveMode == lcModelSaveMode::Document && !SelectedOnly && !LastStep && Root == GetMainModel() && Models.size() == GetSavedModels().size();

	for (const ExportEntry& Entry : Models)
		WholeProject &= Entry.Model->GetProject() == this && NormalizeEmbeddedDataName(Entry.Name) == NormalizeEmbeddedDataName(Entry.Model->GetFileName());

	if (WholeProject)
	{
		QByteArray Bytes;
		QTextStream Stream(&Bytes, QIODevice::WriteOnly);

		if (!Save(Stream))
			return lcUnexpected(tr("Could not serialize all model data."));

		Stream.flush();
		return Bytes;
	}

	std::vector<const Project*> Owners;
	std::map<const Project*, std::set<QString>> RequiredNames;

	for (const ExportEntry& Entry : Models)
	{
		const Project* Owner = Entry.Model->GetProject();

		if (!Owner)
			continue;

		if (RequiredNames.find(Owner) == RequiredNames.end())
			Owners.push_back(Owner);

		std::set<QString>& Required = RequiredNames[Owner];
		const std::vector<std::string> References = lcMeshLoader::GetTextureReferences(SerializeModelText(Entry.Model, Entry.SelectedOnly, LastStep, SaveMode));

		for (const std::string& Name : References)
		{
			const QString Bare = QString::fromLatin1(Name.c_str()) + QLatin1String(".png");
			const QString Candidates[] = { QLatin1String("textures/") + Bare, Bare };

			for (const QString& Candidate : Candidates)
			{
				const std::shared_ptr<const lcEmbeddedData> Data = Owner->FindEmbeddedData(Candidate);

				if (!Data)
					continue;

				const QString Key = NormalizeEmbeddedDataName(Data->FileName);
				const auto Existing = AssetLookup.find(Key);

				if (Existing != AssetLookup.end() && !SameEmbeddedData(*Existing->second, *Data))
					return lcUnexpected(tr("Cannot export different embedded data named '%1'.").arg(Data->FileName));

				AssetLookup.emplace(Key, Data);
				Required.insert(Key);
			}
		}
	}

	for (const Project* Owner : Owners)
		for (const std::shared_ptr<const lcEmbeddedData>& Data : Owner->mEmbeddedData)
			if (RequiredNames[Owner].find(NormalizeEmbeddedDataName(Data->FileName)) != RequiredNames[Owner].end())
				Assets.push_back(Data);

	const bool MPD = Models.size() > 1 || !Assets.empty();
	QByteArray Output;
	const auto Append = [&Output](const QByteArray& Bytes)
	{
		if (!Output.isEmpty() && !Output.endsWith('\n') && !Output.endsWith('\r'))
			Output += "\r\n";

		Output += Bytes;
	};

	for (const ExportEntry& Entry : Models)
	{
		const DocumentBlock* Original = nullptr;
		const Project* Owner = Entry.Model->GetProject();

		if (Owner)
			for (const DocumentBlock& Block : Owner->mDocumentBlocks)
				if (Block.Model == Entry.Model)
				{
					Original = &Block;
					break;
				}

		Append(SerializeStoredModel(Entry.Model, Entry.Name, Original, MPD, Entry.SelectedOnly, LastStep, SaveMode));
	}

	for (const std::shared_ptr<const lcEmbeddedData>& Data : Assets)
		Append(Data->RawBlock);

	return Output;
}

lcResult<lcModel*> Project::ImportClipboard(const lcClipboardData& Clipboard, const lcModel& Destination)
{
	Project Source(mIsPreview);
	Source.ClearModels();
	lcGetPiecesLibrary()->ReleaseProjectPieceData(&Source);
	Source.SetDeferModelMeshRequests(true);
	Source.mFileName = mFileName;
	const bool SameProject = Clipboard.ProjectId == mClipboardIdentity;
	const lcResult<void> Loaded = Source.LoadLDrawDocument(Clipboard.Data, this, SameProject);

	if (!Loaded)
		return lcUnexpected(Loaded.error());

	if (Source.mModels.empty())
		return lcUnexpected(tr("Clipboard contains no model."));

	lcModel* Root = Source.GetMainModel();

	// Check the resolved references while all imported dependencies are still temporary.
	for (const std::unique_ptr<lcPiece>& Piece : Root->GetPieces())
		if (Piece->mPieceData && Piece->mPieceData->IncludesModel(&Destination))
			return lcUnexpected(lcModel::tr("Pasting these pieces would create a circular model reference."));

	for (const std::unique_ptr<lcModel>& Model : Source.mModels)
		Model->QueueMeshBuild();

	if (Root->GetPieces().empty())
		return static_cast<lcModel*>(nullptr);

	if (SameProject)
	{
		std::set<const lcModel*> Reachable;
		std::function<void(const lcModel*)> Collect = [&](const lcModel* Model)
		{
			if (!Reachable.insert(Model).second)
				return;

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
				if (Piece->mPieceData->IsModel() && Piece->mPieceData->GetModel()->GetProject() == &Source)
					Collect(Piece->mPieceData->GetModel());
		};
		Collect(Root);

		Source.mModels.erase(std::remove_if(Source.mModels.begin(), Source.mModels.end(), [&Reachable](const std::unique_ptr<lcModel>& Model)
		{
			return Reachable.find(Model.get()) == Reachable.end();
		}), Source.mModels.end());

		// Live reused models already own their current assets. Keep snapshots only
		// for definitions that were missing and therefore still need importing.
		std::set<QString> Required;

		for (const std::unique_ptr<lcModel>& Model : Source.mModels)
		{
			if (Model.get() == Root)
				continue;

			for (const std::string& Name : lcMeshLoader::GetTextureReferences(SerializeModelText(Model.get(), false, 0, lcModelSaveMode::Document)))
			{
				const QString Bare = QString::fromLatin1(Name.c_str()) + QLatin1String(".png");
				Required.insert(NormalizeEmbeddedDataName(Bare));
				Required.insert(NormalizeEmbeddedDataName(QLatin1String("textures/") + Bare));
			}
		}

		Source.mEmbeddedData.erase(std::remove_if(Source.mEmbeddedData.begin(), Source.mEmbeddedData.end(), [&Required](const std::shared_ptr<const lcEmbeddedData>& Data)
		{
			return Required.find(NormalizeEmbeddedDataName(Data->FileName)) == Required.end();
		}), Source.mEmbeddedData.end());

		lcEmbeddedDataLookup& Entries = Source.mEmbeddedDataIndex.Edit();

		for (auto Entry = Entries.begin(); Entry != Entries.end();)
			if (Required.find(Entry->first) == Required.end())
				Entry = Entries.erase(Entry);
			else
				++Entry;
	}

	// Clipboard formatting is generated; only retain the actual assets and submodels.
	Source.mDocumentBlocks.clear();
	const lcResult<void> Result = MergeInternal({ &Source }, Root);

	if (!Result)
		return lcUnexpected(Result.error());

	const auto Entry = std::find_if(mModels.begin(), mModels.end(), [Root](const std::unique_ptr<lcModel>& Model) { return Model.get() == Root; });
	std::unique_ptr<lcModel> Wrapper = std::move(*Entry);
	mModels.erase(Entry);
	NotifyModelsChanged();

	return Wrapper.release();
}

lcResult<void> Project::ExportMainModel(const QString& FileName, const lcCamera* RenderCamera)
{
	lcModel* Model = GetMainModel();

	if (!Model)
		return lcUnexpected(tr("Nothing to export."));

	Model->WaitForAssets();

	lcResult<QByteArray> Result = SerializeModel(Model, false, 0, lcModelSaveMode::CompletedModel, true);

	if (!Result)
		return lcUnexpected(Result.error());

	QByteArray Bytes = std::move(Result.value());

	if (RenderCamera)
	{
		QByteArray CameraLines;
		QTextStream Stream(&CameraLines, QIODevice::WriteOnly);
		RenderCamera->SaveLDraw(Stream);
		Stream.flush();

		// Keep the MPD's FILE header or the single-model description on the first line.
		const qsizetype FirstLineEnd = Bytes.indexOf('\n');
		Bytes.insert(FirstLineEnd + 1, CameraLines);
	}

	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly) || File.write(Bytes) != Bytes.size() || !File.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

	return lcResult<void>();
}

QImage Project::GetMainModelImage(int Width, int Height)
{
	const lcModel* Model = GetMainModel();

	if (!Model)
		return QImage();

	return Model->GetStepImage(Width, Height, Model->GetLastStep());
}

lcResult<void> Project::ExportModel(const QString& FileName, lcModel* Model) const
{
	const lcResult<QByteArray> Bytes = SerializeModel(Model, false, 0, lcModelSaveMode::Document, true);

	if (!Bytes)
		return lcUnexpected(Bytes.error());

	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly) || File.write(Bytes.value()) != Bytes.value().size() || !File.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

	return lcResult<void>();
}

QString Project::MakeExportNameFragment(const QString& Name)
{
	QString Identifier;
	bool AddSeparator = false;

	for (QChar Character : Name)
	{
		const ushort Value = Character.unicode();
		const bool IsAsciiLetter = (Value >= 'A' && Value <= 'Z') || (Value >= 'a' && Value <= 'z');
		const bool IsAsciiDigit = Value >= '0' && Value <= '9';

		if (IsAsciiLetter || IsAsciiDigit)
		{
			if (AddSeparator && !Identifier.isEmpty() && !Identifier.endsWith(QLatin1Char('_')))
				Identifier.append(QLatin1Char('_'));

			Identifier.append(Character);
			AddSeparator = false;
		}
		else
			AddSeparator = true;
	}

	if (Identifier.isEmpty())
		Identifier = QLatin1String("Unnamed");

	if (Identifier.size() > 80)
	{
		const QByteArray Hash = QCryptographicHash::hash(Name.toUtf8(), QCryptographicHash::Sha256).toHex();
		Identifier = Identifier.left(67) + QLatin1Char('_') + QString::fromLatin1(Hash.left(12));
	}

	return Identifier;
}

QString Project::MakeUniqueExportIdentifier(const QString& BaseName, std::set<QString>& UsedNames, const QString& ReservedSuffix)
{
	QString Identifier = BaseName;
	int Suffix = 2;

	while (UsedNames.find(Identifier) != UsedNames.end() ||
		(!ReservedSuffix.isEmpty() && UsedNames.find(Identifier + ReservedSuffix) != UsedNames.end()))
		Identifier = BaseName + QLatin1Char('_') + QString::number(Suffix++);

	UsedNames.insert(Identifier);

	if (!ReservedSuffix.isEmpty())
		UsedNames.insert(Identifier + ReservedSuffix);

	return Identifier;
}

QString Project::GetExportFileName(const QString& FileName, const QString& DefaultExtension, const QString& DialogTitle, const QString& DialogFilter) const
{
	if (!FileName.isEmpty())
		return FileName;

	QString SaveFileName;

	if (!mFileName.isEmpty())
		SaveFileName = mFileName;
	else
		SaveFileName = GetTitle();

	QString Extension = QFileInfo(SaveFileName).suffix().toLower();

	if (Extension.isEmpty())
		SaveFileName += "." + DefaultExtension;
	else if (Extension != DefaultExtension && SaveFileName.length() > 4)
	{
		SaveFileName = SaveFileName.left(SaveFileName.length() - Extension.length() - 1);
		SaveFileName += "." + DefaultExtension;
	}

	return lcGetSaveFileName(gMainWindow, DialogTitle, SaveFileName, DialogFilter, DefaultExtension);
}

lcResult<void> Project::Export3DStudio(const QString& FileName)
{
	const lcResult<void> PartCount = CheckPartCount(GetMainModel());

	if (!PartCount)
		return PartCount;

	const std::vector<lcModelPartsEntry> ModelParts = GetModelParts();

	QString SaveFileName = GetExportFileName(FileName, "3ds", tr("Export 3D Studio"), tr("3DS Files (*.3ds);;All Files (*.*)"));

	if (SaveFileName.isEmpty())
		return lcUnexpected(QString());

	lcDiskFile File(SaveFileName);

	if (!File.Open(QIODevice::WriteOnly))
		return lcUnexpected(tr("Could not open file '%1' for writing.").arg(SaveFileName));

	long M3DStart = File.GetPosition();
	File.WriteU16(0x4D4D); // CHK_M3DMAGIC
	File.WriteU32(0);

	File.WriteU16(0x0002); // CHK_M3D_VERSION
	File.WriteU32(10);
	File.WriteU32(3);

	long MDataStart = File.GetPosition();
	File.WriteU16(0x3D3D); // CHK_MDATA
	File.WriteU32(0);

	File.WriteU16(0x3D3E); // CHK_MESH_VERSION
	File.WriteU32(10);
	File.WriteU32(3);

	const int MaterialNameLength = 11;
	char MaterialName[32];

	for (size_t ColorIdx = 0; ColorIdx < gColorList.size(); ColorIdx++)
	{
		lcColor* Color = &gColorList[ColorIdx];

		snprintf(MaterialName, sizeof(MaterialName), "Material%03d", (int)ColorIdx);

		long MaterialStart = File.GetPosition();
		File.WriteU16(0xAFFF); // CHK_MAT_ENTRY
		File.WriteU32(0);

		File.WriteU16(0xA000); // CHK_MAT_NAME
		File.WriteU32(6 + MaterialNameLength + 1);
		File.WriteBuffer(MaterialName, MaterialNameLength + 1);

		File.WriteU16(0xA010); // CHK_MAT_AMBIENT
		File.WriteU32(24);

		File.WriteU16(0x0011); // CHK_COLOR_24
		File.WriteU32(9);

		File.WriteU8(floor(255.0 * Color->Value[0] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[1] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[2] + 0.5));

		File.WriteU16(0x0012); // CHK_LIN_COLOR_24
		File.WriteU32(9);

		File.WriteU8(floor(255.0 * Color->Value[0] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[1] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[2] + 0.5));

		File.WriteU16(0xA020); // CHK_MAT_AMBIENT
		File.WriteU32(24);

		File.WriteU16(0x0011); // CHK_COLOR_24
		File.WriteU32(9);

		File.WriteU8(floor(255.0 * Color->Value[0] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[1] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[2] + 0.5));

		File.WriteU16(0x0012); // CHK_LIN_COLOR_24
		File.WriteU32(9);

		File.WriteU8(floor(255.0 * Color->Value[0] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[1] + 0.5));
		File.WriteU8(floor(255.0 * Color->Value[2] + 0.5));

		File.WriteU16(0xA030); // CHK_MAT_SPECULAR
		File.WriteU32(24);

		File.WriteU16(0x0011); // CHK_COLOR_24
		File.WriteU32(9);

		File.WriteU8(floor(255.0 * 0.9f + 0.5));
		File.WriteU8(floor(255.0 * 0.9f + 0.5));
		File.WriteU8(floor(255.0 * 0.9f + 0.5));

		File.WriteU16(0x0012); // CHK_LIN_COLOR_24
		File.WriteU32(9);

		File.WriteU8(floor(255.0 * 0.9f + 0.5));
		File.WriteU8(floor(255.0 * 0.9f + 0.5));
		File.WriteU8(floor(255.0 * 0.9f + 0.5));

		File.WriteU16(0xA040); // CHK_MAT_SHININESS
		File.WriteU32(14);

		File.WriteU16(0x0030); // CHK_INT_PERCENTAGE
		File.WriteU32(8);

		File.WriteS16((quint8)floor(100.0 * 0.25 + 0.5));

		File.WriteU16(0xA041); // CHK_MAT_SHIN2PCT
		File.WriteU32(14);

		File.WriteU16(0x0030); // CHK_INT_PERCENTAGE
		File.WriteU32(8);

		File.WriteS16((quint8)floor(100.0 * 0.05 + 0.5));

		File.WriteU16(0xA050); // CHK_MAT_TRANSPARENCY
		File.WriteU32(14);

		File.WriteU16(0x0030); // CHK_INT_PERCENTAGE
		File.WriteU32(8);

		File.WriteS16((quint8)floor(100.0 * (1.0f - Color->Value[3]) + 0.5));

		File.WriteU16(0xA052); // CHK_MAT_XPFALL
		File.WriteU32(14);

		File.WriteU16(0x0030); // CHK_INT_PERCENTAGE
		File.WriteU32(8);

		File.WriteS16((quint8)floor(100.0 * 0.0 + 0.5));

		File.WriteU16(0xA053); // CHK_MAT_REFBLUR
		File.WriteU32(14);

		File.WriteU16(0x0030); // CHK_INT_PERCENTAGE
		File.WriteU32(8);

		File.WriteS16((quint8)floor(100.0 * 0.2 + 0.5));

		File.WriteU16(0xA100); // CHK_MAT_SHADING
		File.WriteU32(8);

		File.WriteS16(3);

		File.WriteU16(0xA084); // CHK_MAT_SELF_ILPCT
		File.WriteU32(14);

		File.WriteU16(0x0030); // CHK_INT_PERCENTAGE
		File.WriteU32(8);

		File.WriteS16((quint8)floor(100.0 * 0.0 + 0.5));

		File.WriteU16(0xA081); // CHK_MAT_TWO_SIDE
		File.WriteU32(6);

		File.WriteU16(0xA087); // CHK_MAT_WIRE_SIZE
		File.WriteU32(10);

		File.WriteFloat(1.0f);

		long MaterialEnd = File.GetPosition();
		File.Seek(MaterialStart + 2, SEEK_SET);
		File.WriteU32(MaterialEnd - MaterialStart);
		File.Seek(MaterialEnd, SEEK_SET);
	}

	const lcModelProperties& Properties = mModels[0]->GetProperties();

	File.WriteU16(0x0100); // CHK_MASTER_SCALE
	File.WriteU32(10);

	File.WriteFloat(1.0f);

	File.WriteU16(0x1400); // CHK_LO_SHADOW_BIAS
	File.WriteU32(10);

	File.WriteFloat(1.0f);

	File.WriteU16(0x1420); // CHK_SHADOW_MAP_SIZE
	File.WriteU32(8);

	File.WriteS16(512);

	File.WriteU16(0x1450); // CHK_SHADOW_FILTER
	File.WriteU32(10);

	File.WriteFloat(3.0f);

	File.WriteU16(0x1460); // CHK_RAY_BIAS
	File.WriteU32(10);

	File.WriteFloat(1.0f);

	File.WriteU16(0x1500); // CHK_O_CONSTS
	File.WriteU32(18);

	File.WriteFloat(0.0f);
	File.WriteFloat(0.0f);
	File.WriteFloat(0.0f);

	File.WriteU16(0x2100); // CHK_AMBIENT_LIGHT
	File.WriteU32(42);

	File.WriteU16(0x0010); // CHK_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(Properties.mAmbientColor.GetFloats(), 3);

	File.WriteU16(0x0013); // CHK_LIN_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(Properties.mAmbientColor.GetFloats(), 3);

	File.WriteU16(0x1200); // CHK_SOLID_BGND
	File.WriteU32(42);

	File.WriteU16(0x0010); // CHK_COLOR_F
	File.WriteU32(18);

	const lcPreferences& Preferences = lcGetPreferences();
	lcVector3 BackgroundSolidColor = lcVector3FromColor(Preferences.mBackgroundSolidColor);

	File.WriteFloats(BackgroundSolidColor.GetFloats(), 3);

	File.WriteU16(0x0013); // CHK_LIN_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(BackgroundSolidColor.GetFloats(), 3);

	File.WriteU16(0x1300); // CHK_V_GRADIENT
	File.WriteU32(118);

	File.WriteFloat(1.0f);

	File.WriteU16(0x0010); // CHK_COLOR_F
	File.WriteU32(18);

	const lcVector3 BackgroundGradientColor1 = lcVector3FromColor(Preferences.mBackgroundGradientColorTop);
	const lcVector3 BackgroundGradientColor2 = lcVector3FromColor(Preferences.mBackgroundGradientColorBottom);

	File.WriteFloats(BackgroundGradientColor1.GetFloats(), 3);

	File.WriteU16(0x0013); // CHK_LIN_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(BackgroundGradientColor1.GetFloats(), 3);

	File.WriteU16(0x0010); // CHK_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(((BackgroundGradientColor1 + BackgroundGradientColor2) / 2.0f).GetFloats(), 3);

	File.WriteU16(0x0013); // CHK_LIN_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(((BackgroundGradientColor1 + BackgroundGradientColor2) / 2.0f).GetFloats(), 3);

	File.WriteU16(0x0010); // CHK_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(BackgroundGradientColor2.GetFloats(), 3);

	File.WriteU16(0x0013); // CHK_LIN_COLOR_F
	File.WriteU32(18);

	File.WriteFloats(BackgroundGradientColor2.GetFloats(), 3);

	if (Preferences.mBackgroundGradient)
	{
		File.WriteU16(0x1301); // LIB3DS_USE_V_GRADIENT
		File.WriteU32(6);
	}
	else
	{
		File.WriteU16(0x1201); // LIB3DS_USE_SOLID_BGND
		File.WriteU32(6);
	}

	int NumPieces = 0;
	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;
		const int NumVertices = Mesh ? Mesh->mNumVertices + Mesh->mNumTexturedVertices : 0;

		if (!Mesh || Mesh->mIndexType == GL_UNSIGNED_INT || NumVertices > std::numeric_limits<quint16>::max())
			continue;

		long NamedObjectStart = File.GetPosition();
		File.WriteU16(0x4000); // CHK_NAMED_OBJECT
		File.WriteU32(0);

		char Name[32];
		snprintf(Name, sizeof(Name), "Piece%.3d", NumPieces);
		NumPieces++;
		File.WriteBuffer(Name, strlen(Name) + 1);

		long TriObjectStart = File.GetPosition();
		File.WriteU16(0x4100); // CHK_N_TRI_OBJECT
		File.WriteU32(0);

		File.WriteU16(0x4110); // CHK_POINT_ARRAY
		File.WriteU32(8 + 12 * NumVertices);

		File.WriteU16(NumVertices);

		const lcVertex* Verts = Mesh->GetVertexData();
		const lcVertexTextured* TexturedVerts = Mesh->GetTexturedVertexData();
		const lcMatrix44& ModelWorld = ModelPart.WorldMatrix;

		for (int VertexIdx = 0; VertexIdx < Mesh->mNumVertices; VertexIdx++)
		{
			lcVector3 Pos = lcMul31(Verts[VertexIdx].Position, ModelWorld);
			File.WriteFloat(Pos[0]);
			File.WriteFloat(Pos[1]);
			File.WriteFloat(Pos[2]);
		}

		for (int VertexIdx = 0; VertexIdx < Mesh->mNumTexturedVertices; VertexIdx++)
		{
			lcVector3 Pos = lcMul31(TexturedVerts[VertexIdx].Position, ModelWorld);
			File.WriteFloat(Pos[0]);
			File.WriteFloat(Pos[1]);
			File.WriteFloat(Pos[2]);
		}

		File.WriteU16(0x4160); // CHK_MESH_MATRIX
		File.WriteU32(54);

		lcMatrix44 Matrix = lcMatrix44Identity();
		File.WriteFloats(Matrix[0].GetFloats(), 3);
		File.WriteFloats(Matrix[1].GetFloats(), 3);
		File.WriteFloats(Matrix[2].GetFloats(), 3);
		File.WriteFloats(Matrix[3].GetFloats(), 3);

		File.WriteU16(0x4165); // CHK_MESH_COLOR
		File.WriteU32(7);

		File.WriteU8(0);

		long FaceArrayStart = File.GetPosition();
		File.WriteU16(0x4120); // CHK_FACE_ARRAY
		File.WriteU32(0);

		int NumTriangles = 0;

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LC_MESH_LOD_HIGH].NumSections; SectionIdx++)
		{
			lcMeshSection* Section = &Mesh->mLods[LC_MESH_LOD_HIGH].Sections[SectionIdx];

			if (Section->PrimitiveType != LC_MESH_TRIANGLES && Section->PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
				continue;

			NumTriangles += Section->DrawCount / 3;
		}

		File.WriteU16(NumTriangles);

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LC_MESH_LOD_HIGH].NumSections; SectionIdx++)
		{
			lcMeshSection* Section = &Mesh->mLods[LC_MESH_LOD_HIGH].Sections[SectionIdx];

			if (Section->PrimitiveType != LC_MESH_TRIANGLES && Section->PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
				continue;

			quint16* Indices = (quint16*)Mesh->mIndexData + Section->DrawOffset / sizeof(quint16);
			const quint16 VertexOffset = Section->PrimitiveType == LC_MESH_TEXTURED_TRIANGLES ? Mesh->mNumVertices : 0;

			for (int IndexIdx = 0; IndexIdx < Section->DrawCount; IndexIdx += 3)
			{
				File.WriteU16(Indices[IndexIdx + 0] + VertexOffset);
				File.WriteU16(Indices[IndexIdx + 1] + VertexOffset);
				File.WriteU16(Indices[IndexIdx + 2] + VertexOffset);
				File.WriteU16(7);
			}
		}

		NumTriangles = 0;

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LC_MESH_LOD_HIGH].NumSections; SectionIdx++)
		{
			lcMeshSection* Section = &Mesh->mLods[LC_MESH_LOD_HIGH].Sections[SectionIdx];

			if (Section->PrimitiveType != LC_MESH_TRIANGLES && Section->PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
				continue;

			int MaterialIndex = Section->ColorIndex == gDefaultColor ? ModelPart.ColorIndex : Section->ColorIndex;

			File.WriteU16(0x4130); // CHK_MSH_MAT_GROUP
			File.WriteU32(6 + MaterialNameLength + 1 + 2 + 2 * Section->DrawCount / 3);

			snprintf(MaterialName, sizeof(MaterialName), "Material%03d", MaterialIndex);
			File.WriteBuffer(MaterialName, MaterialNameLength + 1);

			File.WriteU16(Section->DrawCount / 3);

			for (int IndexIdx = 0; IndexIdx < Section->DrawCount; IndexIdx += 3)
				File.WriteU16(NumTriangles++);
		}

		long FaceArrayEnd = File.GetPosition();
		File.Seek(FaceArrayStart + 2, SEEK_SET);
		File.WriteU32(FaceArrayEnd - FaceArrayStart);
		File.Seek(FaceArrayEnd, SEEK_SET);

		long TriObjectEnd = File.GetPosition();
		File.Seek(TriObjectStart + 2, SEEK_SET);
		File.WriteU32(TriObjectEnd - TriObjectStart);
		File.Seek(TriObjectEnd, SEEK_SET);

		long NamedObjectEnd = File.GetPosition();
		File.Seek(NamedObjectStart + 2, SEEK_SET);
		File.WriteU32(NamedObjectEnd - NamedObjectStart);
		File.Seek(NamedObjectEnd, SEEK_SET);
	}

	long MDataEnd = File.GetPosition();
	File.Seek(MDataStart + 2, SEEK_SET);
	File.WriteU32(MDataEnd - MDataStart);
	File.Seek(MDataEnd, SEEK_SET);

	long KFDataStart = File.GetPosition();
	File.WriteU16(0xB000); // CHK_KFDATA
	File.WriteU32(0);

	File.WriteU16(0xB00A); // LIB3DS_KFHDR
	File.WriteU32(6 + 2 + 1 + 4);

	File.WriteS16(5);
	File.WriteU8(0);
	File.WriteS32(100);

	long KFDataEnd = File.GetPosition();
	File.Seek(KFDataStart + 2, SEEK_SET);
	File.WriteU32(KFDataEnd - KFDataStart);
	File.Seek(KFDataEnd, SEEK_SET);

	long M3DEnd = File.GetPosition();
	File.Seek(M3DStart + 2, SEEK_SET);
	File.WriteU32(M3DEnd - M3DStart);
	File.Seek(M3DEnd, SEEK_SET);

	return lcResult<void>();
}

lcResult<void> Project::ExportBrickLink(const QString& FileName)
{
	const std::vector<lcBrickLinkItem> Items = !mModels.empty() ? lcCheckBrickLink(mModels[0].get()).Items : std::vector<lcBrickLinkItem>();

	if (Items.empty())
		return lcUnexpected(tr("Nothing to export."));

	QString SaveFileName = GetExportFileName(FileName, "xml", tr("Export BrickLink"), tr("XML Files (*.xml);;All Files (*.*)"));

	if (SaveFileName.isEmpty())
		return lcUnexpected(QString());

	return lcSaveBrickLinkXml(SaveFileName, Items);
}

lcResult<void> Project::ExportCOLLADA(const QString& FileName)
{
	const lcResult<void> PartCount = CheckPartCount(GetMainModel());

	if (!PartCount)
		return PartCount;

	const std::vector<lcModelPartsEntry> ModelParts = GetModelParts();

	QString SaveFileName = GetExportFileName(FileName, "dae", tr("Export COLLADA"), tr("COLLADA Files (*.dae);;All Files (*.*)"));

	if (SaveFileName.isEmpty())
		return lcUnexpected(QString());

	QSaveFile File(SaveFileName);

	if (!File.open(QIODevice::WriteOnly))
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, File.errorString()));

	QTextStream Stream(&File);

	Stream << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n";
	Stream << "<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\r\n";

	Stream << "<asset>\r\n";
	Stream << "\t<created>" << QDateTime::currentDateTime().toString(Qt::ISODate) << "</created>\r\n";
	Stream << "\t<modified>" << QDateTime::currentDateTime().toString(Qt::ISODate) << "</modified>\r\n";
	Stream << "<unit name=\"LeoCAD\" meter=\"0.0004\" />\r\n";
	Stream << "\t<up_axis>Z_UP</up_axis>\r\n";
	Stream << "</asset>\r\n";

	std::vector<QString> ColorIDs(gColorList.size());
	std::set<QString> UsedColorIDs;

	for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
	{
		const QString BaseName = QLatin1String("Color_") + MakeExportNameFragment(QString::fromLatin1(gColorList[ColorIndex].SafeName));
		QString Identifier = BaseName;

		if (UsedColorIDs.find(Identifier) != UsedColorIDs.end())
			Identifier += QLatin1Char('_') + QString::number(ColorIndex);

		ColorIDs[ColorIndex] = MakeUniqueExportIdentifier(Identifier, UsedColorIDs, QString());
	}

	Stream << "<library_effects>\r\n";

	for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
	{
		const lcColor& Color = gColorList[ColorIndex];
		const QString& ColorName = ColorIDs[ColorIndex];

		Stream << QString("\t<effect id=\"%1-phong\">\r\n").arg(ColorName);
		Stream << "\t\t<profile_COMMON>\r\n";
		Stream << "\t\t\t<technique sid=\"phong1\">\r\n";
		Stream << "\t\t\t\t<phong>\r\n";
		Stream << "\t\t\t\t\t<emission>\r\n";
		Stream << "\t\t\t\t\t\t<color>0.0 0.0 0.0 0.0</color>\r\n";
		Stream << "\t\t\t\t\t</emission>\r\n";
		Stream << "\t\t\t\t\t<ambient>\r\n";
		Stream << QString("\t\t\t\t\t\t<color>%1 %2 %3 1.0</color>\r\n").arg(QString::number(Color.Value[0]), QString::number(Color.Value[1]), QString::number(Color.Value[2]));
		Stream << "\t\t\t\t\t</ambient>\r\n";
		Stream << "\t\t\t\t\t<diffuse>\r\n";
		Stream << QString("\t\t\t\t\t\t<color>%1 %2 %3 1.0</color>\r\n").arg(QString::number(Color.Value[0]), QString::number(Color.Value[1]), QString::number(Color.Value[2]));
		Stream << "\t\t\t\t\t</diffuse>\r\n";
		Stream << "\t\t\t\t\t<specular>\r\n";
		Stream << "\t\t\t\t\t\t<color>0.9 0.9 0.9 1.0</color>\r\n";
		Stream << "\t\t\t\t\t</specular>\r\n";
		Stream << "\t\t\t\t\t<shininess>\r\n";
		Stream << "\t\t\t\t\t\t<float>20.0</float>\r\n";
		Stream << "\t\t\t\t\t</shininess>\r\n";
		Stream << "\t\t\t\t\t<transparent>\r\n";
		Stream << QString("\t\t\t\t\t\t<color>%1 %2 %3 %4</color>\r\n").arg(QString::number(Color.Value[0]), QString::number(Color.Value[1]), QString::number(Color.Value[2]), QString::number(Color.Value[3]));
		Stream << "\t\t\t\t\t</transparent>\r\n";
		Stream << "\t\t\t\t\t<transparency>\r\n";
		Stream << "\t\t\t\t\t\t<float>1.0</float>\r\n";
		Stream << "\t\t\t\t\t</transparency>\r\n";
		Stream << "\t\t\t\t</phong>\r\n";
		Stream << "\t\t\t</technique>\r\n";
		Stream << "\t\t</profile_COMMON>\r\n";
		Stream << "\t</effect>\r\n";
	}

	Stream << "</library_effects>\r\n";
	Stream << "<library_materials>\r\n";

	for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
	{
		const QString& ColorName = ColorIDs[ColorIndex];
		Stream << QString("\t<material id=\"%1-material\">\r\n").arg(ColorName);
		Stream << QString("\t\t<instance_effect url=\"#%1-phong\" />\r\n").arg(ColorName);
		Stream << "\t</material>\r\n";
	}

	Stream << "</library_materials>\r\n";
	Stream << "<library_geometries>\r\n";
	std::map<const lcMesh*, QString> MeshIDs;
	std::set<QString> UsedMeshIDs;

	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;

		if (!Mesh)
			continue;

		if (MeshIDs.find(Mesh) != MeshIDs.end())
			continue;

		const QString BaseName = QLatin1String("Part_") + MakeExportNameFragment(QString::fromUtf8(ModelPart.PieceData->mFileName));
		const QString ID = MakeUniqueExportIdentifier(BaseName, UsedMeshIDs, QString());
		MeshIDs.emplace(Mesh, ID);
		const int NumVertices = Mesh->mNumVertices + Mesh->mNumTexturedVertices;

		Stream << QString("\t<geometry id=\"%1\">\r\n").arg(ID);
		Stream << "\t\t<mesh>\r\n";

		Stream << QString("\t\t\t<source id=\"%1-pos\">\r\n").arg(ID);
		Stream << QString("\t\t\t\t<float_array id=\"%1-pos-array\" count=\"%2\">\r\n").arg(ID, QString::number(NumVertices * 3));

		const lcVertex* Verts = static_cast<const lcVertex*>(Mesh->mVertexData);

		for (int VertexIdx = 0; VertexIdx < Mesh->mNumVertices; VertexIdx++)
		{
			const lcVector3& Position = Verts[VertexIdx].Position;
			Stream << QString("\t\t\t\t\t%1 %2 %3\r\n").arg(QString::number(Position.x), QString::number(Position.y), QString::number(Position.z));
		}

		const lcVertexTextured* TexturedVerts = reinterpret_cast<const lcVertexTextured*>(Verts + Mesh->mNumVertices);

		for (int VertexIdx = 0; VertexIdx < Mesh->mNumTexturedVertices; VertexIdx++)
		{
			const lcVector3& Position = TexturedVerts[VertexIdx].Position;
			Stream << QString("\t\t\t\t\t%1 %2 %3\r\n").arg(QString::number(Position.x), QString::number(Position.y), QString::number(Position.z));
		}

		Stream << "\t\t\t\t</float_array>\r\n";
		Stream << "\t\t\t\t<technique_common>\r\n";
		Stream << QString("\t\t\t\t\t<accessor source=\"#%1-pos-array\" count=\"%2\" stride=\"3\">\r\n").arg(ID, QString::number(NumVertices));
		Stream << "\t\t\t\t\t\t<param name=\"X\" type=\"float\" />\r\n";
		Stream << "\t\t\t\t\t\t<param name=\"Y\" type=\"float\" />\r\n";
		Stream << "\t\t\t\t\t\t<param name=\"Z\" type=\"float\" />\r\n";
		Stream << "\t\t\t\t\t</accessor>\r\n";
		Stream << "\t\t\t\t</technique_common>\r\n";
		Stream << "\t\t\t</source>\r\n";

		Stream << QString("\t\t\t<source id=\"%1-normal\">\r\n").arg(ID);
		Stream << QString("\t\t\t\t<float_array id=\"%1-normal-array\" count=\"%2\">\r\n").arg(ID, QString::number(NumVertices * 3));

		for (int VertexIdx = 0; VertexIdx < Mesh->mNumVertices; VertexIdx++)
		{
			lcVector3 Normal = lcUnpackNormal(Verts[VertexIdx].Normal);
			Stream << QString("\t\t\t\t\t%1 %2 %3\r\n").arg(QString::number(Normal.x), QString::number(Normal.y), QString::number(Normal.z));
		}

		for (int VertexIdx = 0; VertexIdx < Mesh->mNumTexturedVertices; VertexIdx++)
		{
			lcVector3 Normal = lcUnpackNormal(TexturedVerts[VertexIdx].Normal);
			Stream << QString("\t\t\t\t\t%1 %2 %3\r\n").arg(QString::number(Normal.x), QString::number(Normal.y), QString::number(Normal.z));
		}

		Stream << "\t\t\t\t</float_array>\r\n";
		Stream << "\t\t\t\t<technique_common>\r\n";
		Stream << QString("\t\t\t\t\t<accessor source=\"#%1-normal-array\" count=\"%2\" stride=\"3\">\r\n").arg(ID, QString::number(NumVertices));
		Stream << "\t\t\t\t\t\t<param name=\"X\" type=\"float\" />\r\n";
		Stream << "\t\t\t\t\t\t<param name=\"Y\" type=\"float\" />\r\n";
		Stream << "\t\t\t\t\t\t<param name=\"Z\" type=\"float\" />\r\n";
		Stream << "\t\t\t\t\t</accessor>\r\n";
		Stream << "\t\t\t\t</technique_common>\r\n";
		Stream << "\t\t\t</source>\r\n";

		Stream << QString("\t\t\t<vertices id=\"%1-vertices\">\r\n").arg(ID);
		Stream << QString("\t\t\t\t<input semantic=\"POSITION\" source=\"#%1-pos\"/>\r\n").arg(ID);
		Stream << "\t\t\t</vertices>\r\n";

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LC_MESH_LOD_HIGH].NumSections; SectionIdx++)
		{
			lcMeshSection* Section = &Mesh->mLods[LC_MESH_LOD_HIGH].Sections[SectionIdx];
			int Offset = 0;

			if (Section->PrimitiveType == LC_MESH_TRIANGLES)
				Offset = 0;
			else if (Section->PrimitiveType == LC_MESH_TEXTURED_TRIANGLES)
				Offset = Mesh->mNumVertices;
			else
				continue;

			const QString& ColorName = ColorIDs[Section->ColorIndex];

			if (Mesh->mIndexType == GL_UNSIGNED_SHORT)
			{
				quint16* Indices = (quint16*)Mesh->mIndexData + Section->DrawOffset / sizeof(quint16);

				Stream << QString("\t\t\t<triangles count=\"%1\" material=\"%2\">\r\n").arg(QString::number(Section->DrawCount / 3), ColorName);
				Stream << QString("\t\t\t<input semantic=\"VERTEX\" source=\"#%1-vertices\" offset=\"0\" />\r\n").arg(ID);
				Stream << QString("\t\t\t<input semantic=\"NORMAL\" source=\"#%1-normal\" offset=\"0\" />\r\n").arg(ID);
				Stream << "\t\t\t<p>\r\n";

				for (int Idx = 0; Idx < Section->DrawCount; Idx += 3)
				{
					QString idx1 = QString::number(Indices[Idx + 0] + Offset);
					QString idx2 = QString::number(Indices[Idx + 1] + Offset);
					QString idx3 = QString::number(Indices[Idx + 2] + Offset);

					Stream << QString("\t\t\t\t %1 %2 %3\r\n").arg(idx1, idx2, idx3);
				}
			}
			else
			{
				quint32* Indices = (quint32*)Mesh->mIndexData + Section->DrawOffset / sizeof(quint32);

				Stream << QString("\t\t\t<triangles count=\"%1\" material=\"%2\">\r\n").arg(QString::number(Section->DrawCount / 3), ColorName);
				Stream << QString("\t\t\t<input semantic=\"VERTEX\" source=\"#%1-vertices\" offset=\"0\" />\r\n").arg(ID);
				Stream << QString("\t\t\t<input semantic=\"NORMAL\" source=\"#%1-normal\" offset=\"0\" />\r\n").arg(ID);
				Stream << "\t\t\t<p>\r\n";

				for (int Idx = 0; Idx < Section->DrawCount; Idx += 3)
				{
					QString idx1 = QString::number(Indices[Idx + 0] + Offset);
					QString idx2 = QString::number(Indices[Idx + 1] + Offset);
					QString idx3 = QString::number(Indices[Idx + 2] + Offset);

					Stream << QString("\t\t\t\t %1 %2 %3\r\n").arg(idx1, idx2, idx3);
				}
			}

			Stream << "\t\t\t\t</p>\r\n";
			Stream << "\t\t\t</triangles>\r\n";
		}

		Stream << "\t\t</mesh>\r\n";
		Stream << "\t</geometry>\r\n";
	}

	Stream << "</library_geometries>\r\n";
	Stream << "<library_visual_scenes>\r\n";
	Stream << "\t<visual_scene id=\"DefaultScene\">\r\n";

	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;

		if (!Mesh)
			continue;

		const QString& ID = MeshIDs.at(Mesh);

		Stream << "\t\t<node>\r\n";
		Stream << "\t\t\t<matrix>\r\n";

		const lcMatrix44& Matrix = ModelPart.WorldMatrix;
		Stream << QString("\t\t\t\t%1 %2 %3 %4\r\n").arg(QString::number(Matrix[0][0]), QString::number(Matrix[1][0]), QString::number(Matrix[2][0]), QString::number(Matrix[3][0]));
		Stream << QString("\t\t\t\t%1 %2 %3 %4\r\n").arg(QString::number(Matrix[0][1]), QString::number(Matrix[1][1]), QString::number(Matrix[2][1]), QString::number(Matrix[3][1]));
		Stream << QString("\t\t\t\t%1 %2 %3 %4\r\n").arg(QString::number(Matrix[0][2]), QString::number(Matrix[1][2]), QString::number(Matrix[2][2]), QString::number(Matrix[3][2]));
		Stream << QString("\t\t\t\t%1 %2 %3 %4\r\n").arg(QString::number(Matrix[0][3]), QString::number(Matrix[1][3]), QString::number(Matrix[2][3]), QString::number(Matrix[3][3]));

		Stream << "\t\t\t</matrix>\r\n";
		Stream << QString("\t\t\t<instance_geometry url=\"#%1\">\r\n").arg(ID);
		Stream << "\t\t\t\t<bind_material>\r\n";
		Stream << "\t\t\t\t\t<technique_common>\r\n";

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LC_MESH_LOD_HIGH].NumSections; SectionIdx++)
		{
			lcMeshSection* Section = &Mesh->mLods[LC_MESH_LOD_HIGH].Sections[SectionIdx];

			if (Section->PrimitiveType != LC_MESH_TRIANGLES && Section->PrimitiveType != LC_MESH_TEXTURED_TRIANGLES)
				continue;

			const QString& SourceColorName = ColorIDs[Section->ColorIndex];
			const QString* TargetColorName;
			if (Section->ColorIndex == gDefaultColor)
				TargetColorName = &ColorIDs[ModelPart.ColorIndex];
			else
				TargetColorName = &SourceColorName;

			Stream << QString("\t\t\t\t\t\t<instance_material symbol=\"%1\" target=\"#%2-material\"/>\r\n").arg(SourceColorName, *TargetColorName);
		}

		Stream << "\t\t\t\t\t</technique_common>\r\n";
		Stream << "\t\t\t\t</bind_material>\r\n";
		Stream << "\t\t\t</instance_geometry>\r\n";
		Stream << "\t\t</node>\r\n";
	}

	Stream << "\t</visual_scene>\r\n";
	Stream << "</library_visual_scenes>\r\n";
	Stream << "<scene>\r\n";
	Stream << "\t<instance_visual_scene url=\"#DefaultScene\"/>\r\n";
	Stream << "</scene>\r\n";

	Stream << "</COLLADA>\r\n";
	Stream.flush();

	if (Stream.status() != QTextStream::Ok)
	{
		if (File.error() != QFileDevice::NoError)
			return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, File.errorString()));

		return lcUnexpected(tr("Error writing text to file '%1'.").arg(SaveFileName));
	}

	if (!File.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, File.errorString()));

	return lcResult<void>();
}

// Spreadsheets run text that starts with these characters as a formula, and the names in a project can come from anyone. The apostrophe marks it as text.
static QString lcGetCsvText(QString Text)
{
	if (!Text.isEmpty() && QString::fromLatin1("=+-@\t\r").contains(Text[0]))
		Text.prepend(QLatin1Char('\''));

	return Text.replace(QLatin1Char('"'), QLatin1String("\"\""));
}

lcResult<void> Project::ExportCSV(const QString& FileName)
{
	const lcResult<void> PartCount = CheckPartCount(GetMainModel());

	if (!PartCount)
		return PartCount;

	lcPartsList PartsList;

	if (!mModels.empty())
		mModels[0]->GetPartsList(gDefaultColor, true, false, PartsList);

	if (PartsList.empty())
		return lcUnexpected(tr("Nothing to export."));

	QString SaveFileName = GetExportFileName(FileName, "csv", tr("Export CSV"), tr("CSV Files (*.csv);;All Files (*.*)"));

	if (SaveFileName.isEmpty())
		return lcUnexpected(QString());

	QSaveFile CSVFile(SaveFileName);
	if (!CSVFile.open(QIODevice::WriteOnly))
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, CSVFile.errorString()));

	CSVFile.write("Part Name,Color,Quantity,Part ID,Color Code\n");

	for (const auto& PartIt : PartsList)
	{
		const lcPieceData* PieceData = PartIt.first;

		for (const auto& ColorIt : PartIt.second)
		{
			// Names of parts in the library never need quotes, and were always written without them.
			const QString PartName = QString::fromLatin1(PieceData->mFileName);
			QString PartId = lcGetCsvText(PartName);

			if (PartId != PartName || PartName.contains(QRegularExpression(QLatin1String("[,;\\s]"))))
				PartId = QLatin1Char('"') + PartId + QLatin1Char('"');

			CSVFile.write(QString::fromLatin1("\"%1\",\"%2\",%3,%4,%5\n").arg(lcGetCsvText(PieceData->GetPartsListDescription()), lcGetCsvText(QString::fromLatin1(gColorList[ColorIt.first].Name)), QString::number(ColorIt.second), PartId, QString::number(gColorList[ColorIt.first].Code)).toUtf8());
		}
	}

	if (!CSVFile.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, CSVFile.errorString()));

	return lcResult<void>();
}

lcResult<void> Project::ExportHTML(const lcHTMLExportOptions& Options)
{
	std::set<lcModel*> IncludedModels = { mActiveModel };

	if (Options.SubModels && !Options.CurrentOnly)
		mActiveModel->GetSubModels(IncludedModels);

	// The set is in the order of the addresses, which is another one each time.
	std::vector<lcModel*> Models;

	for (const std::unique_ptr<lcModel>& Model : mModels)
		if ((!Options.CurrentOnly && !Options.SubModels) || IncludedModels.find(Model.get()) != IncludedModels.end())
			Models.push_back(Model.get());

	for (const lcModel* Model : Models)
		Model->WaitForAssets();

	QDir Dir(Options.PathName);
	Dir.mkpath(QLatin1String("."));

	const QString ProjectTitle = GetTitle();
	auto MakeSafeFileName = [](const QString& Name)
	{
		const QByteArray Utf8Name = Name.toUtf8();
		QString SafeName;
		SafeName.reserve(Utf8Name.size() * 3);

		for (char Byte : Utf8Name)
		{
			const unsigned char Value = static_cast<unsigned char>(Byte);

			if ((Value >= 'A' && Value <= 'Z') || (Value >= 'a' && Value <= 'z') || (Value >= '0' && Value <= '9') || Value == '-')
				SafeName.append(QLatin1Char(Value));
			else
				SafeName.append(QString("_%1").arg(Value, 2, 16, QLatin1Char('0')));
		}

		if (SafeName.isEmpty())
			return QString("Model");

		if (SafeName.size() > 80)
		{
			const QByteArray Digest = QCryptographicHash::hash(Utf8Name, QCryptographicHash::Sha256).toHex();
			SafeName = SafeName.left(60) + '-' + QString::fromLatin1(Digest.left(16));
		}

		if (lcIsDeviceName(SafeName))
			SafeName.prepend('_');

		return SafeName;
	};

	const QString ProjectBaseName = MakeSafeFileName(QFileInfo(ProjectTitle).completeBaseName());
	std::map<const lcModel*, QString> ModelBaseNames;
	int ModelOrdinal = 0;

	for (const lcModel* Model : Models)
	{
		QString BaseName = ProjectBaseName;

		if (Models.size() > 1)
			BaseName += QString("-%1-%2").arg(++ModelOrdinal).arg(MakeSafeFileName(Model->GetProperties().mFileName));

		ModelBaseNames.emplace(Model, std::move(BaseName));
	}

	auto AddPartsListImage = [&Dir](QTextStream& Stream, lcModel* Model, lcStep Step, const QString& BaseName) -> lcResult<void>
	{
		lcPartsList PartsList;

		if (Step == 0)
			Model->GetPartsList(gDefaultColor, true, false, PartsList);
		else
			Model->GetPartsListForStep(Step, gDefaultColor, PartsList, false);

		if (PartsList.empty())
			return lcResult<void>();

		const lcResult<QImage> Image = Model->GetPartsListImage(1024, Step, LC_RGBA(255, 255, 255, 0), QFont("Arial", 16, QFont::Bold), Qt::black, true);

		if (!Image)
			return lcUnexpected(Image.error());

		QString ImageName = BaseName + QLatin1String("-parts.png");
		QString FileName = QFileInfo(Dir, ImageName).absoluteFilePath();
		QImageWriter Writer(FileName);

		if (!Writer.write(Image.value()))
			return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, Writer.errorString()));

		Stream << QString::fromLatin1("<p><IMG SRC=\"%1\" /></p><br><br>\r\n").arg(ImageName.toHtmlEscaped());

		return lcResult<void>();
	};

	auto WriteHeader = [](QTextStream& Stream, const QString& Title)
	{
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
		Stream.setCodec("UTF-8");
#endif
		Stream << QString::fromLatin1("<HTML>\r\n<HEAD>\r\n<META CHARSET=\"UTF-8\">\r\n<TITLE>%1</TITLE>\r\n</HEAD>\r\n<BR>\r\n<CENTER>\r\n").arg(Title.toHtmlEscaped());
	};

	const QString CreatedBy = tr("Created by %1").toHtmlEscaped().arg(QLatin1String("<A HREF=\"https://www.leocad.org\">LeoCAD</A>"));

	for (lcModel* Model : Models)
	{
		const QString& BaseName = ModelBaseNames.at(Model);
		lcStep LastStep = Model->GetLastStep();
		QString PageTitle;

		if (Models.size() > 1)
			PageTitle = Model->GetProperties().mFileName;
		else
			PageTitle = ProjectTitle;

		if (Options.SinglePage)
		{
			QString FileName = QFileInfo(Dir, BaseName + QLatin1String(".html")).absoluteFilePath();
			QFile File(FileName);

			if (!File.open(QIODevice::WriteOnly))
				return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

			QTextStream Stream(&File);

			WriteHeader(Stream, tr("Instructions for %1").arg(PageTitle));

			for (lcStep Step = 1; Step <= LastStep; Step++)
			{
				QString StepString = QString::fromLatin1("%1").arg(Step, 2, 10, QLatin1Char('0'));
				Stream << QString::fromLatin1("<p><IMG SRC=\"%1-%2.png\" ALT=\"%3\" WIDTH=%4 HEIGHT=%5></p><BR><BR>\r\n").arg(BaseName.toHtmlEscaped(), StepString, tr("Step %1").arg(StepString).toHtmlEscaped(), QString::number(Options.StepImagesWidth), QString::number(Options.StepImagesHeight));

				if (Options.PartsListStep)
				{
					const lcResult<void> PartsImageSaved = AddPartsListImage(Stream, Model, Step, QString("%1-%2").arg(BaseName, StepString));

					if (!PartsImageSaved)
						return PartsImageSaved;
				}
			}

			if (Options.PartsListEnd)
			{
				const lcResult<void> PartsImageSaved = AddPartsListImage(Stream, Model, 0, BaseName);

				if (!PartsImageSaved)
					return PartsImageSaved;
			}

			Stream << QString::fromLatin1("</CENTER>\r\n<BR><HR><BR><B><I>%1</I></B><BR></HTML>\r\n").arg(CreatedBy);
		}
		else
		{
			if (Options.IndexPage)
			{
				QString FileName = QFileInfo(Dir, BaseName + QLatin1String("-index.html")).absoluteFilePath();
				QFile File(FileName);

				if (!File.open(QIODevice::WriteOnly))
					return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

				QTextStream Stream(&File);

				WriteHeader(Stream, tr("Instructions for %1").arg(PageTitle));

				for (lcStep Step = 1; Step <= LastStep; Step++)
					Stream << QString::fromLatin1("<A HREF=\"%1-%2.html\">%3<BR>\r\n</A>").arg(BaseName, QString("%1").arg(Step, 2, 10, QLatin1Char('0')), tr("Step %1").arg(QString::number(Step)).toHtmlEscaped());

				if (Options.PartsListEnd)
					Stream << QString::fromLatin1("<A HREF=\"%1-pieces.html\">%2</A><BR>\r\n").arg(BaseName, tr("Pieces Used").toHtmlEscaped());

				Stream << QString::fromLatin1("</CENTER>\r\n<BR><HR><BR><B><I>%1</I></B><BR></HTML>\r\n").arg(CreatedBy);
			}

			for (lcStep Step = 1; Step <= LastStep; Step++)
			{
				QString StepString = QString::fromLatin1("%1").arg(Step, 2, 10, QLatin1Char('0'));
				QString FileName = QFileInfo(Dir, QString("%1-%2.html").arg(BaseName, StepString)).absoluteFilePath();
				QFile File(FileName);

				if (!File.open(QIODevice::WriteOnly))
					return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

				QTextStream Stream(&File);

				WriteHeader(Stream, tr("%1 - Step %2").arg(PageTitle, QString::number(Step)));
				Stream << QString::fromLatin1("<IMG SRC=\"%1-%2.png\" ALT=\"%3\" WIDTH=%4 HEIGHT=%5><BR><BR>\r\n").arg(BaseName.toHtmlEscaped(), StepString, tr("Step %1").arg(StepString).toHtmlEscaped(), QString::number(Options.StepImagesWidth), QString::number(Options.StepImagesHeight));

				if (Options.PartsListStep)
				{
					const lcResult<void> PartsImageSaved = AddPartsListImage(Stream, Model, Step, QString("%1-%2").arg(BaseName, StepString));

					if (!PartsImageSaved)
						return PartsImageSaved;
				}

				Stream << QLatin1String("</CENTER>\r\n<BR><HR><BR>");
				if (Step != 1)
					Stream << QString::fromLatin1("<A HREF=\"%1-%2.html\">%3</A> ").arg(BaseName, QString("%1").arg(Step - 1, 2, 10, QLatin1Char('0')), tr("Previous").toHtmlEscaped());

				if (Options.IndexPage)
					Stream << QString::fromLatin1("<A HREF=\"%1-index.html\">%2</A> ").arg(BaseName, tr("Index").toHtmlEscaped());

				if (Step != LastStep)
					Stream << QString::fromLatin1("<A HREF=\"%1-%2.html\">%3</A>").arg(BaseName, QString("%1").arg(Step + 1, 2, 10, QLatin1Char('0')), tr("Next").toHtmlEscaped());
				else if (Options.PartsListEnd)
					Stream << QString::fromLatin1("<A HREF=\"%1-pieces.html\">%2</A>").arg(BaseName, tr("Pieces Used").toHtmlEscaped());

				Stream << QLatin1String("<BR></HTML>\r\n");
			}

			if (Options.PartsListEnd)
			{
				QString FileName = QFileInfo(Dir, BaseName + QLatin1String("-pieces.html")).absoluteFilePath();
				QFile File(FileName);

				if (!File.open(QIODevice::WriteOnly))
					return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

				QTextStream Stream(&File);

				WriteHeader(Stream, tr("Pieces used by %1").arg(PageTitle));

				const lcResult<void> PartsImageSaved = AddPartsListImage(Stream, Model, 0, BaseName);

				if (!PartsImageSaved)
					return PartsImageSaved;

				Stream << QLatin1String("</CENTER>\r\n<BR><HR><BR>");
				Stream << QString::fromLatin1("<A HREF=\"%1-%2.html\">%3</A> ").arg(BaseName, QString("%1").arg(LastStep, 2, 10, QLatin1Char('0')), tr("Previous").toHtmlEscaped());

				if (Options.IndexPage)
					Stream << QString::fromLatin1("<A HREF=\"%1-index.html\">%2</A> ").arg(BaseName, tr("Index").toHtmlEscaped());

				Stream << QLatin1String("<BR></HTML>\r\n");
			}
		}

		QString StepImageBaseName = QFileInfo(Dir, BaseName + QLatin1String("-%1.png")).absoluteFilePath();
		const lcResult<void> ImagesSaved = Model->SaveStepImages(StepImageBaseName, true, Options.StepImagesWidth, Options.StepImagesHeight, 1, LastStep, { Options.TransparentImages ? lcBackgroundMode::Transparent : lcBackgroundMode::Opaque }, nullptr);

		if (!ImagesSaved)
			return ImagesSaved;
	}

	if (Models.size() > 1)
	{
		QString FileName = QFileInfo(Dir, ProjectBaseName + QLatin1String("-index.html")).absoluteFilePath();
		QFile File(FileName);

		if (!File.open(QIODevice::WriteOnly))
			return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

		QTextStream Stream(&File);

		WriteHeader(Stream, tr("Instructions for %1").arg(ProjectTitle));

		for (const lcModel* Model : Models)
		{
			const QString& BaseName = ModelBaseNames.at(Model);

			if (Options.SinglePage)
			{
				FileName = BaseName + QLatin1String(".html");
				Stream << QString::fromLatin1("<p><a href=\"%1\">%2</a>").arg(FileName.toHtmlEscaped(), Model->GetProperties().mFileName.toHtmlEscaped());
			}
			else if (Options.IndexPage)
			{
				FileName = BaseName + QLatin1String("-index.html");
				Stream << QString::fromLatin1("<p><a href=\"%1\">%2</a>").arg(FileName.toHtmlEscaped(), Model->GetProperties().mFileName.toHtmlEscaped());
			}
			else
			{
				lcStep LastStep = Model->GetLastStep();

				Stream << QString::fromLatin1("<p>%1</p>").arg(Model->GetProperties().mFileName.toHtmlEscaped());

				for (lcStep Step = 1; Step <= LastStep; Step++)
					Stream << QString::fromLatin1("<A HREF=\"%1-%2.html\">%3<BR>\r\n</A>").arg(BaseName, QString("%1").arg(Step, 2, 10, QLatin1Char('0')), tr("Step %1").arg(QString::number(Step)).toHtmlEscaped());

				if (Options.PartsListEnd)
					Stream << QString::fromLatin1("<A HREF=\"%1-pieces.html\">%2</A><BR>\r\n").arg(BaseName, tr("Pieces Used").toHtmlEscaped());
			}
		}

		Stream << QString::fromLatin1("</CENTER>\r\n<BR><HR><BR><B><I>%1</I></B><BR></HTML>\r\n").arg(CreatedBy);
	}

	return lcResult<void>();
}

lcResult<void> Project::ExportPOVRay(const QString& FileName, const lcCamera* RenderCamera, const std::function<lcResult<void>(const QStringList&)>& CheckImageFiles)
{
	const lcResult<void> PartCount = CheckPartCount(GetMainModel());

	if (!PartCount)
		return PartCount;

	const std::vector<lcModelPartsEntry> ModelParts = GetModelParts();

	QString SaveFileName = GetExportFileName(FileName, QLatin1String("pov"), tr("Export POV-Ray"), tr("POV-Ray Files (*.pov);;All Files (*.*)"));

	if (SaveFileName.isEmpty())
		return lcUnexpected(QString());

	const std::vector<lcPOVRayImage> Images = lcPOVRayExporter::GetImages(ModelParts, SaveFileName);
	QStringList ImageFiles;

	for (const lcPOVRayImage& Image : Images)
		ImageFiles.append(Image.FileName);

	if (CheckImageFiles && !ImageFiles.isEmpty())
		if (const lcResult<void> Result = CheckImageFiles(ImageFiles); !Result)
			return Result;

	lcSaveFile POVFile(SaveFileName);

	if (!POVFile.Open())
		return lcUnexpected(tr("Could not open file '%1' for writing.").arg(SaveFileName));

	lcCamera ViewCamera(true);
	const lcCamera* Camera = RenderCamera;

	if (!Camera)
	{
		const lcView* ActiveView = gMainWindow->GetActiveView();
		ActiveView->CopyCameraPosition(&ViewCamera);
		ViewCamera.SetName(ActiveView->GetCamera()->GetName());
		Camera = &ViewCamera;
	}

	const lcPOVRayScene Scene =
	{
		mModels[0]->GetProperties().mFileName,
		QLatin1String("LC_") + MakeExportNameFragment(QString(mModels[0]->GetFileName())),
		mModels[0]->GetPOVRayOptions(),
		ModelParts,
		Images,
		gMainWindow->GetActiveModel()->GetLights(),
		gMainWindow->GetActiveView()->GetActiveSubmodelTransform(),
		*Camera,
		lcVector3FromColor(lcGetPreferences().mBackgroundSolidColor),
		lcGetProfileString(LC_PROFILE_POVRAY_LGEO_PATH)
	};

	if (const lcResult<void> Result = lcPOVRayExporter(POVFile, Scene).Export(); !Result)
		return Result;

	std::unique_ptr<lcExportFolder> ImageFolder;

	if (!Images.empty())
	{
		ImageFolder = std::make_unique<lcExportFolder>(QFileInfo(SaveFileName).absoluteDir());

		for (size_t ImageIndex = 0; ImageIndex < Images.size(); ImageIndex++)
			if (!ImageFolder->IsValid() || !Images[ImageIndex].Image.save(ImageFolder->GetFilePath(static_cast<int>(ImageIndex)), "PNG"))
				return lcUnexpected(tr("Could not open file '%1' for writing.").arg(Images[ImageIndex].FileName));

		if (const lcResult<void> Result = ImageFolder->PlaceFiles(ImageFiles); !Result)
			return Result;
	}

	if (!POVFile.Commit())
	{
		if (ImageFolder)
			ImageFolder->UndoPlaceFiles();

		return lcUnexpected(tr("Error writing file '%1'.").arg(SaveFileName));
	}

	return lcResult<void>();
}

lcResult<void> Project::ExportWavefront(const QString& FileName)
{
	const lcResult<void> PartCount = CheckPartCount(GetMainModel());

	if (!PartCount)
		return PartCount;

	const std::vector<lcModelPartsEntry> ModelParts = GetModelParts();

	QString SaveFileName = GetExportFileName(FileName, QLatin1String("obj"), tr("Export Wavefront"), tr("Wavefront Files (*.obj);;All Files (*.*)"));

	if (SaveFileName.isEmpty())
		return lcUnexpected(QString());

	QSaveFile OBJFile(SaveFileName);
	char Line[1024];

	if (!OBJFile.open(QIODevice::WriteOnly))
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, OBJFile.errorString()));

	OBJFile.write("# Model exported from LeoCAD\n");

	QFileInfo SaveInfo(SaveFileName);
	QString MaterialFileName = QDir(SaveInfo.absolutePath()).absoluteFilePath(SaveInfo.completeBaseName() + QLatin1String(".mtl"));

	snprintf(Line, sizeof(Line), "#\n\nmtllib %s\n\n", QFileInfo(MaterialFileName).fileName().toLatin1().constData());
	OBJFile.write(Line);

	QSaveFile MaterialFile(MaterialFileName);

	if (!MaterialFile.open(QIODevice::WriteOnly))
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(MaterialFileName, MaterialFile.errorString()));

	MaterialFile.write("# Colors used by LeoCAD\n\n");

	for (const lcColor& Color : gColorList)
	{
		if (Color.Translucent)
			snprintf(Line, sizeof(Line), "newmtl %s\nKd %.2f %.2f %.2f\nD %.2f\n\n", Color.SafeName, Color.Value[0], Color.Value[1], Color.Value[2], Color.Value[3]);
		else
			snprintf(Line, sizeof(Line), "newmtl %s\nKd %.2f %.2f %.2f\n\n", Color.SafeName, Color.Value[0], Color.Value[1], Color.Value[2]);

		MaterialFile.write(Line);
	}

	auto WritePositions=[&Line, &OBJFile](const auto* Verts, int VertexCount, const lcMatrix44& ModelWorld)
	{
		for (int VertexIndex = 0; VertexIndex < VertexCount; VertexIndex++)
		{
			lcVector3 Position = lcMul31(Verts[VertexIndex].Position, ModelWorld);
			snprintf(Line, sizeof(Line), "v %.2f %.2f %.2f\n", Position[0], Position[1], Position[2]);
			OBJFile.write(Line);
		}
	};

	auto WriteNormals=[&Line, &OBJFile](const auto* Verts, int VertexCount, const lcMatrix44& ModelWorld)
	{
		for (int VertexIndex = 0; VertexIndex < VertexCount; VertexIndex++)
		{
			lcVector3 Normal = lcMul30(lcUnpackNormal(Verts[VertexIndex].Normal), ModelWorld);
			snprintf(Line, sizeof(Line), "vn %.2f %.2f %.2f\n", Normal[0], Normal[1], Normal[2]);
			OBJFile.write(Line);
		}
	};

	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;

		if (!Mesh)
			continue;

		const lcVertex* Verts = static_cast<const lcVertex*>(Mesh->mVertexData);

		WritePositions(Verts, Mesh->mNumVertices, ModelPart.WorldMatrix);

		const lcVertexTextured* VertsTextured = reinterpret_cast<const lcVertexTextured*>(Verts + Mesh->mNumVertices);

		WritePositions(VertsTextured, Mesh->mNumTexturedVertices, ModelPart.WorldMatrix);

		OBJFile.write("#\n\n");
	}

	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;

		if (!Mesh)
			continue;

		const lcVertex* Verts = static_cast<const lcVertex*>(Mesh->mVertexData);

		WriteNormals(Verts, Mesh->mNumVertices, ModelPart.WorldMatrix);

		const lcVertexTextured* VertsTextured = reinterpret_cast<const lcVertexTextured*>(Verts + Mesh->mNumVertices);

		WriteNormals(VertsTextured, Mesh->mNumTexturedVertices, ModelPart.WorldMatrix);

		OBJFile.write("#\n\n");
	}

	int PieceCount = 0;
	quint32 BaseVertex = 1;

	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;

		if (!Mesh)
			continue;

		snprintf(Line, sizeof(Line), "g Piece%.3d\n", PieceCount++);
		OBJFile.write(Line);

		Mesh->ExportWavefrontIndices(OBJFile, ModelPart.ColorIndex, BaseVertex);
		BaseVertex += Mesh->mNumVertices + Mesh->mNumTexturedVertices;
	}

	if (!OBJFile.flush() || OBJFile.error() != QFileDevice::NoError)
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, OBJFile.errorString()));

	if (!MaterialFile.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(MaterialFileName, MaterialFile.errorString()));

	if (!OBJFile.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(SaveFileName, OBJFile.errorString()));

	return lcResult<void>();
}

lcResult<void> Project::SaveImage(const lcImageDialogOptions& Options)
{
	QString FilePath = Options.FilePath;
	QString Extension = QFileInfo(FilePath).suffix();

	if (!Extension.isEmpty())
		lcSetProfileString(LC_PROFILE_IMAGE_EXTENSION, FilePath.right(Extension.length() + 1));

	if (Options.Start != Options.End)
		FilePath = FilePath.insert(FilePath.length() - Extension.length() - 1, QLatin1String("%1"));

	return mActiveModel->SaveStepImages(FilePath, Options.Start != Options.End, Options.Width, Options.Height, Options.Start, Options.End, lcBackgroundOptions(), nullptr);
}

void Project::UpdatePieceData(lcPieceData* PieceData) const
{
	if (!mModels.empty())
	{
		std::vector<lcModel*> UpdatedModels;
		mModels[0]->UpdatePieceData(UpdatedModels);

		lcBoundingBox BoundingBox = mModels[0]->GetPieceData()->GetBoundingBox();
		PieceData->SetBoundingBox(BoundingBox.Min, BoundingBox.Max);
	}
}

void Project::MarkAsModified()
{
	mModified = true;
}
