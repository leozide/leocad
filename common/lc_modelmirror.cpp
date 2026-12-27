#include "lc_global.h"
#include "lc_modelmirror.h"
#include "group.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "project.h"

static constexpr float lcModelMirrorCellSize = 4.0f;
static constexpr float lcModelMirrorMaxDistance = 0.25f;
static constexpr float lcModelMirrorMaxRotation = 0.01f;

static quint64 lcModelMirrorGetCell(const lcVector3& Position, int OffsetX, int OffsetY, int OffsetZ)
{
	constexpr quint64 Mask = (1 << 21) - 1;
	const quint64 x = static_cast<quint64>(static_cast<qint64>(floorf(Position.x / lcModelMirrorCellSize)) + OffsetX) & Mask;
	const quint64 y = static_cast<quint64>(static_cast<qint64>(floorf(Position.y / lcModelMirrorCellSize)) + OffsetY) & Mask;
	const quint64 z = static_cast<quint64>(static_cast<qint64>(floorf(Position.z / lcModelMirrorCellSize)) + OffsetZ) & Mask;

	return x | (y << 21) | (z << 42);
}

lcModelMirror::lcModelMirror(const lcModel* Model, lcMirrorResult& Result)
	: mModel(Model), mResult(Result), mProjectParts(lcPartMirrorCache::LoadTwins(QLatin1String(":/resources/mirror_twins.txt")))
{
}

std::optional<lcMirrorNoteType> lcModelMirror::GetSkipReason(const lcPiece* Piece)
{
	if (Piece->HasTransformKeyFrames())
		return lcMirrorNoteType::SkippedAnimated;

	if (Piece->mPieceData && Piece->mPieceData->GetSynthInfo())
		return lcMirrorNoteType::SkippedFlexible;

	return std::nullopt;
}

void lcModelMirror::AddSkippedPiece(const lcPiece* Piece, lcMirrorNoteType Type)
{
	AddNote(Type, QString(), Piece, QString::fromLatin1(Piece->mPieceData->mFileName), QString());
}

void lcModelMirror::AddNote(lcMirrorNoteType Type, const QString& ModelName, const lcPiece* Piece, const QString& Part, const QString& Twin)
{
	mResult.Notes.push_back(lcMirrorNote{ Type, ModelName, Piece->GetId(), Part, Twin });
}

void lcModelMirror::MirrorPiece(lcPiece* Piece, const lcMatrix44& Plane, lcStep Step, const QString& ModelName)
{
	const lcMatrix44 World = Piece->mModelWorld;
	const QString Part = QString::fromLatin1(Piece->mPieceData->mFileName);
	const lcModel* const SubModel = Piece->mPieceData->IsModel() ? Piece->mPieceData->GetModel() : nullptr;
	const lcPartMirror* Mirror = &GetMirror(Piece->mPieceData.Get());

	// The same part is right for a piece that is already mirrored.
	const bool Exact = World.Determinant() < 0.0f;

	if (!Exact && Mirror->Type == lcPartMirrorType::None && SubModel && !SubModel->GetPieces().empty() && !SubModel->HasDirectGeometry() && SubModel->GetProject() == mModel->GetProject())
		Mirror = &CreateMirroredModel(SubModel, World, Plane);

	lcMatrix44 Mirrored = lcPartMirrorCache::GetMirroredTransform(*Mirror, World, Plane);
	lcMatrix33 Rotation(Mirrored);

	Rotation.SnapToAxisAligned();

	if (!Exact)
	{
		if (Mirror->Twin && Mirror->Twin != Piece->mPieceData)
		{
			const QString Twin = QString::fromLatin1(Mirror->Twin->mFileName);

			Piece->SetPieceData(lcPieceDataRef(Mirror->Twin), Twin, false, true);
			AddNote(lcMirrorNoteType::Swapped, ModelName, Piece, Part, Twin);

			if (SubModel && Mirror->Twin->IsModel())
				mSwappedSubModels.push_back(SwappedSubModel{ ModelName, Piece->GetStepShow(), SubModel->GetFileName(), Mirror->Twin->GetModel()->GetFileName() });
		}

		if (Mirror->Type == lcPartMirrorType::Nearly)
			AddNote(lcMirrorNoteType::Nearly, ModelName, Piece, Part, QString());
		else if (Mirror->Type == lcPartMirrorType::PrintDiffers)
			AddNote(lcMirrorNoteType::PrintDiffers, ModelName, Piece, Part, QString());
		else if (Mirror->Type == lcPartMirrorType::None)
			AddNote(lcMirrorNoteType::NotMirrored, ModelName, Piece, Part, QString());
	}

	Piece->SetRotation(Rotation, Step, false);
	Piece->SetPosition(Mirrored.GetTranslation(), Step, false);
	Piece->ResetPivotPoint();
	Piece->UpdatePosition(Step);
}

void lcModelMirror::UpdateCallouts(lcInstructionsModelData& Data, const QString& ModelName, const std::vector<std::unique_ptr<lcPiece>>& Pieces)
{
	if (!Data.HasCallouts())
		return;

	std::set<std::pair<lcStep, QString>> UsedSubModels;

	for (const std::unique_ptr<lcPiece>& Piece : Pieces)
		if (Piece->mPieceData->IsModel())
			UsedSubModels.emplace(Piece->GetStepShow(), Piece->mPieceData->GetModel()->GetFileName());

	for (const SwappedSubModel& SubModel : mSwappedSubModels)
	{
		lcInstructionsStepData StepData = Data.GetStep(SubModel.Step);

		if (SubModel.ModelName != ModelName || !StepData.HasCallout(SubModel.Name))
			continue;

		StepData.SetCallout(SubModel.Twin, true);
		Data.SetStep(SubModel.Step, StepData);
	}

	for (const SwappedSubModel& SubModel : mSwappedSubModels)
	{
		if (SubModel.ModelName != ModelName || UsedSubModels.find(std::make_pair(SubModel.Step, SubModel.Name)) != UsedSubModels.end())
			continue;

		lcInstructionsStepData StepData = Data.GetStep(SubModel.Step);

		// The copy takes the place.
		for (const auto& [Element, Rect] : std::map<lcInstructionsElementId, lcInstructionsRect>(StepData.Rects))
			if (Element.Type == lcInstructionsElementType::Callout && Element.Model.compare(SubModel.Name, Qt::CaseInsensitive) == 0 && StepData.HasCallout(SubModel.Twin))
				StepData.SetRect(lcInstructionsElementId{ lcInstructionsElementType::Callout, SubModel.Twin }, Rect);

		StepData.SetCallout(SubModel.Name, false);
		Data.SetStep(SubModel.Step, StepData);
	}
}

// The results for library parts are kept, but the parts of a project can change.
lcPartMirrorCache& lcModelMirror::GetParts(const lcPieceData* PieceData)
{
	return PieceData->IsLibraryPiece() ? lcGetPiecesLibrary()->GetPartMirrorCache() : mProjectParts;
}

const lcPartMirror& lcModelMirror::GetMirror(lcPieceData* PieceData)
{
	const lcModel* const Model = GetSubModel(PieceData);

	if (!Model)
		return GetParts(PieceData).GetMirror(PieceData);

	const lcPieceData* const FirstCopy = GetFirstCopy(PieceData);
	const auto Existing = mModels.find(FirstCopy);

	if (Existing != mModels.end())
		return Existing->second;

	lcPartMirror Mirror = FindModelMirror(Model);

	return mModels.emplace(FirstCopy, std::move(Mirror)).first->second;
}

// Returns null for something that is compared like a part.
const lcModel* lcModelMirror::GetSubModel(const lcPieceData* PieceData)
{
	const lcModel* const Model = PieceData->IsModel() ? PieceData->GetModel() : nullptr;

	return Model && !Model->GetPieces().empty() && !Model->IsInlinePart() ? Model : nullptr;
}

// Returns the number of levels of submodels, which is 1 for a model that only has parts. Projects limit how many there can be.
int lcModelMirror::GetLevels(const lcModel* Model)
{
	const auto [Entry, Inserted] = mLevels.emplace(Model, 1);
	int& Levels = Entry->second;

	if (!Inserted)
		return Levels;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		if (const lcModel* const SubModel = GetSubModel(Piece->mPieceData.Get()))
			Levels = std::max(Levels, GetLevels(SubModel) + 1);

	return Levels;
}

bool lcModelMirror::HasSkippedPieces(const lcModel* Model)
{
	return std::any_of(Model->GetPieces().begin(), Model->GetPieces().end(), [](const std::unique_ptr<lcPiece>& Piece) { return GetSkipReason(Piece.get()).has_value(); });
}

// Projects can have several submodels with the same pieces, and any of them can be in the mirror image of another model. Returns the first one, or the same part.
const lcPieceData* lcModelMirror::GetFirstCopy(const lcPieceData* PieceData)
{
	const lcModel* const Model = GetSubModel(PieceData);

	if (!Model)
		return PieceData;

	const auto Existing = mFirstCopies.find(Model);

	if (Existing != mFirstCopies.end())
		return Existing->second->GetPieceData();

	const lcModel* const FirstCopy = FindFirstCopy(Model);

	mFirstCopies.emplace(Model, FirstCopy);

	return FirstCopy->GetPieceData();
}

const lcModel* lcModelMirror::FindFirstCopy(const lcModel* Model)
{
	if (Model->HasDirectGeometry() || HasSkippedPieces(Model))
		return Model;

	for (const std::unique_ptr<lcModel>& Other : Model->GetProject()->GetModels())
	{
		if (Other.get() == Model)
			break;

		if (Other->HasDirectGeometry() || Other->GetPieces().size() != Model->GetPieces().size() || GetLevels(Other.get()) != GetLevels(Model) || HasSkippedPieces(Other.get()))
			continue;

		const PoseIndex& OtherPoses = GetPoseIndex(Other.get());
		PoseMatcher Matcher(GetPoseIndex(Model));

		if (std::all_of(OtherPoses.Poses.begin(), OtherPoses.Poses.end(), [&Matcher](const Pose& Part) { return Matcher.UsePiece(Part.PieceData, Part.ColorCode, Part.World); }))
			return Other.get();
	}

	return Model;
}

// Finds out if a submodel is symmetric, or if the project has another one that is its mirror image.
lcPartMirror lcModelMirror::FindModelMirror(const lcModel* Model)
{
	lcPartMirror Mirror;

	if (!Model->HasDirectGeometry())
	{
		if (CompareModels(Model, Model, Mirror))
			return Mirror;

		for (const std::unique_ptr<lcModel>& Other : Model->GetProject()->GetModels())
		{
			if (Other.get() == Model || Other->HasDirectGeometry() || Other->GetPieces().size() != Model->GetPieces().size() || Other->GetPieceData()->IncludesModel(mModel))
				continue;

			// The mirror image of a model has the same levels. Comparing other models could need the result for the model that is being compared.
			if (GetLevels(Other.get()) != GetLevels(Model))
				continue;

			if (!CompareModels(Other.get(), Model, Mirror))
				continue;

			if (Mirror.Type == lcPartMirrorType::Symmetric)
				Mirror.Type = lcPartMirrorType::Twin;

			Mirror.Twin = Other->GetPieceData();

			return Mirror;
		}
	}

	Mirror.Type = lcPartMirrorType::None;
	Mirror.Symmetries.clear();

	for (int Axis = 0; Axis < 3; Axis++)
		Mirror.Symmetries.emplace_back(lcMatrix44(lcPartMirrorCache::GetRotations()[Axis], lcVector3(0.0f, 0.0f, 0.0f)));

	return Mirror;
}

const lcModelMirror::PoseIndex& lcModelMirror::GetPoseIndex(const lcModel* Model)
{
	const auto [Entry, Inserted] = mPoseIndices.emplace(Model, PoseIndex());
	PoseIndex& Index = Entry->second;

	if (!Inserted)
		return Index;

	std::array<double, 3> Center = { 0.0, 0.0, 0.0 };

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		const lcBoundingBox& BoundingBox = Piece->mPieceData->GetBoundingBox();
		const lcMatrix44 World = Piece->GetWorldMatrix(LC_STEP_MAX);
		const lcVector3 PieceCenter = lcMul31((BoundingBox.Min + BoundingBox.Max) * 0.5f, World);

		// The mirror image of a part never has an old number.
		const lcPieceData* const PieceData = Piece->mPieceData->IsModel() ? GetFirstCopy(Piece->mPieceData.Get()) : GetParts(Piece->mPieceData.Get()).GetCurrentPart(Piece->mPieceData.Get());

		Index.Cells.emplace(lcModelMirrorGetCell(World.GetTranslation(), 0, 0, 0), Index.Poses.size());
		Index.Poses.push_back(Pose{ PieceData, Piece->GetColorCode(), World });

		for (int Axis = 0; Axis < 3; Axis++)
			Center[Axis] += PieceCenter[Axis];
	}

	for (int Axis = 0; Axis < 3; Axis++)
		Index.Center[Axis] = static_cast<float>(Center[Axis] / static_cast<double>(Index.Poses.size()));

	return Index;
}

// Fills the ways to mirror the first model into the second one, and returns false if there aren't any.
bool lcModelMirror::CompareModels(const lcModel* First, const lcModel* Second, lcPartMirror& Mirror)
{
	const PoseIndex& FirstPoses = GetPoseIndex(First);
	const PoseIndex& SecondPoses = GetPoseIndex(Second);

	Mirror.Symmetries.clear();

	if (HasSkippedPieces(First))
		return false;

	for (const lcMatrix33& Rotation : lcPartMirrorCache::GetRotations())
	{
		const lcMatrix44 Symmetry(Rotation, SecondPoses.Center - lcMul(FirstPoses.Center, Rotation));
		lcPartMirrorType Type = lcPartMirrorType::Symmetric;

		if (!CompareMirroredPoses(FirstPoses, SecondPoses, Symmetry, Type))
			continue;

		Mirror.Type = Mirror.Symmetries.empty() ? Type : std::max(Mirror.Type, Type);
		Mirror.Symmetries.push_back(Symmetry);
	}

	return !Mirror.Symmetries.empty();
}

bool lcModelMirror::PoseMatcher::UsePiece(const lcPieceData* PieceData, quint32 ColorCode, const lcMatrix44& World)
{
	const lcVector3 Position = World.GetTranslation();

	for (int OffsetX = -1; OffsetX <= 1; OffsetX++)
	{
		for (int OffsetY = -1; OffsetY <= 1; OffsetY++)
		{
			for (int OffsetZ = -1; OffsetZ <= 1; OffsetZ++)
			{
				const auto Range = mIndex.Cells.equal_range(lcModelMirrorGetCell(Position, OffsetX, OffsetY, OffsetZ));

				for (auto Cell = Range.first; Cell != Range.second; ++Cell)
				{
					const Pose& Other = mIndex.Poses[Cell->second];

					if (mUsed[Cell->second] || Other.PieceData != PieceData || Other.ColorCode != ColorCode || lcLength(Other.World.GetTranslation() - Position) > lcModelMirrorMaxDistance)
						continue;

					bool SameRotation = true;

					for (int Row = 0; Row < 3; Row++)
						SameRotation &= lcLength(lcVector3(Other.World[Row]) - lcVector3(World[Row])) <= lcModelMirrorMaxRotation;

					if (!SameRotation)
						continue;

					mUsed[Cell->second] = true;

					return true;
				}
			}
		}
	}

	return false;
}

// Checks if there is a piece at each place where one of the other model is after mirroring it.
bool lcModelMirror::CompareMirroredPoses(const PoseIndex& First, const PoseIndex& Second, const lcMatrix44& Symmetry, lcPartMirrorType& Type)
{
	PoseMatcher Matcher(Second);

	for (const Pose& Part : First.Poses)
	{
		if (Part.World.Determinant() < 0.0f)
		{
			if (!Matcher.UsePiece(Part.PieceData, Part.ColorCode, lcMul(Part.World, Symmetry)))
				return false;

			continue;
		}

		const lcPartMirror& Mirror = GetMirror(const_cast<lcPieceData*>(Part.PieceData));

		if (Mirror.Type == lcPartMirrorType::None)
			return false;

		const lcPieceData* const PieceData = Mirror.Twin ? GetFirstCopy(Mirror.Twin) : Part.PieceData;

		if (std::none_of(Mirror.Symmetries.begin(), Mirror.Symmetries.end(), [&](const lcMatrix44& PartSymmetry)
			{
				return Matcher.UsePiece(PieceData, Part.ColorCode, lcMul(lcMul(PartSymmetry, Part.World), Symmetry));
			}))
			return false;

		if (Mirror.Type != lcPartMirrorType::Twin)
			Type = std::max(Type, Mirror.Type);
	}

	return true;
}

QString lcModelMirror::GetMirroredModelName(const QString& Name) const
{
	static const QRegularExpression Extension(QLatin1String("\\.[^.]*$"));
	static const QRegularExpression Mirrored(QLatin1String(" mirrored( \\d+)?$"));
	const Project* const Project = mModel->GetProject();
	const QString BaseName = QString(Name).remove(Extension).remove(Mirrored);

	for (int Number = 1; ; Number++)
	{
		const QString NewName = BaseName + (Number == 1 ? QString() : QLatin1Char(' ') + QString::number(Number)) + QLatin1String(" mirrored.ldr");

		if (!lcGetPiecesLibrary()->FindPieceData(NewName.toLatin1().constData(), const_cast<class Project*>(Project)))
			return NewName;
	}
}

const lcPartMirror& lcModelMirror::CreateMirroredModel(const lcModel* Source, const lcMatrix44& World, const lcMatrix44& Plane)
{
	// Any axis would do, so use the one that keeps the orientation of the piece.
	lcPartMirror Mirror;

	for (int Axis = 0; Axis < 3; Axis++)
		Mirror.Symmetries.emplace_back(lcMatrix44(lcPartMirrorCache::GetRotations()[Axis], lcVector3(0.0f, 0.0f, 0.0f)));

	const lcMatrix44 Flip = lcPartMirrorCache::GetBestSymmetry(Mirror.Symmetries, World, Plane);

	Mirror.Symmetries = { Flip };

	lcModel* const Model = Source->GetProject()->CreateModel(GetMirroredModelName(Source->GetFileName()));

	mResult.NewModels.append(Model->GetFileName());
	Model->SetDescription(Source->GetProperties().mDescription);

	lcInstructionsModelData InstructionsData = Source->GetInstructionsData();
	int FlipAxis = 0;

	while (FlipAxis < 2 && Flip[FlipAxis][FlipAxis] > 0.0f)
		FlipAxis++;

	// The parents of groups are not always in front of them.
	for (const std::unique_ptr<lcGroup>& Group : Source->GetGroups())
		Model->GetGroup(Group->mName, true);

	for (const std::unique_ptr<lcGroup>& Group : Source->GetGroups())
		if (Group->mGroup)
			Model->GetGroup(Group->mName, true)->mGroup = Model->GetGroup(Group->mGroup->mName, true);

	std::vector<std::unique_ptr<lcPiece>> Pieces;

	Pieces.reserve(Source->GetPieces().size());

	for (const std::unique_ptr<lcPiece>& Piece : Source->GetPieces())
	{
		std::unique_ptr<lcPiece> NewPiece = std::make_unique<lcPiece>(*Piece);

		NewPiece->SetSelected(false);
		NewPiece->SetGroup(Piece->GetGroup() ? Model->GetGroup(Piece->GetGroup()->mName, true) : nullptr);
		NewPiece->UpdatePosition(LC_STEP_MAX);

		// There is no original that could stay in its place, so add these pieces as well as possible.
		if (GetSkipReason(NewPiece.get()))
		{
			NewPiece->RemoveKeyFrames();
			AddNote(lcMirrorNoteType::NotMirrored, Model->GetFileName(), NewPiece.get(), QString::fromLatin1(NewPiece->mPieceData->mFileName), QString());

			const lcMatrix44 Mirrored = lcPartMirrorCache::GetMirroredTransform(Mirror, NewPiece->mModelWorld, Flip);

			NewPiece->SetRotation(lcMatrix33(Mirrored), LC_STEP_MAX, false);
			NewPiece->SetPosition(Mirrored.GetTranslation(), LC_STEP_MAX, false);
			NewPiece->UpdatePosition(LC_STEP_MAX);
		}
		else
			MirrorPiece(NewPiece.get(), Flip, LC_STEP_MAX, Model->GetFileName());

		Pieces.push_back(std::move(NewPiece));
	}

	Model->AddPieces(std::move(Pieces));

	InstructionsData.Mirror(FlipAxis);
	UpdateCallouts(InstructionsData, Model->GetFileName(), Model->GetPieces());
	Model->SetInstructionsData(InstructionsData);

	Model->SetTemporaryStep(Source->GetCurrentStep());
	Model->SetActive(false);

	std::vector<lcModel*> UpdatedModels;
	Model->UpdatePieceData(UpdatedModels);

	lcPartMirror SourceMirror;

	SourceMirror.Type = lcPartMirrorType::Twin;
	SourceMirror.Twin = Source->GetPieceData();
	SourceMirror.Symmetries.push_back(Flip);
	mModels[GetFirstCopy(Model->GetPieceData())] = std::move(SourceMirror);

	Mirror.Type = lcPartMirrorType::Twin;
	Mirror.Twin = Model->GetPieceData();

	return mModels[GetFirstCopy(Source->GetPieceData())] = std::move(Mirror);
}
