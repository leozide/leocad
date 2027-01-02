#include "lc_global.h"
#include "lc_math.h"
#include "lc_mesh.h"
#include "lc_previewwidget.h"
#include "piece.h"
#include "lc_piecedata.h"
#include "camera.h"
#include "project.h"
#include "lc_instructions.h"
#include "light.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "lc_view.h"
#include "lc_library.h"
#include "lc_thumbnailmanager.h"
#include "lc_application.h"
#include "lc_export.h"
#include "lc_profile.h"
#include "lc_file.h"
#include "lc_zipfile.h"
#include "lc_modellistdialog.h"
#include "lc_string.h"
#include "lc_colors.h"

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
	mInstructions.reset();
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
	mEmbeddedData.clear();
	mEmbeddedDataIndex.clear();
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
	mFileName = std::move(Candidate.mFileName);
	mFileHash = std::move(Candidate.mFileHash);
	mFileExists = Candidate.mFileExists;
	mFileReadable = Candidate.mFileReadable;
	mFileReadAttempts = 0;
	mDocumentBlocks = std::move(Candidate.mDocumentBlocks);
	mEmbeddedData = std::move(Candidate.mEmbeddedData);
	mEmbeddedDataIndex = std::move(Candidate.mEmbeddedDataIndex);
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
	mPieceIndex[Name] = PieceData;
}

void Project::UnregisterPieceData(lcPieceData* PieceData)
{
	for (std::map<std::string, lcPieceData*>::iterator It = mPieceIndex.begin(); It != mPieceIndex.end();)
	{
		if (It->second == PieceData)
			It = mPieceIndex.erase(It);
		else
			It++;
	}
}

void Project::ClearPieceDataIndex()
{
	mPieceIndex.clear();
}

void Project::TransferPieceDataIndexTo(Project* Destination)
{
	for (const std::map<std::string, lcPieceData*>::value_type& Entry : mPieceIndex)
	{
		if (!Destination->FindPieceData(Entry.first))
			Destination->RegisterPieceData(Entry.first, Entry.second);
	}

	mPieceIndex.clear();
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

	mModels.erase(It);
	mModified = true;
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

	mModels.emplace_back(std::move(CreateModel(Name, nullptr).value()));
	lcModel* Model = mModels.back().get();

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

	for (const lcPieceData* Data : Removed)
		Changes.emplace(lcPiecesLibrary::NormalizePieceDataName(Data->mFileName), nullptr);

	for (const lcModelListDialogEntry& Entry : Results)
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Entry.Name.toLatin1().constData());
		const lcPieceData* Data = FindPieceData(Name);

		// References to retained models follow their identities through name swaps.
		if (!Data || !Data->IsModel() || Changes.count(Name))
			Changes[Name] = Entry.ExistingModel ? Entry.ExistingModel : Entry.DuplicateSource;
	}

	const lcResult<void> References = ValidateModelReferences(Changes);

	if (!References)
	{
		QMessageBox::information(gMainWindow, tr("Submodels"), References.error());
		return;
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

	mActiveModel = nullptr;
	mModels = std::move(NewModels);

	UpdateModelList(ModelIndex < static_cast<int>(mModels.size()) ? mModels[ModelIndex].get() : GetMainModel());

	if (!Renames.empty())
		gMainWindow->GetPreviewWidget()->RefreshDescription();

	for (lcModel* Model : ChangedModels)
		Model->UpdateReferencedModels();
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

	return State.Hash != mFileHash || State.Exists != mFileExists || State.Readable != mFileReadable;
}

void Project::CheckForFileChanges()
{
	if (!gMainWindow || this != lcGetActiveProject() || mFileName.isEmpty())
		return;

	if (mCheckingFileChanges)
	{
		mFileCheckTimer.start();
		return;
	}

	UpdateFileWatcher();
	const FileState State = ReadFileState(mFileName);

	if (State.Exists && !State.Readable && ++mFileReadAttempts < 3)
	{
		mFileCheckTimer.start();
		return;
	}

	mFileReadAttempts = 0;

	if (State.Hash == mFileHash && State.Exists == mFileExists && State.Readable == mFileReadable)
		return;

	// A modal dialog can switch projects, reload this one or trigger another check.
	const std::shared_ptr<Project> Target = gApplication->GetProject();
	const QScopedValueRollback<bool> Checking(mCheckingFileChanges, true);
	const quint64 Revision = mFileRevision;

	if (!gMainWindow->ProjectFileChanged(Target) || !IsActiveRevision(Revision))
		return;

	mFileHash = State.Hash;
	mFileExists = State.Exists;
	mFileReadable = State.Readable;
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

	const auto Entry = mEmbeddedDataIndex.find(NormalizeEmbeddedDataName(FileName));

	if (Entry == mEmbeddedDataIndex.end())
		return std::shared_ptr<const lcEmbeddedData>();

	return Entry->second;
}

lcResult<void> Project::LoadLDrawDocument(const QByteArray& FileData, const Project* ReferenceProject, bool ReuseExistingModels)
{
	enum class BlockType { ImplicitModel, Model, Data, Ignore };
	struct ModelBlock
	{
		QString FileName;
		size_t LayoutIndex;
	};

	std::vector<ModelBlock> ModelBlocks;
	BlockType Type = BlockType::ImplicitModel;
	qint64 BlockBegin = 0;
	QString ModelName;
	bool HasImplicitContent = false;
	bool HasImplicitGeometry = false;
	int LineNumber = 0;
	std::shared_ptr<lcEmbeddedData> Data;

	const auto FinishBlock = [&](qint64 End, bool KeepImplicit)
	{
		DocumentBlock Block;
		Block.Raw = FileData.mid(BlockBegin, End - BlockBegin);

		if (Type == BlockType::Model)
		{
			ModelBlocks.push_back({ ModelName, mDocumentBlocks.size() });
			Block.ExplicitModel = true;
			Block.OriginalName = ModelName;
		}
		else if (Type == BlockType::ImplicitModel && KeepImplicit && HasImplicitContent)
		{
			const QString Name = QFileInfo(mFileName).fileName();
			ModelBlocks.push_back({ Name, mDocumentBlocks.size() });
			Block.OriginalName = Name;
		}
		else if (Type == BlockType::Data)
		{
			Data->RawBlock = Block.Raw;

			if (Data->FileName.isEmpty())
				Data->Error = tr("Embedded data has no filename.");
			else
				mEmbeddedDataIndex.emplace(NormalizeEmbeddedDataName(Data->FileName), Data);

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

	// Before !DATA, a header without geometry is a preamble only if a FILE follows.
	if (ModelBlocks.empty() && (mEmbeddedData.empty() || HasImplicitContent))
	{
		ModelBlocks.push_back({ QFileInfo(mFileName).fileName(), 0 });
		mDocumentBlocks.front().HeaderBeforeData = !mEmbeddedData.empty();
	}

	std::vector<std::pair<const ModelBlock*, lcModel*>> Models;

	for (const ModelBlock& Block : ModelBlocks)
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Block.FileName.toLatin1().constData());

		if (FindPieceData(Name))
			return lcUnexpected(tr("Duplicate model '%1'. Model names are case-insensitive.").arg(Block.FileName));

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

	// Every model and asset is registered before geometry resolves references.
	for (const std::pair<const ModelBlock*, lcModel*>& Entry : Models)
	{
		QBuffer ModelBuffer;
		ModelBuffer.setData(mDocumentBlocks[Entry.first->LayoutIndex].Raw);
		ModelBuffer.open(QIODevice::ReadOnly);
		const lcResult<void> Loaded = Entry.second->LoadLDraw(ModelBuffer, this);

		if (!Loaded)
			return Loaded;

		mDocumentBlocks[Entry.first->LayoutIndex].OriginalName = Entry.second->GetFileName();
		Entry.second->SetSaved();
	}

	for (DocumentBlock& Block : mDocumentBlocks)
		if (Block.Model)
			Block.Baseline = SerializeModelText(Block.Model, false, 0, lcModelSaveMode::Document);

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

lcResult<void> Project::Load(const QString& FileName)
{
	if (mClosed)
		return lcUnexpected(tr("The project is closed."));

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
	mEmbeddedData.clear();
	mEmbeddedDataIndex.clear();

	lcGetPiecesLibrary()->ReleaseProjectPieceData(this);
	SetFileName(FileName);

	mFileHash = QCryptographicHash::hash(FileData, QCryptographicHash::Sha256);
	mFileExists = true;
	mFileReadable = true;
	mFileReadAttempts = 0;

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
		for (const std::unique_ptr<lcModel>& Model : mModels)
			Model->UpdatePieceData(UpdatedModels);
	}

	mModified = false;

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

	return lcResult<void>();
}

bool Project::Save(QTextStream& Stream) const
{
	const bool MPD = mModels.size() > 1 || !mEmbeddedData.empty();
	std::set<const lcModel*> WrittenModels;
	std::set<const lcEmbeddedData*> WrittenData;
	std::vector<const lcModel*> OriginalOrder;

	const auto IsPresent = [this](const lcModel* Model)
	{
		return std::any_of(mModels.begin(), mModels.end(), [Model](const std::unique_ptr<lcModel>& Entry) { return Entry.get() == Model; });
	};

	for (const DocumentBlock& Block : mDocumentBlocks)
		if (Block.Model && IsPresent(Block.Model))
			OriginalOrder.push_back(Block.Model);

	bool Reordered = false;

	for (size_t Index = 0; Index < OriginalOrder.size(); Index++)
		Reordered |= OriginalOrder[Index] != mModels[Index].get();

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

			const lcModel* Model = Reordered ? mModels[NextModel++].get() : Block.Model;
			const bool NeedsHeader = mModels.size() > 1 || (!Block.HeaderBeforeData && !mEmbeddedData.empty() && Model->GetPieces().empty() && !Model->HasDirectGeometry());
			Append(SerializeStoredModel(Model, Model->GetFileName(), OriginalFor(Model), NeedsHeader, false, 0, lcModelSaveMode::Document));
			WrittenModels.insert(Model);
		}
		else
		{
			Append(Block.Raw);
			if (Block.Data)
				WrittenData.insert(Block.Data.get());
		}
	}

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		if (WrittenModels.find(Model.get()) != WrittenModels.end())
			continue;

		// Without a FILE header, reloading replaces an assigned model name with the disk filename.
		const bool NeedsHeader = MPD || !mDocumentBlocks.empty() || Model->HasExplicitFileName();
		Append(SerializeStoredModel(Model.get(), Model->GetFileName(), OriginalFor(Model.get()), NeedsHeader, false, 0, lcModelSaveMode::Document));
	}

	for (const std::shared_ptr<const lcEmbeddedData>& Data : mEmbeddedData)
		if (WrittenData.find(Data.get()) == WrittenData.end())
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

lcResult<void> Project::ValidateMergedTextureBindings(const Project& Source, const std::map<QString, std::shared_ptr<const lcEmbeddedData>>& MergedData, const lcModel* ClipboardRoot) const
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
			lcTextureRef Before = Library->AcquireTexture(Name.c_str(), BeforeDirectories, Source.mEmbeddedDataIndex, BeforeSource);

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
	std::map<QString, std::shared_ptr<const lcEmbeddedData>> MergedData = mEmbeddedDataIndex;
	std::unordered_set<const lcEmbeddedData*> ReusedData;
	const size_t OriginalDataCount = mEmbeddedData.size();

	// Validate every incoming asset before reserving names or moving models.
	for (const Project* Source : Sources)
	{
		for (const auto& [Name, Data] : Source->mEmbeddedDataIndex)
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

	mEmbeddedDataIndex = std::move(MergedData);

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

		Source->mEmbeddedData.clear();
		Source->mEmbeddedDataIndex.clear();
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
	}

	return lcResult<void>();
}

bool Project::ImportLDD(const QString& FileName)
{
	lcZipFile ZipFile;

	if (!ZipFile.OpenRead(FileName))
		return false;

	lcMemFile XMLFile;
	if (!ZipFile.ExtractFile("IMAGE100.LXFML", XMLFile))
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
	mEmbeddedDataIndex.clear();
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

	return true;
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
	mEmbeddedDataIndex.clear();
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

	return true;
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

lcResult<QByteArray> Project::SerializeModel(const lcModel* Root, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode) const
{
	struct ExportEntry
	{
		const lcModel* Model;
		QString Name;
		bool SelectedOnly;
		lcStep LastStep;
	};

	std::vector<ExportEntry> Models;
	std::map<QString, const lcModel*> Names;
	std::vector<std::shared_ptr<const lcEmbeddedData>> Assets;
	std::map<QString, std::shared_ptr<const lcEmbeddedData>> AssetLookup;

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
		const lcStep ModelLastStep = Model == Root ? LastStep : 0;
		Models.push_back({ Model, Name, FilterSelection, ModelLastStep });

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			if ((FilterSelection && !Piece->IsSelected()) || (ModelLastStep && Piece->GetStepShow() > ModelLastStep))
				continue;

			if (SaveMode == lcModelSaveMode::CompletedModel && !Piece->IsVisible(ModelLastStep ? ModelLastStep : LC_STEP_MAX))
				continue;

			const lcPieceData* PieceData = Piece->mPieceData.Get();
			const lcModel* Child = nullptr;

			if (PieceData && PieceData->IsModel())
				Child = PieceData->GetModel();
			else if (PieceData && PieceData->IsProject())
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
	bool WholeProject = SaveMode == lcModelSaveMode::Document && !SelectedOnly && !LastStep && Root == GetMainModel() && Models.size() == mModels.size();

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
		const std::vector<std::string> References = lcMeshLoader::GetTextureReferences(SerializeModelText(Entry.Model, Entry.SelectedOnly, Entry.LastStep, SaveMode));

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

		Append(SerializeStoredModel(Entry.Model, Entry.Name, Original, MPD, Entry.SelectedOnly, Entry.LastStep, SaveMode));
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

		for (auto Entry = Source.mEmbeddedDataIndex.begin(); Entry != Source.mEmbeddedDataIndex.end();)
			if (Required.find(Entry->first) == Required.end())
				Entry = Source.mEmbeddedDataIndex.erase(Entry);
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

	return Wrapper.release();
}

lcResult<void> Project::ExportMainModel(const QString& FileName, const lcModel* Model, lcStep LastStep, const lcCamera* RenderCamera)
{
	if (!Model)
		return lcUnexpected(tr("Nothing to export."));

	Model->WaitForAssets();

	lcResult<QByteArray> Result = SerializeModel(Model, false, LastStep, lcModelSaveMode::CompletedModel);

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
	const lcResult<QByteArray> Bytes = SerializeModel(Model, false, 0, lcModelSaveMode::Document);

	if (!Bytes)
		return lcUnexpected(Bytes.error());

	QSaveFile File(FileName);

	if (!File.open(QIODevice::WriteOnly) || File.write(Bytes.value()) != Bytes.value().size() || !File.commit())
		return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, File.errorString()));

	return lcResult<void>();
}

lcResult<void> Project::Export3DStudio(const QString& SaveFileName)
{
	const lcModel* MainModel = GetMainModel();

	if (!MainModel)
		return lcUnexpected(tr("Nothing to export."));

	return lcExport3DStudio(SaveFileName, MainModel->GetModelParts(lcRenderScope::Model), MainModel->GetProperties().mAmbientColor);
}

lcResult<void> Project::ExportBrickLink(const QString& SaveFileName)
{
	lcPartsList PartsList;

	if (!mModels.empty())
		mModels[0]->GetPartsList(gDefaultColor, true, false, PartsList);

	if (PartsList.empty())
		return lcUnexpected(tr("Nothing to export."));

	return lcExportBrickLink(SaveFileName, PartsList);
}

lcResult<void> Project::ExportCOLLADA(const QString& SaveFileName)
{
	const lcModel* MainModel = GetMainModel();

	if (!MainModel)
		return lcUnexpected(tr("Nothing to export."));

	return lcExportCOLLADA(SaveFileName, MainModel->GetModelParts(lcRenderScope::Model));
}

lcResult<void> Project::ExportCSV(const QString& SaveFileName)
{
	lcPartsList PartsList;

	if (!mModels.empty())
		mModels[0]->GetPartsList(gDefaultColor, true, false, PartsList);

	return lcExportCSV(SaveFileName, PartsList);
}

lcInstructions* Project::GetInstructions()
{
	mInstructions.reset();
	mInstructions = std::unique_ptr<lcInstructions>(new lcInstructions(this));

	return mInstructions.get();
}

lcResult<void> Project::ExportHTML(const lcHTMLExportOptions& Options)
{
	std::set<lcModel*> Models;

	if (Options.CurrentOnly)
		Models.insert(mActiveModel);
	else if (Options.SubModels)
	{
		Models.insert(mActiveModel);
		mActiveModel->GetSubModels(Models);
	}
	else
	{
		for (const std::unique_ptr<lcModel>& Model : mModels)
			Models.insert(Model.get());
	}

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

		// Windows reserves device names even when a file has an extension.
		const QString UpperName = SafeName.toUpper();
		const bool NumberedDevice = UpperName.size() == 4 && (UpperName.startsWith(QLatin1String("COM")) || UpperName.startsWith(QLatin1String("LPT"))) &&
			UpperName[3] >= QLatin1Char('1') && UpperName[3] <= QLatin1Char('9');

		if (UpperName == QLatin1String("CON") || UpperName == QLatin1String("PRN") || UpperName == QLatin1String("AUX") || UpperName == QLatin1String("NUL") || NumberedDevice)
			SafeName.prepend('_');

		return SafeName;
	};

	const QString ProjectBaseName = MakeSafeFileName(QFileInfo(ProjectTitle).completeBaseName());
	std::map<const lcModel*, QString> ModelBaseNames;
	int ModelOrdinal = 0;

	for (const std::unique_ptr<lcModel>& Model : mModels)
	{
		if (Models.find(Model.get()) == Models.end())
			continue;

		QString BaseName = ProjectBaseName;

		if (Models.size() > 1)
			BaseName += QString("-%1-%2").arg(++ModelOrdinal).arg(MakeSafeFileName(Model->GetProperties().mFileName));

		ModelBaseNames.emplace(Model.get(), std::move(BaseName));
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

lcResult<void> Project::ExportPOVRay(const QString& SaveFileName, const lcModel* Model, lcRenderScope Scope, const lcCamera* RenderCamera)
{
	if (!Model)
		return lcUnexpected(tr("Nothing to export."));

	lcCamera ViewCamera(true);
	const lcCamera* Camera = RenderCamera;

	if (!Camera)
	{
		const lcView* ActiveView = gMainWindow->GetActiveView();
		ActiveView->CopyCameraPosition(&ViewCamera);
		ViewCamera.SetName(ActiveView->GetCamera()->GetName());
		Camera = &ViewCamera;
	}

	const lcModel* RenderModel = Scope == lcRenderScope::Model ? GetMainModel() : Model;
	const lcView* ActiveView = gMainWindow->GetActiveView();
	const lcModel* LightModel = Scope == lcRenderScope::Model ? ActiveView->GetActiveModel() : RenderModel;
	const lcMatrix44 SubmodelTransform = Scope == lcRenderScope::Model ? ActiveView->GetActiveSubmodelTransform() : lcMatrix44Identity();
	return lcExportPOVRay(SaveFileName, QString(RenderModel->GetFileName()), RenderModel->GetModelParts(Scope), RenderModel->GetPOVRayOptions(),
		*Camera, LightModel->GetLights(), SubmodelTransform);
}

lcResult<void> Project::ExportWavefront(const QString& SaveFileName)
{
	const lcModel* MainModel = GetMainModel();

	if (!MainModel)
		return lcUnexpected(tr("Nothing to export."));

	return lcExportWavefront(SaveFileName, MainModel->GetModelParts(lcRenderScope::Model));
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
