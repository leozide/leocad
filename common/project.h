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

	const std::map<QString, std::shared_ptr<const lcEmbeddedData>>& GetEmbeddedDataLookup() const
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
	QString GetTitle() const;

	QString GetFileName() const
	{
		return mFileName;
	}

	QString GetImageFileName(bool AllowCurrentFolder) const;
	void UpdateFileWatcher();
	bool HasFileChangedOnDisk() const;

	// Includes this project and every transitively referenced external project, once.
	std::vector<const Project*> GetDependencies() const;
	bool ReferencesFile(const QString& FileName) const;

	lcInstructions* GetInstructions();

	void SetActiveModel(lcModel* Model, bool UpdateInterface);
	void SetActiveModel(int ModelIndex, bool UpdateInterface);
	void SetActiveModel(const QString& FileName, bool UpdateInterface);

	lcModel* CreateNewModel(bool ShowModel);
	lcResult<lcModel*> AddModel(const QString& Name, const lcModel* DuplicateSource);
	lcResult<void> RemoveModel(lcModel& Model);
	lcResult<void> RenameModel(lcModel& Model, const QString& Name);
	QString GetNewModelName(QWidget* ParentWidget, const QString& DialogTitle, const QString& SuggestedName, const QString& CurrentName, const QStringList& ExistingModels) const;
	void ShowModelListDialog();

	lcResult<void> Load(const QString& FileName);
	lcResult<void> Save(const QString& FileName);
	bool Save(QTextStream& Stream) const;
	lcResult<void> Merge(const std::vector<Project*>& Sources);
	bool ImportLDD(const QString& FileName);
	bool ImportInventory(const std::vector<lcSetInventoryItem>& SetInventory, const QString& Name, const QString& Description);

	lcResult<void> SaveImage(const lcImageDialogOptions& Options);
	std::vector<lcPieceDataRef> GetRequiredPieceData() const;
	std::vector<lcPiece*> GetRequiredSynthPieces() const;
	lcResult<void> EnsureAssetsReady() const;
	lcResult<void> ExportMainModel(const QString& FileName, const lcCamera* RenderCamera);
	QImage GetMainModelImage(int Width, int Height);
	lcResult<QByteArray> SerializeModel(const lcModel* Model, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode) const;

	const QUuid& GetClipboardIdentity() const
	{
		return mClipboardIdentity;
	}

	// Caller owns the returned model; imported dependencies remain in this project.
	lcResult<lcModel*> ImportClipboard(const lcClipboardData& Clipboard, const lcModel& Destination);
	lcResult<void> ExportModel(const QString& FileName, lcModel* Model) const;
	lcResult<void> Export3DStudio(const QString& FileName);
	lcResult<void> ExportBrickLink();
	lcResult<void> ExportCOLLADA(const QString& FileName);
	lcResult<void> ExportCSV(const QString& FileName);
	lcResult<void> ExportHTML(const lcHTMLExportOptions& Options);
	lcResult<void> ExportPOVRay(const QString& FileName, const lcCamera* RenderCamera);
	lcResult<void> ExportWavefront(const QString& FileName);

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
	lcResult<std::unique_ptr<lcModel>> CreateModel(const QString& Name, const lcModel* DuplicateSource);
	void PrepareModelRemoval(const lcModel* Model);
	void UpdateModelList(lcModel* ActiveModel);
	lcResult<QString> ValidateModelName(QString Name, const QString& CurrentName, const QStringList& ExistingModels) const;
	static lcResult<void> ValidateModelReferences(const std::map<const lcPieceData*, const lcModel*>& Changes);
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
	static QString NormalizeEmbeddedDataName(const QString& FileName);
	lcResult<void> LoadLDrawDocument(const QByteArray& FileData, const Project* ReferenceProject, bool ReuseExistingModels);
	std::vector<QString> GetMergedAssetDirectories(const lcModel* Model) const;
	lcResult<void> ValidateMergedTextureBindings(const Project& Source, const std::map<QString, std::shared_ptr<const lcEmbeddedData>>& MergedData, const lcModel* ClipboardRoot) const;
	lcResult<void> MergeInternal(const std::vector<Project*>& Sources, const lcModel* ClipboardRoot);
	static FileState ReadFileState(const QString& FileName);
	void CheckForFileChanges();
	static QString MakeExportNameFragment(const QString& Name);
	static QString MakeUniqueExportIdentifier(const QString& BaseName, std::set<QString>& UsedNames, const QString& ReservedSuffix);

protected:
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
	bool mCheckingFileChanges = false;
	int mFileReadAttempts = 0;
	QFileSystemWatcher mFileWatcher;
	QTimer mFileCheckTimer;

	std::vector<DocumentBlock> mDocumentBlocks;
	std::vector<std::shared_ptr<const lcEmbeddedData>> mEmbeddedData;
	// First definition wins; retain duplicate blocks in mEmbeddedData for saving.
	std::map<QString, std::shared_ptr<const lcEmbeddedData>> mEmbeddedDataIndex;
	std::vector<std::unique_ptr<lcModel>> mModels;
	// Maps normalized local filenames to lcPieceData objects visible in this project.
	// This map does not own them; lcPiecesLibrary tracks and deletes them.
	std::map<std::string, lcPieceData*> mPieceIndex;
	lcModel* mActiveModel;
	std::unique_ptr<lcInstructions> mInstructions;

	Q_DECLARE_TR_FUNCTIONS(Project);
};
