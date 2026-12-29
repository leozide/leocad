#pragma once

#include "lc_context.h"
#include "lc_meshloader.h"
#include "lc_result.h"
#include "lc_assettypes.h"
#include "lc_partkeywords.h"

struct lcModelPieceRename;
struct lcTrainTrackConnectionType;
class lcZipFile;
struct lcLibrarySource;
class lcPartMirrorCache;

struct lcOpenedLibraryFile
{
	std::unique_ptr<lcFile> File;
	lcFileSource Source;
};

enum class lcAcquirePieceDataFlag
{
	None = 0, // Look up existing project or library data only.
	CreateMissing = 1 << 0, // Create a failed placeholder when the name cannot be resolved.
	SearchProjectFolder = 1 << 1, // Also try loading from the current project's folder.
	ProjectFileOnly = 1 << 2 // Require an external file; implies folder search and cannot combine with CreateMissing.
};

Q_DECLARE_FLAGS(lcAcquirePieceDataFlags, lcAcquirePieceDataFlag)
Q_DECLARE_OPERATORS_FOR_FLAGS(lcAcquirePieceDataFlags)

enum class lcStudStyle
{
	Plain,
	ThinLinesLogo,
	OutlineLogo,
	SharpTopLogo,
	RoundedTopLogo,
	FlattenedLogo,
	HighContrast,
	HighContrastLogo,
	Count
};

constexpr bool lcIsHighContrast(lcStudStyle StudStyle)
{
	return StudStyle == lcStudStyle::HighContrast || StudStyle == lcStudStyle::HighContrastLogo;
}

enum class lcZipFileType
{
	Official,
	Unofficial,
	StudStyle,
	Count
};

enum class lcLibraryFolderType
{
	Official,
	Unofficial,
	Count
};

enum class lcPrimitiveState
{
	NotLoaded,
	Loading,
	Loaded
};

class lcLibraryPrimitive
{
public:
	explicit lcLibraryPrimitive(lcFileSource Source, const char* Name, bool Stud, bool StudStyle, bool SubFile);

	void Unload()
	{
		mState = lcPrimitiveState::NotLoaded;
		mMeshData.Clear();
		mLoadError.clear();
	}

	lcFileSource mSource;
	char mName[LC_MAXNAME];
	lcPrimitiveState mState;
	lcLibraryPrimitive* mDependency = nullptr; // Active include, protected by mPrimitiveMutex.
	bool mStud;
	bool mStudStyle;
	bool mSubFile;
	lcLibraryMeshData mMeshData;
	QString mLoadError;
};

// Coordinates asset sources, loading, settings and shared render buffers.
// Piece/texture managers own identities and references; the loader owns pending work.
// Acquisition, scheduling and publication run on the UI thread; workers use source snapshots.
class lcPiecesLibrary : public QObject
{
	Q_OBJECT

public:
	lcPiecesLibrary(lcStudStyle StudStyle, bool StudCylinderColorEnabled);
	~lcPiecesLibrary();

	lcPiecesLibrary(const lcPiecesLibrary&) = delete;
	lcPiecesLibrary(lcPiecesLibrary&&) = delete;
	lcPiecesLibrary& operator=(const lcPiecesLibrary&) = delete;
	lcPiecesLibrary& operator=(lcPiecesLibrary&&) = delete;

	// Both load methods reject replacement while any asset references remain.
	// Replaces the current library with an archive or directory and initializes its metadata.
	// OfficialLibrary enables archive update checks; directories remain excluded.
	bool Load(const QString& LibraryPath, bool ShowProgress, bool OfficialLibrary);

	// Loads the bundled fallback library and its default settings.
	bool LoadBuiltinPieceLibrary();

	// Resolves a file path relative to the library directory without opening it.
	QString GetLibraryFilePath(const QString& FileName) const
	{
		return mLibraryDir.absoluteFilePath(FileName);
	}

	// External tools need a filesystem directory or the original archive path. The built-in library has neither.
	QString GetLibraryDirectory() const
	{
		if (mSources.empty() || mLibraryDir.path().startsWith(QLatin1Char(':')))
			return QString();

		return mLibraryDir.absolutePath();
	}

	QString GetLibraryPath() const
	{
		return mArchiveFileName.isEmpty() ? GetLibraryDirectory() : mLibraryDir.absoluteFilePath(mArchiveFileName);
	}

	// Returns the official archive count for update checks, or zero for custom/directory libraries.
	int GetOfficialPieceCount() const
	{
		return mOfficialPieceCount;
	}

	// False if there is no shadow.bin file next to the library. The connections that come with LeoCAD are used then, which only have
	// some of the studs and don't know the lower side of most parts.
	bool HasConnectionLibrary() const
	{
		return mHasConnectionLibrary;
	}

	// Remembers how library parts look in a mirror until the library is replaced.
	lcPartMirrorCache& GetPartMirrorCache();

	// Returns the numbers of other catalogs that the header of a library part has. Reads the file the first time, and remembers the result until the library is replaced.
	const lcPartKeywords& GetPartKeywords(const lcPieceData* PieceData);

	// Returns the BrickLink numbers of all parts that have some. The first call reads the headers of all parts, which takes a few seconds.
	std::vector<std::pair<QString, const lcPieceData*>> GetBrickLinkNumbers();

	// Returns the part that has the shape of a part that was moved to another number, or null.
	const lcPieceData* FindMovedPart(const lcPieceData* PieceData);

	// Returns the numbers of the sets that are in the keywords of a part. They are never complete, and most ordinary parts have none.
	QStringList FindPartSets(const lcPieceData* PieceData);

	// Reloads the configured colors and updates the loading mesh.
	void LoadColors();

	lcStudStyle GetStudStyle() const
	{
		return mStudStyle;
	}

	// Drains running workers before changing settings; queues replacement meshes asynchronously.
	void UpdateStudStyleAndColors(lcStudStyle StudStyle, bool StudCylinderColorEnabled);

	// Normalizes case and slashes, preserving the piece name length limit.
	static std::string NormalizePieceDataName(const char* PieceName);

	// Returns true if a name can't be the path of a file in another folder, on any system.
	static bool IsPlainFileName(const QString& Name);

	// Returns the path of a file in the same folder or in one below it without the parts that aren't needed, or an empty string for all other paths.
	static QString GetRelativeFilePath(const QString& Name);
	static bool IsInFolder(const QString& FileName, const QString& Folder);
	bool HasTexture(const QString& TextureName, const std::vector<QString>& SearchDirectories, const lcEmbeddedDataLookup& EmbeddedData, bool CheckContents);
	// Returns true for the texture of a model that isn't looked for on the disk because its name isn't a plain file name.
	bool IsTextureNameRefused(const QString& TextureName, const lcEmbeddedDataLookup& EmbeddedData) const;

	// Returns a borrowed project identity, falling back to the library. No I/O or creation.
	lcPieceData* FindPieceData(const char* PieceName, Project* Project);

	// Resolves or creates an identity and returns one scoped reference; does not ensure readiness.
	// ProjectFileOnly rejects names already resolving to embedded models or library parts.
	lcPieceDataRef AcquirePieceData(const char* PieceName, Project* Project, lcAcquirePieceDataFlags Flags);

	// Creates or reuses a local identity and returns one scoped reference for the model.
	// Reused data is invalidated before returning.
	lcPieceDataRef AcquireModelPieceData(const char* PieceName, Project* Project, bool& Reused);

	// Renames the model identity and its index key, rejecting collisions in the same scope.
	bool RenameModelPieceData(lcPieceData* PieceData, const char* NewName);

	// Returns the rejected input entry without changing the registry, or nullptr on success.
	const lcModelPieceRename* RenameModelPieceDataBatch(Project* Owner, const std::vector<lcModelPieceRename>& Renames, const std::set<lcPieceData*>& Removed);

	// Rechecks an external/missing identity against the project directory; returns whether it changed.
	bool RemapProjectPieceData(lcPieceData* PieceData, const QString& ProjectDirectory, bool IsPreview);

	// Removes unreferenced non-library identities.
	void RemoveTemporaryPieceData();

	// Detaches the project's borrowed index and deletes its unreferenced local identities.
	void ReleaseProjectPieceData(Project* OwnerProject);

	// Transfers registrations and borrowed indexes, preserving destination name collisions.
	void TransferProjectPieceData(Project* Source, Project* Destination);

	// Starts or promotes asynchronous loading. Adds no consumer references and never waits.
	// Priority controls scheduling only; the caller retains the identity while it needs the result.
	void RequestPieceDataLoad(lcPieceData* PieceData, lcLoadPriority LoadPriority);

	// Starts or promotes loading, then waits. Adds no consumer references; false means failure/cancellation.
	// Does not traverse container children or wait for per-instance synth geometry.
	bool WaitForPieceData(const lcPieceDataRef& PieceDataRef);
	bool WaitForPieceData(const std::vector<lcPieceDataRef>& PieceDataRefs);

	// Also settles container children/synths and updates bounds; the caller retains the identity.
	bool EnsurePieceDataAssetsReady(const lcPieceDataRef& PieceData);

	// Obsoletes pending work and resets readiness without acquiring a reference.
	void InvalidatePieceDataLoad(lcPieceData* PieceData);

	// Invalidates the model mesh, releases old geometry and requests an asynchronous rebuild.
	void RebuildModelPieceData(lcPieceData* PieceData);

	// Sparse diagnostics; an empty error does not imply readiness.
	void SetPieceDataLoadError(const lcPieceData* PieceData, QString Error);
	QString GetPieceDataLoadError(const lcPieceData* PieceData) const;
	void ClearPieceDataLoadError(const lcPieceData* PieceData);

	// Resolves or creates a texture and returns one scoped reference without decoding or uploading.
	lcTextureRef AcquireTexture(const char* TextureName, Project* CurrentProject, bool SearchProjectFolder);
	lcTextureRef AcquireTexture(const char* TextureName, const std::vector<QString>& SearchDirectories, const lcEmbeddedDataLookup& EmbeddedData, lcFileSource& Source);

	// Starts or promotes asynchronous loading; the caller retains the texture. Never waits.
	void RequestTextureLoad(lcTexture* Texture, lcLoadPriority LoadPriority);

	// Starts or promotes loading, then waits for settlement; the caller retains the texture.
	bool WaitForTexture(const lcTextureRef& TextureRef);

	// Replaces pending generation for this instance; snapshots control points for workers.
	void RequestSynthMesh(lcPiece* Piece);

	// Cancels pending generation and removes the instance's diagnostic entry.
	void CancelSynthMesh(lcPiece* Piece);

	// Promotes and waits for queued generations; false means missing or outdated generated geometry.
	// Call RequestSynthMesh() to start a generation; keep the instances alive through the wait.
	bool WaitForSynthMeshes(const std::vector<lcPiece*>& Pieces);

	// Returns the last generation error; an empty error does not imply readiness.
	QString GetSynthMeshError(const lcPiece* Piece) const;

	// Returns a borrowed library snapshot in name order. Caller prevents identity teardown.
	std::vector<lcPieceData*> GetParts() const;

	// Matches library-part descriptions against category keywords.
	bool PieceDataInCategory(lcPieceData* PieceData, const char* CategoryKeywords) const;

	// Fills borrowed category entries, optionally grouping patterned pieces under their parent.
	void GetCategoryEntries(int CategoryIndex, bool GroupPieces, std::vector<lcPieceData*>& SinglePieces, std::vector<lcPieceData*>& GroupedPieces);
	void GetCategoryEntries(const char* CategoryKeywords, bool GroupPieces, std::vector<lcPieceData*>& SinglePieces, std::vector<lcPieceData*>& GroupedPieces);

	// Returns borrowed visible track parts compatible with the connection type.
	std::vector<lcPieceData*> GetVisibleTrainTrackParts(const lcTrainTrackConnectionType& ConnectionType) const;

	// Resolves normalized library IDs, preserving input order and duplicates; missing IDs are skipped.
	std::vector<lcPieceData*> GetPartsFromSet(const std::vector<std::string>& PartIds) const;

	// Returns the library index key, or an empty string for an unregistered/local identity.
	std::string GetPartId(const lcPieceData* PieceData) const;

	// Queries primitive sources; FindPrimitive() returns a borrowed entry.
	lcLibraryPrimitive* FindPrimitive(const char* Name) const;

	// Loads shared primitive data, waiting for another worker when necessary.
	lcResult<void> LoadPrimitive(lcLibraryPrimitive* Primitive);

	// Opens an owned include on the reading thread, positioned at zero, or returns an error.
	// Piece lookup preserves official-first search order; callers decide whether missing includes are fatal.
	lcResult<lcOpenedLibraryFile> OpenPrimitiveFile(const lcLibraryPrimitive* Primitive) const;
	lcResult<lcOpenedLibraryFile> OpenPieceDataFile(const char* PieceName) const;

	// Reads a normalized entry from the optional bundled connection archive.
	QString GetConnectionPath(const lcFileSource& Source) const;
	bool ReadConnectionFile(const QString& FileName, lcMemFile& File) const;

	// Worker builds poll this shutdown flag without consulting live UI state.
	bool ShouldCancelLoading() const
	{
		return mCancelLoading.load();
	}

	// Returns the library-owned asynchronous thumbnail service.
	lcThumbnailManager* GetThumbnailManager() const
	{
		return mThumbnailManager.get();
	}

	// Rebuilds shared mesh buffers when dirty, using the supplied render context.
	void UpdateBuffers(lcContext* Context);

	// Returns borrowed read-only references to the shared vertex and index buffers.
	std::pair<const lcVertexBuffer&, const lcIndexBuffer&> GetBuffers() const
	{
		return { mVertexBuffer, mIndexBuffer };
	}

	// Returns the borrowed placeholder mesh for pending or failed piece geometry.
	lcMesh* GetLoadingMesh() const;

	// Returns private decoded pixels/errors without GL upload or publication.
	lcTextureBuildResult BuildTextureData(const lcFileSource& Source);

signals:
	void AssetStatusChanged(lcPieceData* PieceData);
	void PartLoaded(lcPieceData* PieceData);
	void PartLoadFailed(lcPieceData* PieceData, const QString& Error);
	void GeneratedMeshSettled(const lcPiece* Piece);
	void ColorsLoaded();
	void StudStyleChanged();

protected:
	friend class lcAssetLoader;
	template<typename T> friend class lcAssetRef;

	bool CanReplaceLibrary() const;

	// Drains the loader and clears pieces before sources, textures and archives.
	// Consumers must release references before teardown; the library remains alive during callbacks.
	void Unload();

	// Internal retain/release primitives for scoped references. Retaining never starts work.
	// Piece release also lets the loader cancel unused queued work.
	void AddPieceDataReference(lcPieceData* PieceData);
	void ReleasePieceData(lcPieceData* PieceData);
	void AddTextureReference(lcTexture* Texture);
	void ReleaseTexture(lcTexture* Texture);

	// Snapshots live piece/model sources on the UI thread for a private worker build.
	lcPieceSourceSnapshot SnapshotPieceDataSource(const lcPieceData* PieceData) const;

	// Returns a converted private mesh or an error without publishing asset state.
	lcPieceBuildResult BuildPieceData(const lcPieceSourceSnapshot& Source);

	// Serializes geometry on the UI thread; compression and atomic writes run in the global pool.
	void SaveBuiltPieceDataCache(const lcPieceSourceSnapshot& Source, lcMesh& Mesh, const lcConnections& Connections = lcConnections());

	// The loader calls this only when cancelling the current request, before releasing its hold.
	void PieceDataLoadCancelled(lcPieceData* PieceData);

	// Publishes current results on the UI thread; the loader rejects stale requests first.
	// A successful piece result may have no mesh when its geometry is empty.
	bool PublishPieceDataMesh(lcPieceData* PieceData, std::unique_ptr<lcMesh> Mesh, lcConnections Connections, QString Error);
	bool PublishSynthMesh(lcPiece* Piece, std::unique_ptr<lcMesh> Mesh, QString Error);

	// Applies decoded pixels or a decode failure; upload scheduling and retries stay in the loader.
	void PublishTexture(lcTexture* Texture, lcTextureBuildResult Result);

	// Opens a resolved source on the reading thread, positioned at zero.
	// Caller owns the file; archive replacement requires draining workers first.
	lcResult<std::unique_ptr<lcFile>> OpenFile(const lcFileSource& Source) const;

	// Loads an external project, rejecting recursive include cycles.
	lcResult<Project*> LoadExternalProject(const QFileInfo& FileInfo, bool Preview, bool DeferModelMeshRequests);

	// Discovers source entries before workers consume their metadata.
	void LoadConnectionArchive();
	bool OpenArchive(const QString& FileName, lcZipFileType ZipFileType);
	bool OpenArchive(std::unique_ptr<lcFile> File, lcZipFileType ZipFileType);
	bool OpenDirectory(const QDir& LibraryDir, bool ShowProgress);

	// Initializes descriptions from source files and compatible description caches.
	void ReadArchiveDescriptions(const QString& OfficialFileName, const QString& UnofficialFileName);
	void ReadDirectoryDescriptions(const QFileInfoList (&FileLists)[static_cast<int>(lcLibraryFolderType::Count)], bool ShowProgress);

	enum class CacheType : quint32
	{
		Archive = 0x0001,
		Directory = 0x0002
	};

	struct lcArchiveCheckSum
	{
		qint64 OfficialSize;
		qint64 OfficialLastModified;
		qint64 UnofficialSize;
		qint64 UnofficialLastModified;
		quint32 ConnectionCrc = 0;
		quint32 ConnectionEntryCount = 0;
	};

	// Reads/writes Qt-compressed caches with version, size and payload checksum validation.
	// Check parts archive sizes and timestamps, plus the connection index CRC and entry count.
	bool ReadCacheFile(const QString& FileName, lcMemFile& CacheFile, CacheType Type);
	static bool WriteCacheFile(const QString& FileName, const lcMemFile& CacheFile, CacheType Type, const lcArchiveCheckSum& ArchiveCheckSum);

	// Restores/saves descriptions and patterned parent IDs in library index order.
	bool LoadCacheIndex(const QString& FileName);
	bool SaveArchiveCacheIndex(const QString& FileName);

	// Builds primitive data after dependency tracking selects this worker as its loader.
	lcResult<void> LoadPrimitiveData(lcLibraryPrimitive* Primitive);

	static bool IsStudPrimitive(const char* FileName);
	static bool IsStudStylePrimitive(const char* FileName);
	static qint32 MeshCacheSettingsKey(lcStudStyle StudStyle, bool StudCylinderColorEnabled);

	// Updates placeholder colors and the active stud-style source after settings change.
	void UpdateLoadingMeshColors();
	void UpdateStudStyleSource();

	// Resolves embedded, project and library texture sources on the UI thread.
	static QString FindProjectTextureFile(const QString& ProjectPath, const QString& Folder, const QString& TextureName);
	static std::shared_ptr<const lcEmbeddedData> FindEmbeddedTexture(const QString& TextureName, const lcEmbeddedDataLookup& EmbeddedData);
	lcFileSource FindLibraryTexture(const QString& TextureName) const;
	lcFileSource ResolveTextureSource(const char* TextureName, const std::vector<QString>& SearchDirectories, const lcEmbeddedDataLookup& EmbeddedData, QString& ProjectPath);

	// Defers repacking until work settles, then marks buffers dirty and refreshes views.
	void ScheduleBufferRepack();

	void ReleaseBuffers();

	using DirectoryFilePaths = std::unordered_map<const lcPieceData*, QString>;

	// Classifies descriptions, decorations and alias parents after all parts are registered.
	// Directory paths are temporary discovery metadata; archive entries use their stored indices.
	void ClassifyPieces(const DirectoryFilePaths& FilePaths);
	static std::string ReadAliasTarget(lcFile& File);

	// Description cache strings are bounded to the piece name/description length limit.
	static bool ReadIndexString(lcMemFile& File, std::string& String);
	static bool WriteIndexString(lcMemFile& File, const std::string& String);

	// Library directory, archive readers and primitive sources; workers drain before replacement or teardown.
	QDir mLibraryDir;
	QString mArchiveFileName;
	std::unique_ptr<lcZipFile> mZipFiles[static_cast<int>(lcZipFileType::Count)];
	std::unique_ptr<lcZipFile> mConnectionZipFile;
	std::map<QString, quint32> mConnectionArchiveEntries;
	std::vector<std::unique_ptr<lcLibrarySource>> mSources;
	bool mHasUnofficial;
	bool mHasConnectionLibrary = false;
	bool mReplacingLibrary = false;

	// Captured before unofficial additions/overrides; custom libraries skip update checks.
	int mOfficialPieceCount = 0;

	// Settings captured by worker source snapshots and mesh cache keys.
	lcStudStyle mStudStyle;
	bool mStudCylinderColorEnabled;

	// Identity managers and asynchronous services. Unload() clears them in dependency order.
	std::unique_ptr<lcPieceManager> mPieceManager;
	std::unique_ptr<lcTextureManager> mTextureManager;
	std::unique_ptr<lcAssetLoader> mAssetLoader;
	std::unique_ptr<lcThumbnailManager> mThumbnailManager;
	std::unique_ptr<lcPartMirrorCache> mPartMirrorCache;
	std::unordered_map<const lcPieceData*, lcPartKeywords> mPartKeywords;

	// UI-thread live synth instances and their last generation errors (empty on success or retry).
	// Instances unregister before destruction; the library does not own them.
	std::unordered_map<lcPiece*, QString> mSynthPieces;

	// Active dependency edges include both nested loads and waits on other workers.
	QMutex mPrimitiveMutex;
	QWaitCondition mPrimitiveLoaded;
	std::unordered_map<QThread*, std::vector<lcLibraryPrimitive*>> mPrimitiveLoadStacks;

	// Normalized texture names mapped to disk paths or archive entry indices.
	std::map<QString, QString> mTextureDiskEntries;
	std::map<QString, int> mTextureArchiveEntries[static_cast<int>(lcZipFileType::Count)];

	// Cache location and official/unofficial/connection archive size/timestamp validation data.
	QString mCachePath;
	lcArchiveCheckSum mArchiveCheckSum{};
	std::vector<QFuture<void>> mCacheWrites;

	// Shared GPU buffers, placeholder geometry and deferred repacking state.
	lcVertexBuffer mVertexBuffer;
	lcIndexBuffer mIndexBuffer;
	bool mBuffersDirty;
	std::unique_ptr<lcMesh> mLoadingMesh;
	bool mStreamingBuffersPending = false;
	bool mBufferRepackScheduled = false;

	// Shutdown flag polled by workers while the UI thread drains outstanding builds.
	std::atomic_bool mCancelLoading = false;
};
