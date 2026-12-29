#pragma once

#include "lc_application.h"
#include "lc_assettypes.h"
#include "lc_result.h"

enum class lcModelSaveMode;
struct lcModelPieceRename;

#define LC_HTML_SINGLEPAGE    0x01
#define LC_HTML_INDEX         0x02
#define LC_HTML_LISTEND       0x08
#define LC_HTML_LISTSTEP      0x10
#define LC_HTML_SUBMODELS     0x40
#define LC_HTML_CURRENT_ONLY  0x80

struct lcStudioImportReport;

class lcHTMLExportOptions
{
public:
	lcHTMLExportOptions(const Project* Project);
	void SaveDefaults();

	QString PathName;
	bool TransparentImages;
	bool SubModels;
	bool CurrentOnly;
	bool SinglePage;
	bool IndexPage;
	int StepImagesWidth;
	int StepImagesHeight;
	bool PartsListStep;
	bool PartsListEnd;
};

struct lcImageDialogOptions
{
	QString FilePath;
	int Width;
	int Height;
	int Start;
	int End;
};

struct lcSetInventoryItem
{
	QByteArray PartID;
	int Quantity;
	int ColorCode;
};

struct lcEmbeddedData
{
	bool HasValidEncoding() const;
	QString FileName;
	QByteArray EncodedData;
	QByteArray RawBlock;
	QString Error;
};

struct lcDecoratedPart;

class Project
{
public:
	Project(bool IsPreview = false);
	~Project();

	Project(const Project&) = delete;
	Project(Project&&) = delete;
	Project& operator=(const Project&) = delete;
	Project& operator=(Project&&) = delete;

	const std::vector<std::unique_ptr<lcModel>>& GetModels() const
	{
		return mModels;
	}

	const std::vector<std::shared_ptr<const lcEmbeddedData>>& GetEmbeddedData() const
	{
		return mEmbeddedData;
	}

	const lcEmbeddedDataIndex& GetEmbeddedDataIndex() const
	{
		return mEmbeddedDataIndex;
	}

	std::shared_ptr<const lcEmbeddedData> FindEmbeddedData(const QString& FileName) const;
	lcModel* GetModel(const QString& FileName) const;
	lcPieceData* FindPieceData(const std::string& Name) const;
	void RegisterPieceData(const std::string& Name, lcPieceData* PieceData);
	void UnregisterPieceData(lcPieceData* PieceData);
	void ClearPieceDataIndex();
	void TransferPieceDataIndexTo(Project* Destination);

	lcModel* GetActiveModel() const
	{
		return mActiveModel;
	}

	lcModel* GetMainModel() const
	{
		return !mModels.empty() ? mModels[0].get() : nullptr;
	}

	// Many functions call themselves for each level of submodels, so files and tools can't add more of them.
	static constexpr int MaxModelLevels = 250;

	// Each copy of a submodel takes time and memory, but not its pieces. The number can double with each level, so a few lines are enough for any number of them.
	static constexpr qint64 MaxPlacedSubmodels = 500000;

	static QString GetLoadStoppedError();

	// Returns an error if one of these can't be added as a piece of a model, because there would be too many levels.
	lcResult<void> CheckSubmodelLevels(const lcModel* Model, const std::vector<const lcPieceData*>& PieceData) const;

	// The same in two parts, for many pieces in the same model.
	int GetMaxSubmodelLevels(const lcModel* Model) const;
	static lcResult<void> CheckSubmodelLevels(const lcPieceData* PieceData, int MaxSubmodelLevels);

	// Returns an error if a model of the project would have too many submodels after changing the pieces of this one.
	lcResult<void> CheckSubmodelCount(const lcModel* Model, const std::vector<const lcPieceData*>& Added, const std::vector<const lcPieceData*>& Removed) const;

	// Returns the model in the list that adds the most submodels with all of its copies, and how many it has. The list needs at least one model.
	static std::pair<const lcModel*, qint64> GetLargestSubmodel(const std::vector<const lcPieceData*>& PieceData);

	static lcResult<void> CheckPartCount(const lcModel* Model);

	bool IsPreview() const
	{
		return mIsPreview;
	}

	bool DefersModelMeshRequests() const
	{
		return mDeferModelMeshRequests;
	}

	void SetDeferModelMeshRequests(bool Defer)
	{
		mDeferModelMeshRequests = Defer;
	}

	bool HasActiveBatchEdit() const;
	bool IsModified() const;
	void MarkAsModified();

	// Turns the project into one that was never saved, with unsaved changes.
	void DetachFile();
	QString GetTitle() const;

	QString GetFileName() const
	{
		return mFileName;
	}

	QString GetImageFileName(bool AllowCurrentFolder) const;
	void UpdateFileWatcher();
	bool HasFileChangedOnDisk() const;

	// Returns false if the project only counts as modified because another program changed its file.
	bool HasEdits() const;

	// The project isn't in its file anymore, so it can't be closed without a question.
	void MarkFileAsChanged()
	{
		mFileOutdated = true;
	}

	// Returns true if another program changed the file, and the user didn't decide yet what to do about it.
	bool IsFileChangePending() const
	{
		return mFileChangePending;
	}

	// The user keeps the project as it is in the window.
	void IgnoreFileChange()
	{
		mFileChangePending = false;
	}

	// Includes this project and every transitively referenced external project, once.
	std::vector<const Project*> GetDependencies() const;

	// Returns the pictures that the models use but that were not found, and also the ones that can't be read if the contents are checked.
	QStringList GetMissingPictures(bool CheckContents) const;

	// Joins the names for a message, without the last ones if there are too many of them and without the middle of long ones.
	static QString GetNameList(const QStringList& Names);
	bool ReferencesFile(const QString& FileName) const;


	void SetActiveModel(lcModel* Model, bool UpdateInterface);
	void SetActiveModel(int ModelIndex, bool UpdateInterface);
	void SetActiveModel(const QString& FileName, bool UpdateInterface);

	lcModel* CreateNewModel(bool ShowModel);
	// Adds an empty model without showing dialogs, the name must be valid and unused.
	lcModel* AddEmptyModel(const QString& Name, bool ShowModel);

	// Adds an empty model without updating the interface.
	lcModel* AppendEmptyModel(const QString& Name);
	// Creates a model from the LDraw lines of a single model, or replaces the contents of an existing one. Nothing changes if there is an error.
	// Doesn't update the other models or the user interface, so the cost doesn't depend on the number of models: call lcMainWindow::DeferAssetUpdate() when done.
	// The text can come from another program, so it can't make the project use other files: references only find library parts and the models of the project.
	lcResult<lcModel*> SetModelLDraw(const QString& Name, const QByteArray& LDraw);
	// The same for any number of models with different names, which can use each other in any order. Adds a message for the lines that were ignored.
	// The function is like the one of SetLoadProgress(), nothing changes if it stops this.
	lcResult<std::vector<lcModel*>> SetModelsLDraw(std::vector<std::pair<QString, QByteArray>> Models, QStringList& Warnings, const std::function<bool()>& Progress);
	// Adds a part and its picture, or replaces another decorated part. The same part isn't added again.
	// Adds the names of older parts to RemovedParts that were removed because nothing used them and there are too many.
	lcResult<lcModel*> AddDecoratedPart(const lcDecoratedPart& Part, bool Replace, QStringList* RemovedParts = nullptr);
	// Takes a decorated part that nothing uses out of the project.
	lcResult<void> RemoveDecoratedPart(lcModel* Model);
	// Returns the decorated parts of this session that no piece uses, the oldest one first. They stay in the project for undo and to be placed, but aren't saved.
	std::vector<lcModel*> GetUnusedDecoratedParts() const;

	// Returns the piece data for a model that isn't in the project yet, without looking for a file with that name.
	lcPieceDataRef CreateModelPlaceholder(const QString& Name);

	// Returns false if a piece that isn't in the library must not be loaded from the folder of the project.
	bool CanLoadProjectFile(const std::string& Name);
	// Called when the user inserts the file.
	void AllowProjectFile(const std::string& Name);
	lcResult<lcModel*> AddModel(const QString& Name, const lcModel* DuplicateSource);
	lcResult<void> RemoveModel(lcModel& Model);
	lcResult<void> RenameModel(lcModel& Model, const QString& Name);
	QString GetNewModelName(QWidget* ParentWidget, const QString& DialogTitle, const QString& SuggestedName, const QString& CurrentName, const QStringList& ExistingModels) const;
	void ShowModelListDialog();

	lcResult<void> Load(const QString& FileName);

	// The function is called every now and then by Load(), and returns false to stop. The project can't be used after that. The function can be empty.
	void SetLoadProgress(const std::function<bool()>& LoadProgress)
	{
		mLoadProgress = LoadProgress;
		mLoadStopped = false;
	}

	bool ContinueLoad()
	{
		mLoadStopped = mLoadStopped || (mLoadProgress && !mLoadProgress());

		return !mLoadStopped;
	}
	void AddLoadWarning(const QString& Warning);

	// Returns what is different from the file if the project was imported from BrickLink Studio, or null.
	const lcStudioImportReport* GetStudioImportReport() const
	{
		return mStudioImportReport.get();
	}

	std::vector<QString> GetLoadWarningDetails() const;
	lcResult<void> Save(const QString& FileName);
	bool Save(QTextStream& Stream) const;
	lcResult<void> Merge(const std::vector<Project*>& Sources);
	bool ImportLDD(const QString& FileName);
	lcResult<void> ImportStudio(const QString& FileName);
	bool ImportInventory(const std::vector<lcSetInventoryItem>& SetInventory, const QString& Name, const QString& Description);

	lcResult<void> SaveImage(const lcImageDialogOptions& Options);
	std::vector<lcPieceDataRef> GetRequiredPieceData() const;
	std::vector<lcPiece*> GetRequiredSynthPieces() const;
	lcResult<void> EnsureAssetsReady() const;
	lcResult<void> ExportMainModel(const QString& FileName, const lcCamera* RenderCamera);
	QImage GetMainModelImage(int Width, int Height);
	lcResult<QByteArray> SerializeModel(const lcModel* Model, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode, bool IncludeExternalModels) const;

	const QUuid& GetClipboardIdentity() const
	{
		return mClipboardIdentity;
	}

	// Caller owns the returned model; imported dependencies remain in this project.
	lcResult<lcModel*> ImportClipboard(const lcClipboardData& Clipboard, const lcModel& Destination);
	lcResult<void> ExportModel(const QString& FileName, lcModel* Model) const;
	lcResult<void> Export3DStudio(const QString& FileName);
	lcResult<void> ExportBrickLink(const QString& FileName);
	lcResult<void> ExportCOLLADA(const QString& FileName);
	lcResult<void> ExportCSV(const QString& FileName);
	lcResult<void> ExportHTML(const lcHTMLExportOptions& Options);
	// Uses the camera of the active view if RenderCamera is null. Writes the pictures of the textures next to the scene. CheckImageFiles gets their names before
	// anything is written, and can return an error. All files are replaced at the end, or none of them.
	lcResult<void> ExportPOVRay(const QString& FileName, const lcCamera* RenderCamera, const std::function<lcResult<void>(const QStringList&)>& CheckImageFiles = nullptr);
	lcResult<void> ExportWavefront(const QString& FileName);
	static QString MakeExportNameFragment(const QString& Name);
	static QString MakeUniqueExportIdentifier(const QString& BaseName, std::set<QString>& UsedNames, const QString& ReservedSuffix);

	void UpdatePieceData(lcPieceData* PieceData) const;

	lcResult<void> Close();
	bool IsClosed() const { return mClosed; }
	// Modal dialogs can switch projects or replace the contents of this one.
	quint64 GetFileRevision() const { return mFileRevision; }
	bool IsActiveRevision(quint64 Revision) const { return this == lcGetActiveProject() && mFileRevision == Revision; }
	bool IsWatchingFile() const { return !mFileWatcher.files().isEmpty() || !mFileWatcher.directories().isEmpty(); }

	const QByteArray& GetTabLayout() const { return mTabLayout; }
	void SetTabLayout(const QByteArray& Layout) { mTabLayout = Layout; }

	// Detach views before replacing contents with a loaded, non-preview project.
	void ReplaceContents(Project& Candidate);

private:
	struct LoadWarning
	{
		QString FileName;
		QString Message;
	};
	void AddLoadWarning(const LoadWarning& Warning);

	lcResult<std::unique_ptr<lcModel>> CreateModel(const QString& Name, const lcModel* DuplicateSource);
	void PrepareModelRemoval(const lcModel* Model);
	void UpdateModelList(lcModel* ActiveModel);
	lcResult<QString> ValidateModelName(QString Name, const QString& CurrentName, const QStringList& ExistingModels) const;
	lcResult<void> ValidateModelReferences(const std::map<std::string, const lcModel*>& Changes) const;
	lcResult<void> RenameModels(const std::vector<lcModelPieceRename>& Renames, const std::set<lcPieceData*>& Removed);
	void ReleaseContents();
	void ClearModels();

	bool mClosed = false;
	quint64 mFileRevision = 0;
	QByteArray mTabLayout;

	struct FileState
	{
		QByteArray Hash;
		bool Exists = false;
		bool Readable = false;
	};

	struct DocumentBlock
	{
		lcModel* Model = nullptr;
		std::shared_ptr<const lcEmbeddedData> Data;
		QByteArray Raw;
		QByteArray Terminator;
		QByteArray Baseline;
		QString OriginalName;
		bool ExplicitModel = false;
		bool HeaderBeforeData = false;
	};

	static QByteArray TerminateModelBlock(QByteArray Text, const DocumentBlock* Original);
	static QByteArray SerializeModelText(const lcModel* Model, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode);
	static QByteArray SerializeStoredModel(const lcModel* Model, const QString& Name, const DocumentBlock* Original, bool NeedsHeader, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode);
	static bool WriteRaw(QTextStream& Stream, const QByteArray& Bytes);
	static bool SameEmbeddedData(const lcEmbeddedData& First, const lcEmbeddedData& Second);
	std::set<QString> GetUsedPictures(const lcModel* Model) const;
	void RemoveEmbeddedData(const QString& FileName);
	static std::shared_ptr<const lcEmbeddedData> MakeEmbeddedData(const QString& FileName, const QByteArray& Bytes);
	static lcResult<std::unique_ptr<Project>> ReadDecoratedPart(const lcDecoratedPart& Part, const lcEmbeddedData& Picture);
	static QStringList GetDrawnPartLines(const lcModel* Model);
	std::vector<const lcModel*> GetSavedModels() const;
	std::set<QString> GetUnsavedPictures(const std::vector<const lcModel*>& SavedModels) const;
	std::set<std::string> GetHistoryPieceNames() const;
	bool CanDeleteDecoratedPart(const lcModel* Model, const std::set<std::string>& HistoryPieceNames) const;
	void RemoveUnusedPictures();
	static std::vector<std::string> GetModelTextures(const lcModel* Model);
	void AddTextureWarnings();
	void DeleteDecoratedPart(const lcModel* Model);
	bool RemoveOldDecoratedParts(qint64 MaxCount, qint64 MaxSize, const lcModel* KeepModel, QStringList* RemovedParts);
	std::pair<qint64, qint64> GetEmbeddedDataSize() const;
	static QString NormalizeEmbeddedDataName(const QString& FileName);
	lcResult<void> LoadLDrawDocument(const QByteArray& FileData, const Project* ReferenceProject, bool ReuseExistingModels);
	lcResult<void> CheckNewModels(const std::vector<std::unique_ptr<lcModel>>& Models) const;
	std::vector<QString> GetMergedAssetDirectories(const lcModel* Model) const;
	lcResult<void> ValidateMergedTextureBindings(const Project& Source, const lcEmbeddedDataLookup& MergedData, const lcModel* ClipboardRoot) const;
	lcResult<void> MergeInternal(const std::vector<Project*>& Sources, const lcModel* ClipboardRoot);
	static FileState ReadFileState(const QString& FileName);
	void CheckForFileChanges();

protected:
	void NotifyModelsChanged() const;
	lcResult<void> ReadStudioFile(const QString& FileName);
	lcResult<void> ReadLDrawFile(const QString& FileName);
	static bool CanShareMergePieceData(const lcPieceData* Existing, const lcPieceData* Incoming);
	QString GetExportFileName(const QString& FileName, const QString& DefaultExtension, const QString& DialogTitle, const QString& DialogFilter) const;

	std::vector<lcModelPartsEntry> GetModelParts();
	void SetFileName(const QString& FileName);

	QUuid mClipboardIdentity = QUuid::createUuid();
	bool mIsPreview;
	// External projects can parse their models before queuing direct meshes.
	bool mDeferModelMeshRequests = false;
	bool mModified;
	QString mFileName;
	QByteArray mFileHash;
	bool mFileExists = false;
	bool mFileReadable = false;
	int mFileReadAttempts = 0;
	bool mFileChangePending = false;
	bool mFileOutdated = false; // Until the project is saved.
	QFileSystemWatcher mFileWatcher;
	QTimer mFileCheckTimer;

	std::vector<DocumentBlock> mDocumentBlocks;
	std::vector<LoadWarning> mLoadWarnings;
	std::shared_ptr<const lcStudioImportReport> mStudioImportReport;
	std::vector<std::shared_ptr<const lcEmbeddedData>> mEmbeddedData;
	// First definition wins; retain duplicate blocks in mEmbeddedData for saving.
	lcEmbeddedDataIndex mEmbeddedDataIndex;
	// The names of pictures that were made for decorated parts, which are not saved if nothing uses them.
	std::set<QString> mDecorationPictures;
	std::vector<std::unique_ptr<lcModel>> mModels;
	// Maps normalized local filenames to lcPieceData objects visible in this project.
	// This map does not own them; lcPiecesLibrary tracks and deletes them.
	std::map<std::string, lcPieceData*> mPieceIndex;
	// All names that a piece data was registered with, another one can have replaced it since then.
	std::unordered_map<const lcPieceData*, std::vector<std::string>> mPieceNames;
	// Normalized names that were only used by SetModelLDraw() and CreateModelPlaceholder(), files with these names are not loaded.
	std::set<std::string> mBlockedFiles;
	bool mBlockFiles = false;
	std::function<bool()> mLoadProgress;
	bool mLoadStopped = false;
	lcModel* mActiveModel;

	Q_DECLARE_TR_FUNCTIONS(Project);
};
