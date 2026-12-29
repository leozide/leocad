#pragma once

#include "lc_handletarget.h"
#include "lc_math.h"
#include "lc_assettypes.h"
#include "lc_background.h"
#include "lc_commands.h"
#include "lc_instructionsdata.h"
#include "lc_modelmirror.h"
#include "lc_objectproperty.h"
#include "lc_piecelist.h"
#include "lc_placement.h"
#include "lc_result.h"

enum class lcGeometryBoundsMode
{
	IncludeFallback,
	AvailableOnly
};

enum class lcEditMode
{
	Interactive,
	Batch
};

enum class lcModelSaveMode
{
	Document,
	CompletedModel
};

enum class lcFindReplaceAction
{
	FindNext, // Select the next matching piece.
	FindPrevious, // Select the previous matching piece.
	FindAll, // Select all matching pieces.
	ReplaceNext, // Replace the focused match and select the next match.
	ReplaceAll // Replace all matching pieces.
};

enum class lcPieceEditType
{
	Add,
	Move,
	SetPosition,
	SetRotation,
	Rotate,
	SetColor,
	SetPieceData,
	SetStep,
	Remove,
	Group,
	Ungroup,
	Mirror
};

enum class lcCameraProjection;
struct lcDecoratedPart;
struct lcSetInventoryItem;
struct lcFindReplaceParams;
struct lcModelHistoryEditState;
struct lcGroupHistoryState;
struct lcPieceHistoryState;
struct lcCameraHistoryState;
struct lcLightHistoryState;
struct lcTrainTrackSnapContext;
template<typename StateType> class lcObjectHistory;
class lcModelHistory;
class lcModelHistoryEdit;
class lcModelHistoryProperties;
enum class lcModelChange;
class lcRenderTarget;
enum class lcModelHistoryEditMerge;

#define LC_SEL_NO_PIECES                0x0001 // No pieces in model
#define LC_SEL_PIECE                    0x0002 // At least 1 piece selected
#define LC_SEL_CAMERA                   0x0004 // At least 1 camera selected
#define LC_SEL_LIGHT                    0x0008 // At least 1 light selected
#define LC_SEL_SELECTED                 0x0010 // At least 1 object selected
#define LC_SEL_UNSELECTED               0x0020 // At least 1 piece unselected
#define LC_SEL_HIDDEN                   0x0040 // At least one piece hidden
#define LC_SEL_HIDDEN_SELECTED          0x0080 // At least one piece selected is hidden
#define LC_SEL_VISIBLE_SELECTED         0x0100 // At least one piece selected is not hidden
#define LC_SEL_GROUPED                  0x0200 // At least one piece selected is grouped
#define LC_SEL_FOCUS_GROUPED            0x0400 // Focused piece is grouped
#define LC_SEL_CAN_GROUP                0x0800 // Can make a new group
#define LC_SEL_MODEL_SELECTED           0x1000 // At least one model reference is selected
#define LC_SEL_CAN_ADD_CONTROL_POINT    0x2000 // Can add control points to focused piece
#define LC_SEL_CAN_REMOVE_CONTROL_POINT 0x4000 // Can remove control points from focused piece
#define LC_SEL_TRAIN_TRACK_VISIBLE      0x8000 // Focused piece has train track connections

enum class lcSelectionMode
{
	Single,
	Piece,
	Color,
	PieceColor,
	Adjacent,
	Connected
};

enum class lcTransformType
{
	First,
	AbsoluteTranslation = First,
	RelativeTranslation,
	AbsoluteRotation,
	RelativeRotation,
	Count
};

enum class lcModelTransformFlag
{
	None = 0,
	Relative = 1 << 0,
	RotatePivotPoint = 1 << 1,
	Checkpoint = 1 << 2,
	FirstMove = 1 << 3
};

Q_DECLARE_FLAGS(lcModelTransformFlags, lcModelTransformFlag)
Q_DECLARE_OPERATORS_FOR_FLAGS(lcModelTransformFlags)

// Stored insertion previews own their definitions; lcPlacementPieceInfo remains borrowed.
struct lcPreviewInsertPieceInfo
{
	explicit lcPreviewInsertPieceInfo(const lcPlacementPieceInfo& Info)
		: PieceData(Info.PieceData), Transform(Info.Transform), ColorIndex(Info.ColorIndex)
	{
	}

	lcPieceDataRef PieceData;
	lcMatrix44 Transform;
	int ColorIndex;
};

struct lcModelPieceRename
{
	lcPieceData* PieceData;
	QString OldName;
	QString NewName;
};

struct lcStepLinePiece;
class lcStepLineWriter;

// A change made by lcModel::EditPieces(), only the members that the type needs are used.
struct lcPieceEdit
{
	lcPieceEditType Type;
	std::vector<lcPiece*> Pieces; // Existing pieces to change, not used by Add.
	lcPieceDataRef PieceData; // Add and SetPieceData.
	QString PieceId; // File name for Add and SetPieceData.
	quint32 ColorCode = 16; // Add and SetColor.
	lcStep Step = 1; // Add and SetStep.
	lcVector3 Position = lcVector3(0.0f, 0.0f, 0.0f); // Position for Add and SetPosition, distance for Move, center for Rotate, a point on the plane for Mirror.
	lcMatrix33 Rotation = lcMatrix33Identity(); // Orientation for Add and SetRotation, relative rotation for Rotate.
	bool RotateInPlace = false; // Rotate each piece around its own origin and ignore the center.
	lcVector3 Normal = lcVector3(1.0f, 0.0f, 0.0f); // Direction that Mirror flips.
	bool Copy = false; // Mirror copies of the pieces and keep the originals.
	bool MirrorAtCenter = false; // Mirror the pieces around their center and ignore the position.
	QString GroupName; // Add and Group, created if it doesn't exist. Add ignores it if empty and Group creates a name.
};

// Used by lcModel::EditPieces() to change the order of the pieces only once.
struct lcPieceEditState
{
	std::vector<lcPiece*> NewPieces;
	std::unordered_map<const lcPiece*, size_t> PieceOrder; // Order of the pieces that have the same step, empty if it didn't change.
	std::vector<lcPiece*> MovedPieces; // Pieces with another step that are still at their old place in the list, can have duplicates.
	size_t NextOrder = 0;
	lcMirrorResult MirrorResult;
};

struct lcModelAssetSourceState
{
	std::vector<QString> Directories;
	bool PreferCurrentDirectory;
};

struct lcModelPieceLine
{
	int ColorCode = 0;
	std::array<float, 12> Numbers = {}; // The position and the matrix.
	QString PartName;
};

class lcModelProperties
{
public:
	void LoadDefaults();
	void SaveDefaults();

	bool operator==(const lcModelProperties& Properties) const
	{
		if (mFileName != Properties.mFileName || mModelName != Properties.mModelName || mAuthor != Properties.mAuthor ||
			mDescription != Properties.mDescription || mComments != Properties.mComments)
			return false;

		if (mAmbientColor != Properties.mAmbientColor)
			return false;

		return true;
	}

	bool operator!=(const lcModelProperties& Properties) const
	{
		return !(*this == Properties);
	}

	void SaveLDraw(QTextStream& Stream) const;
	bool ParseLDrawHeader(QString Line, bool FirstLine);
	void ParseLDrawLine(QTextStream& Stream);

	// The description as it's saved after the 0 of the first line: always a single line, and with a comment mark if it would be read as a command.
	QString GetDescriptionLine() const;

	QString mFileName;
	QString mDescription;
	QString mModelName;
	QString mAuthor;
	QString mComments;

	lcVector3 mAmbientColor;
};

class lcPOVRayOptions
{
public:
	void ParseLDrawLine(QTextStream& LineStream);
	void SaveLDraw(QTextStream& Stream) const;

	bool UseLGEO = false;
	bool ExcludeFloor = false;
	bool ExcludeBackground = false;
	bool NoReflection = false;
	bool NoShadow = false;
	int FloorAxis = 1;
	float FloorAmbient = 0.4f;
	float FloorDiffuse = 0.4f;
	lcVector3 FloorColor = lcVector3(0.8f,0.8f,0.8f);
	QString HeaderIncludeFile;
	QString FooterIncludeFile;
};

struct lcModelHistoryEntry
{
	std::unique_ptr<lcModelHistory> History;
	QString Description;
	quint64 Revision = 0;
};

class lcModel : public lcHandleTarget
{
public:
	lcModel(const QString& FileName, Project* Project, bool Preview);
	~lcModel();

	lcModel(const lcModel&) = delete;
	lcModel(lcModel&&) = delete;
	lcModel& operator=(const lcModel&) = delete;
	lcModel& operator=(lcModel&&) = delete;

	Project* GetProject() const
	{
		return mProject;
	}

	void SetProject(Project* Project, bool PreserveAssetDirectory);
	void PreserveAssetSourceDirectory(const QString& Directory, bool PreferCurrentDirectory);
	lcModelAssetSourceState GetAssetSourceState() const;
	void RestoreAssetSourceState(const lcModelAssetSourceState& State);
	std::vector<QString> GetAssetSearchDirectories() const;

	bool IsModified() const;
	void SetSaved();

	bool GetPieceWorldMatrix(lcPiece* Piece, lcMatrix44& ParentWorldMatrix) const;
	bool IncludesModel(const lcModel* Model) const;
	bool ReferencesModel(const lcModel* Model, const std::map<std::string, const lcModel*>& Replacements) const;
	void CreatePieceData(Project* Project);
	bool RebindPieceData(lcPieceData* Previous, lcPieceData* Replacement);
	void UpdatePieceData(std::vector<lcModel*>& UpdatedModels);
	void QueueMeshBuild();
	void UpdateAllViews() const;
	void UpdateReferencedModels() const;
	std::vector<lcPieceDataRef> GetRequiredPieceData() const;
	std::vector<lcPiece*> GetRequiredSynthPieces() const;
	void WaitForAssets() const;

	// Adds the connections of a part, or of the visible parts of a submodel, with their places.
	static void AddPartConnections(const lcPieceData* PieceData, const lcMatrix44& World, std::vector<std::pair<const lcConnections*, lcMatrix44>>& Shapes);
	lcResult<void> EnsureAssetsReady() const;

	lcPieceData* GetPieceData() const
	{
		return mPieceData.Get();
	}

	const std::vector<std::unique_ptr<lcPiece>>& GetPieces() const
	{
		return mPieces.GetPieces();
	}

	const lcPieceList& GetPieceList() const
	{
		return mPieces;
	}

	// Used to draw this model in large projects.
	lcModelProxy& GetProxy() const;

	// Returns true if this model has so many pieces that only approximate sizes are calculated and the views don't draw all details.
	bool IsLarge() const;

	const std::vector<std::unique_ptr<lcCamera>>& GetCameras() const
	{
		return mCameras;
	}

	const std::vector<std::unique_ptr<lcLight>>& GetLights() const
	{
		return mLights;
	}

	const std::vector<std::unique_ptr<lcGroup>>& GetGroups() const
	{
		return mGroups;
	}

	const lcModelProperties& GetProperties() const
	{
		return mProperties;
	}

	const lcPOVRayOptions& GetPOVRayOptions() const
	{
		return mPOVRayOptions;
	}

	void SetFileName(const QString& FileName)
	{
		if (mProperties.mModelName == mProperties.mFileName)
			mProperties.mModelName = FileName;
		mProperties.mFileName = FileName;
		mHasExplicitFileName = true;
	}

	bool HasExplicitFileName() const
	{
		return mHasExplicitFileName;
	}

	const QString& GetFileName() const
	{
		return mProperties.mFileName;
	}

	void SetDescription(const QString& Description)
	{
		mProperties.mDescription = Description;
	}

	// For new models, see SetInstructionsDataAction for the other ones.
	void SetInstructionsData(const lcInstructionsModelData& Data)
	{
		mInstructionsData = Data;
	}

	const lcInstructionsModelData& GetInstructionsData() const
	{
		return mInstructionsData;
	}

	const QStringList& GetFileLines() const
	{
		return mFileLines;
	}

	bool HasDirectGeometry() const
	{
		return mHasDirectGeometry;
	}

	// Returns true if this is a part that is drawn in the project instead of a model that is made of parts.
	bool IsInlinePart() const;
	// Returns the part of the library that was decorated to make this one, or nullptr. The file can have anything there, so it's only a hint.
	const lcPieceData* GetBasePart() const;

	// Parts that were made with a picture in LeoCAD can be replaced with another one, even if their text was changed since then.
	bool IsDecoratedPart() const
	{
		return mDecoratedPart || GetBasePart();
	}

	void SetDecoratedPart()
	{
		mDecoratedPart = true;
	}

	// What the part had when it was made in this session, see Project::GetUnusedDecoratedParts(). Empty for all other models.
	const QStringList& GetDecoratedPartLines() const
	{
		return mDecoratedPartLines;
	}

	void SetDecoratedPartLines(const QStringList& Lines)
	{
		mDecoratedPartLines = Lines;
	}

	lcStep GetLastStep() const; // The last one that has something.
	lcStep GetStepCount() const; // With the current step, which can be an empty one at the end.

	lcStep GetCurrentStep() const
	{
		return mCurrentStep;
	}
	void SetCurrentStep(lcStep Step, bool UpdateUI);

	void ShowFirstStep();
	void ShowLastStep();
	void ShowPreviousStep();
	void ShowNextStep();
	void InsertStepAction(lcStep Step);
	void SetInstructionsDataAction(const lcInstructionsModelData& Data, const QString& Description);
	void RemoveStepAction(lcStep Step);

	void LoadEditHistoryState(const lcModelHistoryEditState& HistoryState);
	void LoadModelPropertiesState(const lcModelProperties& ModelProperties);

	// Place and focus a piece using the current UI settings and record the action.
	lcPiece* AddPieceAction(lcPieceData* PieceData, quint32 Section);

	// Take ownership without starting an edit or changing selection. Pieces follow
	// existing pieces at the same step. Cameras and lights get unique names.
	void AddPiece(std::unique_ptr<lcPiece> Piece);
	void AddPieces(std::vector<std::unique_ptr<lcPiece>> Pieces);
	void AddCamera(std::unique_ptr<lcCamera> Camera);
	void AddLight(std::unique_ptr<lcLight> Light);

	// The function must not read the list of pieces.
	bool RemoveObjects(const std::function<bool(const lcObject&)>& Matches);
	void DeleteSelectedObjects();
	void ResetSelectedPiecesPivotPoint();

	// Moves the pivot point to a connection between the selected pieces and the other ones, or to the next one if it's already there.
	// Returns the number of connections with different axes.
	size_t SetSelectedPiecesPivotToConnection();
	void ShowSelectedPiecesPivotToConnection();

	// The tools always use the pivot point at a connection, and turn all selected pieces around it, no matter what the options for transforms are.
	// This ends when another piece gets the focus, the pivot point is reset, or the user changes these options.
	bool UsesConnectionPivot() const;
	void ClearConnectionPivot();
	bool IsTransformRelative() const;
	bool IsTransformSeparate() const;
	void RemoveSelectedObjectsKeyFrames();
	void InsertControlPoint();
	void RemoveFocusedControlPoint();
	void FocusNextTrainTrack();
	void FocusPreviousTrainTrack();
	void RotateFocusedTrainTrack(int Direction);
	void ShowSelectedPiecesEarlier();
	void ShowSelectedPiecesLater();
	void InsertStepAndMoveSelectedPieces(lcStep Step);
	void SetPieceSteps(const std::vector<std::pair<lcPiece*, lcStep>>& PieceSteps);

	// Replaces all steps with the ones of a lcStepSuggestion, which has one for each piece in the order of the model, and shows the last step. Returns false if the model already has these steps.
	bool SetSuggestedStepsAction(const std::vector<lcStep>& Steps);

	// The number of ROTSTEP lines that are saved.
	size_t GetStepRotationCount() const;

	// The number of ROTSTEP lines that these steps would remove from the file, because several of their steps become one.
	size_t GetRemovedStepRotations(const std::vector<lcStep>& Steps) const;

	// The data for the building instructions that SetSuggestedStepsAction() would remove.
	lcInstructionsRemovedData GetRemovedInstructions(const std::vector<lcStep>& Steps) const;

	void RenamePieces(const std::vector<lcModelPieceRename>& Renames);
	// Adds the normalized names of the parts that undo and redo can bring back.
	void AddHistoryPieceNames(std::set<std::string>& Names) const;

	// Updates the names of submodels that are shown as callouts in the instructions, also for undo. Returns the names of the ones that were removed because the submodel was deleted.
	QStringList RenameCallouts(const std::vector<lcInstructionsRename>& Renames);

	void SetPOVRayIncludeFiles(const QString& HeaderIncludeFile, const QString& FooterIncludeFile)
	{
		mPOVRayOptions.HeaderIncludeFile = HeaderIncludeFile;
		mPOVRayOptions.FooterIncludeFile = FooterIncludeFile;
	}

	// Applies all edits in order as a single undo step and returns the new pieces. The edits must be valid: they can't use a piece after removing it,
	// and can't reference a model that includes this one. Nothing is added to the undo history if the edits don't change anything.
	// The mirror result can be null.
	std::vector<lcPiece*> EditPieces(const std::vector<lcPieceEdit>& Edits, const QString& Description, lcMirrorResult* MirrorResult);

	// Replaces the part of the pieces with a decorated one, which is added to the project. This is one undo step, but the part stays in the project.
	lcResult<void> DecoratePieces(const std::vector<lcPiece*>& Pieces, const lcDecoratedPart& Part);

	// Mirrors the selected pieces, or selected copies of them, as a single undo step.
	lcMirrorResult MirrorSelectedPieces(const lcVector3& Normal, const lcVector3& Point, bool Copy);

	// Center of some pieces, rounded to keep them on the grid when they are mirrored there.
	lcVector3 GetMirrorCenter(const std::vector<lcPiece*>& Pieces) const;

	// Takes the contents of a model that isn't used anywhere. Keeps the name and identity of this model but clears its undo history.
	void ReplaceContents(lcModel& Source);

	void MoveSelectionToModel(lcModel* Model);
	void InlineSelectedModels();

	lcGroup* AddGroup(const QString& Prefix, lcGroup* Parent);
	lcGroup* GetGroup(const QString& Name, bool CreateIfMissing);
	void RemoveGroup(lcGroup* Group);
	void GroupSelection();
	void UngroupSelection();
	void AddSelectedPiecesToGroup();
	void RemoveFocusPieceFromGroup();
	void ShowEditGroupsDialog();

	void SaveLDraw(QTextStream& Stream, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode) const;
	// Can stop in the middle, see Project::ContinueLoad().
	lcResult<void> LoadLDraw(QIODevice& Device, Project* Project);
	lcResult<void> LoadLDraw(QIODevice& Device, Project* Project, int FirstLineNumber); // The number of the first line in the file, for messages.

	// Reads what is after the type in a line of type 1, from a stream of this line. Files and text from other places use the same rules.
	static lcResult<lcModelPieceLine> ParsePieceLine(const QString& Line, QTextStream& LineStream);
	bool LoadLDD(const QString& FileData);
	bool LoadInventory(const std::vector<lcSetInventoryItem>& SetInventory);
	void Merge(std::unique_ptr<lcModel> Other);

	void SetMinifig(const lcMinifig& Minifig);
	void SetPreviewPieceData(lcPieceData* PieceData, int ColorIndex);

	lcResult<void> Cut();
	lcResult<void> Copy();
	lcResult<void> Paste(bool PasteToCurrentStep);
	void DuplicateSelectedPieces();
	void PaintSelectedPieces();
	void UpdateTrainTrackConnections(lcPiece* TrackPiece, bool IgnoreSelected) const;
	quint64 GetCurrentHistoryRevision() const;
	quint64 GetCurrentHistoryHeadRevision() const;

	// Returns the revision of the change that redo brings back next, without the ones that only select something. Returns 0 if there is none.
	quint64 GetNextRedoRevision() const;

	// Return true if a change is still in the history, as one that was made or as one that was undone.
	bool HasUndoRevision(quint64 Revision) const;
	bool HasRedoRevision(quint64 Revision) const;
	void UpdateSelectedPiecesTrainTrackConnections();
	void SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>&& PreviewInsertPieceInfo);

	const std::vector<lcPreviewInsertPieceInfo>& GetPreviewInsertPieceInfo() const
	{
		return mPreviewInsertPieceInfo;
	}

	void GetScene(lcScene* Scene, const lcCamera* ViewCamera, lcStep Step, bool AllowHighlight, bool AllowFade, bool UseEditorVisibility) const;
	void AddSubModelRenderMeshes(lcScene* Scene, const lcMatrix44& WorldMatrix, int DefaultColorIndex, lcRenderMeshState RenderMeshState, bool ParentActive) const;
	QImage GetStepImage(int Width, int Height, lcStep Step) const;
	// Waits for the required assets and never shows messages. The camera must be a simple camera, it's only changed to show all pieces if Zoom is set.
	lcResult<QImage> RenderStepImage(bool Zoom, int Width, int Height, lcStep Step, lcCamera* Camera, const lcBackgroundOptions& Background, const lcRenderOptions& Options, lcRenderInfo* Info) const;
	// Empty inventory succeeds with a null image; rendering failures return an error.
	lcResult<QImage> GetPartsListImage(int MaxWidth, lcStep Step, quint32 BackgroundColor, QFont Font, QColor TextColor, bool KeepMissingParts) const;
	lcResult<void> SaveStepImages(const QString& BaseName, bool AddStepSuffix, int Width, int Height, lcStep Start, lcStep End, const lcBackgroundOptions& Background, const lcCamera* Camera) const;

	void RayTest(lcObjectRayTest& ObjectRayTest) const;
	void BoxTest(lcObjectBoxTest& ObjectBoxTest) const;
	bool SubModelMinIntersectDist(const lcVector3& WorldStart, const lcVector3& WorldEnd, float& MinDistance, lcPieceRayTest& PieceRayTest) const;
	bool SubModelBoxTest(const lcVector4 Planes[6]) const;
	void SubModelCompareBoundingBox(const lcMatrix44& WorldMatrix, lcVector3& Min, lcVector3& Max) const;
	void SubModelAddBoundingBoxPoints(const lcMatrix44& WorldMatrix, std::vector<lcVector3>& Points, lcGeometryBoundsMode Mode) const;

	bool HasPieces() const
	{
		return !mPieces.empty();
	}

	bool AnyPiecesSelected() const;
	bool AnyObjectsSelected() const;
	lcModel* GetFirstSelectedSubmodel() const;
	void GetSubModels(std::set<lcModel*>& SubModels) const;
	bool GetMoveRotateTransform(lcVector3& Center, lcMatrix33& RelativeRotation) const;
	bool CanRotateSelection() const;
	bool GetPieceFocusOrSelectionCenter(lcVector3& Center) const;
	lcVector3 GetSelectionOrModelCenter() const;
	bool GetFocusPosition(lcVector3& Position) const;
	lcObject* GetFocusObject() const;
	bool GetSelectionCenter(lcVector3& Center) const;
	lcBoundingBox GetAllPiecesBoundingBox() const;
	bool GetVisiblePiecesBoundingBox(lcVector3& Min, lcVector3& Max) const;
	std::vector<lcVector3> GetPiecesBoundingBoxPoints(lcGeometryBoundsMode Mode) const;
	std::vector<lcVector3> GetPiecesBoundingBoxPointsAtStep(lcStep Step, lcGeometryBoundsMode Mode) const;
	void GetPartsList(int DefaultColorIndex, bool ScanSubModels, bool AddSubModels, lcPartsList& PartsList) const;
	void GetPartsListForStep(lcStep Step, int DefaultColorIndex, lcPartsList& PartsList, bool Cumulative) const;
	void GetModelParts(const lcMatrix44& WorldMatrix, int DefaultColorIndex, std::vector<lcModelPartsEntry>& ModelParts) const;
	void GetSelectionInformation(int* Flags, std::vector<lcObject*>& Selection, lcObject** Focus) const;

	bool ClearSelectionAction();
	bool SetSelectionAndFocusAction(const std::vector<lcObject*>& Selection, lcObject* Focus, quint32 Section, lcSelectionMode SelectionMode);
	bool FocusOrDeselectObjectAction(lcObject* Object, uint32_t Section, lcSelectionMode SelectionMode);
	void SelectAllPiecesAction();
	void InvertPieceSelectionAction();
	bool AddToSelectionAction(const std::vector<lcObject*>& Objects);
	bool RemoveFromSelectionAction(const std::vector<lcObject*>& Objects);

	void HideSelectedPieces();
	void HideUnselectedPieces();
	void UnhideSelectedPieces();
	void UnhideAllPieces();

	void FindReplacePiece(const lcFindReplaceParams& Params, lcFindReplaceAction Action);

	// These do nothing and return an error if the project changed, and this model would contain itself or have too many levels of submodels.
	lcResult<void> Undo();
	lcResult<void> Redo();

	// The same, but show the error.
	void UndoAction();
	void RedoAction();
	bool CanUndo() const;
	bool CanRedo() const;
	QString GetUndoDescription() const;
	QString GetRedoDescription() const;

	lcVector3 SnapPosition(const lcVector3& Delta) const;
	lcVector3 SnapRotation(const lcVector3& Delta) const;
	lcMatrix33 GetRelativeRotation() const;

	const lcVector3& GetMouseToolDistance() const
	{
		return mMouseToolDistance;
	}

	bool GetMouseToolMovePositions(lcVector3& Start, lcVector3& End) const
	{
		if (!mMouseToolMovePositionValid)
			return false;

		Start = mMouseToolMoveStartPosition;
		End = mMouseToolMoveEndPosition;

		return true;
	}

	[[nodiscard]] bool BeginMouseTool(lcTool Tool, lcView* View);
	void EndMouseTool(lcTool Tool, lcView* View, bool Accept);
	bool InsertPieceToolClicked();
	void InsertCameraToolClicked(const lcVector3& Position);
	void InsertLightToolClicked(const lcVector3& Position, lcLightType LightType);
	void UpdateMoveTool(const lcVector3& Distance, bool AllowRelative, bool AlternateButtonDrag, bool Snap);
	void UpdateFreeMoveTool(lcPiece* MousePiece, const lcMatrix44& StartTransform, const lcPlacementResult& Placement, bool AlternateButtonDrag);
	void UpdateRotateTool(const lcVector3& Axis, float Angle, bool AlternateButtonDrag, bool Relative);
	void UpdateRotateTool(const lcMatrix33& RotationMatrix, bool AlternateButtonDrag, bool Relative);
	void UpdateScaleTool(const float Scale);
	void EraserToolClicked(lcObject* Object);
	void PaintToolClicked(lcObject* Object);
	void ColorPickerToolClicked(const lcObject* Object);
	void UpdateZoomTool(lcCamera* Camera, float Mouse);
	void UpdatePanTool(lcCamera* Camera, const lcVector3& Distance);
	void UpdateOrbitTool(lcCamera* Camera, const lcMatrix44& ModelToCamera, float MouseX, float MouseY);
	void UpdateRollTool(lcCamera* Camera, float Mouse);
	void ZoomRegionToolClicked(lcView* View, float AspectRatio, const lcVector3& Position, const lcVector3& TargetPosition, const lcVector3* Corners);
	void LookAt(lcCamera* Camera, const lcMatrix44& ModelToCamera);
	void MoveCamera(lcCamera* Camera, const lcVector3& Direction);
	void ZoomExtents(lcCamera* Camera, float Aspect, const lcMatrix44& WorldMatrix, lcGeometryBoundsMode Mode, bool AdjustFarPlane);
	void ZoomSelection(lcCamera* Camera, float Aspect, const lcMatrix44& WorldMatrix);
	void Zoom(lcCamera* Camera, float Amount, lcModelHistoryEditMerge ModelHistoryEditMerge);

	void MoveSelectedObjects(const lcVector3& Distance, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge)
	{
		MoveSelectedObjects(Distance, Distance, Flags, ModelHistoryEditMerge);

		if (!Flags.testFlag(lcModelTransformFlag::Checkpoint))
			UpdateTransformInterface();
	}

	void RotateSelectedObjects(const lcVector3& Angles, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge);
	void RotateSelectedObjects(const lcMatrix33& RotationMatrix, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge);
	void ScaleSelectedPieces(const float Scale);
	void TransformSelectedObjects(lcTransformType TransformType, const lcVector3& Transform);
	void SetObjectsKeyFrame(const std::vector<lcObject*>& Objects, lcObjectPropertyId PropertyId, bool KeyFrame);
	void SetSelectedPiecesColorIndex(int ColorIndex);
	lcResult<void> SetPieceStep(lcPiece& Piece, lcObjectPropertyId PropertyId, lcStep Step);
	lcResult<void> SetObjectTransform(lcPiece& Piece, const lcVector3* Position, const lcMatrix33* Rotation);
	lcResult<void> SetObjectTransform(lcLight& Light, const lcVector3* Position, const lcMatrix33* Rotation);
	lcResult<void> SetObjectTransform(lcCamera& Camera, const lcVector3* Position, const lcVector3* Target, const lcVector3* Up);
	void SetSelectedPiecesStepShow(lcStep Step);
	void SetSelectedPiecesStepHide(lcStep Step);

	bool BeginEdit(lcEditMode Mode = lcEditMode::Interactive, std::optional<bool> AddKeysOverride = std::nullopt);
	void EndEdit(const QString& Description);
	void CancelEdit();

	// Returns true while a mouse tool, a property editor or a batch of changes isn't finished.
	bool IsEditActive() const
	{
		return mEdit.has_value();
	}

	bool IsBatchEditActive() const;
	bool GetAddKeysForEdit() const;

	lcResult<void> SetObjectsProperty(const std::vector<lcObject*>& Objects, lcObjectPropertyId PropertyId, const QVariant& Value,
	                                  lcModelHistoryEditMerge Merge);
	void BeginPropertyEdit(lcObjectPropertyId PropertyId, uint32_t ObjectId);

	bool IsPropertyEditActive(lcObjectPropertyId PropertyId) const
	{
		return mEdit && mEdit->ActiveProperty == PropertyId;
	}

	bool IsEditingProperty() const
	{
		return mEdit && mEdit->ActiveProperty != lcObjectPropertyId::Count;
	}

	void EndPropertyEdit(lcObjectPropertyId PropertyId, bool Accept);

	// Returns true if the user is in a field for a property but didn't change it yet. The next change of the field begins a new edit.
	bool IsPropertyEditUnchanged() const;
	void DiscardUnchangedPropertyEdit();

	void SetCameraProjection(lcCamera* Camera, lcCameraProjection CameraProjection);

	void ShowPropertiesDialog();
	void ShowArrayDialog();
	void ShowMirrorDialog();
	void ShowDecorateDialog();
	void ShowSuggestStepsDialog();
	void ShowPartSetsDialog();
	void ShowMinifigDialog();
	void UpdateInterface();

private:
	void CompareBoundingBox(const lcPiece* Piece, const lcMatrix44& PieceWorldMatrix, lcVector3& Min, lcVector3& Max) const;
	void AddApproximateBoundingBoxPoints(const lcMatrix44& WorldMatrix, std::vector<lcVector3>& Points) const;

	bool IsInActiveProject() const;
	std::vector<lcPieceData*> UpdateReferencedPieceData() const;
	void UpdateHistoryActions() const;
	void UpdateHistoryInterface(bool UpdatePartsInUse) const;
	void UpdateTransformInterface() const;
	lcContext* PrepareStepImage(int Width, int Height, lcCamera* DefaultCamera, lcRenderTarget& Target) const;
	// Returns true if all pieces are the same at this step as in a model that uses this one.
	bool LooksLikeSubmodel(lcStep Step) const;
	QImage RenderStepImage(lcContext* Context, const lcCamera& Camera, lcRenderTarget& Target, lcStep Step, const lcBackgroundOptions& Background, const lcRenderOptions& Options, lcRenderInfo* Info) const;
	bool CanCopySelectedPieces(int CopyCount) const;
	// Shows a message if a piece can't be added because there would be too many levels of submodels.
	bool CanAddSubmodel(const lcPieceData* PieceData) const;

	void MoveSelectedObjects(const lcVector3& PieceDistance, const lcVector3& ObjectDistance, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge);
	void ApplyMoveTool(const lcVector3& Distance, const lcVector3& PieceDistance, bool AllowRelative, bool AlternateButtonDrag);

	// Puts a copy behind each piece and copies their groups. Returns the copies in the order of the pieces.
	std::vector<lcPiece*> CopyPieces(const std::vector<lcPiece*>& SourcePieces);

	lcStep GetEmptyLastSteps(lcStep LastPieceStep) const;
	std::vector<lcStepLinePiece> GetStepLinePieces(const std::vector<lcStep>* Steps) const;
	lcStepLineWriter MakeStepLineWriter(const std::vector<lcStepLinePiece>& Pieces, lcStep LastStep, std::function<void(const QString& Line)> WriteFunction) const;
	size_t CountStepRotations(const std::vector<lcStepLinePiece>& Pieces) const;
	std::vector<lcVector3> GetPiecesBoundingBoxPoints(lcStep Step, lcGeometryBoundsMode Mode, bool UseEditorState) const;
	void UpdateCurrentStep();
	void DeleteModel();
	lcPieceDataRef AcquireInsertPieceData(lcPieceData* PieceData) const;

	std::unordered_map<uint32_t, lcGroup*> RestoreGroups(const lcObjectHistory<lcGroupHistoryState>& History);
	void RestorePieces(const lcObjectHistory<lcPieceHistoryState>& History, const std::unordered_map<uint32_t, lcGroup*>& GroupsById);
	void RestoreCameras(const lcObjectHistory<lcCameraHistoryState>& History);
	void RestoreLights(const lcObjectHistory<lcLightHistoryState>& History);

	lcResult<void> EditObjectTransform(lcObject& Object, const QString& Description, const std::function<void(lcStep, bool)>& Apply);

	// Selection actions record history. Direct mutations are part of the current edit.
	bool ApplySelectionChange(std::function<void()> Callback);
	void SetSelectionAndFocus(const std::vector<lcObject*>& Objects, lcObject* FocusObject, uint32_t FocusSection, lcSelectionMode SelectionMode);
	std::vector<lcObject*> GetSelectionModePieces(lcSelectionMode SelectionMode, const lcPiece* SelectedPiece) const;
	void DeselectAllObjects();
	void SetFocusedObject(lcObject* FocusObject, uint32_t FocusSection, lcSelectionMode SelectionMode);
	void SetObjectsSelected(const std::vector<lcObject*>& Objects, bool Selected);
	void SelectGroup(lcGroup* TopGroup, bool Select);

	bool MovePieces(const std::function<bool(lcPiece*)>& SetStep);
	void ApplyPieceEdit(const lcPieceEdit& Edit, lcPieceEditState& State);
	void InsertMovedPieces(lcPieceEditState& State);
	void ShowMirrorResult(const lcMirrorResult& Result);
	std::vector<lcPiece*> MirrorPieces(const std::vector<lcPiece*>& SourcePieces, const lcVector3& Normal, const lcVector3& Point, bool Copy, lcMirrorResult& Result);
	bool GetZoomExtentsPoints(const lcMatrix44& WorldMatrix, lcGeometryBoundsMode Mode, std::vector<lcVector3>& Points) const;
	void ZoomToPoints(lcCamera* Camera, float Aspect, const std::vector<lcVector3>& Points, bool AdjustFarPlane, const QString& Description);
	std::vector<lcObject*> FindConnectedPieces(const lcPiece* Seed, bool AllConnected) const;
	static void AddPieceConnections(const lcPiece* Piece, lcStep Step, const lcMatrix44& Transform, std::vector<std::pair<const lcConnections*, lcMatrix44>>& Shapes);

	bool BeginEdit(lcModelHistoryEditMerge Merge, lcObjectPropertyId PropertyId, uint32_t ObjectId);
	std::unique_ptr<lcModelHistory> TakeEditHistory();
	void CommitHistory(std::unique_ptr<lcModelHistory> History, const QString& Description);
	void SetModelProperties(const lcModelProperties& ModelProperties);
	void ShowRemovedStepRotations(size_t OldRotationCount) const;

	enum class HistoryAction { Undo, Redo, Rollback };

	const lcModel* FindHistorySubmodel(const lcPieceHistoryState& State) const;
	lcResult<void> ApplyHistoryAction(HistoryAction Action);
	void ShowHistoryResult(HistoryAction Action);
	void RestoreHistory(const lcModelHistory& History, HistoryAction Action);
	void RestoreCurrentStep(const lcModelHistoryEdit& Edit, HistoryAction Action);

	void NotifyChange(const std::optional<lcModelChange>& Change) const;
	static std::optional<lcModelChange> GetHistoryChange(const lcModelHistory& History);

	QString GetGroupName(const QString& Prefix);
	void RemoveEmptyGroups();
	bool RemoveSelectedObjects();
	void RemoveCameraFromViews(lcCamera* Camera);

	// Preserve an exact position within a step. The caller must maintain step order.
	void InsertPieceAt(std::unique_ptr<lcPiece> Piece, size_t PieceIndex);
	void InsertStep(lcStep Step);
	void RemoveStep(lcStep Step);
	void ChangeStepsAction(void (lcModel::*Change)(lcStep), lcStep Step, const QString& Description);

	lcPOVRayOptions mPOVRayOptions;
	QString mBasePart;
	bool mDecoratedPart = false;
	QStringList mDecoratedPartLines;
	lcModelProperties mProperties;
	Project* mProject;
	// Search roots retained when a model moves between project directories.
	// Their order and the current-directory preference are saved with the model.
	std::vector<QString> mAssetSourceDirectories;
	bool mPreferCurrentAssetDirectory = true;
	lcPieceDataRef mPieceData;

	bool mIsPreview;
	bool mHasExplicitFileName = false;
	lcStep mCurrentStep;
	lcVector3 mMouseToolDistance;
	lcVector3 mMouseToolMoveStartPosition;
	lcVector3 mMouseToolMoveEndPosition;
	bool mMouseToolMovePositionValid = false;
	bool mMouseToolMoveUsesFocus = false;
	bool mMouseToolFirstMove;
	std::optional<lcObjectId> mConnectionPivotPiece;
	std::vector<lcPreviewInsertPieceInfo> mPreviewInsertPieceInfo;

	lcPieceList mPieces;
	mutable std::unique_ptr<lcModelProxy> mProxy;
	lcVector3 mUpdatedBounds[2];
	quint64 mUpdatedBoundsRevision = 0;
	quint64 mUpdatedBoundsMeshId = 0;
	std::vector<std::unique_ptr<lcCamera>> mCameras;
	std::vector<std::unique_ptr<lcLight>> mLights;
	std::vector<std::unique_ptr<lcGroup>> mGroups;
	QStringList mFileLines;
	std::vector<int> mFilePieceLines; // The lines of the pieces when the file was loaded, only for files with rotations.
	bool mHasStepRotations = false; // The file had ROTSTEP lines.
	lcInstructionsModelData mInstructionsData;
	lcStep mFileLastStep = 1; // Of the pieces when the file was loaded.
	lcStep mFileEmptySteps = 0; // After the last piece of the file.
	bool mHasDirectGeometry = false;

	struct PendingEdit
	{
		std::unique_ptr<lcModelHistoryEdit> History;
		lcEditMode Mode = lcEditMode::Interactive;
		std::optional<bool> AddKeysOverride;
		lcObjectPropertyId ActiveProperty = lcObjectPropertyId::Count;
		size_t StepRotationCount = 0; // Before the edit.
	};

	std::optional<PendingEdit> mEdit;
	quint64 mSavedHistoryRevision = 0;
	quint64 mNextHistoryRevision = 1;
	std::vector<std::unique_ptr<lcModelHistoryEntry>> mUndoHistory;
	std::vector<std::unique_ptr<lcModelHistoryEntry>> mRedoHistory;

	Q_DECLARE_TR_FUNCTIONS(lcModel);
};
