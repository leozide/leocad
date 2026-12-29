#pragma once

#include "lc_partmirror.h"

class lcInstructionsModelData;
enum class lcObjectId : uint32_t;

enum class lcMirrorNoteType
{
	Swapped,         // Replaced with the part or submodel that is its mirror image.
	Nearly,          // Has small differences to the mirror image.
	PrintDiffers,    // The print isn't mirrored.
	NotMirrored,     // Placed as well as possible, but doesn't look like the mirror image.
	SkippedFlexible, // Not changed because it's a flexible part.
	SkippedAnimated  // Not changed because it has key frames.
};

// Something that is worth knowing about a piece that was mirrored.
struct lcMirrorNote
{
	lcMirrorNoteType Type;
	QString Model; // Name of the new submodel that has the piece, empty for the model that was changed.
	lcObjectId Piece;
	QString Part;  // The part before it was mirrored.
	QString Twin;  // The new part for Swapped.
};

struct lcMirrorResult
{
	std::vector<lcMirrorNote> Notes;
	QStringList NewModels; // Not removed by undo.
};

// Mirrors the pieces of a model, and creates a mirrored copy of a submodel if there is no other way.
class lcModelMirror
{
public:
	lcModelMirror(const lcModel* Model, lcMirrorResult& Result);

	// Returns the type of the note if a piece can't be mirrored at all.
	static std::optional<lcMirrorNoteType> GetSkipReason(const lcPiece* Piece);

	// Moves, rotates and replaces a piece without changing anything else.
	void MirrorPiece(lcPiece* Piece, const lcMatrix44& Plane, lcStep Step)
	{
		MirrorPiece(Piece, Plane, Step, QString());
	}

	void AddSkippedPiece(const lcPiece* Piece, lcMirrorNoteType Type);

	// Adds the mirrored copies of submodels to the steps that show the submodels as callouts, and removes the ones that the steps don't use any more. The name is empty for the model that is changed.
	void UpdateCallouts(lcInstructionsModelData& Data, const QString& ModelName, const std::vector<std::unique_ptr<lcPiece>>& Pieces);

protected:
	// The shape and place of a piece.
	struct Pose
	{
		const lcPieceData* PieceData;
		quint32 ColorCode;
		lcMatrix44 World;
	};

	// Pieces of a model that can be found by their place. Submodels with the same pieces as another one are replaced with the first one of these.
	struct PoseIndex
	{
		std::vector<Pose> Poses;
		std::unordered_multimap<quint64, size_t> Cells;
		lcVector3 Center = lcVector3(0.0f, 0.0f, 0.0f);
	};

	// Finds a different piece of a model for each pose.
	class PoseMatcher
	{
	public:
		explicit PoseMatcher(const PoseIndex& Index)
			: mIndex(Index), mUsed(Index.Poses.size(), false)
		{
		}

		bool UsePiece(const lcPieceData* PieceData, quint32 ColorCode, const lcMatrix44& World);

	protected:
		const PoseIndex& mIndex;
		std::vector<bool> mUsed;
	};

	// A piece that uses a mirrored copy of its submodel now.
	struct SwappedSubModel
	{
		QString ModelName; // Of the model with the piece.
		lcStep Step;
		QString Name;
		QString Twin;
	};

	void MirrorPiece(lcPiece* Piece, const lcMatrix44& Plane, lcStep Step, const QString& ModelName);
	void AddNote(lcMirrorNoteType Type, const QString& ModelName, const lcPiece* Piece, const QString& Part, const QString& Twin);

	lcPartMirrorCache& GetParts(const lcPieceData* PieceData);
	const lcPartMirror& GetMirror(lcPieceData* PieceData);
	lcPartMirror FindModelMirror(const lcModel* Model);
	const lcPartMirror& CreateMirroredModel(const lcModel* Source, const lcMatrix44& World, const lcMatrix44& Plane);
	QString GetMirroredModelName(const QString& Name) const;

	static const lcModel* GetSubModel(const lcPieceData* PieceData);
	static bool HasSkippedPieces(const lcModel* Model);
	int GetLevels(const lcModel* Model);
	const lcPieceData* GetFirstCopy(const lcPieceData* PieceData);
	const lcModel* FindFirstCopy(const lcModel* Model);
	const PoseIndex& GetPoseIndex(const lcModel* Model);
	bool CompareModels(const lcModel* First, const lcModel* Second, lcPartMirror& Mirror);
	bool CompareMirroredPoses(const PoseIndex& First, const PoseIndex& Second, const lcMatrix44& Symmetry, lcPartMirrorType& Type);

	const lcModel* mModel;
	lcMirrorResult& mResult;
	lcPartMirrorCache mProjectParts;
	std::unordered_map<const lcPieceData*, lcPartMirror> mModels;
	std::vector<SwappedSubModel> mSwappedSubModels;
	std::unordered_map<const lcModel*, PoseIndex> mPoseIndices;
	std::unordered_map<const lcModel*, int> mLevels;
	std::unordered_map<const lcModel*, const lcModel*> mFirstCopies;
};
