#include "lc_global.h"
#include "lc_modelhistory.h"
#include "lc_model.h"
#include "piece.h"
#include "camera.h"
#include "light.h"
#include "group.h"
#include "lc_library.h"

void lcModelHistorySelect::SaveStartState(const lcModel* Model)
{
	SaveState(mStartState, Model);
}

void lcModelHistorySelect::SaveEndState(const lcModel* Model)
{
	SaveState(mEndState, Model);
}

void lcModelHistorySelect::LoadStartState(lcModel* Model) const
{
	LoadState(mStartState, Model);
}

void lcModelHistorySelect::LoadEndState(lcModel* Model) const
{
	LoadState(mEndState, Model);
}

bool lcModelHistorySelect::StateChanged() const
{
	return mStartState != mEndState;
}

void lcModelHistorySelect::SaveState(lcModelHistorySelectState& State, const lcModel* Model)
{
	State = lcModelHistorySelectState();

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	State.PieceCount = Pieces.size();

	for (size_t PieceIndex = 0; PieceIndex < Pieces.size(); PieceIndex++)
	{
		lcPiece* Piece = Pieces[PieceIndex].get();

		if (!Piece->IsSelected())
			continue;

		State.SelectedPieceIds.insert(static_cast<uint32_t>(Piece->GetId()));

		if (Piece->IsFocused())
		{
			State.FocusId = static_cast<uint32_t>(Piece->GetId());
			State.FocusSection = Piece->GetFocusSection();
			State.FocusObjectType = lcObjectType::Piece;
		}
	}

	const std::vector<std::unique_ptr<lcCamera>>& Cameras = Model->GetCameras();
	State.CameraSelection.resize(Cameras.size(), false);

	for (size_t CameraIndex = 0; CameraIndex < Cameras.size(); CameraIndex++)
	{
		lcCamera* Camera = Cameras[CameraIndex].get();

		if (!Camera->IsSelected())
			continue;

		State.CameraSelection[CameraIndex] = true;

		if (Camera->IsFocused())
		{
			State.FocusId = static_cast<uint32_t>(Camera->GetId());
			State.FocusSection = Camera->GetFocusSection();
			State.FocusObjectType = lcObjectType::Camera;
		}
	}

	const std::vector<std::unique_ptr<lcLight>>& Lights = Model->GetLights();
	State.LightSelection.resize(Lights.size(), false);

	for (size_t LightIndex = 0; LightIndex < Lights.size(); LightIndex++)
	{
		lcLight* Light = Lights[LightIndex].get();

		if (!Light->IsSelected())
			continue;

		State.LightSelection[LightIndex] = true;

		if (Light->IsFocused())
		{
			State.FocusId = static_cast<uint32_t>(Light->GetId());
			State.FocusSection = Light->GetFocusSection();
			State.FocusObjectType = lcObjectType::Light;
		}
	}
}

void lcModelHistorySelect::LoadState(const lcModelHistorySelectState& State, lcModel* Model)
{
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	const std::vector<std::unique_ptr<lcCamera>>& Cameras = Model->GetCameras();
	const std::vector<std::unique_ptr<lcLight>>& Lights = Model->GetLights();

	if (Pieces.size() != State.PieceCount || Cameras.size() != State.CameraSelection.size() || Lights.size() != State.LightSelection.size())
		return;

	for (size_t PieceIndex = 0; PieceIndex < Pieces.size(); PieceIndex++)
	{
		lcPiece* Piece = Pieces[PieceIndex].get();

		Piece->SetSelected(State.SelectedPieceIds.count(static_cast<uint32_t>(Piece->GetId())) != 0);

		if (State.FocusObjectType == lcObjectType::Piece && State.FocusId == static_cast<uint32_t>(Piece->GetId()))
			Piece->SetFocused(State.FocusSection, true);
		else
			Piece->SetFocused(State.FocusSection, false);
	}

	for (size_t CameraIndex = 0; CameraIndex < Cameras.size(); CameraIndex++)
	{
		lcCamera* Camera = Cameras[CameraIndex].get();

		Camera->SetSelected(State.CameraSelection[CameraIndex]);

		if (State.FocusObjectType == lcObjectType::Camera && State.FocusId == static_cast<uint32_t>(Camera->GetId()))
			Camera->SetFocused(State.FocusSection, true);
		else
			Camera->SetFocused(State.FocusSection, false);
	}

	for (size_t LightIndex = 0; LightIndex < Lights.size(); LightIndex++)
	{
		lcLight* Light = Lights[LightIndex].get();

		Light->SetSelected(State.LightSelection[LightIndex]);

		if (State.FocusObjectType == lcObjectType::Light && State.FocusId == static_cast<uint32_t>(Light->GetId()))
			Light->SetFocused(State.FocusSection, true);
		else
			Light->SetFocused(State.FocusSection, false);
	}
}

lcModelHistoryEdit::lcModelHistoryEdit(lcModelHistoryEditMergeKey MergeKey)
	: mMergeKey(MergeKey)
{
}

lcModelHistoryEdit::~lcModelHistoryEdit()
{
}

void lcModelHistoryEdit::SaveState(lcModelHistoryEditState& State, const lcModel* Model)
{
	State.Groups.Save(Model->GetGroups());
	State.Pieces.Save(Model->GetPieces());
	State.Cameras.Save(Model->GetCameras());
	State.Lights.Save(Model->GetLights());
	State.Instructions = Model->GetInstructionsData();
}

void lcModelHistoryEdit::LoadState(const lcModelHistoryEditState& State, lcModel* Model)
{
	Model->LoadEditHistoryState(State);
}

void lcModelHistoryEdit::SaveStartState(const lcModel* Model)
{
	SaveState(mStartState, Model);
	mStartStep = Model->GetCurrentStep();
	mSelection = std::make_unique<lcModelHistorySelect>();
	mSelection->SaveStartState(Model);
}

void lcModelHistoryEdit::SaveEndState(const lcModel* Model)
{
	SaveState(mEndState, Model);
	mEndStep = Model->GetCurrentStep();

	lcObjectHistory<lcGroupHistoryState>::Compact(mStartState.Groups, mEndState.Groups);
	lcObjectHistory<lcPieceHistoryState>::Compact(mStartState.Pieces, mEndState.Pieces);
	lcObjectHistory<lcCameraHistoryState>::Compact(mStartState.Cameras, mEndState.Cameras);
	lcObjectHistory<lcLightHistoryState>::Compact(mStartState.Lights, mEndState.Lights);

	if (mStartState.Instructions == mEndState.Instructions)
	{
		mStartState.Instructions.reset();
		mEndState.Instructions.reset();
	}
}

void lcModelHistoryEdit::SaveEndSelection(const lcModel* Model)
{
	// A replacement can leave the same camera or light index selected.
	mSelection->SaveEndState(Model);

	if (!mSelection->StateChanged() && !mStartState.Cameras.GetOrder() && !mStartState.Lights.GetOrder())
		mSelection.reset();
}

void lcModelHistoryEdit::LoadStartState(lcModel* Model) const
{
	LoadState(mStartState, Model);

	if (mSelection)
		mSelection->LoadStartState(Model);
}

void lcModelHistoryEdit::LoadEndState(lcModel* Model) const
{
	LoadState(mEndState, Model);

	if (mSelection)
		mSelection->LoadEndState(Model);
}

bool lcModelHistoryEdit::StateChanged() const
{
	return !mStartState.IsEmpty() || !mEndState.IsEmpty();
}

bool lcModelHistoryEdit::IsStartState(const lcModel* Model) const
{
	lcModelHistoryEditState State;
	SaveState(State, Model);

	return State.Groups == mStartState.Groups && State.Pieces == mStartState.Pieces && State.Cameras == mStartState.Cameras && State.Lights == mStartState.Lights &&
		State.Instructions == mStartState.Instructions;
}

bool lcModelHistoryEdit::AffectsPartsInUse() const
{
	// Compaction leaves only changed pieces. GetPartsList skips hidden pieces
	// and pieces with a hide step, and the category ignores colors and counts.
	const auto SamePart = [](const lcPieceHistoryState& Before, const lcPieceHistoryState& After)
	{
		return Before.Id == After.Id && Before.PieceId == After.PieceId && Before.Hidden == After.Hidden && Before.StepHide == After.StepHide;
	};

	const std::vector<lcPieceHistoryState>& Before = GetStartPieces();
	const std::vector<lcPieceHistoryState>& After = GetEndPieces();

	return !std::equal(Before.begin(), Before.end(), After.begin(), After.end(), SamePart);
}

void lcModelHistoryEdit::RenamePieces(const std::vector<lcModelPieceRename>& Renames, const lcPieceData* ModelPieceData)
{
	Q_UNUSED(ModelPieceData);

	auto RenamePieceIds = [&Renames](lcModelHistoryEditState& State)
	{
		for (lcPieceHistoryState& Piece : State.Pieces.GetStates())
		{
			const std::string PieceName = lcPiecesLibrary::NormalizePieceDataName(Piece.PieceId.toLatin1().constData());

			for (const lcModelPieceRename& Rename : Renames)
			{
				if (PieceName != lcPiecesLibrary::NormalizePieceDataName(Rename.OldName.toLatin1().constData()))
					continue;

				Piece.PieceId = Rename.NewName;
				break;
			}
		}
	};

	RenamePieceIds(mStartState);
	RenamePieceIds(mEndState);
}

void lcModelHistoryEdit::AddPieceNames(std::set<std::string>& Names) const
{
	for (const lcModelHistoryEditState* State : { &mStartState, &mEndState })
		for (const lcPieceHistoryState& Piece : State->Pieces.GetStates())
			Names.insert(lcPiecesLibrary::NormalizePieceDataName(Piece.PieceId.toLatin1().constData()));
}

void lcModelHistoryEdit::RenameCallouts(const std::vector<lcInstructionsRename>& Renames)
{
	for (lcModelHistoryEditState* const State : { &mStartState, &mEndState })
		if (State->Instructions)
			State->Instructions->RenameCallouts(Renames);
}

bool lcModelHistoryEdit::CanMergeWith(const lcModelHistory* Other) const
{
	const lcModelHistoryEdit* OtherModelHistoryEdit = dynamic_cast<const lcModelHistoryEdit*>(Other);

	return OtherModelHistoryEdit && !mSelection && !OtherModelHistoryEdit->mSelection && mMergeKey.Operation != lcModelHistoryEditMerge::None && mMergeKey == OtherModelHistoryEdit->mMergeKey;
}

void lcModelHistoryEdit::MergeWith(lcModelHistory* Other)
{
	lcModelHistoryEdit* OtherModelHistoryEdit = dynamic_cast<lcModelHistoryEdit*>(Other);

	if (!OtherModelHistoryEdit)
		return;

	lcObjectHistory<lcGroupHistoryState>::Merge(mStartState.Groups, mEndState.Groups, OtherModelHistoryEdit->mStartState.Groups, OtherModelHistoryEdit->mEndState.Groups);
	lcObjectHistory<lcPieceHistoryState>::Merge(mStartState.Pieces, mEndState.Pieces, OtherModelHistoryEdit->mStartState.Pieces, OtherModelHistoryEdit->mEndState.Pieces);
	lcObjectHistory<lcCameraHistoryState>::Merge(mStartState.Cameras, mEndState.Cameras, OtherModelHistoryEdit->mStartState.Cameras, OtherModelHistoryEdit->mEndState.Cameras);
	lcObjectHistory<lcLightHistoryState>::Merge(mStartState.Lights, mEndState.Lights, OtherModelHistoryEdit->mStartState.Lights, OtherModelHistoryEdit->mEndState.Lights);

	if (OtherModelHistoryEdit->mEndState.Instructions)
	{
		if (!mStartState.Instructions)
			mStartState.Instructions = std::move(OtherModelHistoryEdit->mStartState.Instructions);

		mEndState.Instructions = std::move(OtherModelHistoryEdit->mEndState.Instructions);
	}
}

void lcModelHistoryProperties::SaveStartState(const lcModel* Model)
{
	SaveState(mStartState, Model);
}

void lcModelHistoryProperties::SaveEndState(const lcModel* Model)
{
	SaveState(mEndState, Model);
}

void lcModelHistoryProperties::LoadStartState(lcModel* Model) const
{
	LoadState(mStartState, Model);
}

void lcModelHistoryProperties::LoadEndState(lcModel* Model) const
{
	LoadState(mEndState, Model);
}

bool lcModelHistoryProperties::StateChanged() const
{
	return mStartState != mEndState;
}

void lcModelHistoryProperties::RenamePieces(const std::vector<lcModelPieceRename>& Renames, const lcPieceData* ModelPieceData)
{
	auto RenameModel = [&Renames, ModelPieceData](lcModelProperties& Properties)
	{
		for (const lcModelPieceRename& Rename : Renames)
		{
			if (Rename.PieceData != ModelPieceData || Properties.mFileName.compare(Rename.OldName, Qt::CaseInsensitive) != 0)
				continue;

			if (Properties.mModelName == Properties.mFileName)
				Properties.mModelName = Rename.NewName;

			Properties.mFileName = Rename.NewName;
			break;
		}
	};

	RenameModel(mStartState);
	RenameModel(mEndState);
}

void lcModelHistoryProperties::SaveState(lcModelProperties& State, const lcModel* Model)
{
	State = Model->GetProperties();
}

void lcModelHistoryProperties::LoadState(const lcModelProperties& State, lcModel* Model)
{
	Model->LoadModelPropertiesState(State);
}
