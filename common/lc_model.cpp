#include "lc_global.h"
#include "lc_model.h"
#include "lc_modelproxy.h"
#include "lc_modelhistory.h"
#include "lc_partimages.h"
#include "lc_povrayexport.h"
#include "piece.h"
#include "camera.h"
#include "light.h"
#include "group.h"
#include "project.h"
#include "lc_mainwindow.h"
#include "lc_profile.h"
#include "lc_library.h"
#include "lc_scene.h"
#include "lc_connectiongraph.h"
#include "lc_connectionplacement.h"
#include "lc_traintrack.h"
#include "lc_piecedata.h"
#include "lc_view.h"
#include "lc_rendertarget.h"
#include "minifig.h"
#include "lc_arraydialog.h"
#include "lc_decoratedialog.h"
#include "lc_minifigdialog.h"
#include "lc_mirrordialog.h"
#include "lc_partsetsdialog.h"
#include "lc_steplines.h"
#include "lc_stepsuggestiondialog.h"
#include "lc_groupdialog.h"
#include "lc_editgroupsdialog.h"
#include "lc_qpropertiesdialog.h"
#include "lc_qutils.h"
#include "lc_lxf.h"
#include "lc_previewwidget.h"
#include "lc_thumbnailmanager.h"
#include "lc_string.h"

void lcModelProperties::LoadDefaults()
{
	mAuthor = lcGetProfileString(LC_PROFILE_DEFAULT_AUTHOR_NAME);
	mAmbientColor = lcVector3FromColor(lcGetProfileUInt(LC_PROFILE_DEFAULT_AMBIENT_COLOR));
}

void lcModelProperties::SaveDefaults()
{
	lcSetProfileUInt(LC_PROFILE_DEFAULT_AMBIENT_COLOR, lcColorFromVector3(mAmbientColor));
}

void lcModelProperties::SaveLDraw(QTextStream& Stream) const
{
	const QLatin1String LineEnding("\r\n");

	Stream << QLatin1String("0 ") << GetDescriptionLine() << LineEnding;
	Stream << QLatin1String("0 Name: ") << mModelName << LineEnding;
	Stream << QLatin1String("0 Author: ") << mAuthor << LineEnding;

	if (!mComments.isEmpty())
	{
		const QStringList Comments = mComments.split('\n');
		for (const QString& Comment : Comments)
			Stream << QLatin1String("0 !LEOCAD MODEL COMMENT ") << Comment << LineEnding;
	}

//	lcVector3 mAmbientColor;
}

QString lcModelProperties::GetDescriptionLine() const
{
	QString Line = mDescription;
	Line.replace(QLatin1Char('\r'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' '));

	QTextStream LineStream(&Line, QIODevice::ReadOnly);
	QString Token;
	LineStream >> Token;

	// These are read as something else at the beginning of a file or model, and the first three even begin or end a model.
	static const QStringList Commands = { QStringLiteral("FILE"), QStringLiteral("NOFILE"), QStringLiteral("!DATA"), QStringLiteral("!LEOCAD"), QStringLiteral("Name:"), QStringLiteral("Author:") };

	return Commands.contains(Token) ? QLatin1String("// ") + Line : Line;
}

bool lcModelProperties::ParseLDrawHeader(QString Line, bool FirstLine)
{
	QTextStream LineStream(&Line, QIODevice::ReadOnly);

	QString Token;
	LineStream >> Token;
	const int StartPos = LineStream.pos();
	LineStream >> Token;

	if (Token == QLatin1String("!LEOCAD"))
		return false;

	if (Token == QLatin1String("Name:"))
	{
		mModelName = LineStream.readLine().mid(1);
		return true;
	}

	if (Token == QLatin1String("Author:"))
	{
		mAuthor = LineStream.readLine().mid(1);
		return true;
	}

	if (FirstLine)
	{
		LineStream.seek(StartPos);
		mDescription = LineStream.readLine().mid(1);
		return true;
	}

	return false;
}

void lcModelProperties::ParseLDrawLine(QTextStream& Stream)
{
	QString Token;
	Stream >> Token;

	if (Token == QLatin1String("AUTHOR"))
		mAuthor = Stream.readLine().mid(1);
	else if (Token == QLatin1String("DESCRIPTION"))
		mDescription = Stream.readLine().mid(1);
	else if (Token == QLatin1String("COMMENT"))
	{
		QString Comment = Stream.readLine().mid(1);
		if (!mComments.isEmpty())
			mComments += '\n';
		mComments += Comment;
	}
}

void lcPOVRayOptions::ParseLDrawLine(QTextStream& LineStream)
{
	QString Token;
	LineStream >> Token;

	if (Token == QLatin1String("HEADER_INCLUDE_FILE"))
	{
		HeaderIncludeFile = LineStream.readAll().trimmed();
	}
	else if (Token == QLatin1String("FOOTER_INCLUDE_FILE"))
	{
		FooterIncludeFile = LineStream.readAll().trimmed();
	}
	else if (Token == QLatin1String("FLOOR_AXIS"))
	{
		LineStream >> FloorAxis;
		if (FloorAxis < 0 || FloorAxis > 2)
			FloorAxis = 1; // y
	}
	else if (Token == QLatin1String("FLOOR_COLOR_RGB"))
		LineStream >> FloorColor[0] >> FloorColor[1] >> FloorColor[2];
	else if (Token == QLatin1String("FLOOR_AMBIENT"))
		LineStream >> FloorAmbient;
	else if (Token == QLatin1String("FLOOR_DIFFUSE"))
		LineStream >> FloorDiffuse;
	else if (Token == QLatin1String("EXCLUDE_FLOOR"))
		ExcludeFloor = true;
	else if (Token == QLatin1String("EXCLUDE_BACKGROUND"))
		ExcludeBackground = true;
	else if (Token == QLatin1String("NO_REFLECTION"))
		NoReflection = true;
	else if (Token == QLatin1String("NO_SHADOWS"))
		NoShadow = true;
	else if (Token == QLatin1String("USE_LGEO"))
		UseLGEO = true;
}

void lcPOVRayOptions::SaveLDraw(QTextStream& Stream) const
{
	const QLatin1String LineEnding("\r\n");
	if (!HeaderIncludeFile.isEmpty())
		Stream << QLatin1String("0 !LEOCAD POV_RAY HEADER_INCLUDE_FILE ") << HeaderIncludeFile << LineEnding;
	if (!FooterIncludeFile.isEmpty())
		Stream << QLatin1String("0 !LEOCAD POV_RAY FOOTER_INCLUDE_FILE ") << FooterIncludeFile << LineEnding;
	if (FloorAxis != 1)
		Stream << QLatin1String("0 !LEOCAD POV_RAY FLOOR_AXIS ") << FloorAxis << LineEnding;
	if (FloorColor != lcVector3(0.8f,0.8f,0.8f))
		Stream << QLatin1String("0 !LEOCAD POV_RAY FLOOR_COLOR_RGB ") << FloorColor[0] << ' ' << FloorColor[1] << ' ' << FloorColor[2] << LineEnding;
	if (FloorAmbient != 0.4f)
		Stream << QLatin1String("0 !LEOCAD POV_RAY FLOOR_AMBIENT ") << FloorAmbient << LineEnding;
	if (FloorDiffuse != 0.4f)
		Stream << QLatin1String("0 !LEOCAD POV_RAY FLOOR_DIFFUSE ") << FloorDiffuse << LineEnding;
	if (ExcludeFloor)
		Stream << QLatin1String("0 !LEOCAD POV_RAY EXCLUDE_FLOOR") << LineEnding;
	if (ExcludeBackground)
		Stream << QLatin1String("0 !LEOCAD POV_RAY EXCLUDE_BACKGROUND") << LineEnding;
	if (NoReflection)
		Stream << QLatin1String("0 !LEOCAD POV_RAY NO_REFLECTION") << LineEnding;
	if (NoShadow)
		Stream << QLatin1String("0 !LEOCAD POV_RAY NO_SHADOWS") << LineEnding;
	if (UseLGEO)
		Stream << QLatin1String("0 !LEOCAD POV_RAY USE_LGEO") << LineEnding;
}

lcModel::lcModel(const QString& FileName, Project* Project, bool Preview)
	: mProject(Project), mIsPreview(Preview)
{
	mProperties.mModelName = FileName;
	mProperties.mFileName = FileName;
	mProperties.LoadDefaults();

	mCurrentStep = 1;
}

void lcModel::SetProject(Project* Project, bool PreserveAssetDirectory)
{
	if (mProject && mProject != Project)
	{
		InvalidateHandles();

		if (PreserveAssetDirectory)
		{
			const QString SourceFileName = mProject->GetFileName();
			const QString SourceDirectory = SourceFileName.isEmpty() ? QString() : QFileInfo(SourceFileName).absolutePath();

			PreserveAssetSourceDirectory(SourceDirectory, false);
		}
	}

	mProject = Project;
}

void lcModel::PreserveAssetSourceDirectory(const QString& Directory, bool PreferCurrentDirectory)
{
	if (!Directory.isEmpty())
	{
		const QString CleanDirectory = QDir::cleanPath(Directory);
		const std::vector<QString>::iterator NewEnd = std::remove(mAssetSourceDirectories.begin(), mAssetSourceDirectories.end(), CleanDirectory);

		mAssetSourceDirectories.erase(NewEnd, mAssetSourceDirectories.end());

		if (mPreferCurrentAssetDirectory)
			mAssetSourceDirectories.insert(mAssetSourceDirectories.begin(), CleanDirectory);
		else
			mAssetSourceDirectories.push_back(CleanDirectory);
	}

	mPreferCurrentAssetDirectory = PreferCurrentDirectory;
}

lcModelAssetSourceState lcModel::GetAssetSourceState() const
{
	return { mAssetSourceDirectories, mPreferCurrentAssetDirectory };
}

void lcModel::RestoreAssetSourceState(const lcModelAssetSourceState& State)
{
	mAssetSourceDirectories = State.Directories;
	mPreferCurrentAssetDirectory = State.PreferCurrentDirectory;
}

std::vector<QString> lcModel::GetAssetSearchDirectories() const
{
	std::vector<QString> Directories;
	QString CurrentDirectory;

	if (mProject && !mProject->GetFileName().isEmpty())
		CurrentDirectory = QFileInfo(mProject->GetFileName()).absolutePath();

	if (mPreferCurrentAssetDirectory && !CurrentDirectory.isEmpty())
		Directories.push_back(CurrentDirectory);

	for (const QString& Directory : mAssetSourceDirectories)
	{
		if (mPreferCurrentAssetDirectory && Directory == CurrentDirectory)
			continue;

		Directories.push_back(Directory);
	}

	if (!mPreferCurrentAssetDirectory && !CurrentDirectory.isEmpty() &&
		std::find(mAssetSourceDirectories.begin(), mAssetSourceDirectories.end(), CurrentDirectory) == mAssetSourceDirectories.end())
		Directories.push_back(CurrentDirectory);

	return Directories;
}

bool lcModel::IsInActiveProject() const
{
	return !mIsPreview && mProject && mProject == lcGetActiveProject();
}

lcModel::~lcModel()
{
	InvalidateHandles();

	mPreviewInsertPieceInfo.clear();

	if (mPieceData)
	{
		if (mPieceData->GetModel() == this)
		{
			if (gMainWindow && gMainWindow->GetInsertPieceData() == mPieceData)
				gMainWindow->SetInsertPieceData(nullptr);

			// Keep the name indexed while placements still reference the deleted model.
			lcGetPiecesLibrary()->InvalidatePieceDataLoad(mPieceData.Get());
			mPieceData->DetachContainer();
			mPieceData->SetFailed(tr("Model '%1' was deleted.").arg(QString::fromLatin1(mPieceData->mFileName)));
		}

		mPieceData.Reset();
	}

	DeleteModel();
}

bool lcModel::GetPieceWorldMatrix(lcPiece* Piece, lcMatrix44& ParentWorldMatrix) const
{
	for (const std::unique_ptr<lcPiece>& ModelPiece : mPieces)
	{
		if (ModelPiece.get() == Piece)
		{
			ParentWorldMatrix = lcMul(ModelPiece->mModelWorld, ParentWorldMatrix);
			return true;
		}

		const lcPieceData* PieceData = ModelPiece->mPieceData.Get();

		if (PieceData->IsModel())
		{
			lcMatrix44 WorldMatrix = lcMul(ModelPiece->mModelWorld, ParentWorldMatrix);

			if (PieceData->GetPieceWorldMatrix(Piece, WorldMatrix))
			{
				ParentWorldMatrix = WorldMatrix;
				return true;
			}
		}
	}

	return false;
}

const lcModel* lcModel::FindHistorySubmodel(const lcPieceHistoryState& State) const
{
	if (!mProject)
		return nullptr;

	const lcPieceData* Data = mProject->FindPieceData(lcPiecesLibrary::NormalizePieceDataName(State.PieceId.toLatin1().constData()));

	return Data && Data->IsModel() ? Data->GetModel() : nullptr;
}

bool lcModel::IncludesModel(const lcModel* Model) const
{
	return this == Model || ReferencesModel(Model, {});
}

// Without recursion, because this is also used for files with models that are nested too deep.
bool lcModel::ReferencesModel(const lcModel* Model, const std::map<std::string, const lcModel*>& Replacements) const
{
	std::unordered_set<const lcModel*> Visited = { this };
	std::vector<const lcModel*> Models = { this };

	while (!Models.empty())
	{
		const lcModel* Current = Models.back();
		Models.pop_back();

		// An MPD definition takes precedence over a same-named library part on reload.
		// Resolve the serialized ID even when the live placement still uses the part.
		const auto CheckReference = [&](const QString& Id, const lcPieceData* Data)
		{
			const lcModel* Child = Data ? Data->GetModel() : nullptr;

			if (!Replacements.empty() || !Child)
			{
				const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Id.toLatin1().constData());
				const auto It = Replacements.find(Name);

				if (It != Replacements.end())
					Child = It->second;
				else if (!Child && Current->mProject)
				{
					const lcPieceData* Local = Current->mProject->FindPieceData(Name);
					Child = Local ? Local->GetModel() : nullptr;
				}
			}

			if (Child && Child != Model && Visited.insert(Child).second)
				Models.push_back(Child);

			return Child && Child == Model;
		};

		for (const std::unique_ptr<lcPiece>& Piece : Current->mPieces)
			if (CheckReference(Piece->GetID(), Piece->mPieceData.Get()))
				return true;

		// Rollback must still be able to restore every original submodel reference.
		if (Current->IsBatchEditActive())
			for (const lcPieceHistoryState& State : Current->mEdit->History->GetStartPieces())
				if (CheckReference(State.PieceId, nullptr))
					return true;
	}

	return false;
}

void lcModel::DeleteModel()
{
	if (gMainWindow && IsInActiveProject())
		for (const std::unique_ptr<lcCamera>& Camera : mCameras)
			RemoveCameraFromViews(Camera.get());

	mPieces.Clear();
	mCameras.clear();
	mLights.clear();
	mGroups.clear();
	mFileLines.clear();
	mFilePieceLines.clear();
	mHasStepRotations = false;
	mInstructionsData = lcInstructionsModelData();
	mFileLastStep = 1;
	mFileEmptySteps = 0;
	mHasDirectGeometry = false;
}

void lcModel::CreatePieceData(Project* Project)
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	bool Reused;
	mPieceData = Library->AcquireModelPieceData(mProperties.mFileName.toLatin1().constData(), Project, Reused);
	mPieceData->SetModel(this);

	if (Reused)
	{
		// Reusing a referenced name can turn an existing placement into a cycle.
		mPieces.RemoveIf([this](const lcPiece* Piece)
		{
			return Piece->mPieceData && Piece->mPieceData->IncludesModel(this);
		});
	}

	// The model owns the reference acquired by AcquireModelPieceData(), including while
	// mesh requests are deferred until its source lines have been parsed.
	if (!Project->DefersModelMeshRequests())
	{
		if (mIsPreview)
			Library->RequestPieceDataLoad(mPieceData.Get(), lcLoadPriority::Normal);
		else
		{
			Library->WaitForPieceData(mPieceData);

			std::vector<lcModel*> UpdatedModels;
			UpdatePieceData(UpdatedModels);
		}
	}

	if (Reused)
	{
		UpdateAllViews();

		if (!Project->DefersModelMeshRequests())
			UpdateReferencedModels();
	}
}

bool lcModel::RebindPieceData(lcPieceData* Previous, lcPieceData* Replacement)
{
	bool Changed = false;

	mPieces.RemoveIf([this, Previous, Replacement, &Changed](lcPiece* Piece)
	{
		if (Piece->mPieceData != Previous)
			return false;

		Changed = true;

		if (Replacement->IncludesModel(this))
			return true;

		const QString PieceId = Piece->GetID();
		Piece->SetPieceData(lcPieceDataRef(Replacement), PieceId, false, false);

		return false;
	});

	return Changed;
}

bool lcModel::IsInlinePart() const
{
	// Parts can also use other files of the library, which are loaded as pieces.
	return mHasDirectGeometry && (mPieces.empty() || GetFileName().endsWith(QLatin1String(".dat"), Qt::CaseInsensitive));
}

const lcPieceData* lcModel::GetBasePart() const
{
	if (mBasePart.isEmpty() || mBasePart.size() >= LC_PIECE_NAME_LEN || !IsInlinePart())
		return nullptr;

	// Only parts of the library, so this can't lead to another file or back to this model.
	const lcPieceData* const PieceData = lcGetPiecesLibrary()->FindPieceData(mBasePart.toLatin1().constData(), nullptr);

	return PieceData && PieceData->IsLibraryPiece() ? PieceData : nullptr;
}

void lcModel::QueueMeshBuild()
{
	mPieceData->SetModel(this);
	lcGetPiecesLibrary()->RebuildModelPieceData(mPieceData.Get());
}

void lcModel::UpdateAllViews() const
{
	lcView::UpdateProjectViews(mProject);
}

std::vector<lcPieceData*> lcModel::UpdateReferencedPieceData() const
{
	std::vector<lcPieceData*> ChangedPieces;
	std::vector<lcModel*> UpdatedModels;

	for (const std::unique_ptr<lcModel>& Model : mProject->GetModels())
	{
		if (Model->IncludesModel(this))
		{
			Model->UpdatePieceData(UpdatedModels);
			ChangedPieces.push_back(Model->GetPieceData());
		}
	}

	return ChangedPieces;
}

void lcModel::UpdateReferencedModels() const
{
	if (mIsPreview || !mProject)
		return;

	const std::vector<lcPieceData*> ChangedPieces = UpdateReferencedPieceData();

	if (!gMainWindow || !IsInActiveProject())
		return;

	gMainWindow->ScheduleAssetUpdate();
	lcGetPiecesLibrary()->GetThumbnailManager()->RefreshPieces(ChangedPieces);

	if (gMainWindow->GetPreviewWidget())
		gMainWindow->GetPreviewWidget()->RefreshModel(this);
}

std::vector<lcPieceDataRef> lcModel::GetRequiredPieceData() const
{
	std::vector<lcPieceDataRef> RequiredPieceData;
	std::unordered_set<const lcModel*> Visited;

	const std::function<void(const lcModel*)> Collect = [&RequiredPieceData, &Visited, &Collect](const lcModel* Model)
	{
		if (!Model || !Visited.insert(Model).second)
			return;

		if (Model->mPieceData)
			RequiredPieceData.push_back(Model->mPieceData);

		lcModelProxy& Proxy = Model->GetProxy();
		std::vector<lcPieceDataRef> ModelPieceData;

		// Models with many pieces only use a few parts.
		Proxy.Update();
		Proxy.AddPieceData(ModelPieceData);

		for (const lcPieceDataRef& PieceData : ModelPieceData)
		{
			if (PieceData->IsModel())
				Collect(PieceData->GetModel());
			else if (PieceData->IsProject())
				Collect(PieceData->GetProject()->GetMainModel());
			else
				RequiredPieceData.push_back(PieceData);
		}
	};

	Collect(this);

	std::sort(RequiredPieceData.begin(), RequiredPieceData.end());
	RequiredPieceData.erase(std::unique(RequiredPieceData.begin(), RequiredPieceData.end()), RequiredPieceData.end());

	return RequiredPieceData;
}

std::vector<lcPiece*> lcModel::GetRequiredSynthPieces() const
{
	std::vector<lcPiece*> Required;
	std::unordered_set<const lcModel*> Visited;

	const std::function<void(const lcModel*)> Collect = [&Required, &Visited, &Collect](const lcModel* Model)
	{
		if (!Model || !Visited.insert(Model).second)
			return;

		lcModelProxy& Proxy = Model->GetProxy();
		std::vector<lcPieceDataRef> ModelPieceData;

		Proxy.Update();
		Proxy.AddPieceData(ModelPieceData);

		for (const lcPieceDataRef& PieceData : ModelPieceData)
		{
			if (PieceData->IsModel())
				Collect(PieceData->GetModel());
			else if (PieceData->IsProject())
				Collect(PieceData->GetProject()->GetMainModel());
		}

		for (lcPiece* Piece : Proxy.GetSynthPieces())
			if (!Piece->mPieceData->IsModel() && !Piece->mPieceData->IsProject())
				Required.push_back(Piece);
	};

	Collect(this);

	return Required;
}

void lcModel::WaitForAssets() const
{
	const std::vector<lcPieceDataRef> RequiredPieceData = GetRequiredPieceData();
	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	Library->WaitForPieceData(RequiredPieceData);
	Library->WaitForSynthMeshes(GetRequiredSynthPieces());

	// Temporary minifigure and thumbnail models have no container piece to update.
	if (mPieceData)
	{
		std::vector<lcModel*> UpdatedModels;
		const_cast<lcModel*>(this)->UpdatePieceData(UpdatedModels);
	}
}

lcResult<void> lcModel::EnsureAssetsReady() const
{
	WaitForAssets();

	const std::vector<lcPieceDataRef> RequiredPieceData = GetRequiredPieceData();
	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	for (const lcPieceDataRef& RequiredData : RequiredPieceData)
	{
		if (RequiredData->GetAssetState() == lcAssetState::Loaded)
			continue;

		const QString Error = Library->GetPieceDataLoadError(RequiredData.Get());

		if (!Error.isEmpty())
			return lcUnexpected(Error);

		return lcUnexpected(tr("Could not load all required pieces."));
	}

	const std::vector<lcPiece*> GeneratedPieces = GetRequiredSynthPieces();

	for (const lcPiece* Piece : GeneratedPieces)
		if (!Piece->HasGeneratedMesh())
		{
			QString Error = Library->GetSynthMeshError(Piece);

			if (Error.isEmpty())
				Error = tr("Could not generate geometry for piece '%1'.").arg(QString::fromLatin1(Piece->mPieceData->mFileName));

			return lcUnexpected(Error);
		}

	return lcResult<void>();
}

void lcModel::UpdatePieceData(std::vector<lcModel*>& UpdatedModels)
{
	if (std::find(UpdatedModels.begin(), UpdatedModels.end(), this) != UpdatedModels.end())
		return;

	UpdatedModels.push_back(this);

	const lcMesh* Mesh = mPieceData->GetDisplayMesh();

	if (mPieces.empty() && !Mesh)
	{
		mPieceData->SetBoundingBox(lcVector3(0.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 0.0f));
		return;
	}

	lcModelProxy& Proxy = GetProxy();
	Proxy.Update();

	const quint64 MeshId = Mesh ? Mesh->GetId() : 0;

	if (mUpdatedBoundsRevision == Proxy.GetRevision() && mUpdatedBoundsMeshId == MeshId)
	{
		mPieceData->SetBoundingBox(mUpdatedBounds[0], mUpdatedBounds[1]);
		return;
	}

	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsVisibleInSubModel())
		{
			Piece->mPieceData->UpdateBoundingBox(UpdatedModels);
			CompareBoundingBox(Piece.get(), Piece->GetWorldMatrixAtStep(LC_STEP_MAX), Min, Max);
		}
	}

	if (Mesh)
	{
		Min = lcMin(Min, Mesh->mBoundingBox.Min);
		Max = lcMax(Max, Mesh->mBoundingBox.Max);
	}

	if (!lcBoundingBoxIsValid(Min, Max))
		Min = Max = lcVector3(0.0f, 0.0f, 0.0f);

	mPieceData->SetBoundingBox(Min, Max);

	mUpdatedBounds[0] = Min;
	mUpdatedBounds[1] = Max;
	mUpdatedBoundsRevision = Proxy.GetRevision();
	mUpdatedBoundsMeshId = MeshId;
}

void lcModel::CompareBoundingBox(const lcPiece* Piece, const lcMatrix44& PieceWorldMatrix, lcVector3& Min, lcVector3& Max) const
{
	const lcModel* const Submodel = lcPiece::GetSubmodel(Piece->mPieceData.Get());

	if (!Submodel || !IsLarge())
	{
		Piece->CompareBoundingBox(PieceWorldMatrix, Min, Max);
		return;
	}

	std::vector<lcVector3> Points;

	Submodel->AddApproximateBoundingBoxPoints(PieceWorldMatrix, Points);

	for (const lcVector3& Point : Points)
	{
		Min = lcMin(Point, Min);
		Max = lcMax(Point, Max);
	}
}

void lcModel::AddApproximateBoundingBoxPoints(const lcMatrix44& WorldMatrix, std::vector<lcVector3>& Points) const
{
	const lcMesh* const Mesh = mPieceData ? mPieceData->GetDisplayMesh() : nullptr;
	lcModelProxy& Proxy = GetProxy();

	Proxy.Update();

	if (Mesh)
	{
		lcVector3 Corners[8];
		lcGetBoxCorners(Mesh->mBoundingBox, Corners);

		for (const lcVector3& Corner : Corners)
			Points.push_back(lcMul31(Corner, WorldMatrix));
	}

	Proxy.AddBoundingBoxPoints(WorldMatrix, Points);
}

// Returns the lines and steps of the pieces, or the ones with other steps in the same order.
std::vector<lcStepLinePiece> lcModel::GetStepLinePieces(const std::vector<lcStep>* Steps) const
{
	std::vector<lcStepLinePiece> Pieces;

	Pieces.reserve(mPieces.size());

	for (size_t PieceIndex = 0; PieceIndex < mPieces.size(); PieceIndex++)
	{
		const lcPiece* const Piece = mPieces[PieceIndex].get();
		const lcStep Step = Steps ? (*Steps)[PieceIndex] : Piece->GetStepShow();

		// The piece isn't saved at its line if its step changes.
		Pieces.push_back({ Step == Piece->GetStepShow() ? Piece->GetFileLine() : -1, Piece->GetOriginalFileLine(), Step });
	}

	return Pieces;
}

lcStepLineWriter lcModel::MakeStepLineWriter(const std::vector<lcStepLinePiece>& Pieces, lcStep LastStep, std::function<void(const QString& Line)> WriteFunction) const
{
	return lcStepLineWriter({ mFileLines, mFilePieceLines }, Pieces, LastStep, [this](lcStep LastPieceStep) { return GetEmptyLastSteps(LastPieceStep); }, std::move(WriteFunction));
}

// Counts the rotation lines that are saved.
size_t lcModel::CountStepRotations(const std::vector<lcStepLinePiece>& Pieces) const
{
	size_t Count = 0;
	lcStepLineWriter LineWriter = MakeStepLineWriter(Pieces, 0, [&Count](const QString& Line) { Count += lcStepLineWriter::IsRotation(Line); });

	for (const lcStepLinePiece& Piece : Pieces)
		LineWriter.BeginPiece(Piece);

	LineWriter.Finish();

	return Count;
}

size_t lcModel::GetStepRotationCount() const
{
	return mHasStepRotations ? CountStepRotations(GetStepLinePieces(nullptr)) : 0;
}

size_t lcModel::GetRemovedStepRotations(const std::vector<lcStep>& Steps) const
{
	if (Steps.size() != mPieces.size() || !mHasStepRotations)
		return 0;

	std::vector<lcStepLinePiece> Pieces = GetStepLinePieces(&Steps);

	std::stable_sort(Pieces.begin(), Pieces.end(), [](const lcStepLinePiece& First, const lcStepLinePiece& Second) { return First.Step < Second.Step; });

	const size_t OldCount = GetStepRotationCount();
	const size_t NewCount = CountStepRotations(Pieces);

	return OldCount > NewCount ? OldCount - NewCount : 0;
}

lcInstructionsRemovedData lcModel::GetRemovedInstructions(const std::vector<lcStep>& Steps) const
{
	bool Modified = false;
	lcStep LastStep = 1;

	for (size_t PieceIndex = 0; PieceIndex < mPieces.size() && Steps.size() == mPieces.size(); PieceIndex++)
	{
		Modified |= mPieces[PieceIndex]->GetStepShow() != Steps[PieceIndex];
		LastStep = lcMax(LastStep, Steps[PieceIndex]);
	}

	if (!Modified)
		return lcInstructionsRemovedData();

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		LastStep = lcMax(LastStep, Camera->GetLastStep());

	for (const std::unique_ptr<lcLight>& Light : mLights)
		LastStep = lcMax(LastStep, Light->GetLastStep());

	return lcInstructionsModelData(mInstructionsData).ReplaceSteps(GetLastStep(), LastStep);
}

void lcModel::SaveLDraw(QTextStream& Stream, bool SelectedOnly, lcStep LastStep, lcModelSaveMode SaveMode) const
{
	const QLatin1String LineEnding("\r\n");

	mProperties.SaveLDraw(Stream);

	mPOVRayOptions.SaveLDraw(Stream);

	if (!mBasePart.isEmpty())
		Stream << QLatin1String("0 !LEOCAD PART BASE ") << mBasePart << LineEnding;

	if (!SelectedOnly)
		mInstructionsData.SaveSettings(Stream);

	std::vector<lcGroup*> CurrentGroups;
	lcStepLineWriter LineWriter = MakeStepLineWriter(GetStepLinePieces(nullptr), LastStep, [&Stream](const QString& Line) { Stream << Line; });

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (SelectedOnly && !Piece->IsSelected())
			continue;

		if (SaveMode == lcModelSaveMode::CompletedModel && !Piece->IsVisibleInSubModel())
			continue;

		if (!LineWriter.BeginPiece({ Piece->GetFileLine(), Piece->GetOriginalFileLine(), Piece->GetStepShow() }))
			break;

		lcGroup* PieceGroup = Piece->GetGroup();

		if (PieceGroup)
		{
			if (CurrentGroups.empty() || (!CurrentGroups.empty() && PieceGroup != CurrentGroups[CurrentGroups.size() - 1]))
			{
				std::deque<lcGroup*> PieceParents;

				for (lcGroup* Group = PieceGroup; Group; Group = Group->mGroup)
					PieceParents.push_front(Group);

				std::deque<lcGroup*>::iterator ParentsToAdd = PieceParents.begin();

				while (!CurrentGroups.empty())
				{
					lcGroup* Group = CurrentGroups.back();
					const std::deque<lcGroup*>::iterator ParentFound = std::find(PieceParents.begin(), PieceParents.end(), Group);

					if (ParentFound == PieceParents.end())
					{
						CurrentGroups.pop_back();
						Stream << QLatin1String("0 !LEOCAD GROUP END\r\n");
					}
					else
					{
						ParentsToAdd = ParentFound + 1;
						break;
					}
				}

				for (std::deque<lcGroup*>::iterator ParentIt = ParentsToAdd; ParentIt != PieceParents.end(); ParentIt++)
				{
					lcGroup* Group = *ParentIt;
					CurrentGroups.emplace_back(Group);
					Stream << QLatin1String("0 !LEOCAD GROUP BEGIN ") << Group->mName << LineEnding;
				}
			}
		}
		else
		{
			while (CurrentGroups.size())
			{
				CurrentGroups.pop_back();
				Stream << QLatin1String("0 !LEOCAD GROUP END\r\n");
			}
		}

		if (Piece->mPieceData->GetSynthInfo())
		{
			Stream << QLatin1String("0 !LEOCAD SYNTH BEGIN\r\n");

			const std::vector<lcPieceControlPoint>& ControlPoints = Piece->GetControlPoints();
			for (const lcPieceControlPoint& ControlPoint : ControlPoints)
			{
				Stream << QLatin1String("0 !LEOCAD SYNTH CONTROL_POINT");

				const float* FloatMatrix = ControlPoint.Transform.GetFloats();
				const float Numbers[13] = { FloatMatrix[12], -FloatMatrix[14], FloatMatrix[13], FloatMatrix[0], -FloatMatrix[8], FloatMatrix[4], -FloatMatrix[2], FloatMatrix[10], -FloatMatrix[6], FloatMatrix[1], -FloatMatrix[9], FloatMatrix[5], ControlPoint.Scale };

				for (int NumberIdx = 0; NumberIdx < 13; NumberIdx++)
					Stream << ' ' << lcFormatValue(Numbers[NumberIdx], NumberIdx < 3 ? 4 : 6);

				Stream << LineEnding;
			}
		}

		Piece->SaveLDraw(Stream);

		if (Piece->mPieceData->GetSynthInfo())
			Stream << QLatin1String("0 !LEOCAD SYNTH END\r\n");
	}

	LineWriter.Finish();

	while (CurrentGroups.size())
	{
		CurrentGroups.pop_back();
		Stream << QLatin1String("0 !LEOCAD GROUP END\r\n");
	}

	if (!SelectedOnly)
	{
		// Data of steps that are gone is kept for undo, but not saved.
		const lcStep ModelLastStep = GetLastStep();

		mInstructionsData.SaveSteps(Stream, LastStep ? lcMin(LastStep, ModelLastStep) : ModelLastStep);
	}

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		if (!SelectedOnly || Camera->IsSelected())
			Camera->SaveLDraw(Stream);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		if (!SelectedOnly || Light->IsSelected())
			Light->SaveLDraw(Stream);

	Stream.flush();
}

// The steps of the file that are left over when the model gets fewer steps are not saved, except for the end of the last one that many programs write.
lcStep lcModel::GetEmptyLastSteps(lcStep LastPieceStep) const
{
	return LastPieceStep < mFileLastStep ? lcMin(mFileEmptySteps, static_cast<lcStep>(1)) : mFileEmptySteps;
}

lcResult<lcModelPieceLine> lcModel::ParsePieceLine(const QString& Line, QTextStream& LineStream)
{
	lcModelPieceLine Piece;

	// The stream also reads the beginning of a word as a number, and a line without the last number would use the part 3001.dat as 3001 and dat.
	const auto IsAtSpace = [&Line, &LineStream]()
	{
		const int Position = static_cast<int>(LineStream.pos());

		return Position >= Line.size() || Line[Position].isSpace();
	};

	LineStream >> Piece.ColorCode;
	bool Valid = IsAtSpace();

	for (float& Number : Piece.Numbers)
	{
		LineStream >> Number;
		Valid = Valid && std::isfinite(Number) && IsAtSpace();
	}

	if (!Valid || LineStream.status() != QTextStream::Ok)
		return lcUnexpected(tr("the color, position and matrix must be 13 numbers"));

	Piece.PartName = LineStream.readAll().trimmed();

	if (Piece.PartName.isEmpty())
		return lcUnexpected(tr("the name of the part is missing"));

	return Piece;
}

lcResult<void> lcModel::LoadLDraw(QIODevice& Device, Project* Project)
{
	return LoadLDraw(Device, Project, 1);
}

lcResult<void> lcModel::LoadLDraw(QIODevice& Device, Project* Project, int FirstLineNumber)
{
	std::unique_ptr<lcPiece> Piece;
	std::unique_ptr<lcCamera> Camera;
	std::unique_ptr<lcLight> Light;
	std::vector<lcGroup*> CurrentGroups;
	std::vector<lcPieceControlPoint> ControlPoints;
	int CurrentStep = 1;
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	mHasDirectGeometry = false;
	mBasePart.clear();

	mProperties.mAuthor.clear();
	mProperties.mDescription.clear();
	mProperties.mComments.clear();
	mAssetSourceDirectories.clear();
	mPreferCurrentAssetDirectory = true;
	mInstructionsData = lcInstructionsModelData();
	bool ReadingHeader = true;
	bool FirstLine = true;
	bool AfterStep = true;
	bool ExplicitModel = false;
	bool NameConflictsWithPart = false;
	int LineNumber = 0;
	QString Error;

	while (!Device.atEnd())
	{
		LineNumber++;

		if (LineNumber % 256 == 0 && !Project->ContinueLoad())
			break;

		const qint64 Pos = Device.pos();
		QString OriginalLine = Device.readLine();
		QString Line = OriginalLine.trimmed();
		QTextStream LineStream(&Line, QIODevice::ReadOnly);

		QString Token;
		LineStream >> Token;

		if (Token == QLatin1String("0"))
		{
			LineStream >> Token;

			if (Token == QLatin1String("FILE"))
			{
				ExplicitModel = true;
				QString Name = LineStream.readAll().trimmed();

				if (mProperties.mFileName != Name)
				{
					Device.seek(Pos);
					break;
				}

				continue;
			}
			else if (Token == QLatin1String("NOFILE") || Token == QLatin1String("!DATA"))
			{
				break;
			}

			if (ReadingHeader)
			{
				ReadingHeader = mProperties.ParseLDrawHeader(Line, FirstLine);
				FirstLine = false;

				if (ReadingHeader)
					continue;
			}

			if (Token == QLatin1String("STEP"))
			{
				Piece.reset();
				CurrentStep++;
				AfterStep = true;
				mFileLines.append(OriginalLine);
				continue;
			}

			// The rotation isn't used, but the line is kept. Directly after a STEP it belongs to that one.
			if (Token == QLatin1String("ROTSTEP"))
			{
				if (!AfterStep)
				{
					Piece.reset();
					CurrentStep++;
				}

				AfterStep = false;
				mHasStepRotations = true;
				mFileLines.append(OriginalLine);
				continue;
			}

			if (Token != QLatin1String("!LEOCAD"))
			{
				mFileLines.append(OriginalLine);

				if (Token == QLatin1String("!:"))
				{
					LineStream >> Token;

					if (Token == QLatin1String("1") || Token == QLatin1String("2") || Token == QLatin1String("3") || Token == QLatin1String("4") || Token == QLatin1String("5"))
						mHasDirectGeometry = true;
				}

				continue;
			}

			LineStream >> Token;

			if (Token == QLatin1String("MODEL"))
				mProperties.ParseLDrawLine(LineStream);
			else if (Token == QLatin1String("PART"))
			{
				// Other lines for parts stay in the file, they can be from a newer version.
				LineStream >> Token;

				if (Token == QLatin1String("BASE") && mBasePart.isEmpty())
					mBasePart = LineStream.readAll().trimmed();
				else
					mFileLines.append(OriginalLine);
			}
			else if (Token == QLatin1String("INSTRUCTIONS"))
			{
				const lcInstructionsLineResult Result = mInstructionsData.ParseLDrawLine(LineStream);

				if (Result == lcInstructionsLineResult::Invalid && Project)
					Project->AddLoadWarning(tr("Model '%1': building instructions with numbers or names that make no sense were ignored.").arg(GetFileName()));
				else if (Result == lcInstructionsLineResult::TooMuch && Project)
					Project->AddLoadWarning(tr("Model '%1': building instructions for steps after %2, or in more than %3 lines that this version doesn't know, or more than %4 callouts of a step, were ignored.").arg(GetFileName(), QString::number(lcInstructionsMaxStep), QString::number(lcInstructionsMaxUnknownLines), QString::number(lcInstructionsMaxCallouts)));
			}
			else if (Token == QLatin1String("PIECE"))
			{
				if (!Piece)
					Piece = std::make_unique<lcPiece>(nullptr);

				Piece->ParseLDrawLine(LineStream);
			}
			else if (Token == QLatin1String("CAMERA"))
			{
				if (!Camera)
					Camera = std::make_unique<lcCamera>(false);

				if (Camera->ParseLDrawLine(LineStream))
					AddCamera(std::move(Camera));
			}
			else if (Token == QLatin1String("LIGHT"))
			{
				if (!Light)
					Light = std::make_unique<lcLight>(lcVector3(0.0f, 0.0f, 0.0f), lcLightType::Point);

				if (Light->ParseLDrawLine(LineStream))
					AddLight(std::move(Light));
			}
			else if (Token == QLatin1String("POV_RAY"))
			{
				mPOVRayOptions.ParseLDrawLine(LineStream);
			}
			else if (Token == QLatin1String("GROUP"))
			{
				LineStream >> Token;

				if (Token == QLatin1String("BEGIN"))
				{
					QString Name = LineStream.readAll().trimmed();
					lcGroup* Group = GetGroup(Name, true);
					if (!CurrentGroups.empty())
						Group->mGroup = CurrentGroups[CurrentGroups.size() - 1];
					else
						Group->mGroup = nullptr;
					CurrentGroups.emplace_back(Group);
				}
				else if (Token == QLatin1String("END"))
				{
					if (!CurrentGroups.empty())
						CurrentGroups.pop_back();
				}
			}
			else if (Token == QLatin1String("SYNTH"))
			{
				LineStream >> Token;

				if (Token == QLatin1String("BEGIN"))
				{
					ControlPoints.clear();
				}
				else if (Token == QLatin1String("END"))
				{
					ControlPoints.clear();
				}
				else if (Token == QLatin1String("CONTROL_POINT"))
				{
					float Numbers[13];
					for (int TokenIdx = 0; TokenIdx < 13; TokenIdx++)
						LineStream >> Numbers[TokenIdx];

					lcPieceControlPoint& PieceControlPoint = ControlPoints.emplace_back();
					PieceControlPoint.Transform = lcMatrix44(lcVector4(Numbers[3], Numbers[9], -Numbers[6], 0.0f), lcVector4(Numbers[5], Numbers[11], -Numbers[8], 0.0f),
					                                         lcVector4(-Numbers[4], -Numbers[10], Numbers[7], 0.0f), lcVector4(Numbers[0], Numbers[2], -Numbers[1], 1.0f));
					PieceControlPoint.Scale = Numbers[12];
				}
			}

			continue;
		}
		else if (Token == QLatin1String("1"))
		{
			ReadingHeader = false;
			const lcResult<lcModelPieceLine> PieceLine = ParsePieceLine(Line, LineStream);

			if (!PieceLine)
			{
				Error = tr("Model '%1', line %2: invalid piece reference, %3.").arg(GetFileName(), QString::number(FirstLineNumber + LineNumber - 1), PieceLine.error());
				break;
			}

			const std::array<float, 12>& IncludeMatrix = PieceLine.value().Numbers;
			lcMatrix44 IncludeTransform(lcVector4(IncludeMatrix[3], IncludeMatrix[6], IncludeMatrix[9], 0.0f), lcVector4(IncludeMatrix[4], IncludeMatrix[7], IncludeMatrix[10], 0.0f),
										lcVector4(IncludeMatrix[5], IncludeMatrix[8], IncludeMatrix[11], 0.0f), lcVector4(IncludeMatrix[0], IncludeMatrix[1], IncludeMatrix[2], 1.0f));

			const QString PartId = PieceLine.value().PartName;

			QByteArray CleanId = PartId.toLatin1().toUpper().replace('\\', '/');

			if (Library->FindPrimitive(CleanId.constData()))
			{
				mFileLines.append(OriginalLine);
				mHasDirectGeometry = true;
			}
			else
			{
				if (!Piece)
					Piece = std::make_unique<lcPiece>(nullptr);

				if (!CurrentGroups.empty())
					Piece->SetGroup(CurrentGroups[CurrentGroups.size() - 1]);

				lcPieceDataRef PieceData = Library->AcquirePieceData(PartId.toLatin1().constData(), Project, lcAcquirePieceDataFlag::CreateMissing | lcAcquirePieceDataFlag::SearchProjectFolder);

				// An implicit filename is not an MPD definition. Let a same-named
				// library part resolve before treating the placement as a cycle.
				if (!ExplicitModel && PieceData->IsModel() && PieceData->GetModel() == this)
				{
					lcPieceDataRef Part = Library->AcquirePieceData(PartId.toLatin1().constData(), nullptr, lcAcquirePieceDataFlag::None);

					if (Part && Part->IsLibraryPiece())
					{
						PieceData = std::move(Part);
						NameConflictsWithPart = true;
					}
				}

				if (PieceData->IsModel() && PieceData->GetModel()->IncludesModel(this))
				{
					Error = tr("Model '%1', line %2: reference to '%3' would create a circular reference.").arg(GetFileName()).arg(FirstLineNumber + LineNumber - 1).arg(PartId);
					break;
				}

				const float* Matrix = IncludeTransform.GetFloats();
				const lcMatrix44 Transform(lcVector4(Matrix[0], Matrix[2], -Matrix[1], 0.0f), lcVector4(Matrix[8], Matrix[10], -Matrix[9], 0.0f),
									       lcVector4(-Matrix[4], -Matrix[6], Matrix[5], 0.0f), lcVector4(Matrix[12], Matrix[14], -Matrix[13], 1.0f));

				Piece->SetFileLine(mFileLines.size());
				Piece->SetPieceData(std::move(PieceData), PartId, false, false);
				Piece->Initialize(Transform, CurrentStep);
				Piece->SetColorCode(PieceLine.value().ColorCode);
				Piece->VerifyControlPoints(ControlPoints);
				Piece->SetControlPoints(ControlPoints);
				ControlPoints.clear();

				AddPiece(std::move(Piece));
				AfterStep = false;
			}
		}
		else
		{
			ReadingHeader = false;
			mFileLines.append(OriginalLine);

			if (Token == QLatin1String("2") || Token == QLatin1String("3") || Token == QLatin1String("4") || Token == QLatin1String("5"))
				mHasDirectGeometry = true;
		}

		FirstLine = false;
	}

	if (mHasStepRotations)
	{
		for (const std::unique_ptr<lcPiece>& FilePiece : mPieces)
			mFilePieceLines.push_back(FilePiece->GetFileLine());

		std::sort(mFilePieceLines.begin(), mFilePieceLines.end());
	}

	for (const QString& FileName : { mPOVRayOptions.HeaderIncludeFile, mPOVRayOptions.FooterIncludeFile })
		if (!FileName.isEmpty() && Project && !lcPOVRayExporter::CanInclude(FileName, mPOVRayOptions.UseLGEO))
			Project->AddLoadWarning(tr("Model '%1': the include file '%2' for POV-Ray is ignored. It must be the name of a file in the include folder of POV-Ray or LGEO, without a path.").arg(GetFileName(), FileName));

	mFileLastStep = mPieces.empty() ? 1 : mPieces.back()->GetStepShow();
	mFileEmptySteps = CurrentStep - mFileLastStep;


	if (!Error.isEmpty())
		return lcUnexpected(Error);

	if (NameConflictsWithPart)
	{
		// Reserve a separate internal name so undo and paste resolve the part too.
		// Keep the authored Name header and the project's disk filename unchanged.
		for (int Suffix = 1; ; Suffix++)
		{
			const QString Name = QStringLiteral("Model %1.ldr").arg(Suffix);
			const QByteArray Id = Name.toLatin1();

			if (Library->FindPieceData(Id.constData(), Project) || Library->FindPrimitive(Id.toUpper().constData()))
				continue;

			if (!Library->RenameModelPieceData(mPieceData.Get(), Id.constData()))
				return lcUnexpected(tr("Could not assign a unique name to model '%1'.").arg(GetFileName()));

			mProperties.mFileName = Name;
			break;
		}
	}

	SetCurrentStep(CurrentStep, false);
	return lcResult<void>();
}

bool lcModel::LoadLDD(const QString& FileData)
{
	std::vector<lcPiece*> Pieces;
	std::vector<std::vector<lcPiece*>> Groups;

	if (!lcImportLXFMLFile(FileData, mProject, Pieces, Groups))
	{
		for (lcPiece* Piece : Pieces)
			delete Piece;

		return false;
	}

	for (lcPiece* Piece : Pieces)
		AddPiece(std::unique_ptr<lcPiece>(Piece));

	for (const std::vector<lcPiece*>& Group : Groups)
	{
		lcGroup* NewGroup = AddGroup(tr("Group #"), nullptr);
		for (lcPiece* Piece : Group)
			Piece->SetGroup(NewGroup);
	}

	UpdateCurrentStep();

	return true;
}

bool lcModel::LoadInventory(const std::vector<lcSetInventoryItem>& SetInventory)
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	for (const lcSetInventoryItem& SetInventoryItem : SetInventory)
	{
		const lcPieceDataRef PieceData = Library->AcquirePieceData(SetInventoryItem.PartID + ".dat", mProject, lcAcquirePieceDataFlag::CreateMissing);
		int Quantity = SetInventoryItem.Quantity;

		while (Quantity--)
		{
			std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(nullptr);
			Piece->SetPieceData(PieceData, QString(), false, true);
			Piece->Initialize(lcMatrix44Identity(), 1);
			Piece->SetColorCode(SetInventoryItem.ColorCode);
			AddPiece(std::move(Piece));
		}
	}

	if (mPieces.empty())
		return false;

	std::vector<lcPieceDataRef> RequiredPieceData;

	RequiredPieceData.reserve(mPieces.size());

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		RequiredPieceData.push_back(Piece->mPieceData);

	if (!Library->WaitForPieceData(RequiredPieceData))
		return false;

	auto RoundBounds = [](float& Value)
	{
		Value = ((Value < 0.0f) ? floor((Value - 5.0f) / 10.0f) : ceil((Value + 5.0f) / 10.0f)) * 10.0f;
	};

	constexpr float TargetHeight = 800.0f;
	float CurrentX = 0.0f;
	float CurrentY = 0.0f;
	float ColumnWidth = 0.0f;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		lcBoundingBox BoundingBox = Piece->mPieceData->GetBoundingBox();
		RoundBounds(BoundingBox.Min.x);
		RoundBounds(BoundingBox.Min.y);
		RoundBounds(BoundingBox.Max.x);
		RoundBounds(BoundingBox.Max.y);

		const float PieceWidth = BoundingBox.Max.x - BoundingBox.Min.x;
		const float PieceHeight = BoundingBox.Max.y - BoundingBox.Min.y;

		if (CurrentY + PieceHeight > TargetHeight)
		{
			CurrentY = 0.0f;
			CurrentX += ColumnWidth;
			ColumnWidth = 0.0f;
		}

		Piece->SetPosition(lcVector3(CurrentX + PieceWidth / 2.0f, CurrentY + PieceHeight / 2.0f, 0.0f), 1, false);
		CurrentY += PieceHeight;
		ColumnWidth = qMax(ColumnWidth, PieceWidth);
	}

	UpdateCurrentStep();

	return true;
}

void lcModel::Merge(std::unique_ptr<lcModel> Other)
{
	for (const std::unique_ptr<lcPiece>& Piece : Other->mPieces)
		Piece->SetFileLine(-1);

	mPieces.Add(Other->mPieces.TakeIf([](const lcPiece*) { return true; }));

	for (std::unique_ptr<lcCamera>& Camera : Other->mCameras)
		AddCamera(std::move(Camera));

	Other->mCameras.clear();

	for (std::unique_ptr<lcLight>& Light : Other->mLights)
		AddLight(std::move(Light));

	Other->mLights.clear();

	for (std::vector<std::unique_ptr<lcGroup>>::iterator GroupIt = Other->mGroups.begin(); GroupIt != Other->mGroups.end(); GroupIt++)
	{
		std::unique_ptr<lcGroup>& Group = *GroupIt;
		Group->CreateName(mGroups);
		mGroups.emplace_back(std::move(Group));
	}

	Other->mGroups.clear();
}

lcResult<void> lcModel::Cut()
{
	if (!AnyObjectsSelected())
		return lcResult<void>();

	const lcResult<void> Result = Copy();

	if (!Result)
		return Result;

	if (!BeginEdit())
		return lcUnexpected(tr("The model already has an edit in progress."));

	RemoveSelectedObjects();

	EndEdit(tr("Cut"));

	return lcResult<void>();
}

lcResult<void> lcModel::Copy()
{
	if (mProject)
	{
		const lcResult<QByteArray> File = mProject->SerializeModel(this, true, 0, lcModelSaveMode::Document, true);

		if (!File)
			return lcUnexpected(File.error());

		gApplication->ExportClipboard(lcClipboardData{ File.value(), mProject->GetClipboardIdentity() });
	}
	else
	{
		QByteArray File;
		QTextStream Stream(&File, QIODevice::WriteOnly);
		SaveLDraw(Stream, true, 0, lcModelSaveMode::Document);
		gApplication->ExportClipboard(lcClipboardData{ File, QUuid() });
	}

	return lcResult<void>();
}

lcResult<void> lcModel::Paste(bool PasteToCurrentStep)
{
	if (gApplication->mClipboard.Data.isEmpty())
		return lcResult<void>();

	const lcResult<lcModel*> Imported = lcGetActiveProject()->ImportClipboard(gApplication->mClipboard, *this);

	if (!Imported)
		return lcUnexpected(Imported.error());

	std::unique_ptr<lcModel> Model(Imported.value());

	if (!Model)
		return lcResult<void>();

	const std::vector<std::unique_ptr<lcPiece>>& PastedPieces = Model->GetPieces();
	std::vector<lcObject*> SelectedObjects;
	SelectedObjects.reserve(PastedPieces.size());

	std::vector<const lcPieceData*> PastedPieceData;

	for (const std::unique_ptr<lcPiece>& Piece : PastedPieces)
		PastedPieceData.push_back(Piece->mPieceData.Get());

	const lcResult<void> LevelsResult = mProject ? mProject->CheckSubmodelLevels(this, PastedPieceData) : lcResult<void>();

	if (!LevelsResult)
		return LevelsResult;

	for (const std::unique_ptr<lcPiece>& Piece : PastedPieces)
	{
		Piece->SetFileLine(-1);

		if (PasteToCurrentStep)
		{
			Piece->SetStepShow(mCurrentStep);
			SelectedObjects.emplace_back(Piece.get());
		}
		else
		{
			if (Piece->GetStepShow() <= mCurrentStep)
				SelectedObjects.emplace_back(Piece.get());
		}
	}

	if (PastedPieces.empty())
		return lcResult<void>();

	if (!BeginEdit())
		return lcUnexpected(tr("The model already has an edit in progress."));

	Merge(std::move(Model));

	UpdateCurrentStep();

	if (SelectedObjects.size() == 1)
		SetSelectionAndFocus(std::vector<lcObject*>(), SelectedObjects.front(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	else
		SetSelectionAndFocus(SelectedObjects, nullptr, 0, lcSelectionMode::Single);

	EndEdit(tr("Paste"));

	return lcResult<void>();
}

std::vector<lcPiece*> lcModel::CopyPieces(const std::vector<lcPiece*>& SourcePieces)
{
	std::unordered_map<const lcPiece*, size_t> SourceIndices;
	std::vector<lcPiece*> Copies(SourcePieces.size());
	std::map<lcGroup*, lcGroup*> GroupMap;

	for (size_t Index = 0; Index < SourcePieces.size(); Index++)
		SourceIndices.emplace(SourcePieces[Index], Index);

	std::function<lcGroup*(lcGroup*)> GetNewGroup = [this, &GroupMap, &GetNewGroup](lcGroup* Group)
	{
		const auto GroupIt = GroupMap.find(Group);

		if (GroupIt != GroupMap.end())
			return GroupIt->second;
		else
		{
			lcGroup* Parent = Group->mGroup ? GetNewGroup(Group->mGroup) : nullptr;
			QString GroupName = Group->mName;

			while (!GroupName.isEmpty())
			{
				const QChar Last = GroupName[GroupName.size() - 1];
				if (Last.isDigit())
					GroupName.chop(1);
				else
					break;
			}

			if (GroupName.isEmpty())
				GroupName = Group->mName;

			lcGroup* NewGroup = AddGroup(GroupName, Parent);
			GroupMap[Group] = NewGroup;
			return NewGroup;
		}
	};

	// Each copy goes behind its original.
	mPieces.Modify([this, &SourceIndices, &Copies, &GetNewGroup](std::vector<std::unique_ptr<lcPiece>>& Pieces)
	{
		std::vector<std::unique_ptr<lcPiece>> OldPieces;

		OldPieces.swap(Pieces);
		Pieces.reserve(OldPieces.size());

		for (std::unique_ptr<lcPiece>& OldPiece : OldPieces)
		{
			const lcPiece* Piece = OldPiece.get();

			Pieces.emplace_back(std::move(OldPiece));

			const auto Source = SourceIndices.find(Piece);

			if (Source == SourceIndices.end())
				continue;

			lcPiece* NewPiece = new lcPiece(*Piece);
			NewPiece->UpdatePosition(mCurrentStep);
			Copies[Source->second] = NewPiece;

			Pieces.emplace_back(NewPiece);

			lcGroup* Group = Piece->GetGroup();
			if (Group)
				NewPiece->SetGroup(GetNewGroup(Group));
		}
	});

	return Copies;
}

void lcModel::DuplicateSelectedPieces()
{
	if (!AnyPiecesSelected())
	{
		QMessageBox::information(gMainWindow, tr("Duplicate Pieces"), tr("No pieces selected."));
		return;
	}

	if (!CanCopySelectedPieces(1))
		return;

	if (!BeginEdit())
		return;

	std::vector<lcPiece*> Pieces;
	lcPiece* Focus = nullptr;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected())
			Pieces.push_back(Piece.get());

	const std::vector<lcPiece*> Copies = CopyPieces(Pieces);
	const std::vector<lcObject*> NewPieces(Copies.begin(), Copies.end());

	for (size_t Index = 0; Index < Pieces.size(); Index++)
		if (Pieces[Index]->IsFocused())
			Focus = Copies[Index];

	SetSelectionAndFocus(NewPieces, Focus, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	EndEdit(tr("Duplicate"));
}

void lcModel::PaintSelectedPieces()
{
	SetSelectedPiecesColorIndex(gMainWindow->mColorIndex);
}

void lcModel::GetScene(lcScene* Scene, const lcCamera* ViewCamera, lcStep Step, bool AllowHighlight, bool AllowFade, bool UseEditorVisibility) const
{
	if (mPieceData)
		mPieceData->AddRenderMesh(*Scene);

	lcPiece* FocusPiece = nullptr;

	lcModelProxy::BeginFrame();
	Scene->SetLargeModel(IsLarge());

	Scene->BeginLimited();

	do
	{
		FocusPiece = nullptr;

		// The pieces of this model can also be simplified if nobody edits them.
		if (!Scene->GetDrawInterface() && Scene->GetLimiter().UsesLowDetails() && !AllowHighlight && !AllowFade && LooksLikeSubmodel(Step))
		{
			if (Scene->BeginSubmodel(this, lcMatrix44Identity(), gDefaultColor, lcRenderMeshState::Default, false))
			{
				AddSubModelRenderMeshes(Scene, lcMatrix44Identity(), gDefaultColor, lcRenderMeshState::Default, false);
				Scene->EndSubmodel();
			}

			continue;
		}

		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		{
			if (UseEditorVisibility ? Piece->IsVisibleInEditor(Step) : Piece->IsVisible(Step))
			{
				if (Piece->IsFocused())
					FocusPiece = Piece.get();

				const lcStep StepShow = Piece->GetStepShow();
				const bool New = StepShow <= Step && StepShow >= qMin(Step, Scene->GetRenderOptions().HighlightFirstStep);

				Piece->AddMainModelRenderMeshes(Scene, Step, AllowHighlight && New, AllowFade && StepShow < Step && !New);
			}
		}

		if (!Scene->GetActiveSubmodelInstance() && Scene->GetDrawInsertPreview())
		{
			for (const lcPreviewInsertPieceInfo& PreviewPieceInfoTransform : mPreviewInsertPieceInfo)
				PreviewPieceInfoTransform.PieceData->AddRenderMeshes(Scene, PreviewPieceInfoTransform.Transform, PreviewPieceInfoTransform.ColorIndex, lcRenderMeshState::Preview, false);
		}
	}
	while (!Scene->EndLimited());

	if (Scene->GetDrawInterface())
	{
		const lcModel* InterfaceModel = this;

		if (const lcPiece* ActiveSubmodelInstance = Scene->GetActiveSubmodelInstance())
			InterfaceModel = ActiveSubmodelInstance->mPieceData->GetModel();
		else if (FocusPiece)
			UpdateTrainTrackConnections(FocusPiece, false);

		for (const std::unique_ptr<lcCamera>& Camera : InterfaceModel->GetCameras())
			if (Camera.get() != ViewCamera && Camera->IsVisible())
				Scene->AddInterfaceObject(Camera.get());

		for (const std::unique_ptr<lcLight>& Light : InterfaceModel->GetLights())
			if (Light->IsVisible())
				Scene->AddInterfaceObject(Light.get());
	}
}

bool lcModel::LooksLikeSubmodel(lcStep Step) const
{
	return Step >= GetLastStep() && std::all_of(mPieces.begin(), mPieces.end(), [Step](const std::unique_ptr<lcPiece>& Piece)
	{
		return Piece->IsVisible(Step) == Piece->IsVisibleInSubModel();
	});
}

lcModelProxy& lcModel::GetProxy() const
{
	if (!mProxy)
		mProxy = std::make_unique<lcModelProxy>(mPieces);

	return *mProxy;
}

bool lcModel::IsLarge() const
{
	lcModelProxy& Proxy = GetProxy();

	Proxy.Update();

	return Proxy.IsLarge();
}

void lcModel::AddSubModelRenderMeshes(lcScene* Scene, const lcMatrix44& WorldMatrix, int DefaultColorIndex, lcRenderMeshState RenderMeshState, bool ParentActive) const
{
	const bool Editing = ParentActive || (RenderMeshState != lcRenderMeshState::Preview && Scene->IsModelInstanceOnEditingPath());
	const lcStep Step = Editing ? mCurrentStep : LC_STEP_MAX;

	if (Scene->IsLargeModel() && !Editing)
	{
		lcModelProxy& Proxy = GetProxy();

		if (!Scene->IsVisible(Proxy.GetBoundingBox(), WorldMatrix))
			return;

		if (!Proxy.HasPieces() || Scene->AddProxy(Proxy, WorldMatrix, DefaultColorIndex, RenderMeshState))
		{
			for (const lcPiece* const Piece : Proxy.GetTranslucentPieces())
				Piece->AddSubModelRenderMeshes(Scene, WorldMatrix, Step, DefaultColorIndex, RenderMeshState, false);

			for (const lcModelProxy::Submodel& Submodel : Proxy.GetSubmodels())
				Submodel.Piece->AddSubModelRenderMeshes(Scene, WorldMatrix, Step, DefaultColorIndex, RenderMeshState, false);

			return;
		}

		if (Scene->CanSkipHiddenPieces(RenderMeshState) && !Proxy.IsIncomplete())
		{
			for (const lcPiece* const Piece : Proxy.GetVisiblePieces())
				Piece->AddSubModelRenderMeshes(Scene, WorldMatrix, Step, DefaultColorIndex, RenderMeshState, false);

			for (const lcModelProxy::Submodel& Submodel : Proxy.GetSubmodels())
				Submodel.Piece->AddSubModelRenderMeshes(Scene, WorldMatrix, Step, DefaultColorIndex, RenderMeshState, false);

			return;
		}
	}

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		const bool Visible = Editing ? Piece->IsVisibleInEditor(mCurrentStep) : Piece->IsVisibleInSubModel();

		if (Visible)
		{
			if (ParentActive && Piece->IsFocused())
				UpdateTrainTrackConnections(Piece.get(), false);

			Piece->AddSubModelRenderMeshes(Scene, WorldMatrix, Step, DefaultColorIndex, RenderMeshState, ParentActive);
		}
	}

	if (ParentActive && Scene->GetDrawInsertPreview())
	{
		for (const lcPreviewInsertPieceInfo& PreviewPieceInfoTransform : mPreviewInsertPieceInfo)
			PreviewPieceInfoTransform.PieceData->AddRenderMeshes(Scene, lcMul(PreviewPieceInfoTransform.Transform, WorldMatrix), PreviewPieceInfoTransform.ColorIndex, lcRenderMeshState::Preview, false);
	}
}

lcContext* lcModel::PrepareStepImage(int Width, int Height, lcCamera* DefaultCamera, lcRenderTarget& Target) const
{
	if (Width <= 0 || Height <= 0)
		return nullptr;

	WaitForAssets();
	lcContext* Context = lcContext::GetGlobalOffscreenContext();

	if (!Context)
		return nullptr;

	Context->MakeCurrent();

	if (QOpenGLContext::currentContext() != Context->GetGLContext() || !Target.Initialize(Width, Height))
		return nullptr;

	if (!DefaultCamera)
		return Context;

	const lcView* ActiveView = gMainWindow ? gMainWindow->GetActiveView() : nullptr;

	if (ActiveView)
		ActiveView->CopyCameraPosition(DefaultCamera);
	else
	{
		DefaultCamera->SetViewpoint(lcViewpoint::Home);
		const lcStep Step = GetLastStep();
		DefaultCamera->ZoomExtents(static_cast<float>(Width) / Height,
			GetPiecesBoundingBoxPointsAtStep(Step, lcGeometryBoundsMode::AvailableOnly), Step, false, true);
	}

	return Context;
}

QImage lcModel::RenderStepImage(lcContext* Context, const lcCamera& Camera, lcRenderTarget& Target, lcStep Step, const lcBackgroundOptions& Background, const lcRenderOptions& Options, lcRenderInfo* Info) const
{
	QImage Image = lcView::RenderModelToImageAtStep(Context, *this, Camera, Target, Step, Background, Options, Info);

	if (Background.Mode == lcBackgroundMode::Opaque)
		Image = Image.convertToFormat(QImage::Format_RGB32);

	return Image;
}

lcResult<QImage> lcModel::RenderStepImage(bool Zoom, int Width, int Height, lcStep Step, lcCamera* Camera, const lcBackgroundOptions& Background, const lcRenderOptions& Options, lcRenderInfo* Info) const
{
	const lcScopedGLContextState GLState;
	lcRenderTarget Target;
	lcRenderInfo ImageInfo;
	QImage Image;

	WaitForAssets();

	lcContext* Context = lcContext::GetGlobalOffscreenContext();

	if (Context)
	{
		Context->MakeCurrent();

		if (QOpenGLContext::currentContext() == Context->GetGLContext() && Target.Initialize(Width, Height, Options.Multisample))
		{
			if (Zoom)
			{
				const std::vector<lcVector3> Points = GetPiecesBoundingBoxPointsAtStep(Step, lcGeometryBoundsMode::AvailableOnly);

				if (!Points.empty())
					Camera->ZoomExtents(static_cast<float>(Width) / Height, Points, Step, false, true);
			}

			Image = RenderStepImage(Context, *Camera, Target, Step, Background, Options, &ImageInfo);
		}
	}

	if (Info)
		*Info = ImageInfo;

	if (Image.isNull())
		return lcUnexpected(lcView::GetImageError(ImageInfo));

	return Image;
}

QImage lcModel::GetStepImage(int Width, int Height, lcStep Step) const
{
	QImage Image;
	lcRenderInfo Info;

	{
		const lcScopedGLContextState GLState;
		lcCamera Camera(true);
		lcRenderTarget Target;

		if (lcContext* Context = PrepareStepImage(Width, Height, &Camera, Target))
			Image = RenderStepImage(Context, Camera, Target, Step, {}, lcRenderOptions(), &Info);
	}

	if (Image.isNull() && gMainWindow)
		QMessageBox::warning(gMainWindow, tr("Create Step Image"), lcView::GetImageError(Info));

	return Image;
}

lcResult<QImage> lcModel::GetPartsListImage(int MaxWidth, lcStep Step, quint32 BackgroundColor, QFont Font, QColor TextColor, bool KeepMissingParts) const
{
	lcScopedGLContextState GLState;

	WaitForAssets();

	lcPartsList PartsList;

	if (Step == 0)
		GetPartsList(gDefaultColor, true, false, PartsList);
	else
		GetPartsListForStep(Step, gDefaultColor, PartsList, false);

	if (PartsList.empty())
		return QImage();

	const int ImageSize = qMin(MaxWidth, 512);
	std::vector<lcPartImage> Images = lcGetPartImages(PartsList, KeepMissingParts);

	if (!Images.empty())
	{
		const lcResult<void> Rendered = lcRenderPartImages(Images, ImageSize);

		if (!Rendered)
			return lcUnexpected(Rendered.error());

		lcCropPartImages(Images, ImageSize, KeepMissingParts);
	}

	if (Images.empty())
	{
		QImage Image(1, 1, QImage::Format_ARGB32);

		if (Image.isNull())
			return lcUnexpected(tr("Could not allocate the pieces list image."));

		Image.fill(lcQColorFromRGBA(BackgroundColor));
		return Image;
	}

	QImage DummyImage(16, 16, QImage::Format_ARGB32);

	if (DummyImage.isNull())
		return lcUnexpected(tr("Could not allocate the pieces list image."));

	QPainter DummyPainter(&DummyImage);

	DummyPainter.setFont(Font);

	const int Ascent = DummyPainter.fontMetrics().ascent();
	const QSize ImagesSize = lcArrangePartImages(Images, MaxWidth, Ascent);

	QImage PainterImage(ImagesSize.width() + 40, ImagesSize.height() + 40, QImage::Format_ARGB32);

	if (PainterImage.isNull())
		return lcUnexpected(tr("Could not allocate the pieces list image."));

	PainterImage.fill(lcQColorFromRGBA(BackgroundColor));

	QPainter Painter(&PainterImage);
	Painter.setFont(Font);
	Painter.setPen(TextColor);

	for (const lcPartImage& Image : Images)
	{
		const QPoint Position = Image.Position + QPoint(20, 20);
		Painter.drawImage(Position, Image.Image, Image.Bounds);
		Painter.drawText(QPoint(Position.x(), Position.y() + Image.Bounds.height() + Ascent), QString::number(Image.Count) + 'x');
	}

	Painter.end();

	return PainterImage;
}

lcResult<void> lcModel::SaveStepImages(const QString& BaseName, bool AddStepSuffix, int Width, int Height, lcStep Start, lcStep End, const lcBackgroundOptions& Background, const lcCamera* Camera) const
{
	// Only the final marker is the step suffix. Earlier percent sequences belong to the path.
	const qsizetype StepMarker = AddStepSuffix ? BaseName.lastIndexOf(QLatin1String("%1")) : -1;

	if (End < Start || (AddStepSuffix && StepMarker < 0))
		return lcUnexpected(tr("Error creating images."));

	const lcScopedGLContextState GLState;
	lcCamera DefaultCamera(true);
	lcRenderTarget Target;
	lcContext* Context = PrepareStepImage(Width, Height, Camera ? nullptr : &DefaultCamera, Target);

	if (!Context)
		return lcUnexpected(tr("Error creating images."));

	for (quint64 Index = Start; Index <= End; Index++)
	{
		const lcStep Step = static_cast<lcStep>(Index);
		lcRenderInfo Info;
		const QImage Image = RenderStepImage(Context, Camera ? *Camera : DefaultCamera, Target, Step, Background, lcRenderOptions(), &Info);

		if (Image.isNull())
			return lcUnexpected(lcView::GetImageError(Info));

		QString FileName = BaseName;

		if (AddStepSuffix)
			FileName.replace(StepMarker, 2, QString::number(Step).rightJustified(2, QLatin1Char('0')));


		QImageWriter Writer(FileName);

		if (Writer.format().isEmpty())
			Writer.setFormat("png");

		if (!Writer.write(Image))
			return lcUnexpected(tr("Error writing to file '%1':\n%2").arg(FileName, Writer.errorString()));
	}

	return lcResult<void>();
}

void lcModel::RayTest(lcObjectRayTest& ObjectRayTest) const
{
	ObjectRayTest.PieceRayTest.ClearResults();

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsVisibleInEditor(mCurrentStep) && (!ObjectRayTest.IgnoreSelected || !Piece->IsSelected()))
			Piece->RayTest(ObjectRayTest);

	if (ObjectRayTest.PiecesOnly)
		return;

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		if (Camera.get() != ObjectRayTest.ViewCamera && Camera->IsVisible() && (!ObjectRayTest.IgnoreSelected || !Camera->IsSelected()))
			Camera->RayTest(ObjectRayTest);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		if (Light->IsVisible() && (!ObjectRayTest.IgnoreSelected || !Light->IsSelected()))
			Light->RayTest(ObjectRayTest);
}

void lcModel::BoxTest(lcObjectBoxTest& ObjectBoxTest) const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsVisibleInEditor(mCurrentStep))
			Piece->BoxTest(ObjectBoxTest);

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		if (Camera.get() != ObjectBoxTest.ViewCamera && Camera->IsVisible())
			Camera->BoxTest(ObjectBoxTest);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		if (Light->IsVisible())
			Light->BoxTest(ObjectBoxTest);
}

bool lcModel::SubModelMinIntersectDist(const lcVector3& WorldStart, const lcVector3& WorldEnd, float& MinDistance, lcPieceRayTest& PieceRayTest) const
{
	bool MinIntersect = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsVisibleInSubModel())
			continue;

		const lcMatrix44 WorldMatrix = Piece->GetWorldMatrixAtStep(LC_STEP_MAX);
		const lcMatrix44 InverseWorldMatrix = lcMatrix44AffineInverse(WorldMatrix);
		const lcVector3 Start = lcMul31(WorldStart, InverseWorldMatrix);
		const lcVector3 End = lcMul31(WorldEnd, InverseWorldMatrix);

		if (Piece->MinIntersectDist(Start, End, MinDistance, PieceRayTest))
		{
			MinIntersect = true;
			PieceRayTest.Transform = lcMul(PieceRayTest.Transform, WorldMatrix);
		}
	}

	return MinIntersect;
}

bool lcModel::SubModelBoxTest(const lcVector4 Planes[6]) const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsVisibleInSubModel() && Piece->IntersectsPlanes(Piece->GetWorldMatrixAtStep(LC_STEP_MAX), Planes))
			return true;

	return false;
}

void lcModel::SubModelCompareBoundingBox(const lcMatrix44& WorldMatrix, lcVector3& Min, lcVector3& Max) const
{
	const lcMesh* Mesh = mPieceData ? mPieceData->GetDisplayMesh() : nullptr;

	if (Mesh)
	{
		lcVector3 Box[8];
		lcGetBoxCorners(Mesh->mBoundingBox, Box);

		for (const lcVector3& Corner : Box)
		{
			const lcVector3 Point = lcMul31(Corner, WorldMatrix);
			Min = lcMin(Min, Point);
			Max = lcMax(Max, Point);
		}
	}

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsVisibleInSubModel())
			Piece->CompareBoundingBox(lcMul(Piece->GetWorldMatrixAtStep(LC_STEP_MAX), WorldMatrix), Min, Max);
}

void lcModel::SubModelAddBoundingBoxPoints(const lcMatrix44& WorldMatrix, std::vector<lcVector3>& Points, lcGeometryBoundsMode Mode) const
{
	const lcMesh* Mesh = mPieceData ? mPieceData->GetDisplayMesh() : nullptr;

	if (Mode == lcGeometryBoundsMode::AvailableOnly && mPieceData && mPieceData->GetAssetState() != lcAssetState::Loaded)
		Mesh = nullptr;

	if (Mesh)
	{
		lcVector3 Box[8];
		lcGetBoxCorners(Mesh->mBoundingBox, Box);

		for (const lcVector3& Corner : Box)
			Points.emplace_back(lcMul31(Corner, WorldMatrix));
	}

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsVisibleInSubModel())
			Piece->AddBoundingBoxPoints(lcMul(Piece->GetWorldMatrixAtStep(LC_STEP_MAX), WorldMatrix), Points, Mode);
}

bool lcModel::ApplySelectionChange(std::function<void()> Callback)
{
	if (mEdit)
	{
		if (!IsBatchEditActive())
			return false;

		Callback();
		return true;
	}

	std::unique_ptr<lcModelHistorySelect> Selection = std::make_unique<lcModelHistorySelect>();
	Selection->SaveStartState(this);
	Callback();
	Selection->SaveEndState(this);
	CommitHistory(std::move(Selection), tr("Selection"));

	return true;
}

void lcModel::SetSelectionAndFocus(const std::vector<lcObject*>& Objects, lcObject* FocusObject, uint32_t FocusSection, lcSelectionMode SelectionMode)
{
	// An unspecified section keeps existing focus only if the expanded selection includes it.
	const bool KeepFocus = FocusObject && FocusSection == LC_OBJECT_SECTION_INVALID;
	const quint32 Section = KeepFocus ? FocusObject->GetFocusSection() : FocusSection;

	DeselectAllObjects();
	SetObjectsSelected(Objects, true);

	if (!KeepFocus || FocusObject->IsSelected())
		SetFocusedObject(FocusObject, Section, SelectionMode);
}

void lcModel::LoadEditHistoryState(const lcModelHistoryEditState& HistoryState)
{
	const std::unordered_map<uint32_t, lcGroup*> GroupsById = RestoreGroups(HistoryState.Groups);
	RestorePieces(HistoryState.Pieces, GroupsById);
	RestoreCameras(HistoryState.Cameras);
	RestoreLights(HistoryState.Lights);

	if (HistoryState.Instructions)
		mInstructionsData = HistoryState.Instructions.value();
}

std::unordered_map<uint32_t, lcGroup*> lcModel::RestoreGroups(const lcObjectHistory<lcGroupHistoryState>& History)
{
	const std::unordered_map<uint32_t, lcGroup*> GroupsById = History.RestoreObjects(mGroups);

	// The lookup uses saved IDs, so a parent can be linked before its state is restored.
	for (const lcGroupHistoryState& State : History.GetStates())
	{
		const auto Group = GroupsById.find(static_cast<uint32_t>(State.Id));
		const auto Parent = GroupsById.find(State.ParentId);

		if (Group != GroupsById.end())
			Group->second->SetHistoryState(State, Parent != GroupsById.end() ? Parent->second : nullptr);
	}

	return GroupsById;
}

void lcModel::RestorePieces(const lcObjectHistory<lcPieceHistoryState>& History, const std::unordered_map<uint32_t, lcGroup*>& GroupsById)
{
	mPieces.Modify([this, &History, &GroupsById](std::vector<std::unique_ptr<lcPiece>>& Pieces)
	{
		const std::unordered_map<uint32_t, lcPiece*> PiecesById = History.RestoreObjects(Pieces);

		for (const lcPieceHistoryState& State : History.GetStates())
		{
			const auto Piece = PiecesById.find(static_cast<uint32_t>(State.Id));
			const auto Group = GroupsById.find(State.GroupId);

			if (Piece != PiecesById.end())
				Piece->second->SetHistoryState(State, mProject, Group != GroupsById.end() ? Group->second : nullptr);
		}
	});

	// Model-list changes are not undoable, but older edit states can still name
	// a submodel that was replaced. Do not restore references that now recurse.
	mPieces.RemoveIf([this](const lcPiece* Piece)
	{
		return Piece->mPieceData && Piece->mPieceData->IncludesModel(this);
	});
}

// Copies can't add levels, but more submodels than a file can have.
bool lcModel::CanCopySelectedPieces(int CopyCount) const
{
	std::vector<const lcPieceData*> PieceData;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected() && Piece->mPieceData->IsModel())
			PieceData.insert(PieceData.end(), CopyCount, Piece->mPieceData.Get());

	const lcResult<void> Result = mProject && !PieceData.empty() ? mProject->CheckSubmodelCount(this, PieceData, {}) : lcResult<void>();

	if (!Result)
		QMessageBox::warning(gMainWindow, tr("Submodels"), Result.error());

	return Result.has_value();
}

bool lcModel::CanAddSubmodel(const lcPieceData* PieceData) const
{
	const lcResult<void> Result = mProject ? mProject->CheckSubmodelLevels(this, { PieceData }) : lcResult<void>();

	if (!Result)
		QMessageBox::warning(gMainWindow, tr("Submodels"), Result.error());

	return Result.has_value();
}

void lcModel::RestoreCameras(const lcObjectHistory<lcCameraHistoryState>& History)
{
	if (History.IsEmpty())
		return;

	if (History.GetOrder())
	{
		const std::unordered_set<uint32_t> CameraIds(History.GetOrder()->begin(), History.GetOrder()->end());

		for (const std::unique_ptr<lcCamera>& Camera : mCameras)
			if (CameraIds.find(static_cast<uint32_t>(Camera->GetId())) == CameraIds.end())
				RemoveCameraFromViews(Camera.get());
	}

	const std::unordered_map<uint32_t, lcCamera*> CamerasById = History.RestoreObjects(mCameras);

	for (const lcCameraHistoryState& State : History.GetStates())
	{
		const auto Camera = CamerasById.find(static_cast<uint32_t>(State.Id));

		if (Camera != CamerasById.end())
			Camera->second->SetHistoryState(State);
	}
}

void lcModel::RestoreLights(const lcObjectHistory<lcLightHistoryState>& History)
{
	if (History.IsEmpty())
		return;

	const std::unordered_map<uint32_t, lcLight*> LightsById = History.RestoreObjects(mLights);
	
	for (const lcLightHistoryState& State : History.GetStates())
	{
		const auto Light = LightsById.find(static_cast<uint32_t>(State.Id));

		if (Light != LightsById.end())
			Light->second->SetHistoryState(State);
	}
}

bool lcModel::IsBatchEditActive() const
{
	return mEdit && mEdit->Mode == lcEditMode::Batch;
}

bool lcModel::GetAddKeysForEdit() const
{
	if (mEdit && mEdit->AddKeysOverride)
		return *mEdit->AddKeysOverride;

	return gApplication->GetAddKeys();
}

bool lcModel::BeginEdit(lcEditMode Mode, std::optional<bool> AddKeysOverride)
{
	if (!BeginEdit(lcModelHistoryEditMerge::None, lcObjectPropertyId::Count, 0))
		return false;

	mEdit->Mode = Mode;
	mEdit->AddKeysOverride = AddKeysOverride;
	return true;
}

bool lcModel::BeginEdit(lcModelHistoryEditMerge Merge, lcObjectPropertyId PropertyId, uint32_t ObjectId)
{
	if (mEdit)
		return false;

	const bool AddKeys = Merge != lcModelHistoryEditMerge::None && gApplication->GetAddKeys();
	std::unique_ptr<lcModelHistoryEdit> History = std::make_unique<lcModelHistoryEdit>(lcModelHistoryEditMergeKey{ Merge, PropertyId, mCurrentStep, AddKeys, ObjectId });
	History->SaveStartState(this);

	mEdit.emplace();
	mEdit->History = std::move(History);
	mEdit->StepRotationCount = GetStepRotationCount();
	return true;
}

std::unique_ptr<lcModelHistory> lcModel::TakeEditHistory()
{
	std::unique_ptr<lcModelHistoryEdit> Edit = std::move(mEdit->History);
	mEdit.reset();
	Edit->SaveEndSelection(this);

	// Selection alone should not mark the document as modified.
	if (!Edit->StateChanged())
		return Edit->TakeSelection();

	return Edit;
}

void lcModel::EndEdit(const QString& Description)
{
	if (!mEdit)
		return;

	if (IsBatchEditActive())
	{
		// SetStepShow clears file lines. Keep the original comment placement if the
		// batch restored both the show steps and the piece order.
		const std::vector<lcPieceHistoryState>& Start = mEdit->History->GetStartPieces();
		const auto SamePlacement = [](const lcPieceHistoryState& State, const std::unique_ptr<lcPiece>& Piece)
		{
			return State.Id == Piece->GetId() && State.StepShow == Piece->GetStepShow();
		};

		if (std::equal(Start.begin(), Start.end(), mPieces.begin(), mPieces.end(), SamePlacement))
		{
			for (size_t Index = 0; Index < Start.size(); Index++)
				mPieces[Index]->SetFileLine(Start[Index].FileLine);
		}
	}

	Q_ASSERT(mPieces.IsConsistent());
	mEdit->History->SaveEndState(this);
	ShowRemovedStepRotations(mEdit->StepRotationCount);
	CommitHistory(TakeEditHistory(), Description);
}

void lcModel::ShowRemovedStepRotations(size_t OldRotationCount) const
{
	const size_t RotationCount = GetStepRotationCount();

	if (gMainWindow && RotationCount < OldRotationCount)
		gMainWindow->ShowMessage(tr("Rotation steps (ROTSTEP) that are removed from the file by this change: %1. Undo brings them back.").arg(OldRotationCount - RotationCount));
}

void lcModel::CancelEdit()
{
	if (!mEdit)
		return;

	mEdit->History->SaveEndState(this);
	std::unique_ptr<lcModelHistory> History = TakeEditHistory();

	if (!History)
		return;

	RestoreHistory(*History, HistoryAction::Rollback);
	NotifyChange(GetHistoryChange(*History));
}

void lcModel::LoadModelPropertiesState(const lcModelProperties& ModelProperties)
{
	mProperties = ModelProperties;

	if (gMainWindow && IsInActiveProject())
		gMainWindow->GetPreviewWidget()->UpdatePreview();
}

void lcModel::SetModelProperties(const lcModelProperties& ModelProperties)
{
	std::unique_ptr<lcModelHistoryProperties> ModelHistoryProperties = std::make_unique<lcModelHistoryProperties>();
	ModelHistoryProperties->SaveStartState(this);

	LoadModelPropertiesState(ModelProperties);

	ModelHistoryProperties->SaveEndState(this);

	CommitHistory(std::move(ModelHistoryProperties), tr("Change Model Properties"));
}

// Returns what others need to know about a change, or nothing if it's only the selection.
std::optional<lcModelChange> lcModel::GetHistoryChange(const lcModelHistory& History)
{
	if (dynamic_cast<const lcModelHistorySelect*>(&History))
		return std::nullopt;

	const lcModelHistoryEdit* const Edit = dynamic_cast<const lcModelHistoryEdit*>(&History);

	return Edit && Edit->HasPieces() ? lcModelChange::Pieces : lcModelChange::Properties;
}

void lcModel::NotifyChange(const std::optional<lcModelChange>& Change) const
{
	if (Change)
		emit gApplication->GetProjectNotifier()->ModelChanged(this, *Change);
}

void lcModel::UpdateHistoryInterface(bool UpdatePartsInUse) const
{
	if (!gMainWindow || !IsInActiveProject())
		return;

	if (gMainWindow->GetActiveModel() == this)
	{
		// Visibility and grouping affect commands even when selection stays the same.
		gMainWindow->UpdateTimeline(true, false);
		gMainWindow->UpdateSelectedObjects(true);
		gMainWindow->UpdateCurrentStep();
	}

	if (UpdatePartsInUse)
		gMainWindow->UpdateInUseCategory();

	UpdateAllViews();
}

void lcModel::UpdateTransformInterface() const
{
	if (!mIsPreview && gMainWindow && gMainWindow->GetActiveModel() == this)
		gMainWindow->UpdateSelectedObjects(false);

	UpdateAllViews();
}

// The user can look at any step without an edit, so undo and redo only change it if the edit did, or if the edit is the only reason why the step exists.
void lcModel::RestoreCurrentStep(const lcModelHistoryEdit& Edit, HistoryAction Action)
{
	const lcStep Step = Action == HistoryAction::Redo ? Edit.GetEndStep() : Edit.GetStartStep();

	if (Edit.GetStartStep() != Edit.GetEndStep() || mCurrentStep > lcMax(GetLastStep(), Step))
		mCurrentStep = Step;
}

void lcModel::RestoreHistory(const lcModelHistory& History, HistoryAction Action)
{
	if (Action == HistoryAction::Redo)
		History.LoadEndState(this);
	else
		History.LoadStartState(this);

	const lcModelHistoryEdit* Edit = dynamic_cast<const lcModelHistoryEdit*>(&History);

	if (Edit)
	{
		RestoreCurrentStep(*Edit, Action);
		UpdateCurrentStep();
	}

	UpdateHistoryInterface(Edit && Edit->AffectsPartsInUse());

	if (!Edit)
		return;

	if (Action == HistoryAction::Rollback)
	{
		// Other models may have rendered thumbnails using the provisional edit.
		if (gMainWindow && IsInActiveProject())
			lcGetPiecesLibrary()->GetThumbnailManager()->RefreshPieces(UpdateReferencedPieceData());
	}
	else
		UpdateReferencedModels();
}

void lcModel::CommitHistory(std::unique_ptr<lcModelHistory> History, const QString& Description)
{
	if (mIsPreview || !History || !History->StateChanged())
		return;

	const lcModelHistoryEdit* Edit = dynamic_cast<const lcModelHistoryEdit*>(History.get());
	const bool UpdatePartsInUse = Edit && Edit->AffectsPartsInUse();
	const std::optional<lcModelChange> Change = GetHistoryChange(*History);

	if (mRedoHistory.empty() && !mUndoHistory.empty() && mUndoHistory.front()->Revision != mSavedHistoryRevision && History->CanMergeWith(mUndoHistory.front()->History.get()))
	{
		lcModelHistoryEntry& Last = *mUndoHistory.front();
		Last.History->MergeWith(History.get());

		if (Last.History->StateChanged())
			Last.Revision = mNextHistoryRevision++;
		else
			mUndoHistory.erase(mUndoHistory.begin());
	}
	else
	{
		std::unique_ptr<lcModelHistoryEntry> Entry = std::make_unique<lcModelHistoryEntry>();
		Entry->Description = Description;
		Entry->History = std::move(History);
		Entry->Revision = mNextHistoryRevision++;
		mUndoHistory.insert(mUndoHistory.begin(), std::move(Entry));
	}

	mRedoHistory.clear();
	UpdateHistoryActions();
	UpdateHistoryInterface(UpdatePartsInUse);

	if (Edit)
		UpdateReferencedModels();

	NotifyChange(Change);
}

bool lcModel::IsModified() const
{
	return GetCurrentHistoryRevision() != mSavedHistoryRevision;
}

void lcModel::SetSaved()
{
	mSavedHistoryRevision = GetCurrentHistoryRevision();
}

void lcModel::UpdateHistoryActions() const
{
	if (!gMainWindow || !IsInActiveProject())
		return;

	gMainWindow->UpdateModified(mProject->IsModified());

	if (gMainWindow->GetActiveModel() == this)
		gMainWindow->UpdateUndoRedo(!mUndoHistory.empty() ? mUndoHistory.front()->Description : nullptr, !mRedoHistory.empty() ? mRedoHistory.front()->Description : nullptr);
}

// Returns the revision of the first change that does more than to select something.
static quint64 lcGetFirstRevision(const std::vector<std::unique_ptr<lcModelHistoryEntry>>& History)
{
	for (const std::unique_ptr<lcModelHistoryEntry>& Entry : History)
		if (!dynamic_cast<const lcModelHistorySelect*>(Entry->History.get()))
			return Entry->Revision;

	return 0;
}

static bool lcHasRevision(const std::vector<std::unique_ptr<lcModelHistoryEntry>>& History, quint64 Revision)
{
	return std::any_of(History.begin(), History.end(), [Revision](const std::unique_ptr<lcModelHistoryEntry>& Entry) { return Entry->Revision == Revision; });
}

quint64 lcModel::GetCurrentHistoryRevision() const
{
	return lcGetFirstRevision(mUndoHistory);
}

quint64 lcModel::GetNextRedoRevision() const
{
	return lcGetFirstRevision(mRedoHistory);
}

bool lcModel::HasUndoRevision(quint64 Revision) const
{
	return lcHasRevision(mUndoHistory, Revision);
}

bool lcModel::HasRedoRevision(quint64 Revision) const
{
	return lcHasRevision(mRedoHistory, Revision);
}

quint64 lcModel::GetCurrentHistoryHeadRevision() const
{
	return mUndoHistory.empty() ? 0 : mUndoHistory.front()->Revision;
}

void lcModel::UpdateCurrentStep()
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Piece->UpdatePosition(mCurrentStep);

	for (std::unique_ptr<lcCamera>& Camera : mCameras)
		Camera->UpdatePosition(mCurrentStep);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		Light->UpdatePosition(mCurrentStep);
}

void lcModel::SetCurrentStep(lcStep Step, bool UpdateUI)
{
	mCurrentStep = Step;
	UpdateCurrentStep();

	if (!UpdateUI || !gMainWindow || !IsInActiveProject())
		return;

	if (gMainWindow->GetActiveModel() == this)
	{
		gMainWindow->UpdateTimeline(false, false);
		gMainWindow->UpdateSelectedObjects(true);
		gMainWindow->UpdateCurrentStep();
	}

	UpdateAllViews();
}

void lcModel::ShowFirstStep()
{
	if (mCurrentStep == 1)
		return;

	SetCurrentStep(1, true);
}

void lcModel::ShowLastStep()
{
	const lcStep LastStep = GetLastStep();

	if (mCurrentStep == LastStep)
		return;

	SetCurrentStep(LastStep, true);
}

void lcModel::ShowPreviousStep()
{
	if (mCurrentStep == 1)
		return;

	SetCurrentStep(mCurrentStep - 1, true);
}

void lcModel::ShowNextStep()
{
	if (mCurrentStep == LC_STEP_MAX)
		return;

	SetCurrentStep(mCurrentStep + 1, true);
}

lcStep lcModel::GetLastStep() const
{
	lcStep Step = 1;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Step = lcMax(Step, Piece->GetLastStep());

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		Step = lcMax(Step, Camera->GetLastStep());

	for (const std::unique_ptr<lcLight>& Light : mLights)
		Step = lcMax(Step, Light->GetLastStep());

	return Step;
}

// Many programs also end the last step, then the current one is after it and has nothing yet.
lcStep lcModel::GetStepCount() const
{
	return lcMax(GetLastStep(), mCurrentStep);
}

void lcModel::InsertStep(lcStep Step)
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Piece->InsertTime(Step, 1);

	for (std::unique_ptr<lcCamera>& Camera : mCameras)
		Camera->InsertTime(Step, 1);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		Light->InsertTime(Step, 1);

	mInstructionsData.InsertStep(Step);
}

void lcModel::RemoveStep(lcStep Step)
{
	mInstructionsData.RemoveStep(Step, GetLastStep());

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Piece->RemoveTime(Step, 1);

	for (std::unique_ptr<lcCamera>& Camera : mCameras)
		Camera->RemoveTime(Step, 1);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		Light->RemoveTime(Step, 1);
}

// Everything that belongs to a step is moved by the function that changes the steps, so it's a single undo step.
void lcModel::ChangeStepsAction(void (lcModel::*Change)(lcStep), lcStep Step, const QString& Description)
{
	if (!BeginEdit())
		return;

	(this->*Change)(Step);

	UpdateCurrentStep();
	EndEdit(Description);
}

void lcModel::InsertStepAction(lcStep Step)
{
	ChangeStepsAction(&lcModel::InsertStep, Step, tr("Insert Step"));
}

void lcModel::RemoveStepAction(lcStep Step)
{
	ChangeStepsAction(&lcModel::RemoveStep, Step, tr("Remove Step"));
}

void lcModel::SetInstructionsDataAction(const lcInstructionsModelData& Data, const QString& Description)
{
	if (!BeginEdit())
		return;

	mInstructionsData = Data;

	EndEdit(Description);
}

lcGroup* lcModel::AddGroup(const QString& Prefix, lcGroup* Parent)
{
	lcGroup* Group = new lcGroup();
	mGroups.emplace_back(Group);

	Group->mName = GetGroupName(Prefix);
	Group->mGroup = Parent;

	return Group;
}

lcGroup* lcModel::GetGroup(const QString& Name, bool CreateIfMissing)
{
	for (const std::unique_ptr<lcGroup>& Group : mGroups)
		if (Group->mName == Name)
			return Group.get();

	if (CreateIfMissing)
	{
		lcGroup* Group = new lcGroup();
		Group->mName = Name;
		mGroups.emplace_back(Group);

		return Group;
	}

	return nullptr;
}

void lcModel::RemoveGroup(lcGroup* Group)
{
	for (std::vector<std::unique_ptr<lcGroup>>::iterator GroupIt = mGroups.begin(); GroupIt != mGroups.end(); GroupIt++)
	{
		if (GroupIt->get() == Group)
		{
			mGroups.erase(GroupIt);
			break;
		}
	}
}

void lcModel::GroupSelection()
{
	if (!AnyPiecesSelected())
	{
		QMessageBox::information(gMainWindow, tr("Group Selection"), tr("No pieces selected."));
		return;
	}

	lcGroupDialog Dialog(gMainWindow, GetGroupName(tr("Group #")), mGroups);

	if (Dialog.exec() != QDialog::Accepted)
		return;

	if (!BeginEdit())
		return;

	lcGroup* NewGroup = GetGroup(Dialog.mName, true);

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected())
		{
			lcGroup* Group = Piece->GetTopGroup();

			if (!Group)
				Piece->SetGroup(NewGroup);
			else if (Group != NewGroup)
				Group->mGroup = NewGroup;
		}
	}

	EndEdit(tr("Group"));
}

void lcModel::UngroupSelection()
{
	if (!AnyPiecesSelected())
	{
		QMessageBox::information(gMainWindow, tr("Ungroup Selection"), tr("No pieces selected."));
		return;
	}

	std::set<lcGroup*> SelectedGroups;

	if (!BeginEdit())
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected())
		{
			lcGroup* Group = Piece->GetTopGroup();

			if (SelectedGroups.insert(Group).second)
			{
				for (std::vector<std::unique_ptr<lcGroup>>::iterator GroupIt = mGroups.begin(); GroupIt != mGroups.end(); GroupIt++)
				{
					if (GroupIt->get() == Group)
					{
						GroupIt->release();
						mGroups.erase(GroupIt);
						break;
					}
				}
			}
		}
	}

	if (SelectedGroups.empty())
	{
		mEdit.reset();

		QMessageBox::information(gMainWindow, tr("Ungroup Selection"), tr("No groups selected."));

		return;
	}

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		lcGroup* Group = Piece->GetGroup();

		if (SelectedGroups.find(Group) != SelectedGroups.end())
			Piece->SetGroup(nullptr);
	}

	for (const std::unique_ptr<lcGroup>& Group : mGroups)
		if (SelectedGroups.find(Group->mGroup) != SelectedGroups.end())
			Group->mGroup = nullptr;

	for (lcGroup* Group : SelectedGroups)
		delete Group;

	RemoveEmptyGroups();

	EndEdit(tr("Ungroup"));
}

void lcModel::AddSelectedPiecesToGroup()
{
	lcGroup* Group = nullptr;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected())
		{
			Group = Piece->GetTopGroup();
			if (Group)
				break;
		}
	}

	if (!Group)
		return;

	if (!BeginEdit())
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsFocused())
		{
			Piece->SetGroup(Group);
			break;
		}
	}

	RemoveEmptyGroups();

	EndEdit(tr("Group"));
}

void lcModel::RemoveFocusPieceFromGroup()
{
	bool Modified = false;

	if (!BeginEdit())
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsFocused())
		{
			Piece->SetGroup(nullptr);

			Modified = true;

			break;
		}
	}

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	RemoveEmptyGroups();

	EndEdit(tr("Ungroup"));
}

void lcModel::ShowEditGroupsDialog()
{
	lcEditGroupsDialog Dialog(gMainWindow, this);

	if (Dialog.exec() != QDialog::Accepted)
		return;

	if (!BeginEdit())
		return;

	std::function<void(const lcEditGroupsDialog::GroupInfo&, lcGroup*)> UpdateGroups=[this, &UpdateGroups](const lcEditGroupsDialog::GroupInfo& GroupInfo, lcGroup* ParentGroup)
	{
		lcGroup* Group = GroupInfo.Group;

		if (!Group)
		{
			Group = new lcGroup();
			mGroups.emplace_back(Group);
		}

		Group->mName = GroupInfo.Name;
		Group->mGroup = ParentGroup;

		for (const lcEditGroupsDialog::GroupInfo& ChildGroupInfo : GroupInfo.ChildGroups)
			UpdateGroups(ChildGroupInfo, Group);

		for (lcPiece* Piece : GroupInfo.ChildPieces)
			Piece->SetGroup(Group);
	};

	lcEditGroupsDialog::GroupInfo GroupInfo = Dialog.GetGroups();

	for (const lcEditGroupsDialog::GroupInfo& ChildGroupInfo : GroupInfo.ChildGroups)
		UpdateGroups(ChildGroupInfo, nullptr);

	for (lcPiece* Piece : GroupInfo.ChildPieces)
		Piece->SetGroup(nullptr);

	RemoveEmptyGroups();

	mEdit->History->SaveEndState(this);

	if (!mEdit->History->StateChanged())
	{
		mEdit.reset();
		return;
	}

	DeselectAllObjects();

	CommitHistory(TakeEditHistory(), tr("Edit Groups"));
}

QString lcModel::GetGroupName(const QString& Prefix)
{
	const qsizetype Length = Prefix.length();
	int Max = 0;

	for (const std::unique_ptr<lcGroup>& Group : mGroups)
	{
		const QString& Name = Group->mName;

		if (Name.startsWith(Prefix))
		{
			bool Ok = false;
			int GroupNumber = Name.mid(Length).toInt(&Ok);
			if (Ok && GroupNumber > Max)
				Max = GroupNumber;
		}
	}

	return Prefix + QString::number(Max + 1);
}

void lcModel::RemoveEmptyGroups()
{
	bool Removed;

	do
	{
		Removed = false;

		for (std::vector<std::unique_ptr<lcGroup>>::iterator GroupIt = mGroups.begin(); GroupIt != mGroups.end();)
		{
			lcGroup* Group = GroupIt->get();
			int Ref = 0;

			for (const std::unique_ptr<lcPiece>& Piece : mPieces)
				if (Piece->GetGroup() == Group)
					Ref++;

			for (size_t ParentIdx = 0; ParentIdx < mGroups.size(); ParentIdx++)
				if (mGroups[ParentIdx]->mGroup == Group)
					Ref++;

			if (Ref > 1)
			{
				GroupIt++;
				continue;
			}

			if (Ref != 0)
			{
				for (const std::unique_ptr<lcPiece>& Piece : mPieces)
				{
					if (Piece->GetGroup() == Group)
					{
						Piece->SetGroup(Group->mGroup);
						break;
					}
				}

				for (size_t ParentIdx = 0; ParentIdx < mGroups.size(); ParentIdx++)
				{
					if (mGroups[ParentIdx]->mGroup == Group)
					{
						mGroups[ParentIdx]->mGroup = Group->mGroup;
						break;
					}
				}
			}

			GroupIt = mGroups.erase(GroupIt);
			Removed = true;
		}
	}
	while (Removed);
}

lcVector3 lcModel::SnapPosition(const lcVector3& Distance) const
{
	lcVector3 NewDistance(Distance);

	float SnapXY = gMainWindow->GetMoveXYSnap();
	if (SnapXY != 0.0f)
	{
		int i = (int)(NewDistance[0] / SnapXY);
		float Leftover = NewDistance[0] - (SnapXY * i);

		if (Leftover > SnapXY / 2)
			i++;
		else if (Leftover < -SnapXY / 2)
			i--;

		NewDistance[0] = SnapXY * i;

		i = (int)(NewDistance[1] / SnapXY);
		Leftover = NewDistance[1] - (SnapXY * i);

		if (Leftover > SnapXY / 2)
			i++;
		else if (Leftover < -SnapXY / 2)
			i--;

		NewDistance[1] = SnapXY * i;
	}

	float SnapZ = gMainWindow->GetMoveZSnap();
	if (SnapZ != 0.0f)
	{
		int i = (int)(NewDistance[2] / SnapZ);
		const float Leftover = NewDistance[2] - (SnapZ * i);

		if (Leftover > SnapZ / 2)
			i++;
		else if (Leftover < -SnapZ / 2)
			i--;

		NewDistance[2] = SnapZ * i;
	}

	return NewDistance;
}

lcVector3 lcModel::SnapRotation(const lcVector3& Angles) const
{
	const float AngleSnap = gMainWindow->GetAngleSnap();
	lcVector3 NewAngles(Angles);

	if (AngleSnap != 0.0f)
	{
		int Snap[3];

		for (int i = 0; i < 3; i++)
			Snap[i] = (int)(Angles[i] / AngleSnap);

		NewAngles = lcVector3((float)(AngleSnap * Snap[0]), (float)(AngleSnap * Snap[1]), (float)(AngleSnap * Snap[2]));
	}

	return NewAngles;
}

lcMatrix33 lcModel::GetRelativeRotation() const
{
	if (IsTransformRelative())
	{
		const lcObject* Focus = GetFocusObject();

		if (Focus)
		{
			if (Focus->IsPiece())
				return ((lcPiece*)Focus)->GetRelativeRotation();

			if (Focus->IsCamera())
				return ((lcCamera*)Focus)->GetRelativeRotation();

			if (Focus->IsLight())
				return ((lcLight*)Focus)->GetRelativeRotation();
		}
	}

	return lcMatrix33Identity();
}

lcPiece* lcModel::AddPieceAction(lcPieceData* PieceData, quint32 Section)
{
	if (!PieceData)
		PieceData = gMainWindow->GetInsertPieceData().Get();

	if (!PieceData)
		return nullptr;

	const lcPieceDataRef PieceDataRef = AcquireInsertPieceData(PieceData);

	if (!PieceDataRef)
		return nullptr;

	PieceData = PieceDataRef.Get();

	if (!CanAddSubmodel(PieceData))
		return nullptr;

	lcPiece* Last = mPieces.empty() ? nullptr : mPieces.back().get();

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsFocused())
		{
			Last = Piece.get();
			break;
		}
	}

	lcGetPiecesLibrary()->EnsurePieceDataAssetsReady(PieceDataRef);

	if (Last)
	{
		lcGetPiecesLibrary()->EnsurePieceDataAssetsReady(Last->mPieceData);

		if (Last->mPieceData->GetSynthInfo())
			lcGetPiecesLibrary()->WaitForSynthMeshes({ Last });
	}

	const lcBoundingBox& PieceDataBoundingBox = PieceData->GetBoundingBox();
	lcPiece* Piece = nullptr;

	auto CreatePiece=[this, &Piece](lcPieceData* NewPieceData, const lcMatrix44& WorldMatrix, int ColorIndex)
	{
		std::unique_ptr<lcPiece> NewPiece = std::make_unique<lcPiece>(NewPieceData);
		Piece = NewPiece.get();
		Piece->Initialize(WorldMatrix, mCurrentStep);
		Piece->SetColorIndex(ColorIndex);
		AddPiece(std::move(NewPiece));
	};

	if (!BeginEdit())
		return nullptr;

	if (Last)
	{
		std::vector<lcPlacementPieceInfo> TrainTracks;

		if (PieceData->GetTrainTrackInfo() && Last->mPieceData->GetTrainTrackInfo())
		{
			quint32 FocusSection = Last->GetFocusSection();

			if (Section == LC_PIECE_SECTION_INVALID && FocusSection != LC_PIECE_SECTION_INVALID && FocusSection >= LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST)
				Section = FocusSection;

			UpdateTrainTrackConnections(Last, false);

			TrainTracks = lcTrainTrackInfo::GetInsertPieceInfo(Last, PieceData, gMainWindow->mColorIndex, Section, true, std::nullopt);

			for (const lcPlacementPieceInfo& TrainTrack : TrainTracks)
				CreatePiece(TrainTrack.PieceData, TrainTrack.Transform, TrainTrack.ColorIndex);
		}

		if (TrainTracks.empty())
		{
			const lcBoundingBox& LastBoundingBox = Last->GetBoundingBox();
			lcVector3 Dist(0, 0, LastBoundingBox.Max.z - PieceDataBoundingBox.Min.z);
			Dist = SnapPosition(Dist);

			lcMatrix44 WorldMatrix = Last->mModelWorld;
			WorldMatrix.SetTranslation(lcMul31(Dist, Last->mModelWorld));

			CreatePiece(PieceData, WorldMatrix, gMainWindow->mColorIndex);
		}
	}
	else
	{
		lcMatrix44 WorldMatrix = lcMatrix44Translation(lcVector3(0.0f, 0.0f, -PieceDataBoundingBox.Min.z));

		CreatePiece(PieceData, WorldMatrix, gMainWindow->mColorIndex);
	}

	if (!Piece)
	{
		mEdit.reset();

		return nullptr;
	}

	SetSelectionAndFocus(std::vector<lcObject*>(), Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	EndEdit(tr("Add Piece"));

	return Piece;
}

void lcModel::InsertPieceAt(std::unique_ptr<lcPiece> Piece, size_t PieceIndex)
{
	mPieces.Insert(std::move(Piece), PieceIndex);
}

void lcModel::AddPieces(std::vector<std::unique_ptr<lcPiece>> Pieces)
{
	mPieces.Add(std::move(Pieces));
}

void lcModel::AddPiece(std::unique_ptr<lcPiece> Piece)
{
	mPieces.Add(std::move(Piece));
}

void lcModel::AddCamera(std::unique_ptr<lcCamera> Camera)
{
	Camera->CreateName(mCameras);
	mCameras.emplace_back(std::move(Camera));
}

void lcModel::AddLight(std::unique_ptr<lcLight> Light)
{
	Light->CreateName(mLights);
	mLights.emplace_back(std::move(Light));
}

// Moves pieces behind the other ones of their new step. The function returns true for the pieces to move, after changing their step.
bool lcModel::MovePieces(const std::function<bool(lcPiece*)>& SetStep)
{
	std::vector<std::unique_ptr<lcPiece>> MovedPieces = mPieces.TakeIf(SetStep);

	if (MovedPieces.empty())
		return false;

	for (const std::unique_ptr<lcPiece>& Piece : MovedPieces)
		Piece->ResetFileLine();

	mPieces.Add(std::move(MovedPieces));

	return true;
}

void lcModel::FocusNextTrainTrack()
{
	const lcObject* Focus = GetFocusObject();

	if (!Focus || !Focus->IsPiece())
		return;

	lcPiece* FocusPiece = (lcPiece*)Focus;
	const lcTrainTrackInfo* TrainTrackInfo = FocusPiece->mPieceData->GetTrainTrackInfo();

	if (!TrainTrackInfo)
		return;

	quint32 FocusSection = FocusPiece->GetFocusSection();
	int ConnectionIndex = 0;

	if (FocusSection != LC_PIECE_SECTION_INVALID && FocusSection != LC_PIECE_SECTION_POSITION)
	{
		ConnectionIndex = FocusSection - LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST;
		ConnectionIndex = (ConnectionIndex + 1) % TrainTrackInfo->GetConnections().size();
	}

	ApplySelectionChange([&]()
	{
		SetFocusedObject(FocusPiece, LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST + ConnectionIndex, lcSelectionMode::Single);
	});
}

void lcModel::FocusPreviousTrainTrack()
{
	const lcObject* Focus = GetFocusObject();

	if (!Focus || !Focus->IsPiece())
		return;

	lcPiece* FocusPiece = (lcPiece*)Focus;
	const lcTrainTrackInfo* TrainTrackInfo = FocusPiece->mPieceData->GetTrainTrackInfo();

	if (!TrainTrackInfo)
		return;

	quint32 FocusSection = FocusPiece->GetFocusSection();
	int ConnectionIndex = 0;

	if (FocusSection != LC_PIECE_SECTION_INVALID && FocusSection != LC_PIECE_SECTION_POSITION)
	{
		ConnectionIndex = FocusSection - LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST;
		ConnectionIndex = (ConnectionIndex + static_cast<int>(TrainTrackInfo->GetConnections().size()) - 1) % TrainTrackInfo->GetConnections().size();
	}

	ApplySelectionChange([&]()
	{
		SetFocusedObject(FocusPiece, LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST + ConnectionIndex, lcSelectionMode::Single);
	});
}

void lcModel::RotateFocusedTrainTrack(int Direction)
{
	const lcObject* Focus = GetFocusObject();

	if (!Focus || !Focus->IsPiece())
		return;

	lcPiece* FocusPiece = (lcPiece*)Focus;
	const lcTrainTrackInfo* TrainTrackInfo = FocusPiece->mPieceData->GetTrainTrackInfo();

	if (!TrainTrackInfo)
		return;

	quint32 FocusSection = FocusPiece->GetFocusSection();
	std::optional<lcMatrix44> Transform;
	int FirstConnectionIndex = 0, RotateConnectionIndex = 0, TracksConnected = 0;

	UpdateTrainTrackConnections(FocusPiece, false);

	for (int ConnectionIndex = 0; ConnectionIndex < static_cast<int>(TrainTrackInfo->GetConnections().size()); ConnectionIndex++)
	{
		if (FocusPiece->IsTrainTrackConnected(ConnectionIndex))
		{
			if (!TracksConnected)
				FirstConnectionIndex = ConnectionIndex;

			TracksConnected++;
		}
	}

	if (FocusSection != LC_PIECE_SECTION_INVALID && FocusSection != LC_PIECE_SECTION_POSITION)
	{
		RotateConnectionIndex = FocusSection - LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST;
	}
	else
	{
		RotateConnectionIndex = FirstConnectionIndex;

		if (TracksConnected > 1)
		{
			// todo: find most recent connection
		}
	}

	lcMatrix44 ConnectionTransform = lcMul(TrainTrackInfo->GetConnections()[RotateConnectionIndex].Transform, FocusPiece->mModelWorld);
	int NewConnectionIndex = (RotateConnectionIndex + Direction + static_cast<int>(TrainTrackInfo->GetConnections().size())) % TrainTrackInfo->GetConnections().size();

	Transform = lcTrainTrackInfo::CalculateTransformToConnection(ConnectionTransform, FocusPiece->mPieceData.Get(), NewConnectionIndex);

	if (!Transform)
		return;

	if (!BeginEdit())
		return;

	FocusPiece->SetPosition(Transform.value().GetTranslation(), mCurrentStep, gApplication->GetAddKeys());
	FocusPiece->SetRotation(lcMatrix33(Transform.value()), mCurrentStep, gApplication->GetAddKeys());
	FocusPiece->UpdatePosition(mCurrentStep);

	if ((FocusSection != LC_PIECE_SECTION_INVALID && FocusSection != LC_PIECE_SECTION_POSITION) || !TracksConnected)
		SetFocusedObject(FocusPiece, LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST + NewConnectionIndex, lcSelectionMode::Single);

	EndEdit(tr("Rotate"));
}

void lcModel::UpdateTrainTrackConnections(lcPiece* TrackPiece, bool IgnoreSelected) const
{
	if (!TrackPiece)
		return;

	const lcTrainTrackInfo* TrainTrackInfo = TrackPiece->mPieceData->GetTrainTrackInfo();

	if (!TrainTrackInfo)
		return;

	const int ConnectionCount = static_cast<int>(TrainTrackInfo->GetConnections().size());
	std::vector<bool> Connections(ConnectionCount, false);

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece.get() == TrackPiece || !Piece->mPieceData->GetTrainTrackInfo() || !Piece->IsVisibleInEditor(mCurrentStep) || (IgnoreSelected && Piece->IsSelected()))
			continue;

		for (int ConnectionIndex = 0; ConnectionIndex < ConnectionCount; ConnectionIndex++)
			if (!Connections[ConnectionIndex] && lcTrainTrackInfo::GetPieceConnectionIndex(TrackPiece, ConnectionIndex, Piece.get()) != -1)
				Connections[ConnectionIndex] = true;
	}

	TrackPiece->SetTrainTrackConnections(std::move(Connections));
}

void lcModel::UpdateSelectedPiecesTrainTrackConnections()
{
	std::vector<lcPiece *> TrackPieces;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->mPieceData->GetTrainTrackInfo() && Piece->IsSelected())
			TrackPieces.push_back(Piece.get());

	for (lcPiece* TrackPiece : TrackPieces)
	{
		const lcTrainTrackInfo* TrainTrackInfo = TrackPiece->mPieceData->GetTrainTrackInfo();
		const int ConnectionCount = static_cast<int>(TrainTrackInfo->GetConnections().size());
		std::vector<bool> Connections(ConnectionCount, false);

		for (const lcPiece* CheckPiece : TrackPieces)
		{
			if (CheckPiece == TrackPiece)
				continue;

			for (int ConnectionIndex = 0; ConnectionIndex < ConnectionCount; ConnectionIndex++)
				if (!Connections[ConnectionIndex] && lcTrainTrackInfo::GetPieceConnectionIndex(TrackPiece, ConnectionIndex, CheckPiece) != -1)
					Connections[ConnectionIndex] = true;
		}

		TrackPiece->SetTrainTrackConnections(std::move(Connections));
	}
}

void lcModel::SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>&& PreviewInsertPieceInfo)
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	std::vector<lcPieceDataRef> RequiredPieceData;
	std::vector<lcPreviewInsertPieceInfo> PreviewPieces;

	RequiredPieceData.reserve(PreviewInsertPieceInfo.size());
	PreviewPieces.reserve(PreviewInsertPieceInfo.size());

	for (const lcPlacementPieceInfo& InfoTransform : PreviewInsertPieceInfo)
	{
		PreviewPieces.emplace_back(InfoTransform);
		Library->RequestPieceDataLoad(InfoTransform.PieceData, lcLoadPriority::Normal);
		RequiredPieceData.push_back(PreviewPieces.back().PieceData);
	}

	Library->WaitForPieceData(RequiredPieceData);
	mPreviewInsertPieceInfo = std::move(PreviewPieces);

	if (gMainWindow && gMainWindow->GetActiveModel() == this)
		gMainWindow->UpdateStatusBarPosition();

	UpdateAllViews();
}

void lcModel::DeleteSelectedObjects()
{
	if (mIsPreview)
	{
		RemoveSelectedObjects();

		return;
	}

	if (!BeginEdit())
		return;

	bool Modified = RemoveSelectedObjects();

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Delete"));
}

void lcModel::ResetSelectedPiecesPivotPoint()
{
	if (!BeginEdit())
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected())
			Piece->ResetPivotPoint();

	EndEdit(tr("Reset Pivot Point"));
}

size_t lcModel::SetSelectedPiecesPivotToConnection()
{
	std::vector<const lcPiece*> Pieces;
	std::vector<lcObject*> Selection;
	lcPiece* FocusPiece = nullptr;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsSelected())
			continue;

		Pieces.push_back(Piece.get());

		if (Piece->IsFocused())
			FocusPiece = Piece.get();
	}

	if (Pieces.empty())
		return 0;

	WaitForAssets();

	const std::vector<lcConnectionAxis> Axes = lcConnectionPlacement::GetAxes(*this, Pieces);

	if (Axes.empty())
		return 0;

	size_t AxisIndex = 0;

	if (FocusPiece && FocusPiece->HasPivotPoint())
	{
		const lcMatrix44 Pivot = lcMul(FocusPiece->mPivotMatrix, FocusPiece->mModelWorld);
		const lcVector3 PivotAxis(Pivot[2][0], Pivot[2][1], Pivot[2][2]);

		const auto Current = std::find_if(Axes.begin(), Axes.end(), [&Pivot, &PivotAxis](const lcConnectionAxis& Axis)
		{
			const bool Ball = Axis.Type == lcConnectorType::Ball || Axis.Type == lcConnectorType::Socket;

			return lcLength(Axis.Position - Pivot.GetTranslation()) < 0.1f && (Ball || fabsf(lcDot(Axis.Axis, PivotAxis)) > 0.999f);
		});

		if (Current != Axes.end())
			AxisIndex = (static_cast<size_t>(Current - Axes.begin()) + 1) % Axes.size();
	}

	const lcConnectionAxis& Axis = Axes[AxisIndex];

	if (!BeginEdit())
		return 0;

	// The tools only use the pivot point of the focused piece.
	if (!FocusPiece || FocusPiece->GetFocusSection() != LC_PIECE_SECTION_POSITION)
	{
		const lcPiece* const Connected = FocusPiece ? FocusPiece : Axis.Piece;

		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		{
			if (Piece->IsSelected())
				Selection.push_back(Piece.get());

			if (Piece.get() == Connected)
				FocusPiece = Piece.get();
		}

		SetSelectionAndFocus(Selection, FocusPiece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	}

	lcMatrix33 Rotation(FocusPiece->mModelWorld);

	// A ball can turn in all directions. The Z axis is the one of all other connections, and the piece decides about the other two.
	if (Axis.Type != lcConnectorType::Ball && Axis.Type != lcConnectorType::Socket)
	{
		lcVector3 AxisZ = lcNormalize(Axis.Axis);
		int LargestIndex = 0, SideIndex = 0;

		for (int Index = 1; Index < 3; Index++)
		{
			if (fabsf(AxisZ[Index]) > fabsf(AxisZ[LargestIndex]) + 0.001f)
				LargestIndex = Index;

			if (fabsf(lcDot(Rotation.r[Index], AxisZ)) < fabsf(lcDot(Rotation.r[SideIndex], AxisZ)) - 0.001f)
				SideIndex = Index;
		}

		// A connection has no front, but the angles should have the same sign as for the axis of the model.
		if (AxisZ[LargestIndex] < 0.0f)
			AxisZ = -AxisZ;

		const lcVector3 AxisY = lcNormalize(lcCross(AxisZ, Rotation.r[SideIndex]));

		Rotation = lcMatrix33(lcCross(AxisY, AxisZ), AxisY, AxisZ);
		Rotation.SnapToAxisAligned();
	}

	FocusPiece->SetPivotTransform(lcMatrix44(Rotation, Axis.Position));
	EndEdit(tr("Pivot Point to Connection"));

	mConnectionPivotPiece = FocusPiece->GetId();

	UpdateAllViews();

	return Axes.size();
}

bool lcModel::UsesConnectionPivot() const
{
	if (!mConnectionPivotPiece)
		return false;

	const lcPiece* const Piece = mPieces.Find(static_cast<uint32_t>(*mConnectionPivotPiece));

	return Piece && Piece->IsFocused(LC_PIECE_SECTION_POSITION) && Piece->HasPivotPoint();
}

void lcModel::ClearConnectionPivot()
{
	mConnectionPivotPiece.reset();
}

bool lcModel::IsTransformRelative() const
{
	return gMainWindow->GetRelativeTransform() || UsesConnectionPivot();
}

bool lcModel::IsTransformSeparate() const
{
	return gMainWindow->GetSeparateTransform() && !UsesConnectionPivot();
}

void lcModel::ShowSelectedPiecesPivotToConnection()
{
	const size_t AxisCount = SetSelectedPiecesPivotToConnection();

	if (!AxisCount)
	{
		QMessageBox::information(gMainWindow, tr("Pivot Point to Connection"), tr("The selected pieces are not connected to any other piece."));
		return;
	}

	QStringList Messages;

	if (AxisCount > 1)
		Messages.append(tr("The selected pieces are connected at %n places, so they can't turn on their own. Also select the pieces that turn with them, or repeat the command to use the next place.", nullptr, static_cast<int>(AxisCount)));

	if (!gMainWindow->GetRelativeTransform() || gMainWindow->GetSeparateTransform())
		Messages.append(tr("The selected pieces turn together around the pivot point until you select something else, reset the pivot point or change the transform options."));

	if (!Messages.isEmpty())
		gMainWindow->ShowMessage(Messages.join(QLatin1Char(' ')));
}

void lcModel::RemoveSelectedObjectsKeyFrames()
{
	if (!BeginEdit())
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected())
			Piece->RemoveKeyFrames();

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		if (Camera->IsSelected())
			Camera->RemoveKeyFrames();

	for (const std::unique_ptr<lcLight>& Light : mLights)
		if (Light->IsSelected())
			Light->RemoveKeyFrames();

	EndEdit(tr("Remove Keyframes"));
}

void lcModel::InsertControlPoint()
{
	lcPiece* Piece = dynamic_cast<lcPiece*>(GetFocusObject());

	if (!Piece)
		return;

	lcVector3 Start, End;

	gMainWindow->GetActiveView()->GetRayUnderPointer(Start, End);

	if (!BeginEdit())
		return;

	bool Modified = Piece->InsertControlPoint(Start, End);

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Add Control Point"));
}

void lcModel::RemoveFocusedControlPoint()
{
	lcPiece* Piece = dynamic_cast<lcPiece*>(GetFocusObject());

	if (!Piece)
		return;

	if (!BeginEdit())
		return;

	bool Modified = Piece->RemoveFocusedControlPoint();

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Remove Control Point"));
}

void lcModel::ShowSelectedPiecesEarlier()
{
	if (!BeginEdit())
		return;

	const bool Modified = MovePieces([](lcPiece* Piece)
	{
		if (!Piece->IsSelected() || Piece->GetStepShow() <= 1)
			return false;

		Piece->SetStepShow(Piece->GetStepShow() - 1);

		return true;
	});

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Show Earlier"));
}

void lcModel::ShowSelectedPiecesLater()
{
	if (!BeginEdit())
		return;

	const bool Modified = MovePieces([](lcPiece* Piece)
	{
		if (!Piece->IsSelected() || Piece->GetStepShow() >= LC_STEP_MAX)
			return false;

		Piece->SetStepShow(Piece->GetStepShow() + 1);

		return true;
	});

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Show Later"));
}

void lcModel::InsertStepAndMoveSelectedPieces(lcStep Step)
{
	if (!BeginEdit())
		return;

	InsertStep(Step);

	MovePieces([Step](lcPiece* Piece)
	{
		if (!Piece->IsSelected())
			return false;

		Piece->SetStepShow(Step);

		return true;
	});

	EndEdit(tr("Show Pieces"));
}

void lcModel::SetPieceSteps(const std::vector<std::pair<lcPiece*, lcStep>>& PieceSteps)
{
	if (PieceSteps.size() != mPieces.size())
		return;

	if (!BeginEdit())
		return;

	bool Modified = false;

	mPieces.Modify([&PieceSteps, &Modified](std::vector<std::unique_ptr<lcPiece>>& Pieces)
	{
		for (size_t PieceIdx = 0; PieceIdx < PieceSteps.size(); PieceIdx++)
		{
			const std::pair<lcPiece*, lcStep>& PieceStep = PieceSteps[PieceIdx];
			lcPiece* Piece = Pieces[PieceIdx].get();

			if (Piece != PieceStep.first || Piece->GetStepShow() != PieceStep.second)
			{
				Piece = PieceStep.first;
				const lcStep Step = PieceStep.second;

				Pieces[PieceIdx].release();
				Pieces[PieceIdx] = std::unique_ptr<lcPiece>(Piece);
				Piece->SetStepShow(Step);

				Modified = true;
			}
		}

		// The last item of the timeline can have pieces of several steps, in any order after moving them.
		std::stable_sort(Pieces.begin(), Pieces.end(), [](const std::unique_ptr<lcPiece>& First, const std::unique_ptr<lcPiece>& Second)
		{
			return First->GetStepShow() < Second->GetStepShow();
		});
	});

	if (Modified)
		EndEdit(tr("Change Step"));
	else
		mEdit.reset();
}

bool lcModel::SetSuggestedStepsAction(const std::vector<lcStep>& Steps)
{
	if (Steps.size() != mPieces.size())
		return false;

	if (!BeginEdit())
		return false;

	const lcStep OldLastStep = GetLastStep();
	bool Modified = false;

	mPieces.Modify([&Steps, &Modified](std::vector<std::unique_ptr<lcPiece>>& Pieces)
	{
		for (size_t PieceIndex = 0; PieceIndex < Steps.size(); PieceIndex++)
		{
			if (Pieces[PieceIndex]->GetStepShow() != Steps[PieceIndex])
			{
				Pieces[PieceIndex]->SetStepShow(Steps[PieceIndex]);
				Modified = true;
			}
		}

		std::stable_sort(Pieces.begin(), Pieces.end(), [](const std::unique_ptr<lcPiece>& First, const std::unique_ptr<lcPiece>& Second)
		{
			return First->GetStepShow() < Second->GetStepShow();
		});
	});

	if (!Modified)
	{
		mEdit.reset();
		return false;
	}

	mInstructionsData.ReplaceSteps(OldLastStep, GetLastStep());

	// The step that was shown has other pieces now.
	SetCurrentStep(GetLastStep(), false);
	EndEdit(tr("Suggest Steps"));

	return true;
}

void lcModel::RenamePieces(const std::vector<lcModelPieceRename>& Renames)
{
	if (Renames.empty())
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		for (const lcModelPieceRename& Rename : Renames)
			if (Piece->UpdateID(Rename))
				break;
	}

	if (mEdit)
		mEdit->History->RenamePieces(Renames, mPieceData.Get());

	for (const std::unique_ptr<lcModelHistoryEntry>& Entry : mUndoHistory)
		Entry->History->RenamePieces(Renames, mPieceData.Get());

	for (const std::unique_ptr<lcModelHistoryEntry>& Entry : mRedoHistory)
		Entry->History->RenamePieces(Renames, mPieceData.Get());

	std::vector<lcInstructionsRename> CalloutRenames;

	for (const lcModelPieceRename& Rename : Renames)
		CalloutRenames.push_back(lcInstructionsRename{ Rename.OldName, Rename.NewName });

	RenameCallouts(CalloutRenames);
}

void lcModel::AddHistoryPieceNames(std::set<std::string>& Names) const
{
	for (const std::vector<std::unique_ptr<lcModelHistoryEntry>>* const History : { &mUndoHistory, &mRedoHistory })
		for (const std::unique_ptr<lcModelHistoryEntry>& HistoryEntry : *History)
			HistoryEntry->History->AddPieceNames(Names);
}

QStringList lcModel::RenameCallouts(const std::vector<lcInstructionsRename>& Renames)
{
	if (mEdit)
		mEdit->History->RenameCallouts(Renames);

	for (const std::vector<std::unique_ptr<lcModelHistoryEntry>>* const History : { &mUndoHistory, &mRedoHistory })
		for (const std::unique_ptr<lcModelHistoryEntry>& HistoryEntry : *History)
			HistoryEntry->History->RenameCallouts(Renames);

	return mInstructionsData.RenameCallouts(Renames);
}

std::vector<lcPiece*> lcModel::EditPieces(const std::vector<lcPieceEdit>& Edits, const QString& Description, lcMirrorResult* MirrorResult)
{
	lcPieceEditState State;
	bool CleanGroups = false;

	for (const lcPieceEdit& Edit : Edits)
	{
		CleanGroups |= Edit.Type == lcPieceEditType::Remove || Edit.Type == lcPieceEditType::Ungroup;
	}

	if (!BeginEdit())
		return std::vector<lcPiece*>();

	for (const lcPieceEdit& Edit : Edits)
		ApplyPieceEdit(Edit, State);

	InsertMovedPieces(State);

	if (CleanGroups)
		RemoveEmptyGroups();

	EndEdit(Description);

	if (!State.MirrorResult.NewModels.isEmpty())
		gMainWindow->UpdateModels();

	if (MirrorResult)
		*MirrorResult = std::move(State.MirrorResult);

	return State.NewPieces;
}

// Has the same result as removing each piece from the list and calling AddPiece() when its step changed.
void lcModel::InsertMovedPieces(lcPieceEditState& State)
{
	if (State.MovedPieces.empty())
	{
		State.PieceOrder.clear();
		return;
	}

	const std::unordered_set<const lcPiece*> Moved(State.MovedPieces.begin(), State.MovedPieces.end());
	std::vector<std::unique_ptr<lcPiece>> Pieces = mPieces.TakeIf([&Moved](const lcPiece* Piece) { return Moved.find(Piece) != Moved.end(); });

	std::sort(Pieces.begin(), Pieces.end(), [&State](const std::unique_ptr<lcPiece>& First, const std::unique_ptr<lcPiece>& Second)
	{
		return State.PieceOrder.at(First.get()) < State.PieceOrder.at(Second.get());
	});

	mPieces.Add(std::move(Pieces));

	State.PieceOrder.clear();
	State.MovedPieces.clear();
}

void lcModel::ApplyPieceEdit(const lcPieceEdit& Edit, lcPieceEditState& State)
{
	const lcStep EditStep = mCurrentStep;

	switch (Edit.Type)
	{
	case lcPieceEditType::Add:
	{
		std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(nullptr);

		Piece->SetPieceData(Edit.PieceData, Edit.PieceId, false, true);
		Piece->Initialize(lcMatrix44(Edit.Rotation, Edit.Position), Edit.Step);
		Piece->SetColorCode(Edit.ColorCode);
		Piece->UpdatePosition(EditStep);

		if (!Edit.GroupName.isEmpty())
			Piece->SetGroup(GetGroup(Edit.GroupName, true));

		InsertMovedPieces(State);
		State.NewPieces.push_back(Piece.get());
		AddPiece(std::move(Piece));
		break;
	}

	case lcPieceEditType::Move:
	case lcPieceEditType::SetPosition:
	case lcPieceEditType::SetRotation:
	case lcPieceEditType::Rotate:
		for (lcPiece* Piece : Edit.Pieces)
		{
			const lcVector3 Position = Piece->mModelWorld.GetTranslation();

			if (Edit.Type == lcPieceEditType::Move)
				Piece->SetPosition(Position + Edit.Position, EditStep, false);
			else if (Edit.Type == lcPieceEditType::SetPosition)
				Piece->SetPosition(Edit.Position, EditStep, false);
			else if (Edit.Type == lcPieceEditType::SetRotation)
				Piece->SetRotation(Edit.Rotation, EditStep, false);
			else
			{
				lcMatrix33 Rotation = lcMul(lcMatrix33(Piece->mModelWorld), Edit.Rotation);
				Rotation.SnapToAxisAligned();
				Piece->SetRotation(Rotation, EditStep, false);

				if (!Edit.RotateInPlace)
					Piece->SetPosition(lcMul(Position - Edit.Position, Edit.Rotation) + Edit.Position, EditStep, false);
			}

			Piece->UpdatePosition(EditStep);
		}
		break;

	case lcPieceEditType::SetColor:
		for (lcPiece* Piece : Edit.Pieces)
			Piece->SetColorCode(Edit.ColorCode);
		break;

	case lcPieceEditType::SetPieceData:
		for (lcPiece* Piece : Edit.Pieces)
			if (Piece->mPieceData != Edit.PieceData)
				Piece->SetPieceData(Edit.PieceData, Edit.PieceId, false, true);
		break;

	case lcPieceEditType::SetStep:
	{
		std::vector<lcPiece*> Pieces;

		if (State.PieceOrder.empty())
		{
			State.PieceOrder.reserve(mPieces.size());

			for (State.NextOrder = 0; State.NextOrder < mPieces.size(); State.NextOrder++)
				State.PieceOrder.emplace(mPieces[State.NextOrder].get(), State.NextOrder);
		}

		for (lcPiece* Piece : Edit.Pieces)
			if (Piece->GetStepShow() != Edit.Step)
				Pieces.push_back(Piece);

		// The pieces go to the end of the step in the order that they have in the model.
		std::sort(Pieces.begin(), Pieces.end(), [&State](const lcPiece* First, const lcPiece* Second)
		{
			if (First->GetStepShow() != Second->GetStepShow())
				return First->GetStepShow() < Second->GetStepShow();

			return State.PieceOrder.at(First) < State.PieceOrder.at(Second);
		});

		for (lcPiece* Piece : Pieces)
		{
			State.PieceOrder[Piece] = State.NextOrder++;
			State.MovedPieces.push_back(Piece);
		}

		for (lcPiece* Piece : Pieces)
		{
			Piece->SetStepShow(Edit.Step);
			Piece->ResetFileLine();
		}
		break;
	}

	case lcPieceEditType::Remove:
	{
		const std::unordered_set<const lcPiece*> EditedPieces(Edit.Pieces.begin(), Edit.Pieces.end());

		InsertMovedPieces(State);

		mPieces.RemoveIf([&EditedPieces](const lcPiece* Piece) { return EditedPieces.find(Piece) != EditedPieces.end(); });
		break;
	}

	case lcPieceEditType::Group:
	{
		lcGroup* NewGroup = GetGroup(Edit.GroupName.isEmpty() ? GetGroupName(tr("Group #")) : Edit.GroupName, true);

		for (lcPiece* Piece : Edit.Pieces)
		{
			lcGroup* TopGroup = Piece->GetTopGroup();

			// Pieces that are already in a group bring their group with them, unless it contains the new one.
			if (!TopGroup || (TopGroup != NewGroup && TopGroup == NewGroup->GetTopGroup()))
				Piece->SetGroup(NewGroup);
			else if (TopGroup != NewGroup)
				TopGroup->mGroup = NewGroup;
		}
		break;
	}

	case lcPieceEditType::Ungroup:
	{
		std::set<lcGroup*> TopGroups;

		for (lcPiece* Piece : Edit.Pieces)
			if (lcGroup* TopGroup = Piece->GetTopGroup())
				TopGroups.insert(TopGroup);

		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			if (TopGroups.find(Piece->GetGroup()) != TopGroups.end())
				Piece->SetGroup(nullptr);

		for (const std::unique_ptr<lcGroup>& Group : mGroups)
			if (TopGroups.find(Group->mGroup) != TopGroups.end())
				Group->mGroup = nullptr;

		for (lcGroup* Group : TopGroups)
			RemoveGroup(Group);
		break;
	}

	case lcPieceEditType::Mirror:
	{
		if (Edit.Copy)
			InsertMovedPieces(State);

		const lcVector3 Point = Edit.MirrorAtCenter ? GetMirrorCenter(Edit.Pieces) : Edit.Position;
		const std::vector<lcPiece*> Pieces = MirrorPieces(Edit.Pieces, Edit.Normal, Point, Edit.Copy, State.MirrorResult);

		if (Edit.Copy)
		{
			for (lcPiece* Piece : Pieces)
				Piece->SetSelected(false);

			State.NewPieces.insert(State.NewPieces.end(), Pieces.begin(), Pieces.end());
		}
		break;
	}
	}
}

lcVector3 lcModel::GetMirrorCenter(const std::vector<lcPiece*>& Pieces) const
{
	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	if (Pieces.empty())
		return lcVector3(0.0f, 0.0f, 0.0f);

	WaitForAssets();

	for (const lcPiece* Piece : Pieces)
		Piece->CompareBoundingBox(Piece->GetWorldMatrix(), Min, Max);

	const lcVector3 Center = (Min + Max) * 0.5f;

	return lcVector3(roundf(Center.x / 10.0f) * 10.0f, roundf(Center.y / 10.0f) * 10.0f, roundf(Center.z / 4.0f) * 4.0f);
}

// Must be called while the history is being recorded. Returns the pieces that were mirrored, or their mirrored copies.
std::vector<lcPiece*> lcModel::MirrorPieces(const std::vector<lcPiece*>& SourcePieces, const lcVector3& Normal, const lcVector3& Point, bool Copy, lcMirrorResult& Result)
{
	// The shapes of all parts are compared, also the ones in submodels.
	WaitForAssets();

	lcModelMirror Mirror(this, Result);
	std::vector<lcPiece*> Pieces;

	for (lcPiece* Piece : SourcePieces)
	{
		const std::optional<lcMirrorNoteType> SkipReason = lcModelMirror::GetSkipReason(Piece);

		if (SkipReason)
			Mirror.AddSkippedPiece(Piece, SkipReason.value());
		else
			Pieces.push_back(Piece);
	}

	if (Copy)
		Pieces = CopyPieces(Pieces);

	const lcMatrix44 Plane = lcPartMirrorCache::GetPlaneMatrix(Normal, Point);

	for (lcPiece* Piece : Pieces)
		Mirror.MirrorPiece(Piece, Plane, mCurrentStep);

	Mirror.UpdateCallouts(mInstructionsData, QString(), mPieces.GetPieces());

	return Pieces;
}

lcMirrorResult lcModel::MirrorSelectedPieces(const lcVector3& Normal, const lcVector3& Point, bool Copy)
{
	lcMirrorResult Result;
	std::vector<lcPiece*> Pieces;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected())
			Pieces.push_back(Piece.get());

	if (Pieces.empty())
		return Result;

	if (!BeginEdit())
		return Result;

	const std::vector<lcPiece*> MirroredPieces = MirrorPieces(Pieces, Normal, Point, Copy, Result);

	if (Copy && !MirroredPieces.empty())
	{
		lcPiece* Focus = nullptr;
		size_t MirroredIndex = 0;

		// Skipped pieces have no copy.
		for (const lcPiece* Piece : Pieces)
		{
			if (lcModelMirror::GetSkipReason(Piece))
				continue;

			if (Piece->IsFocused())
				Focus = MirroredPieces[MirroredIndex];

			MirroredIndex++;
		}

		SetSelectionAndFocus(std::vector<lcObject*>(MirroredPieces.begin(), MirroredPieces.end()), Focus, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	}

	EndEdit(tr("Mirror"));

	if (!Result.NewModels.isEmpty())
		gMainWindow->UpdateModels();

	return Result;
}

void lcModel::ReplaceContents(lcModel& Source)
{
	const QString FileName = GetFileName();

	mEdit.reset();
	mUndoHistory.clear();
	mRedoHistory.clear();

	DeleteModel();

	mPieces = std::move(Source.mPieces);
	mCameras = std::move(Source.mCameras);
	mLights = std::move(Source.mLights);
	mGroups = std::move(Source.mGroups);
	mFileLines = std::move(Source.mFileLines);
	mFilePieceLines = std::move(Source.mFilePieceLines);
	mHasStepRotations = Source.mHasStepRotations;
	mInstructionsData = Source.mInstructionsData;
	mFileLastStep = Source.mFileLastStep;
	mFileEmptySteps = Source.mFileEmptySteps;
	mHasDirectGeometry = Source.mHasDirectGeometry;
	mPOVRayOptions = Source.mPOVRayOptions;
	mBasePart = Source.mBasePart;
	mAssetSourceDirectories = std::move(Source.mAssetSourceDirectories);
	mPreferCurrentAssetDirectory = Source.mPreferCurrentAssetDirectory;
	mProperties = Source.mProperties;
	mProperties.mFileName = FileName;
	mCurrentStep = Source.mCurrentStep;

	UpdateCurrentStep();
	SetSaved();
}

void lcModel::MoveSelectionToModel(lcModel* Model)
{
	if (!Model || !mProject)
		return;

	// The selected pieces will be one level further down.
	const int MaxSubmodelLevels = mProject->GetMaxSubmodelLevels(this) - 1;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsSelected())
			continue;

		const lcResult<void> LevelsResult = Project::CheckSubmodelLevels(Piece->mPieceData.Get(), MaxSubmodelLevels);

		if (!LevelsResult)
		{
			QMessageBox::warning(gMainWindow, tr("Submodels"), LevelsResult.error());
			return;
		}
	}

	const lcResult<void> SubmodelCount = mProject->CheckSubmodelCount(this, { Model->GetPieceData() }, {});

	if (!SubmodelCount)
	{
		QMessageBox::warning(gMainWindow, tr("Submodels"), SubmodelCount.error());
		return;
	}

	if (!BeginEdit())
		return;

	// The new piece for the model replaces the first one that is moved.
	const auto FirstPiece = std::find_if(mPieces.begin(), mPieces.end(), [](const std::unique_ptr<lcPiece>& Piece) { return Piece->IsSelected(); });
	const size_t ModelPieceIndex = FirstPiece - mPieces.begin();
	std::vector<std::unique_ptr<lcPiece>> Pieces = mPieces.TakeIf([](const lcPiece* Piece) { return Piece->IsSelected(); });

	if (Pieces.empty())
	{
		mEdit.reset();

		return;
	}

	lcStep FirstStep = LC_STEP_MAX;
	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	for (const std::unique_ptr<lcPiece>& Piece : Pieces)
	{
		// The piece survives the transfer, but handles belong to its original model.
		Piece->InvalidateHandles();
		CompareBoundingBox(Piece.get(), Piece->GetWorldMatrix(), Min, Max);
		Piece->SetGroup(nullptr); // todo: copy groups
		FirstStep = qMin(FirstStep, Piece->GetStepShow());
	}

	std::unique_ptr<lcPiece> NewPiece = std::make_unique<lcPiece>(Model->mPieceData);
	NewPiece->SetColorIndex(gDefaultColor);
	lcPiece* const ModelPiece = NewPiece.get();
	InsertPieceAt(std::move(NewPiece), ModelPieceIndex);

	if (!lcBoundingBoxIsValid(Min, Max))
	{
		Min = Max = Pieces.front()->GetWorldMatrix().GetTranslation();

		for (const std::unique_ptr<lcPiece>& Piece : Pieces)
		{
			const lcVector3 Position = Piece->GetWorldMatrix().GetTranslation();
			Min = lcMin(Min, Position);
			Max = lcMax(Max, Position);
		}
	}

	lcVector3 ModelCenter = Min * 0.5f + Max * 0.5f;
	ModelCenter.z = Min.z;

	for (std::unique_ptr<lcPiece>& Piece : Pieces)
	{
		Piece->SetFileLine(-1);
		Piece->SetStepShow(Piece->GetStepShow() - FirstStep + 1);
		Piece->MoveSelected(Piece->GetStepShow(), false, -ModelCenter);
		Piece->UpdatePosition(Model->GetCurrentStep());
	}

	Model->mPieces.Add(std::move(Pieces));

	std::vector<lcModel*> UpdatedModels;
	Model->UpdatePieceData(UpdatedModels);
	ModelPiece->Initialize(lcMatrix44Translation(ModelCenter), FirstStep);
	ModelPiece->UpdatePosition(mCurrentStep);

	SetSelectionAndFocus(std::vector<lcObject*>(), ModelPiece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	EndEdit(tr("Move to Model"));
}

void lcModel::InlineSelectedModels()
{
	if (!BeginEdit())
		return;

	std::vector<lcObject*> NewPieces;
	bool Modified = false;

	// The pieces of a model go to the place of the piece that they replace.
	mPieces.Modify([this, &NewPieces, &Modified](std::vector<std::unique_ptr<lcPiece>>& Pieces)
	{
		std::vector<std::unique_ptr<lcPiece>> OldPieces;

		OldPieces.swap(Pieces);
		Pieces.reserve(OldPieces.size());

		for (std::unique_ptr<lcPiece>& Piece : OldPieces)
		{
			if (!Piece->IsSelected() || !Piece->mPieceData->IsModel())
			{
				Pieces.emplace_back(std::move(Piece));
				continue;
			}

			lcModel* Model = Piece->mPieceData->GetModel();

			Modified = true;

			for (const std::unique_ptr<lcPiece>& ModelPiece : Model->mPieces)
			{
				lcPiece* NewPiece = new lcPiece(nullptr);

				// todo: recreate in groups in the current model

				int ColorIndex = ModelPiece->GetColorIndex();

				if (ColorIndex == gDefaultColor)
					ColorIndex = Piece->GetColorIndex();

				NewPiece->SetPieceData(ModelPiece->mPieceData, ModelPiece->GetID(), true, true);
				NewPiece->Initialize(lcMul(ModelPiece->GetWorldMatrixAtStep(LC_STEP_MAX), Piece->GetWorldMatrix()), Piece->GetStepShow());
				NewPiece->SetColorIndex(ColorIndex);
				NewPiece->UpdatePosition(mCurrentStep);

				NewPieces.emplace_back(NewPiece);
				Pieces.emplace_back(NewPiece);
			}
		}
	});

	if (!Modified)
	{
		QMessageBox::information(gMainWindow, tr("Inline Selected Models"), tr("No models selected."));

		mEdit.reset();

		return;
	}

	SetSelectionAndFocus(NewPieces, nullptr, 0, lcSelectionMode::Single);

	EndEdit(tr("Inline Model"));
}

void lcModel::RemoveCameraFromViews(lcCamera* Camera)
{
	const std::vector<lcView*> Views = lcView::GetCameraViews(Camera);

	for (lcView* View : Views)
		View->RemoveCamera();
}

bool lcModel::RemoveSelectedObjects()
{
	return RemoveObjects([](const lcObject& Object) { return Object.IsSelected(); });
}

bool lcModel::RemoveObjects(const std::function<bool(const lcObject&)>& Matches)
{
	const auto Remove = [this, &Matches](auto& Objects)
	{
		const auto First = std::remove_if(Objects.begin(), Objects.end(), [this, &Matches](const auto& Entry)
		{
			lcObject* Object = Entry.get();

			if (!Matches(*Object))
				return false;

			if (Object->IsCamera())
				RemoveCameraFromViews(static_cast<lcCamera*>(Object));

			return true;
		});

		const bool Removed = First != Objects.end();
		Objects.erase(First, Objects.end());
		return Removed;
	};

	const bool RemovedPieces = mPieces.RemoveIf([&Matches](const lcPiece* Piece) { return Matches(*Piece); });
	const bool RemovedCameras = Remove(mCameras);
	const bool RemovedLights = Remove(mLights);

	if (RemovedPieces)
		RemoveEmptyGroups();

	return RemovedPieces || RemovedCameras || RemovedLights;
}

void lcModel::MoveSelectedObjects(const lcVector3& PieceDistance, const lcVector3& ObjectDistance, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge)
{
	if (Flags.testFlag(lcModelTransformFlag::Checkpoint))
	{
		lcObject* Focus = GetFocusObject();
		const uint32_t ObjectId = Focus ? static_cast<uint32_t>(Focus->GetId()) : 0;

		if (!BeginEdit(ModelHistoryEditMerge, lcObjectPropertyId::Count, ObjectId))
			return;
	}

	bool Moved = false;
	lcMatrix33 RelativeRotation;

	if (Flags.testFlag(lcModelTransformFlag::Relative))
		RelativeRotation = GetRelativeRotation();
	else
		RelativeRotation = lcMatrix33Identity();

	if (PieceDistance.LengthSquared() >= 0.001f)
	{
		lcVector3 TransformedPieceDistance = lcMul(PieceDistance, RelativeRotation);

		if (Flags.testFlag(lcModelTransformFlag::RotatePivotPoint))
		{
			for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			{
				if (Piece->IsFocused())
				{
					Piece->MovePivotPoint(TransformedPieceDistance);
					Moved = true;
					break;
				}
			}
		}
		else
		{
			const bool Separate = IsTransformSeparate();

			for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			{
				if (Piece->IsSelected())
				{
					if (Separate)
						TransformedPieceDistance = lcMul(PieceDistance, Piece->GetRelativeRotation());

					Piece->MoveSelected(mCurrentStep, gApplication->GetAddKeys(), TransformedPieceDistance);
					Piece->UpdatePosition(mCurrentStep);
					Moved = true;
				}
			}
		}
	}

	if (ObjectDistance.LengthSquared() >= 0.001f && !Flags.testFlag(lcModelTransformFlag::RotatePivotPoint))
	{
		const lcVector3 TransformedObjectDistance = lcMul(ObjectDistance, RelativeRotation);

		for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		{
			if (Camera->IsSelected())
			{
				Camera->MoveSelected(mCurrentStep, gApplication->GetAddKeys(), TransformedObjectDistance);
				Camera->UpdatePosition(mCurrentStep);
				Moved = true;
			}
		}

		for (const std::unique_ptr<lcLight>& Light : mLights)
		{
			if (Light->IsSelected())
			{
				Light->MoveSelected(mCurrentStep, gApplication->GetAddKeys(), TransformedObjectDistance, Flags.testFlag(lcModelTransformFlag::FirstMove));
				Light->UpdatePosition(mCurrentStep);
				Moved = true;
			}
		}
	}

	if (!Moved)
	{
		if (Flags.testFlag(lcModelTransformFlag::Checkpoint))
			mEdit.reset();

		return;
	}

	if (Flags.testFlag(lcModelTransformFlag::Checkpoint))
		EndEdit(tr("Move"));
}

void lcModel::RotateSelectedObjects(const lcVector3& Angles, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge)
{
	if (Angles.LengthSquared() < 0.001f)
		return;

	lcMatrix33 RotationMatrix = lcMatrix33Identity();

	if (Angles[0] != 0.0f)
		RotationMatrix = lcMul(lcMatrix33RotationX(Angles[0] * LC_DTOR), RotationMatrix);

	if (Angles[1] != 0.0f)
		RotationMatrix = lcMul(lcMatrix33RotationY(Angles[1] * LC_DTOR), RotationMatrix);

	if (Angles[2] != 0.0f)
		RotationMatrix = lcMul(lcMatrix33RotationZ(Angles[2] * LC_DTOR), RotationMatrix);

	RotateSelectedObjects(RotationMatrix, Flags, ModelHistoryEditMerge);
}

void lcModel::RotateSelectedObjects(const lcMatrix33& InputRotationMatrix, lcModelTransformFlags Flags, lcModelHistoryEditMerge ModelHistoryEditMerge)
{
	if (Flags.testFlag(lcModelTransformFlag::Checkpoint))
	{
		lcObject* Focus = GetFocusObject();
		const uint32_t ObjectId = Focus ? static_cast<uint32_t>(Focus->GetId()) : 0;

		if (!BeginEdit(ModelHistoryEditMerge, lcObjectPropertyId::Count, ObjectId))
			return;
	}

	lcMatrix33 RotationMatrix = InputRotationMatrix;
	bool Rotated = false;

	if (Flags.testFlag(lcModelTransformFlag::RotatePivotPoint))
	{
		lcObject* Focus = GetFocusObject();

		if (Focus && Focus->IsPiece())
		{
			((lcPiece*)Focus)->RotatePivotPoint(RotationMatrix);
			Rotated = true;
		}
	}
	else
	{
		int SelectionFlags;
		std::vector<lcObject*> Selection;
		lcObject* Focus;

		GetSelectionInformation(&SelectionFlags, Selection, &Focus);
		Q_UNUSED(SelectionFlags);
		Q_UNUSED(Focus);

		if (!IsTransformSeparate())
		{
			lcVector3 Center;
			lcMatrix33 RelativeRotation;

			GetMoveRotateTransform(Center, RelativeRotation);

			lcMatrix33 WorldToFocusMatrix;

			if (Flags.testFlag(lcModelTransformFlag::Relative))
			{
				WorldToFocusMatrix = lcMatrix33AffineInverse(RelativeRotation);
				RotationMatrix = lcMul(RotationMatrix, RelativeRotation);
			}
			else
				WorldToFocusMatrix = lcMatrix33Identity();

			for (lcObject* Object : Selection)
			{
				if (Object->IsPiece())
				{
					lcPiece* Piece = (lcPiece*)Object;

					Piece->Rotate(mCurrentStep, gApplication->GetAddKeys(), RotationMatrix, Center, WorldToFocusMatrix);
					Piece->UpdatePosition(mCurrentStep);
					Rotated = true;
				}
				else if (Object->IsCamera())
				{
					lcCamera* Camera = (lcCamera*)Object;

					Camera->Rotate(mCurrentStep, gApplication->GetAddKeys(), RotationMatrix, Center, WorldToFocusMatrix);
					Camera->UpdatePosition(mCurrentStep);
					Rotated = true;
				}
				else if (Object->IsLight())
				{
					lcLight* Light = (lcLight*)Object;

					Light->Rotate(mCurrentStep, gApplication->GetAddKeys(), RotationMatrix, Center, WorldToFocusMatrix);
					Light->UpdatePosition(mCurrentStep);
					Rotated = true;
				}
			}
		}
		else
		{
			for (lcObject* Object : Selection)
			{
				if (Object->IsPiece())
				{
					lcPiece* Piece = (lcPiece*)Object;

					const lcVector3 Center = Piece->GetRotationCenter();
					lcMatrix33 WorldToFocusMatrix;
					lcMatrix33 RelativeRotationMatrix;

					if (Flags.testFlag(lcModelTransformFlag::Relative))
					{
						const lcMatrix33 RelativeRotation = Piece->GetRelativeRotation();
						WorldToFocusMatrix = lcMatrix33AffineInverse(RelativeRotation);
						RelativeRotationMatrix = lcMul(RotationMatrix, RelativeRotation);
					}
					else
					{
						WorldToFocusMatrix = lcMatrix33Identity();
						RelativeRotationMatrix = RotationMatrix;
					}

					Piece->Rotate(mCurrentStep, gApplication->GetAddKeys(), RelativeRotationMatrix, Center, WorldToFocusMatrix);
					Piece->UpdatePosition(mCurrentStep);
					Rotated = true;
				}
				else if (Object->IsCamera())
				{
					lcCamera* Camera = (lcCamera*)Object;

					const lcVector3 Center = Camera->GetRotationCenter();
					lcMatrix33 WorldToFocusMatrix;
					lcMatrix33 RelativeRotationMatrix;

					if (Flags.testFlag(lcModelTransformFlag::Relative))
					{
						const lcMatrix33 RelativeRotation = Camera->GetRelativeRotation();
						WorldToFocusMatrix = lcMatrix33AffineInverse(RelativeRotation);
						RelativeRotationMatrix = lcMul(RotationMatrix, RelativeRotation);
					}
					else
					{
						WorldToFocusMatrix = lcMatrix33Identity();
						RelativeRotationMatrix = RotationMatrix;
					}

					Camera->Rotate(mCurrentStep, gApplication->GetAddKeys(), RelativeRotationMatrix, Center, WorldToFocusMatrix);
					Camera->UpdatePosition(mCurrentStep);
					Rotated = true;
				}
				else if (Object->IsLight())
				{
					lcLight* Light = (lcLight*)Object;

					const lcVector3 Center = Light->GetRotationCenter();
					lcMatrix33 WorldToFocusMatrix;
					lcMatrix33 RelativeRotationMatrix;

					if (Flags.testFlag(lcModelTransformFlag::Relative))
					{
						const lcMatrix33 RelativeRotation = Light->GetRelativeRotation();
						WorldToFocusMatrix = lcMatrix33AffineInverse(RelativeRotation);
						RelativeRotationMatrix = lcMul(RotationMatrix, RelativeRotation);
					}
					else
					{
						WorldToFocusMatrix = lcMatrix33Identity();
						RelativeRotationMatrix = RotationMatrix;
					}

					Light->Rotate(mCurrentStep, gApplication->GetAddKeys(), RelativeRotationMatrix, Center, WorldToFocusMatrix);
					Light->UpdatePosition(mCurrentStep);
					Rotated = true;
				}
			}
		}
	}

	if (!Rotated)
	{
		if (Flags.testFlag(lcModelTransformFlag::Checkpoint))
			mEdit.reset();

		return;
	}

	if (Flags.testFlag(lcModelTransformFlag::Checkpoint))
		EndEdit(tr("Rotate"));
	else
		UpdateTransformInterface();
}

void lcModel::ScaleSelectedPieces(const float Scale)
{
	if (Scale < 0.001f)
		return;

	lcObject* Focus = GetFocusObject();
	if (!Focus || !Focus->IsPiece())
		return;

	lcPiece* Piece = (lcPiece*)Focus;
	const quint32 Section = Piece->GetFocusSection();

	if (Section >= LC_PIECE_SECTION_CONTROL_POINT_FIRST && Section <= LC_PIECE_SECTION_CONTROL_POINT_LAST)
	{
		const int ControlPointIndex = Section - LC_PIECE_SECTION_CONTROL_POINT_FIRST;
		Piece->SetControlPointScale(ControlPointIndex, Scale);
	}
}

void lcModel::TransformSelectedObjects(lcTransformType TransformType, const lcVector3& Transform)
{
	switch (TransformType)
	{
	case lcTransformType::AbsoluteTranslation:
		MoveSelectedObjects(Transform, lcModelTransformFlag::Checkpoint | lcModelTransformFlag::FirstMove, lcModelHistoryEditMerge::None);
		break;

	case lcTransformType::RelativeTranslation:
		MoveSelectedObjects(Transform, lcModelTransformFlag::Relative | lcModelTransformFlag::Checkpoint | lcModelTransformFlag::FirstMove, lcModelHistoryEditMerge::None);
		break;

	case lcTransformType::AbsoluteRotation:
		RotateSelectedObjects(Transform, lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
		break;

	case lcTransformType::RelativeRotation:
		RotateSelectedObjects(Transform, lcModelTransformFlag::Relative | lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
		break;

	case lcTransformType::Count:
		break;
	}
}

void lcModel::SetObjectsKeyFrame(const std::vector<lcObject*>& Objects, lcObjectPropertyId PropertyId, bool KeyFrame)
{
	if (!BeginEdit())
		return;

	bool Modified = false;

	for (lcObject* Object : Objects)
	{
		Modified |= Object->SetKeyFrame(PropertyId, mCurrentStep, KeyFrame);
		Object->UpdatePosition(mCurrentStep);
	}

	if (Modified)
		EndEdit(KeyFrame ? tr("Add Keyframe") : tr("Remove Keyframe"));
	else
		mEdit.reset();
}

void lcModel::SetSelectedPiecesColorIndex(int ColorIndex)
{
	if (!BeginEdit())
		return;

	bool Modified = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected() && Piece->GetColorIndex() != ColorIndex)
		{
			Piece->SetColorIndex(ColorIndex);
			Modified = true;
		}
	}

	if (Modified)
		EndEdit(tr("Paint"));
	else
		mEdit.reset();
}

lcResult<void> lcModel::SetPieceStep(lcPiece& Piece, lcObjectPropertyId PropertyId, lcStep Step)
{
	const bool Show = PropertyId == lcObjectPropertyId::PieceStepShow;

	if (Step == (Show ? Piece.GetStepShow() : Piece.GetStepHide()))
		return lcResult<void>();

	const auto It = std::find_if(mPieces.begin(), mPieces.end(), [&Piece](const std::unique_ptr<lcPiece>& Entry)
	{
		return Entry.get() == &Piece;
	});

	if (It == mPieces.end() || (!Show && PropertyId != lcObjectPropertyId::PieceStepHide) ||
	    (Show && (!Step || Step >= Piece.GetStepHide())) || (!Show && Step <= Piece.GetStepShow()))
		return lcUnexpected(tr("Invalid piece step."));

	const bool Standalone = !IsBatchEditActive();

	if (Standalone && !BeginEdit())
		return lcUnexpected(tr("The model already has an edit in progress."));

	if (Show)
	{
		AddPieces(mPieces.TakeIf([&Piece, Step](lcPiece* Entry)
		{
			if (Entry != &Piece)
				return false;

			Entry->SetStepShow(Step);
			return true;
		}));
	}
	else
		Piece.SetStepHide(Step);

	if (Standalone)
		EndEdit(Show ? tr("Set Show Step") : tr("Set Hide Step"));

	return lcResult<void>();
}

lcResult<void> lcModel::EditObjectTransform(lcObject& Object, const QString& Description, const std::function<void(lcStep, bool)>& Apply)
{
	const bool Standalone = !IsBatchEditActive();

	if (Standalone && !BeginEdit())
		return lcUnexpected(tr("The model already has an edit in progress."));

	Apply(mCurrentStep, GetAddKeysForEdit());
	Object.UpdatePosition(mCurrentStep);

	if (Standalone)
		EndEdit(Description);

	return lcResult<void>();
}

lcResult<void> lcModel::SetObjectTransform(lcPiece& Piece, const lcVector3* Position, const lcMatrix33* Rotation)
{
	return EditObjectTransform(Piece, tr("Transform Piece"), [&](lcStep Step, bool AddKeys)
	{
		if (Position)
			Piece.SetPosition(*Position, Step, AddKeys);

		if (Rotation)
			Piece.SetRotation(*Rotation, Step, AddKeys);
	});
}

lcResult<void> lcModel::SetObjectTransform(lcLight& Light, const lcVector3* Position, const lcMatrix33* Rotation)
{
	return EditObjectTransform(Light, tr("Transform Light"), [&](lcStep Step, bool AddKeys)
	{
		if (Position)
			Light.SetPosition(*Position, Step, AddKeys);

		if (Rotation)
			Light.SetRotation(*Rotation, Step, AddKeys);
	});
}

lcResult<void> lcModel::SetObjectTransform(lcCamera& Camera, const lcVector3* Position, const lcVector3* Target, const lcVector3* Up)
{
	return EditObjectTransform(Camera, tr("Move Camera"), [&](lcStep Step, bool AddKeys)
	{
		if (Position)
			Camera.SetPosition(*Position, Step, AddKeys);

		if (Target)
			Camera.SetTargetPosition(*Target, Step, AddKeys);

		if (Up)
			Camera.SetUpVector(*Up, Step, AddKeys);
	});
}

void lcModel::SetSelectedPiecesStepShow(lcStep Step)
{
	if (!BeginEdit())
		return;

	const bool Modified = MovePieces([Step](lcPiece* Piece)
	{
		if (!Piece->IsSelected() || Piece->GetStepShow() == Step)
			return false;

		Piece->SetStepShow(Step);

		return true;
	});

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Set Show Step"));
}

void lcModel::SetSelectedPiecesStepHide(lcStep Step)
{
	bool Modified = false;

	if (!BeginEdit())
		return;

	MovePieces([Step, &Modified](lcPiece* Piece)
	{
		if (!Piece->IsSelected() || Piece->GetStepHide() == Step)
			return false;

		const lcStep StepShow = Piece->GetStepShow();

		Piece->SetStepHide(Step);
		Modified = true;

		// Pieces are shown earlier if they would be hidden before that.
		return Piece->GetStepShow() != StepShow;
	});

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Set Hide Step"));
}

void lcModel::SetCameraProjection(lcCamera* Camera, lcCameraProjection CameraProjection)
{
	if (Camera->GetProjection() == CameraProjection)
		return;

	if (!Camera->IsSimple() && !BeginEdit())
		return;

	Camera->SetProjection(CameraProjection);
	Camera->UpdatePosition(mCurrentStep);

	if (Camera->IsSimple())
		UpdateTransformInterface();
	else
		EndEdit(tr("Change Projection"));
}

lcResult<void> lcModel::SetObjectsProperty(const std::vector<lcObject*>& Objects, lcObjectPropertyId PropertyId, const QVariant& Value,
                                          lcModelHistoryEditMerge Merge)
{
	if (PropertyId == lcObjectPropertyId::PieceId && mProject)
	{
		const lcResult<void> Result = mProject->CheckSubmodelLevels(this, { static_cast<const lcPieceData*>(Value.value<void*>()) });

		if (!Result)
			return Result;
	}

	const bool AddKeys = GetAddKeysForEdit();

	// Skip the snapshot for unchanged values unless the edit would insert a key.
	if (Merge == lcModelHistoryEditMerge::None)
	{
		const bool CheckKey = AddKeys && lcObject::SupportsKeyFrames(PropertyId);
		const bool Unchanged = std::all_of(Objects.begin(), Objects.end(), [this, PropertyId, &Value, CheckKey](const lcObject* Object)
		{
			return Object->GetPropertyValue(PropertyId, mCurrentStep) == Value &&
			       (!CheckKey || Object->HasKeyFrame(PropertyId, mCurrentStep));
		});

		if (Unchanged)
			return lcResult<void>();
	}

	const bool PropertyEditActive = mEdit && Merge == lcModelHistoryEditMerge::PropertiesEdit && mEdit->ActiveProperty == PropertyId;
	const bool Standalone = !IsBatchEditActive() && !PropertyEditActive;

	if (Standalone)
	{
		const uint32_t ObjectId = Objects.size() == 1 ? static_cast<uint32_t>(Objects.front()->GetId()) : 0;

		if (!BeginEdit(Merge, PropertyId, ObjectId))
			return lcUnexpected(tr("The model already has an edit in progress."));
	}

	bool Modified = false;
	lcObject* ReplacedFocus = nullptr;

	for (lcObject* Object : Objects)
	{
		if (Object->SetPropertyValue(PropertyId, mCurrentStep, AddKeys, Value))
		{
			if (PropertyId == lcObjectPropertyId::PieceId && Object->IsFocused() && !Object->IsFocused(LC_PIECE_SECTION_POSITION))
				ReplacedFocus = Object;

			Object->UpdatePosition(mCurrentStep);
			Modified = true;
		}
	}

	if (!Modified)
	{
		if (Standalone)
			mEdit.reset();

		return lcResult<void>();
	}

	// Control points and track connections belong to the old part. Record the
	// focus change with the replacement so undo and rollback restore the section.
	if (ReplacedFocus)
		SetFocusedObject(ReplacedFocus, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	if (Standalone)
		EndEdit(lcObject::GetCheckpointString(PropertyId));
	else if (PropertyEditActive && gMainWindow && IsInActiveProject())
	{
		// The property editor needs live feedback before the edit is committed.
		if (gMainWindow->GetActiveModel() == this)
		{
			gMainWindow->UpdateSelectedObjects(false);

			if (PropertyId == lcObjectPropertyId::PieceId || PropertyId == lcObjectPropertyId::PieceColor)
				gMainWindow->UpdateTimeline(false, true);
		}

		if (PropertyId == lcObjectPropertyId::PieceId)
			gMainWindow->ScheduleAssetUpdate();
	}

	return lcResult<void>();
}

void lcModel::BeginPropertyEdit(lcObjectPropertyId PropertyId, uint32_t ObjectId)
{
	if (IsBatchEditActive())
		return;

	if (mEdit && mEdit->ActiveProperty != lcObjectPropertyId::Count)
		EndPropertyEdit(mEdit->ActiveProperty, true);

	if (BeginEdit(lcModelHistoryEditMerge::PropertiesEdit, PropertyId, ObjectId))
		mEdit->ActiveProperty = PropertyId;
}

void lcModel::EndPropertyEdit(lcObjectPropertyId PropertyId, bool Accept)
{
	if (!mEdit || mEdit->ActiveProperty == lcObjectPropertyId::Count || mEdit->ActiveProperty != PropertyId)
		return;

	if (!Accept)
	{
		CancelEdit();
		return;
	}

	switch (PropertyId)
	{
	case lcObjectPropertyId::ObjectPositionX:
	case lcObjectPropertyId::ObjectPositionY:
	case lcObjectPropertyId::ObjectPositionZ:
	case lcObjectPropertyId::CameraPositionX:
	case lcObjectPropertyId::CameraPositionY:
	case lcObjectPropertyId::CameraPositionZ:
	case lcObjectPropertyId::CameraTargetX:
	case lcObjectPropertyId::CameraTargetY:
	case lcObjectPropertyId::CameraTargetZ:
	case lcObjectPropertyId::CameraUpX:
	case lcObjectPropertyId::CameraUpY:
	case lcObjectPropertyId::CameraUpZ:
		EndEdit(tr("Move"));
		break;

	case lcObjectPropertyId::ObjectRotationX:
	case lcObjectPropertyId::ObjectRotationY:
	case lcObjectPropertyId::ObjectRotationZ:
		EndEdit(tr("Rotate"));
		break;

	default:
		EndEdit(lcObject::GetCheckpointString(PropertyId));
		break;
	}
}

bool lcModel::IsPropertyEditUnchanged() const
{
	return IsEditingProperty() && mEdit->History->IsStartState(this);
}

void lcModel::DiscardUnchangedPropertyEdit()
{
	// Ending the edit would clear the list of changes to redo.
	mEdit.reset();
}

bool lcModel::AnyPiecesSelected() const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected())
			return true;

	return false;
}

bool lcModel::AnyObjectsSelected() const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected())
			return true;

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		if (Camera->IsSelected())
			return true;

	for (const std::unique_ptr<lcLight>& Light : mLights)
		if (Light->IsSelected())
			return true;

	return false;
}

lcObject* lcModel::GetFocusObject() const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsFocused())
			return Piece.get();

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		if (Camera->IsFocused())
			return Camera.get();

	for (const std::unique_ptr<lcLight>& Light : mLights)
		if (Light->IsFocused())
			return Light.get();

	return nullptr;
}

lcModel* lcModel::GetFirstSelectedSubmodel() const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected() && Piece->mPieceData->IsModel())
			return Piece->mPieceData->GetModel();

	return nullptr;
}

void lcModel::GetSubModels(std::set<lcModel*>& SubModels) const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->mPieceData->IsModel())
		{
			lcModel* SubModel = Piece->mPieceData->GetModel();

			SubModels.insert(SubModel);
		}
	}
}

bool lcModel::GetMoveRotateTransform(lcVector3& Center, lcMatrix33& RelativeRotation) const
{
	const bool Relative = IsTransformRelative();
	int NumSelected = 0;

	Center = lcVector3(0.0f, 0.0f, 0.0f);
	RelativeRotation = lcMatrix33Identity();

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsSelected())
			continue;

		if (Piece->IsFocused() && Relative)
		{
			Center = Piece->GetRotationCenter();
			RelativeRotation = Piece->GetRelativeRotation();
			return true;
		}

		Center += Piece->mModelWorld.GetTranslation();
		NumSelected++;
	}

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
	{
		if (!Camera->IsSelected())
			continue;

		if (Camera->IsFocused() && Relative)
		{
			Center = Camera->GetSectionPosition(Camera->GetFocusSection());
			RelativeRotation = Camera->GetRelativeRotation();
			return true;
		}

		Center += Camera->GetSectionPosition(LC_CAMERA_SECTION_POSITION);
		Center += Camera->GetSectionPosition(LC_CAMERA_SECTION_TARGET);
		Center += Camera->GetSectionPosition(LC_CAMERA_SECTION_UPVECTOR);
		NumSelected += 3;
	}

	for (const std::unique_ptr<lcLight>& Light : mLights)
	{
		if (!Light->IsSelected())
			continue;

		if (Light->IsFocused())
		{
			Center = Light->GetRotationCenter();

			if (Relative)
				RelativeRotation = Light->GetRelativeRotation();

			return true;
		}

		Center += Light->GetSectionPosition(LC_LIGHT_SECTION_POSITION);
		NumSelected++;
	}

	if (NumSelected)
	{
		Center /= NumSelected;
		return true;
	}

	return false;
}

bool lcModel::CanRotateSelection() const
{
	int Flags;
	std::vector<lcObject*> Selection;
	lcObject* Focus;

	GetSelectionInformation(&Flags, Selection, &Focus);

	if (Flags & LC_SEL_PIECE)
	{
		if ((Flags & (LC_SEL_CAMERA | LC_SEL_LIGHT)) == 0)
			return true;
	}

	if ((Flags & (LC_SEL_PIECE | LC_SEL_CAMERA)) == 0)
	{
		if (Focus && Focus->IsLight())
		{
			lcLight* Light = (lcLight*)Focus;

			return (Light->GetAllowedTransforms() & LC_OBJECT_TRANSFORM_ROTATE_XYZ) != 0;
		}
	}

	return false;
}

bool lcModel::GetPieceFocusOrSelectionCenter(lcVector3& Center) const
{
	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	lcPiece* Selected = nullptr;
	int NumSelected = 0;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsFocused())
		{
			Center = Piece->mModelWorld.GetTranslation();
			return true;
		}

		if (Piece->IsSelected())
		{
			CompareBoundingBox(Piece.get(), Piece->GetWorldMatrix(), Min, Max);
			Selected = Piece.get();
			NumSelected++;
		}
	}

	if (NumSelected == 1)
		Center = Selected->mModelWorld.GetTranslation();
	else if (NumSelected)
		Center = (Min + Max) / 2.0f;
	else
		Center = lcVector3(0.0f, 0.0f, 0.0f);

	return NumSelected != 0;
}

lcVector3 lcModel::GetSelectionOrModelCenter() const
{
	lcVector3 Center;

	if (!GetSelectionCenter(Center))
	{
		lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);

		if (GetVisiblePiecesBoundingBox(Min, Max))
			Center = (Min + Max) / 2.0f;
		else
			Center = lcVector3(0.0f, 0.0f, 0.0f);
	}

	return Center;
}

bool lcModel::GetFocusPosition(lcVector3& Position) const
{
	const lcObject* FocusObject = GetFocusObject();

	if (FocusObject)
	{
		Position = FocusObject->GetSectionPosition(FocusObject->GetFocusSection());
		return true;
	}
	else
	{
		Position = lcVector3(0.0f, 0.0f, 0.0f);
		return false;
	}
}

bool lcModel::GetSelectionCenter(lcVector3& Center) const
{
	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	lcPiece* SelectedPiece = nullptr;
	bool SinglePieceSelected = true;
	bool Selected = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected())
		{
			CompareBoundingBox(Piece.get(), Piece->GetWorldMatrix(), Min, Max);
			Selected = true;

			if (!SelectedPiece)
				SelectedPiece = Piece.get();
			else
				SinglePieceSelected = false;
		}
	}

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
	{
		if (Camera->IsSelected())
		{
			Camera->CompareBoundingBox(Min, Max);
			Selected = true;
			SinglePieceSelected = false;
		}
	}

	for (const std::unique_ptr<lcLight>& Light : mLights)
	{
		if (Light->IsSelected())
		{
			Light->CompareBoundingBox(Min, Max);
			Selected = true;
			SinglePieceSelected = false;
		}
	}

	if (SelectedPiece && SinglePieceSelected)
		Center = SelectedPiece->GetSectionPosition(LC_PIECE_SECTION_POSITION);
	else if (Selected)
		Center = (Min + Max) / 2.0f;
	else
		Center = lcVector3(0.0f, 0.0f, 0.0f);

	return Selected;
}

lcBoundingBox lcModel::GetAllPiecesBoundingBox() const
{
	lcBoundingBox Box{ lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		CompareBoundingBox(Piece.get(), Piece->GetWorldMatrix(), Box.Min, Box.Max);

	if (!lcBoundingBoxIsValid(Box.Min, Box.Max))
		Box.Min = Box.Max = lcVector3(0.0f, 0.0f, 0.0f);

	return Box;
}

bool lcModel::GetVisiblePiecesBoundingBox(lcVector3& Min, lcVector3& Max) const
{
	Min = lcVector3(FLT_MAX, FLT_MAX, FLT_MAX);
	Max = lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsVisibleInEditor(mCurrentStep))
			CompareBoundingBox(Piece.get(), Piece->GetWorldMatrix(), Min, Max);

	if (lcBoundingBoxIsValid(Min, Max))
		return true;

	Min = Max = lcVector3(0.0f, 0.0f, 0.0f);
	return false;
}

std::vector<lcVector3> lcModel::GetPiecesBoundingBoxPoints(lcGeometryBoundsMode Mode) const
{
	return GetPiecesBoundingBoxPoints(mCurrentStep, Mode, true);
}

std::vector<lcVector3> lcModel::GetPiecesBoundingBoxPointsAtStep(lcStep Step, lcGeometryBoundsMode Mode) const
{
	return GetPiecesBoundingBoxPoints(Step, Mode, false);
}

std::vector<lcVector3> lcModel::GetPiecesBoundingBoxPoints(lcStep Step, lcGeometryBoundsMode Mode, bool UseEditorState) const
{
	std::vector<lcVector3> Points;
	const lcMesh* Mesh = mPieceData ? mPieceData->GetDisplayMesh() : nullptr;

	if (Mode == lcGeometryBoundsMode::AvailableOnly && mPieceData && mPieceData->GetAssetState() != lcAssetState::Loaded)
		Mesh = nullptr;

	if (Mesh)
	{
		lcVector3 Box[8];
		lcGetBoxCorners(Mesh->mBoundingBox, Box);

		for (const lcVector3& Point : Box)
			Points.emplace_back(Point);
	}

	const bool Large = IsLarge();

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!(UseEditorState ? Piece->IsVisibleInEditor(Step) : Piece->IsVisible(Step)))
			continue;

		const lcMatrix44 WorldMatrix = UseEditorState ? Piece->GetWorldMatrix() : Piece->GetWorldMatrixAtStep(Step);

		if (const lcModel* const Submodel = Large ? lcPiece::GetSubmodel(Piece->mPieceData.Get()) : nullptr)
			Submodel->AddApproximateBoundingBoxPoints(WorldMatrix, Points);
		else
			Piece->AddBoundingBoxPoints(WorldMatrix, Points, Mode);
	}

	return Points;
}

void lcModel::GetPartsList(int DefaultColorIndex, bool ScanSubModels, bool AddSubModels, lcPartsList& PartsList) const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsVisibleInSubModel())
			continue;

		int ColorIndex = Piece->GetColorIndex();

		if (ColorIndex == gDefaultColor)
			ColorIndex = DefaultColorIndex;

		Piece->mPieceData->GetPartsList(ColorIndex, ScanSubModels, AddSubModels, PartsList);
	}
}

void lcModel::GetPartsListForStep(lcStep Step, int DefaultColorIndex, lcPartsList& PartsList, bool Cumulative) const
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Cumulative ? Piece->GetStepShow() > Step : Piece->GetStepShow() != Step || Piece->IsHidden())
			continue;

		int ColorIndex = Piece->GetColorIndex();

		if (ColorIndex == gDefaultColor)
			ColorIndex = DefaultColorIndex;

		Piece->mPieceData->GetPartsList(ColorIndex, false, true, PartsList);
	}
}

void lcModel::GetModelParts(const lcMatrix44& WorldMatrix, int DefaultColorIndex, std::vector<lcModelPartsEntry>& ModelParts) const
{
	if (mHasDirectGeometry && mPieceData->GetMesh())
		ModelParts.emplace_back(lcModelPartsEntry{ WorldMatrix, mPieceData.Get(), mPieceData->GetMesh(), DefaultColorIndex });

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Piece->GetModelParts(WorldMatrix, DefaultColorIndex, ModelParts);
}

void lcModel::GetSelectionInformation(int* Flags, std::vector<lcObject*>& Selection, lcObject** Focus) const
{
	*Flags = 0;
	*Focus = nullptr;

	if (mPieces.empty())
		*Flags |= LC_SEL_NO_PIECES;
	else
	{
		lcGroup* Group = nullptr;
		bool First = true;

		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		{
			if (Piece->IsSelected())
			{
				Selection.emplace_back(Piece.get());

				if (Piece->IsFocused())
					*Focus = Piece.get();

				if (Piece->mPieceData->IsModel())
					*Flags |= LC_SEL_MODEL_SELECTED;

				if (Piece->IsHidden())
					*Flags |= LC_SEL_HIDDEN | LC_SEL_HIDDEN_SELECTED;
				else
					*Flags |= LC_SEL_VISIBLE_SELECTED;

				*Flags |= LC_SEL_PIECE | LC_SEL_SELECTED;

				if (Piece->AreTrainTrackConnectionsVisible())
					*Flags |= LC_SEL_TRAIN_TRACK_VISIBLE;

				if (Piece->CanAddControlPoint())
					*Flags |= LC_SEL_CAN_ADD_CONTROL_POINT;

				if (Piece->CanRemoveControlPoint())
					*Flags |= LC_SEL_CAN_REMOVE_CONTROL_POINT;

				if (Piece->GetGroup() != nullptr)
				{
					*Flags |= LC_SEL_GROUPED;
					if (Piece->IsFocused())
						*Flags |= LC_SEL_FOCUS_GROUPED;
				}

				if (First)
				{
					Group = Piece->GetGroup();
					First = false;
				}
				else
				{
					if (Group != Piece->GetGroup())
						*Flags |= LC_SEL_CAN_GROUP;
					else
						if (Group == nullptr)
							*Flags |= LC_SEL_CAN_GROUP;
				}
			}
			else
			{
				*Flags |= LC_SEL_UNSELECTED;

				if (Piece->IsHidden())
					*Flags |= LC_SEL_HIDDEN;
			}
		}
	}

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
	{
		if (Camera->IsSelected())
		{
			Selection.emplace_back(Camera.get());
			*Flags |= LC_SEL_SELECTED | LC_SEL_CAMERA;

			if (Camera->IsFocused())
				*Focus = Camera.get();
		}
	}

	for (const std::unique_ptr<lcLight>& Light : mLights)
	{
		if (Light->IsSelected())
		{
			Selection.emplace_back(Light.get());
			*Flags |= LC_SEL_SELECTED | LC_SEL_LIGHT;

			if (Light->IsFocused())
				*Focus = Light.get();
		}
	}
}

bool lcModel::ClearSelectionAction()
{
	return ApplySelectionChange([this]() { DeselectAllObjects(); });
}

bool lcModel::SetSelectionAndFocusAction(const std::vector<lcObject*>& Objects, lcObject* Focus, quint32 Section, lcSelectionMode SelectionMode)
{
	return ApplySelectionChange([&]() { SetSelectionAndFocus(Objects, Focus, Section, SelectionMode); });
}

bool lcModel::FocusOrDeselectObjectAction(lcObject* Object, uint32_t Section, lcSelectionMode SelectionMode)
{
	return ApplySelectionChange([&]()
	{
		if (Object && !Object->IsFocused(Section))
			SetFocusedObject(Object, Section, SelectionMode);
		else
			SetFocusedObject(nullptr, 0, SelectionMode);
	});
}

void lcModel::SelectAllPiecesAction()
{
	ApplySelectionChange([this]()
	{
		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			if (Piece->IsVisible(mCurrentStep))
				Piece->SetSelected(true);
	});
}

void lcModel::InvertPieceSelectionAction()
{
	ApplySelectionChange([this]()
	{
		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			if (Piece->IsVisibleInEditor(mCurrentStep))
				Piece->SetSelected(!Piece->IsSelected());
	});
}

// Find visible pieces connected to Seed, either directly or through other pieces.
std::vector<lcObject*> lcModel::FindConnectedPieces(const lcPiece* Seed, bool AllConnected) const
{
	std::vector<lcPiece*> Pieces;
	std::vector<std::vector<std::pair<const lcConnections*, lcMatrix44>>> PieceShapes;
	std::vector<uint32_t> Queue;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		const bool IsSeed = Piece.get() == Seed;

		if (!IsSeed && !Piece->IsVisible(mCurrentStep))
			continue;

		std::vector<std::pair<const lcConnections*, lcMatrix44>> Shapes;

		AddPieceConnections(Piece.get(), mCurrentStep, lcMatrix44Identity(), Shapes);

		if (Shapes.empty())
		{
			if (IsSeed)
				return std::vector<lcObject*>();

			continue;
		}

		if (IsSeed)
			Queue.push_back(static_cast<uint32_t>(Pieces.size()));

		Pieces.push_back(Piece.get());
		PieceShapes.push_back(std::move(Shapes));
	}

	std::vector<lcConnectionGraph::lcShape> GraphShapes;

	for (size_t PieceIndex = 0; PieceIndex < PieceShapes.size(); PieceIndex++)
		for (const auto& [Connections, Transform] : PieceShapes[PieceIndex])
			GraphShapes.push_back({ Connections, &Transform, static_cast<uint32_t>(PieceIndex) });

	const lcConnectionGraph Graph(std::move(GraphShapes));
	std::vector<bool> Reached(Pieces.size(), false);
	std::vector<lcObject*> Found;

	for (uint32_t PieceIndex : Queue)
		Reached[PieceIndex] = true;

	for (size_t QueueIndex = 0; QueueIndex < Queue.size(); QueueIndex++)
	{
		for (uint32_t PieceIndex : Graph.GetNeighbours(Queue[QueueIndex]))
		{
			if (Reached[PieceIndex])
				continue;

			Reached[PieceIndex] = true;
			Found.push_back(Pieces[PieceIndex]);

			if (AllConnected)
				Queue.push_back(PieceIndex);
		}
	}

	return Found;
}

// The connection shapes of a piece's library parts at their place in the model; a submodel by its
// visible parts. Parts without shapes are left out.
void lcModel::AddPieceConnections(const lcPiece* Piece, lcStep Step, const lcMatrix44& Transform, std::vector<std::pair<const lcConnections*, lcMatrix44>>& Shapes)
{
	AddPartConnections(Piece->mPieceData.Get(), lcMul(Piece->GetWorldMatrixAtStep(Step), Transform), Shapes);
}

void lcModel::AddPartConnections(const lcPieceData* PieceData, const lcMatrix44& World, std::vector<std::pair<const lcConnections*, lcMatrix44>>& Shapes)
{
	// Models only have some of their own if they are decorated parts.
	const lcConnections& Connections = PieceData->GetConnections();

	if (!Connections.empty())
		Shapes.emplace_back(&Connections, World);

	const lcModel* const Model = PieceData->IsProject() ? PieceData->GetProject()->GetMainModel() : PieceData->GetModel();

	if (!Model)
		return;

	// The parent view shows inactive submodel instances at their final step.
	for (const std::unique_ptr<lcPiece>& SubModelPiece : Model->GetPieces())
		if (SubModelPiece->IsVisibleInSubModel())
			AddPieceConnections(SubModelPiece.get(), LC_STEP_MAX, World, Shapes);
}

bool lcModel::AddToSelectionAction(const std::vector<lcObject*>& Objects)
{
	return ApplySelectionChange([this, &Objects]() { SetObjectsSelected(Objects, true); });
}

bool lcModel::RemoveFromSelectionAction(const std::vector<lcObject*>& Objects)
{
	return ApplySelectionChange([this, &Objects]() { SetObjectsSelected(Objects, false); });
}

std::vector<lcObject*> lcModel::GetSelectionModePieces(lcSelectionMode SelectionMode, const lcPiece* SelectedPiece) const
{
	const lcPieceData* PieceData = SelectedPiece->mPieceData.Get();
	const int ColorIndex = SelectedPiece->GetColorIndex();
	std::vector<lcObject*> Pieces;

	switch (SelectionMode)
	{
	case lcSelectionMode::Single:
		break;

	case lcSelectionMode::Piece:
		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			if (Piece->IsVisible(mCurrentStep) && Piece->mPieceData == PieceData && Piece.get() != SelectedPiece)
				Pieces.emplace_back(Piece.get());
		break;

	case lcSelectionMode::Color:
		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			if (Piece->IsVisible(mCurrentStep) && Piece->GetColorIndex() == ColorIndex && Piece.get() != SelectedPiece)
				Pieces.emplace_back(Piece.get());
		break;

	case lcSelectionMode::PieceColor:
		for (const std::unique_ptr<lcPiece>& Piece : mPieces)
			if (Piece->IsVisible(mCurrentStep) && Piece->mPieceData == PieceData && Piece->GetColorIndex() == ColorIndex && Piece.get() != SelectedPiece)
				Pieces.emplace_back(Piece.get());
		break;

	case lcSelectionMode::Adjacent:
	case lcSelectionMode::Connected:
		return FindConnectedPieces(SelectedPiece, SelectionMode == lcSelectionMode::Connected);
	}

	return Pieces;
}

void lcModel::DeselectAllObjects()
{
	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		Piece->SetSelected(false);

	for (const std::unique_ptr<lcCamera>& Camera : mCameras)
		Camera->SetSelected(false);

	for (const std::unique_ptr<lcLight>& Light : mLights)
		Light->SetSelected(false);
}

void lcModel::SetFocusedObject(lcObject* FocusObject, uint32_t FocusSection, lcSelectionMode SelectionMode)
{
	lcObject* PreviousFocus = GetFocusObject();

	if (PreviousFocus)
		PreviousFocus->SetFocused(PreviousFocus->GetFocusSection(), false);

	if (FocusObject)
	{
		lcPiece* Piece = dynamic_cast<lcPiece*>(FocusObject);

		if (Piece)
		{
			if (!Piece->IsSelected())
				SetObjectsSelected({ Piece }, true);

			std::vector<lcObject*> Pieces = GetSelectionModePieces(SelectionMode, Piece);

			SetObjectsSelected(Pieces, true);
		}

		FocusObject->SetFocused(FocusSection, true);
	}
}

void lcModel::SetObjectsSelected(const std::vector<lcObject*>& Objects, bool Selected)
{
	for (lcObject* Object : Objects)
	{
		if (Object->IsSelected() == Selected)
			continue;

		Object->SetSelected(Selected);

		if (Object->IsPiece())
		{
			lcPiece* Piece = dynamic_cast<lcPiece*>(Object);

			SelectGroup(Piece->GetTopGroup(), Selected);
		}
	}
}

void lcModel::SelectGroup(lcGroup* TopGroup, bool Select)
{
	if (!TopGroup)
		return;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected() != Select && Piece->GetTopGroup() == TopGroup)
			Piece->SetSelected(Select);
}

void lcModel::HideSelectedPieces()
{
	if (!BeginEdit())
		return;

	bool Modified = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected() && !Piece->IsHidden())
		{
			Piece->SetHidden(true);

			Modified = true;
		}
	}

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	DeselectAllObjects();

	EndEdit(tr("Hide Pieces"));
}

void lcModel::HideUnselectedPieces()
{
	if (!BeginEdit())
		return;

	bool Modified = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsSelected() && !Piece->IsHidden())
		{
			Piece->SetHidden(true);

			Modified = true;
		}
	}

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Hide Pieces"));
}

void lcModel::UnhideSelectedPieces()
{
	if (!BeginEdit())
		return;

	bool Modified = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected() && Piece->IsHidden())
		{
			Piece->SetHidden(false);

			Modified = true;
		}
	}

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Unhide Pieces"));
}

void lcModel::UnhideAllPieces()
{
	if (!BeginEdit())
		return;

	bool Modified = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsHidden())
		{
			Piece->SetHidden(false);

			Modified = true;
		}
	}

	if (!Modified)
	{
		mEdit.reset();

		return;
	}

	EndEdit(tr("Unhide Pieces"));
}

void lcModel::FindReplacePiece(const lcFindReplaceParams& Params, lcFindReplaceAction Action)
{
	if (mPieces.empty())
		return;

	const bool SearchForward = Action != lcFindReplaceAction::FindPrevious;
	const bool FindAll = Action == lcFindReplaceAction::FindAll || Action == lcFindReplaceAction::ReplaceAll;
	const bool Replace = Action == lcFindReplaceAction::ReplaceNext || Action == lcFindReplaceAction::ReplaceAll;

	const bool ReplacePieceData = Replace && Params.ReplacePieceData;
	const bool ReplaceColor = Replace && lcGetColorCode(Params.ReplaceColorIndex) != LC_COLOR_NOCOLOR;

	// Check if we are supposed to actually replace something
	const bool Replacing = (ReplaceColor || ReplacePieceData);

	if (ReplacePieceData && !CanAddSubmodel(Params.ReplacePieceData.Get()))
		return;

	auto PieceMatches = [&Params](const lcPiece* Piece)
	{
		if (Params.FindPieceData && Params.FindPieceData != Piece->mPieceData)
			return false;

		if (!Params.FindString.isEmpty() && !lcstrcasestr(Piece->mPieceData->m_strDescription, Params.FindString.toLatin1()))
			return false;

		return (lcGetColorCode(Params.FindColorIndex) == LC_COLOR_NOCOLOR) || (Piece->GetColorIndex() == Params.FindColorIndex);
	};

	auto ReplacePiece = [&Params, ReplacePieceData, ReplaceColor](lcPiece* Piece)
	{
		if (ReplaceColor)
			Piece->SetColorIndex(Params.ReplaceColorIndex);

		if (ReplacePieceData)
			Piece->SetPieceData(lcPieceDataRef(Params.ReplacePieceData), QString(), true, true);
	};

	size_t StartIndex = mPieces.size() - 1;
	int ReplacedCount = 0;

	if (!BeginEdit())
		return;

	if (!FindAll)
	{
		// We have to find the currently focused piece, in order to find next/prev match and (optionally) to replace it
		lcPiece* const FocusedPiece = dynamic_cast<lcPiece*>(GetFocusObject());

		if (FocusedPiece)
		{
			for (size_t PieceIndex = 0; PieceIndex < mPieces.size(); PieceIndex++)
			{
				if (FocusedPiece == mPieces[PieceIndex].get())
				{
					StartIndex = PieceIndex;
					break;
				}
			}

			if (Replacing && PieceMatches(FocusedPiece))
			{
				ReplacePiece(FocusedPiece);
				ReplacedCount++;
			}
		}
	}

	size_t CurrentIndex = StartIndex;
	lcPiece* Focus = nullptr;
	std::vector<lcObject*> Selection;

	for (;;)
	{
		if (SearchForward)
		{
			CurrentIndex++;

			if (CurrentIndex >= mPieces.size())
				CurrentIndex = 0;
		}
		else
		{
			if (CurrentIndex == 0)
				CurrentIndex = mPieces.size();

			CurrentIndex--;
		}

		lcPiece* Current = mPieces[CurrentIndex].get();

		if (Current->IsVisible(mCurrentStep) && PieceMatches(Current))
		{
			if (FindAll)
			{
				Selection.emplace_back(Current);
				if (Replacing)
				{
					ReplacePiece(Current);
					ReplacedCount++;
				}
			}
			else
			{
				Focus = Current;
				break;
			}
		}

		if (CurrentIndex == StartIndex)
			break;
	}

	if (FindAll)
		SetSelectionAndFocus(Selection, nullptr, 0, lcSelectionMode::Single);
	else
		SetSelectionAndFocus(std::vector<lcObject*>(), Focus, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	if (ReplacedCount)
		EndEdit(tr("Replace Pieces", nullptr, ReplacedCount));
	else
		EndEdit(tr("Selection"));
}

void lcModel::UndoAction()
{
	ShowHistoryResult(HistoryAction::Undo);
}

void lcModel::RedoAction()
{
	ShowHistoryResult(HistoryAction::Redo);
}

lcResult<void> lcModel::Undo()
{
	return ApplyHistoryAction(HistoryAction::Undo);
}

lcResult<void> lcModel::Redo()
{
	return ApplyHistoryAction(HistoryAction::Redo);
}

bool lcModel::CanUndo() const
{
	return !mUndoHistory.empty();
}

bool lcModel::CanRedo() const
{
	return !mRedoHistory.empty();
}

QString lcModel::GetUndoDescription() const
{
	return !mUndoHistory.empty() ? mUndoHistory.front()->Description : QString();
}

QString lcModel::GetRedoDescription() const
{
	return !mRedoHistory.empty() ? mRedoHistory.front()->Description : QString();
}

lcResult<void> lcModel::ApplyHistoryAction(HistoryAction Action)
{
	const bool Undo = Action == HistoryAction::Undo;
	std::vector<std::unique_ptr<lcModelHistoryEntry>>& Source = Undo ? mUndoHistory : mRedoHistory;
	std::vector<std::unique_ptr<lcModelHistoryEntry>>& Destination = Undo ? mRedoHistory : mUndoHistory;

	if (mEdit)
		return lcUnexpected(tr("The model already has an edit in progress."));

	if (Source.empty())
		return lcResult<void>();

	// A different model may now reference us. Check all references the entry
	// would restore before changing selection, loading any state or moving it.
	if (const lcModelHistoryEdit* Edit = dynamic_cast<const lcModelHistoryEdit*>(Source.front()->History.get()))
	{
		std::unordered_set<const lcModel*> Checked;
		const std::vector<lcPieceHistoryState>& Pieces = Undo ? Edit->GetStartPieces() : Edit->GetEndPieces();
		std::optional<int> MaxSubmodelLevels;

		for (const lcPieceHistoryState& State : Pieces)
		{
			const lcModel* Child = FindHistorySubmodel(State);

			if (!Child || !Checked.insert(Child).second)
				continue;

			if (Child->IncludesModel(this))
				return lcUnexpected(tr("Restoring the reference to '%1' in '%2' would create a circular reference.").arg(Child->GetFileName(), GetFileName()));

			// The submodel can also have more levels now.
			if (!MaxSubmodelLevels)
				MaxSubmodelLevels = mProject->GetMaxSubmodelLevels(this);

			const lcResult<void> LevelsResult = Project::CheckSubmodelLevels(Child->GetPieceData(), *MaxSubmodelLevels);

			if (!LevelsResult)
				return LevelsResult;
		}

		const auto GetSubmodels = [this](const std::vector<lcPieceHistoryState>& States)
		{
			std::vector<const lcPieceData*> Submodels;

			for (const lcPieceHistoryState& State : States)
				if (const lcModel* Child = FindHistorySubmodel(State))
					Submodels.push_back(Child->GetPieceData());

			return Submodels;
		};

		if (!Checked.empty())
		{
			const std::vector<const lcPieceData*> Submodels = GetSubmodels(Pieces);
			const lcResult<void> SubmodelCount = mProject->CheckSubmodelCount(this, Submodels, GetSubmodels(Undo ? Edit->GetEndPieces() : Edit->GetStartPieces()));

			// This model isn't the one that has changed since then.
			if (!SubmodelCount)
			{
				const auto [Largest, Count] = Project::GetLargestSubmodel(Submodels);

				return lcUnexpected(tr("%1 This would restore copies of '%2', which has %3 submodels now. Remove some of them first.").arg(SubmodelCount.error(), Largest->GetFileName(), QString::number(Count)));
			}
		}
	}

	std::unique_ptr<lcModelHistoryEntry> Entry = std::move(Source.front());

	RestoreHistory(*Entry->History, Action);
	Source.erase(Source.begin());
	Destination.insert(Destination.begin(), std::move(Entry));

	UpdateHistoryActions();
	NotifyChange(GetHistoryChange(*Destination.front()->History));

	return lcResult<void>();
}

void lcModel::ShowHistoryResult(HistoryAction Action)
{
	if (mEdit)
		return;

	const lcResult<void> Result = ApplyHistoryAction(Action);

	if (!Result && gMainWindow && IsInActiveProject())
		QMessageBox::warning(gMainWindow, Action == HistoryAction::Undo ? tr("Cannot Undo") : tr("Cannot Redo"), Result.error());
}

bool lcModel::BeginMouseTool(lcTool Tool, lcView* View)
{
	if (mEdit)
		return false;

	switch (Tool)
	{
	case lcTool::Move:
	case lcTool::Rotate:
		if (!BeginEdit())
			return false;

		mPreviewInsertPieceInfo.clear();
		break;

	case lcTool::Pan:
	case lcTool::RotateView:
	case lcTool::Roll:
		if (!View->GetCamera()->IsSimple() && !BeginEdit())
			return false;
		break;

	case lcTool::Zoom:
		if (!View->GetCamera()->IsSimple() && !BeginEdit(lcModelHistoryEditMerge::DragZoom, lcObjectPropertyId::Count, static_cast<uint32_t>(View->GetCamera()->GetId())))
			return false;
		break;

	default:
		break;
	}

	mMouseToolDistance = lcVector3(0.0f, 0.0f, 0.0f);
	mMouseToolMoveStartPosition = lcVector3(0.0f, 0.0f, 0.0f);
	mMouseToolMoveEndPosition = lcVector3(0.0f, 0.0f, 0.0f);
	mMouseToolMovePositionValid = false;
	mMouseToolMoveUsesFocus = false;

	if (Tool == lcTool::Move)
	{
		lcObject* Focus = GetFocusObject();

		if (Focus && Focus->GetFocusSection() != LC_OBJECT_SECTION_INVALID)
		{
			mMouseToolMoveStartPosition = Focus->GetSectionPosition(Focus->GetFocusSection());
			mMouseToolMovePositionValid = true;
			mMouseToolMoveUsesFocus = true;
		}
		else
		{
			lcMatrix33 RelativeRotation;
			mMouseToolMovePositionValid = GetMoveRotateTransform(mMouseToolMoveStartPosition, RelativeRotation);
		}

		mMouseToolMoveEndPosition = mMouseToolMoveStartPosition;
	}

	mMouseToolFirstMove = true;
	return true;
}

void lcModel::EndMouseTool(lcTool Tool, lcView* View, bool Accept)
{
	if (mEdit && (IsBatchEditActive() || mEdit->ActiveProperty != lcObjectPropertyId::Count))
		return;

	if (!Accept)
	{
		if (Tool == lcTool::Move)
			mPreviewInsertPieceInfo.clear();

		CancelEdit();
		return;
	}

	const lcCamera* Camera = View->GetCamera();

	switch (Tool)
	{
	case lcTool::Insert:
	case lcTool::PointLight:
	case lcTool::SpotLight:
	case lcTool::DirectionalLight:
	case lcTool::AreaLight:
	case lcTool::Camera:
	case lcTool::Select:
		break;

	case lcTool::Move:
		for (const lcPreviewInsertPieceInfo& Info : mPreviewInsertPieceInfo)
		{
			std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(Info.PieceData);
			Piece->Initialize(Info.Transform, mCurrentStep);
			Piece->SetColorIndex(Info.ColorIndex);
			AddPiece(std::move(Piece));
		}

		mPreviewInsertPieceInfo.clear();
		EndEdit(tr("Move"));
		break;

	case lcTool::Rotate:
		EndEdit(tr("Rotate"));
		break;

	case lcTool::Eraser:
	case lcTool::Paint:
	case lcTool::ColorPicker:
		break;

	case lcTool::Zoom:
		if (!Camera->IsSimple())
			EndEdit(tr("Zoom"));
		break;

	case lcTool::Pan:
		if (!Camera->IsSimple())
			EndEdit(tr("Pan"));
		break;

	case lcTool::RotateView:
		if (!Camera->IsSimple())
			EndEdit(tr("Orbit"));
		break;

	case lcTool::Roll:
		if (!Camera->IsSimple())
			EndEdit(tr("Roll"));
		break;

	case lcTool::ZoomRegion:
		break;

	case lcTool::Count:
		break;
	}
}

lcPieceDataRef lcModel::AcquireInsertPieceData(lcPieceData* PieceData) const
{
	if (!PieceData || !PieceData->IsProject())
		return lcPieceDataRef(PieceData);

	const QByteArray PieceName(PieceData->mFileName);

	return lcGetPiecesLibrary()->AcquirePieceData(PieceName.constData(), mProject, lcAcquirePieceDataFlag::ProjectFileOnly);
}

bool lcModel::InsertPieceToolClicked()
{
	if (mPreviewInsertPieceInfo.empty())
		return false;

	// A preview may outlive an in-place edit to its file or one of its dependencies.
	for (lcPreviewInsertPieceInfo& InsertPieceInfo : mPreviewInsertPieceInfo)
	{
		lcPieceDataRef PieceData = AcquireInsertPieceData(InsertPieceInfo.PieceData.Get());

		if (!PieceData)
		{
			SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>());
			return false;
		}

		InsertPieceInfo.PieceData = std::move(PieceData);

		if (!CanAddSubmodel(InsertPieceInfo.PieceData.Get()))
		{
			SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>());
			return false;
		}
	}

	if (!BeginEdit())
		return false;

	lcPiece* Piece = nullptr;

	for (const lcPreviewInsertPieceInfo& InsertPieceInfo : mPreviewInsertPieceInfo)
	{
		std::unique_ptr<lcPiece> NewPiece = std::make_unique<lcPiece>(InsertPieceInfo.PieceData);
		Piece = NewPiece.get();

		Piece->Initialize(InsertPieceInfo.Transform, mCurrentStep);
		Piece->SetColorIndex(InsertPieceInfo.ColorIndex);
		Piece->UpdatePosition(mCurrentStep);

		AddPiece(std::move(NewPiece));
	}

	SetPreviewInsertPieceInfo(std::vector<lcPlacementPieceInfo>());

	SetSelectionAndFocus(std::vector<lcObject*>(), Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	EndEdit(tr("Add Piece"));

	UpdateTrainTrackConnections(Piece, false);

	return true;
}

void lcModel::InsertCameraToolClicked(const lcVector3& Position)
{
	if (!BeginEdit())
		return;

	AddCamera(std::make_unique<lcCamera>(false, Position, GetSelectionOrModelCenter()));
	SetSelectionAndFocus(std::vector<lcObject*>(), mCameras.back().get(), LC_CAMERA_SECTION_POSITION, lcSelectionMode::Single);

	EndEdit(tr("Add Camera"));
}

void lcModel::InsertLightToolClicked(const lcVector3& Position, lcLightType LightType)
{
	QString ActionName;

	switch (LightType)
	{
	case lcLightType::Point:
		ActionName = tr("Add Point Light");
		break;

	case lcLightType::Spot:
		ActionName = tr("Add Spotlight");
		break;

	case lcLightType::Directional:
		ActionName = tr("Add Directional Light");
		break;

	case lcLightType::Area:
		ActionName = tr("Add Area Light");
		break;

	case lcLightType::Count:
		return;
	}

	if (!BeginEdit())
		return;

	AddLight(std::make_unique<lcLight>(Position, LightType));
	SetSelectionAndFocus(std::vector<lcObject*>(), mLights.back().get(), LC_LIGHT_SECTION_POSITION, lcSelectionMode::Single);

	EndEdit(ActionName);
}

void lcModel::UpdateMoveTool(const lcVector3& Distance, bool AllowRelative, bool AlternateButtonDrag, bool Snap)
{
	const lcVector3 PieceDistance = Snap ? SnapPosition(Distance) - SnapPosition(mMouseToolDistance) : Distance - mMouseToolDistance;
	ApplyMoveTool(Distance, PieceDistance, AllowRelative, AlternateButtonDrag);
}

void lcModel::ApplyMoveTool(const lcVector3& Distance, const lcVector3& PieceDistance, bool AllowRelative, bool AlternateButtonDrag)
{
	const lcVector3 ObjectDistance = Distance - mMouseToolDistance;

	lcModelTransformFlags Flags = (AllowRelative ? lcModelTransformFlag::Relative : lcModelTransformFlag::None) | (AlternateButtonDrag ? lcModelTransformFlag::RotatePivotPoint : lcModelTransformFlag::None) | (mMouseToolFirstMove ? lcModelTransformFlag::FirstMove : lcModelTransformFlag::None);
	MoveSelectedObjects(PieceDistance, ObjectDistance, Flags, lcModelHistoryEditMerge::None);

	if (mMouseToolMovePositionValid)
	{
		if (mMouseToolMoveUsesFocus)
		{
			lcObject* Focus = GetFocusObject();

			if (Focus && Focus->GetFocusSection() != LC_OBJECT_SECTION_INVALID)
				mMouseToolMoveEndPosition = Focus->GetSectionPosition(Focus->GetFocusSection());
			else
				mMouseToolMovePositionValid = false;
		}
		else
		{
			lcMatrix33 RelativeRotation;
			mMouseToolMovePositionValid = GetMoveRotateTransform(mMouseToolMoveEndPosition, RelativeRotation);
		}
	}

	mMouseToolDistance = Distance;
	mMouseToolFirstMove = false;

	UpdateTransformInterface();
}

void lcModel::UpdateFreeMoveTool(lcPiece* MousePiece, const lcMatrix44& StartTransform, const lcPlacementResult& Placement, bool AlternateButtonDrag)
{
	const lcMatrix44& NewTransform = Placement.PrimaryPiece.Transform;
	const lcPlacementResultMode ResultMode = Placement.ResultMode;
	const lcMatrix33 NewRotation = ResultMode == lcPlacementResultMode::Grid ? lcMatrix33(StartTransform) : lcMatrix33(NewTransform);
	const lcMatrix33 CurrentRotation = lcMatrix33(MousePiece->mModelWorld);
	const bool TrackDrag = MousePiece->mPieceData->GetTrainTrackInfo() != nullptr;
	bool RotationChanged = !lcMatrix33Similar(CurrentRotation, NewRotation);
	if (!TrackDrag)
	{
		// Even a tilt smaller than the matching tolerance needs to be undone on release.
		constexpr float RotationToleranceSquared = 1e-10f;
		for (int Axis = 0; Axis < 3; Axis++)
			RotationChanged |= lcLengthSquared(CurrentRotation[Axis] - NewRotation[Axis]) > RotationToleranceSquared;
	}

	const lcVector3 StartPosition = StartTransform.GetTranslation();
	const lcVector3 RequestedPosition = NewTransform.GetTranslation();
	const bool UseOriginalGrid = ResultMode == lcPlacementResultMode::Grid && !AlternateButtonDrag &&
		!gMainWindow->GetSeparateTransform() && !TrackDrag;
	const lcVector3 NewPosition = UseOriginalGrid ? StartPosition + SnapPosition(RequestedPosition - StartPosition) : RequestedPosition;

	if (!RotationChanged && (ResultMode == lcPlacementResultMode::PlacementTransform || UseOriginalGrid))
	{
		ApplyMoveTool(RequestedPosition - StartPosition, NewPosition - MousePiece->mModelWorld.GetTranslation(), false, AlternateButtonDrag);
		return;
	}

	if (ResultMode == lcPlacementResultMode::Connection || ResultMode == lcPlacementResultMode::TrainTrackConnection || RotationChanged)
	{
		const lcVector3 Distance = NewPosition - MousePiece->mModelWorld.GetTranslation();
		const bool ApplyRotation = RotationChanged || ResultMode == lcPlacementResultMode::TrainTrackConnection;

		lcMatrix33 RotationMatrix = lcMul(lcMatrix33AffineInverse(CurrentRotation), NewRotation);

		const lcVector3& Center = NewPosition;
		lcMatrix33 RelativeRotation = MousePiece->GetRelativeRotation();

		lcMatrix33 WorldToFocusMatrix = lcMatrix33AffineInverse(RelativeRotation);
		// Rotate() expects the rotation in the focus frame.
		RotationMatrix = lcMul(RelativeRotation, RotationMatrix);

		int Flags;
		std::vector<lcObject*> Selection;
		lcObject* Focus;

		GetSelectionInformation(&Flags, Selection, &Focus);

		for (lcObject* Object : Selection)
		{
			if (Object->IsPiece())
			{
				lcPiece* Piece = (lcPiece*)Object;

				Piece->MoveSelected(mCurrentStep, gApplication->GetAddKeys(), Distance);
				Piece->UpdatePosition(mCurrentStep);

				if (ApplyRotation)
				{
					Piece->Rotate(mCurrentStep, gApplication->GetAddKeys(), RotationMatrix, Center, WorldToFocusMatrix);
					Piece->UpdatePosition(mCurrentStep);
				}
			}
			else if (Object->IsCamera())
			{
				lcCamera* Camera = (lcCamera*)Object;

				Camera->MoveSelected(mCurrentStep, gApplication->GetAddKeys(), Distance);
				Camera->UpdatePosition(mCurrentStep);

				if (ApplyRotation)
				{
					Camera->Rotate(mCurrentStep, gApplication->GetAddKeys(), RotationMatrix, Center, WorldToFocusMatrix);
					Camera->UpdatePosition(mCurrentStep);
				}
			}
			else if (Object->IsLight())
			{
				lcLight* Light = (lcLight*)Object;

				Light->MoveSelected(mCurrentStep, gApplication->GetAddKeys(), Distance, mMouseToolFirstMove);
				Light->UpdatePosition(mCurrentStep);

				if (ApplyRotation)
				{
					Light->Rotate(mCurrentStep, gApplication->GetAddKeys(), RotationMatrix, Center, WorldToFocusMatrix);
					Light->UpdatePosition(mCurrentStep);
				}
			}
		}

		// Pieces use their applied positions. Camera and light deltas use the requested drag position.
		mMouseToolDistance = RequestedPosition - StartPosition;
		mMouseToolFirstMove = false;

		UpdateTransformInterface();
	}
	else
	{
		lcVector3 Distance = NewPosition - StartPosition;

		// Track placement has already been snapped; preserve exact endpoint offsets when releasing a snap.
		UpdateMoveTool(Distance, false, AlternateButtonDrag, !TrackDrag);
	}
}

void lcModel::UpdateRotateTool(const lcVector3& Axis, float Angle, bool AlternateButtonDrag, bool Relative)
{
	const lcVector3 Angles(Angle, Angle, Angle);
	const float Delta = SnapRotation(Angles)[0] - SnapRotation(mMouseToolDistance)[0];

	if (Delta != 0.0f)
		RotateSelectedObjects(lcMatrix33FromAxisAngle(Axis, Delta * LC_DTOR), (Relative ? lcModelTransformFlag::Relative : lcModelTransformFlag::None) | (AlternateButtonDrag ? lcModelTransformFlag::RotatePivotPoint : lcModelTransformFlag::None), lcModelHistoryEditMerge::None);

	mMouseToolDistance = Angles;
	mMouseToolFirstMove = false;
}

void lcModel::UpdateRotateTool(const lcMatrix33& RotationMatrix, bool AlternateButtonDrag, bool Relative)
{
	RotateSelectedObjects(RotationMatrix, (Relative ? lcModelTransformFlag::Relative : lcModelTransformFlag::None) | (AlternateButtonDrag ? lcModelTransformFlag::RotatePivotPoint : lcModelTransformFlag::None), lcModelHistoryEditMerge::None);
	mMouseToolFirstMove = false;
}

void lcModel::UpdateScaleTool(const float Scale)
{
	ScaleSelectedPieces(Scale);

	UpdateTransformInterface();
}

void lcModel::EraserToolClicked(lcObject* Object)
{
	if (!Object)
		return;

	if (!BeginEdit())
		return;

	RemoveObjects([Object](const lcObject& Item) { return &Item == Object; });

	EndEdit(tr("Delete"));
}

void lcModel::PaintToolClicked(lcObject* Object)
{
	if (!Object || !Object->IsPiece())
		return;

	lcPiece* Piece = (lcPiece*)Object;

	if (Piece->GetColorIndex() != gMainWindow->mColorIndex)
	{
		if (!BeginEdit())
			return;

		Piece->SetColorIndex(gMainWindow->mColorIndex);

		EndEdit(tr("Paint"));
	}
}

void lcModel::ColorPickerToolClicked(const lcObject* Object)
{
	if (!Object || !Object->IsPiece())
		return;

	const lcPiece* Piece = (lcPiece*)Object;

	gMainWindow->SetColorIndex(Piece->GetColorIndex());
}

void lcModel::UpdateZoomTool(lcCamera* Camera, float Mouse)
{
	Camera->Zoom(Mouse - mMouseToolDistance.x, mCurrentStep, gApplication->GetAddKeys());
	mMouseToolDistance.x = Mouse;

	UpdateAllViews();
}

void lcModel::UpdatePanTool(lcCamera* Camera, const lcVector3& Distance)
{
	Camera->Pan(Distance, mCurrentStep, gApplication->GetAddKeys());

	UpdateAllViews();
}

void lcModel::UpdateOrbitTool(lcCamera* Camera, const lcMatrix44& ModelToCamera, float MouseX, float MouseY)
{
	const lcVector3 Center = GetSelectionOrModelCenter();

	Camera->Orbit(MouseX - mMouseToolDistance.x, MouseY - mMouseToolDistance.y, lcMul31(Center, ModelToCamera), mCurrentStep, gApplication->GetAddKeys());
	mMouseToolDistance.x = MouseX;
	mMouseToolDistance.y = MouseY;

	UpdateAllViews();
}

void lcModel::UpdateRollTool(lcCamera* Camera, float Mouse)
{
	Camera->Roll(Mouse - mMouseToolDistance.x, mCurrentStep, gApplication->GetAddKeys());
	mMouseToolDistance.x = Mouse;

	UpdateAllViews();
}

void lcModel::ZoomRegionToolClicked(lcView* View, float AspectRatio, const lcVector3& Position, const lcVector3& TargetPosition, const lcVector3* Corners)
{
	lcCamera* Camera = View->GetCamera();

	if (!Camera->IsSimple() && !BeginEdit())
		return;

	Camera->ZoomRegion(AspectRatio, Position, TargetPosition, Corners, mCurrentStep, gApplication->GetAddKeys());

	if (Camera->IsSimple())
		UpdateTransformInterface();
	else
		EndEdit(tr("Zoom"));
}

void lcModel::LookAt(lcCamera* Camera, const lcMatrix44& ModelToCamera)
{
	lcVector3 Center;

	if (!GetSelectionCenter(Center))
	{
		lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);

		if (GetVisiblePiecesBoundingBox(Min, Max))
			Center = (Min + Max) / 2.0f;
		else
			Center = lcVector3(0.0f, 0.0f, 0.0f);
	}

	if (!Camera->IsSimple() && !BeginEdit())
		return;

	Camera->Center(lcMul31(Center, ModelToCamera), mCurrentStep, gApplication->GetAddKeys());

	if (Camera->IsSimple())
		UpdateTransformInterface();
	else
		EndEdit(tr("Look At"));
}

void lcModel::MoveCamera(lcCamera* Camera, const lcVector3& Direction)
{
	if (!Camera->IsSimple() && !BeginEdit(lcModelHistoryEditMerge::KeyboardMoveCamera, lcObjectPropertyId::Count, static_cast<uint32_t>(Camera->GetId())))
		return;

	Camera->MoveRelative(Direction, mCurrentStep, gApplication->GetAddKeys());

	if (Camera->IsSimple())
		UpdateTransformInterface();
	else
		EndEdit(tr("Move"));
}

bool lcModel::GetZoomExtentsPoints(const lcMatrix44& WorldMatrix, lcGeometryBoundsMode Mode, std::vector<lcVector3>& Points) const
{
	Points = GetPiecesBoundingBoxPoints(Mode);

	if (Points.empty())
		return false;

	for (lcVector3& Point : Points)
		Point = lcMul31(Point, WorldMatrix);

	return true;
}

void lcModel::ZoomExtents(lcCamera* Camera, float Aspect, const lcMatrix44& WorldMatrix, lcGeometryBoundsMode Mode, bool AdjustFarPlane)
{
	std::vector<lcVector3> Points;

	if (GetZoomExtentsPoints(WorldMatrix, Mode, Points))
		ZoomToPoints(Camera, Aspect, Points, AdjustFarPlane, tr("Zoom Extents"));
}

void lcModel::ZoomSelection(lcCamera* Camera, float Aspect, const lcMatrix44& WorldMatrix)
{
	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	bool Selected = false;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (Piece->IsSelected())
		{
			CompareBoundingBox(Piece.get(), Piece->GetWorldMatrix(), Min, Max);
			Selected = true;
		}
	}

	if (!Selected || !lcBoundingBoxIsValid(Min, Max))
		return;

	// Leave enough room to see what is around the pieces.
	constexpr float MinMargin = 40.0f;
	const lcVector3 Size = Max - Min;
	const float Margin = lcMax(lcMax(lcMax(Size.x, Size.y), Size.z) * 0.5f, MinMargin);
	const lcVector3 Extent(Margin, Margin, Margin);
	lcVector3 Corners[8];
	std::vector<lcVector3> Points;

	lcGetBoxCorners(Min - Extent, Max + Extent, Corners);

	for (const lcVector3& Corner : Corners)
		Points.push_back(lcMul31(Corner, WorldMatrix));

	ZoomToPoints(Camera, Aspect, Points, false, tr("Zoom to Selection"));
}

void lcModel::ZoomToPoints(lcCamera* Camera, float Aspect, const std::vector<lcVector3>& Points, bool AdjustFarPlane, const QString& Description)
{
	if (!Camera->IsSimple() && !BeginEdit())
		return;

	Camera->ZoomExtents(Aspect, Points, mCurrentStep, gApplication->GetAddKeys(), AdjustFarPlane);

	if (Camera->IsSimple())
		UpdateTransformInterface();
	else
		EndEdit(Description);
}

void lcModel::Zoom(lcCamera* Camera, float Amount, lcModelHistoryEditMerge ModelHistoryEditMerge)
{
	if (!Camera->IsSimple() && !BeginEdit(ModelHistoryEditMerge, lcObjectPropertyId::Count, static_cast<uint32_t>(Camera->GetId())))
		return;

	Camera->Zoom(Amount, mCurrentStep, gApplication->GetAddKeys());

	if (Camera->IsSimple())
		UpdateTransformInterface();
	else
		EndEdit(tr("Zoom"));
}

void lcModel::ShowPropertiesDialog()
{
	lcPropertiesDialogOptions Options;

	Options.Properties = mProperties;
	Options.BoundingBox = GetAllPiecesBoundingBox();

	GetPartsList(gDefaultColor, true, false, Options.PartsList);

	lcPropertiesDialog Dialog(gMainWindow, &Options);
	if (Dialog.exec() != QDialog::Accepted)
		return;

	if (mEdit || mProperties == Options.Properties)
		return;

	SetModelProperties(Options.Properties);
}

void lcModel::ShowMirrorDialog()
{
	lcMirrorDialogBounds Bounds;
	std::vector<lcPiece*> Pieces;

	WaitForAssets();

	Bounds.Min = lcVector3(FLT_MAX, FLT_MAX, FLT_MAX);
	Bounds.Max = lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		if (!Piece->IsSelected())
			continue;

		if (Piece->IsFocused())
			Bounds.Focus = Piece->mModelWorld.GetTranslation();

		Piece->CompareBoundingBox(Piece->GetWorldMatrix(), Bounds.Min, Bounds.Max);
		Pieces.push_back(Piece.get());
	}

	if (Pieces.empty())
	{
		QMessageBox::information(gMainWindow, tr("Mirror"), tr("No pieces selected."));
		return;
	}

	Bounds.Center = GetMirrorCenter(Pieces);

	lcMirrorDialog Dialog(gMainWindow, Bounds);

	if (Dialog.exec() != QDialog::Accepted)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const lcMirrorResult Result = MirrorSelectedPieces(Dialog.mNormal, Dialog.mPoint, Dialog.mCopy);
	QGuiApplication::restoreOverrideCursor();

	ShowMirrorResult(Result);
}

lcResult<void> lcModel::DecoratePieces(const std::vector<lcPiece*>& Pieces, const lcDecoratedPart& Part)
{
	const lcResult<lcModel*> Model = mProject->AddDecoratedPart(Part, false);

	if (!Model)
		return lcUnexpected(Model.error());

	lcPieceEdit Edit;

	Edit.Type = lcPieceEditType::SetPieceData;
	Edit.Pieces = Pieces;
	Edit.PieceData = lcPieceDataRef(Model.value()->GetPieceData());
	Edit.PieceId = Model.value()->GetFileName();

	EditPieces({ Edit }, tr("Decorate Part"), nullptr);
	gMainWindow->DeferAssetUpdate();

	return lcResult<void>();
}

void lcModel::ShowDecorateDialog()
{
	std::vector<std::pair<const lcPieceData*, int>> Parts;
	const auto GetPart = [](const lcPiece* Piece) { return Piece->mPieceData->IsLibraryPiece() ? Piece->mPieceData.Get() : Piece->mPieceData->GetBasePart(); };

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
	{
		const lcPieceData* const PieceData = Piece->IsSelected() ? GetPart(Piece.get()) : nullptr;

		if (PieceData && std::none_of(Parts.begin(), Parts.end(), [PieceData](const std::pair<const lcPieceData*, int>& Part) { return Part.first == PieceData; }))
			Parts.emplace_back(PieceData, Piece->GetColorIndex());
	}

	if (Parts.empty())
	{
		QMessageBox::information(gMainWindow, tr("Decorate Part"), tr("Select a piece that is a part of the parts library first."));
		return;
	}

	lcDecorateDialog Dialog(gMainWindow, std::move(Parts));

	if (Dialog.exec() != QDialog::Accepted)
		return;

	std::vector<lcPiece*> Pieces;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Piece->IsSelected() && GetPart(Piece.get()) == Dialog.GetPieceData())
			Pieces.push_back(Piece.get());

	if (const lcResult<void> Result = DecoratePieces(Pieces, Dialog.GetPart()); !Result)
		QMessageBox::warning(gMainWindow, tr("Decorate Part"), Result.error());
}

void lcModel::ShowSuggestStepsDialog()
{
	lcStepSuggestionDialog Dialog(gMainWindow, this);

	if (Dialog.HasSteps() && Dialog.exec() == QDialog::Accepted)
		SetSuggestedStepsAction(Dialog.GetSteps());
}

void lcModel::ShowPartSetsDialog()
{
	const lcObject* const Focus = GetFocusObject();
	const lcPiece* Piece = Focus && Focus->IsPiece() ? static_cast<const lcPiece*>(Focus) : nullptr;

	for (size_t PieceIndex = 0; !Piece && PieceIndex < mPieces.size(); PieceIndex++)
		if (mPieces[PieceIndex]->IsSelected())
			Piece = mPieces[PieceIndex].get();

	if (!Piece)
	{
		QMessageBox::information(gMainWindow, tr("Find Sets"), tr("No pieces selected."));
		return;
	}

	lcPartSetsDialog::Open(gMainWindow, Piece->mPieceData.Get());
}

void lcModel::ShowMirrorResult(const lcMirrorResult& Result)
{
	constexpr int MaxLines = 100;

	const std::vector<std::pair<lcMirrorNoteType, QString>> Types =
	{
		{ lcMirrorNoteType::NotMirrored, tr("No part looks like the mirror image:") },
		{ lcMirrorNoteType::PrintDiffers, tr("The print is not mirrored:") },
		{ lcMirrorNoteType::Nearly, tr("Small details are not mirrored:") },
		{ lcMirrorNoteType::SkippedFlexible, tr("Flexible parts were not changed:") },
		{ lcMirrorNoteType::SkippedAnimated, tr("Pieces with key frames were not changed:") }
	};

	std::unordered_set<uint32_t> Ids;
	QStringList Lines;

	for (const auto& [Type, Title] : Types)
	{
		std::map<QString, int> Parts;

		for (const lcMirrorNote& Note : Result.Notes)
		{
			if (Note.Type != Type)
				continue;

			const lcPieceData* const PieceData = lcGetPiecesLibrary()->FindPieceData(Note.Part.toLatin1().constData(), mProject);
			const QString Part = PieceData && !PieceData->IsModel() ? tr("%1 (%2)").arg(QString::fromLatin1(PieceData->m_strDescription), Note.Part) : Note.Part;

			Parts[Note.Model.isEmpty() ? Part : tr("%1 in %2").arg(Part, Note.Model)]++;

			if (Note.Model.isEmpty())
				Ids.insert(static_cast<uint32_t>(Note.Piece));
		}

		if (Parts.empty())
			continue;

		Lines.append(Title);

		for (const auto& [Part, PartCount] : Parts)
			Lines.append(QLatin1String("    ") + (PartCount == 1 ? Part : tr("%1 x %2").arg(QString::number(PartCount), Part)));
	}

	if (Lines.isEmpty())
		return;

	if (Lines.size() > MaxLines)
		Lines = Lines.mid(0, MaxLines) + QStringList(QLatin1String("..."));

	QMessageBox MessageBox(gMainWindow);

	MessageBox.setWindowTitle(tr("Mirror"));
	MessageBox.setIcon(QMessageBox::Information);
	MessageBox.setText(tr("Some pieces could not be mirrored exactly."));
	MessageBox.setStandardButtons(QMessageBox::Ok);

	// A long list would be larger than the screen.
	if (Lines.size() <= 15)
		MessageBox.setInformativeText(Lines.join(QLatin1Char('\n')));
	else
		MessageBox.setDetailedText(Lines.join(QLatin1Char('\n')));

	const QAbstractButton* const SelectButton = Ids.empty() ? nullptr : MessageBox.addButton(tr("&Select Them"), QMessageBox::ActionRole);

	MessageBox.exec();

	if (!SelectButton || MessageBox.clickedButton() != SelectButton)
		return;

	std::vector<lcObject*> Objects;

	for (const std::unique_ptr<lcPiece>& Piece : mPieces)
		if (Ids.find(static_cast<uint32_t>(Piece->GetId())) != Ids.end())
			Objects.push_back(Piece.get());

	SetSelectionAndFocusAction(Objects, nullptr, 0, lcSelectionMode::Single);
}

void lcModel::ShowArrayDialog()
{
	lcVector3 Center;

	if (!GetPieceFocusOrSelectionCenter(Center))
	{
		QMessageBox::information(gMainWindow, tr("Piece Array"), tr("No pieces selected."));
		return;
	}

	lcArrayDialog Dialog(gMainWindow);

	if (Dialog.exec() != QDialog::Accepted)
		return;

	if (Dialog.mCounts[0] * Dialog.mCounts[1] * Dialog.mCounts[2] < 2)
	{
		QMessageBox::information(gMainWindow, tr("Piece Array"), tr("Array only has 1 element or less. No pieces added."));
		return;
	}

	if (!CanCopySelectedPieces(Dialog.mCounts[0] * Dialog.mCounts[1] * Dialog.mCounts[2] - 1))
		return;

	if (!BeginEdit())
		return;

	std::vector<std::unique_ptr<lcPiece>> NewPieces;

	for (int Step1 = 0; Step1 < Dialog.mCounts[0]; Step1++)
	{
		for (int Step2 = 0; Step2 < Dialog.mCounts[1]; Step2++)
		{
			for (int Step3 = (Step1 == 0 && Step2 == 0) ? 1 : 0; Step3 < Dialog.mCounts[2]; Step3++)
			{
				lcMatrix44 ModelWorld;
				lcVector3 Position;

				lcVector3 RotationAngles = Dialog.mRotations[0] * Step1 + Dialog.mRotations[1] * Step2 + Dialog.mRotations[2] * Step3;
				const lcVector3 Offset = Dialog.mOffsets[0] * Step1 + Dialog.mOffsets[1] * Step2 + Dialog.mOffsets[2] * Step3;

				for (const std::unique_ptr<lcPiece>& Piece : mPieces)
				{
					if (!Piece->IsSelected())
						continue;

					ModelWorld = Piece->mModelWorld;

					ModelWorld.r[3] -= lcVector4(Center, 0.0f);
					ModelWorld = lcMul(ModelWorld, lcMatrix44RotationX(RotationAngles[0] * LC_DTOR));
					ModelWorld = lcMul(ModelWorld, lcMatrix44RotationY(RotationAngles[1] * LC_DTOR));
					ModelWorld = lcMul(ModelWorld, lcMatrix44RotationZ(RotationAngles[2] * LC_DTOR));
					ModelWorld.r[3] += lcVector4(Center, 0.0f);

					Position = lcVector3(ModelWorld.r[3].x, ModelWorld.r[3].y, ModelWorld.r[3].z);
					ModelWorld.SetTranslation(Position + Offset);

					std::unique_ptr<lcPiece> NewPiece = std::make_unique<lcPiece>(nullptr);
					NewPiece->SetPieceData(Piece->mPieceData, Piece->GetID(), true, true);
					NewPiece->Initialize(ModelWorld, mCurrentStep);
					NewPiece->SetColorIndex(Piece->GetColorIndex());

					NewPieces.emplace_back(std::move(NewPiece));
				}
			}
		}
	}

	for (std::unique_ptr<lcPiece>& Piece : NewPieces)
	{
		Piece->UpdatePosition(mCurrentStep);
		Piece->SetSelected(true);
		AddPiece(std::move(Piece));
	}

	EndEdit(tr("Piece Array"));
}

void lcModel::ShowMinifigDialog()
{
	lcMinifigDialog Dialog(gMainWindow);

	if (Dialog.exec() != QDialog::Accepted)
		return;

	gMainWindow->GetActiveView()->MakeCurrent();

	if (!BeginEdit())
		return;

	lcGroup* Group = AddGroup(tr("Minifig #"), nullptr);
	std::vector<lcObject*> Pieces;
	lcMinifig& Minifig = Dialog.mMinifigWizard->mMinifig;

	Pieces.reserve(LC_MFW_NUMITEMS);

	for (int PartIndex = 0; PartIndex < LC_MFW_NUMITEMS; PartIndex++)
	{
		if (!Minifig.PieceData[PartIndex])
			continue;

		std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(Minifig.PieceData[PartIndex]);

		Piece->Initialize(Minifig.Matrices[PartIndex], mCurrentStep);
		Piece->SetColorIndex(Minifig.ColorIndices[PartIndex]);
		Piece->SetGroup(Group);
		Piece->UpdatePosition(mCurrentStep);

		Pieces.emplace_back(Piece.get());
		AddPiece(std::move(Piece));
	}

	SetSelectionAndFocus(Pieces, nullptr, 0, lcSelectionMode::Single);

	EndEdit(tr("Add Minifig"));
}

void lcModel::SetMinifig(const lcMinifig& Minifig)
{
	DeleteModel();

	for (int PartIdx = 0; PartIdx < LC_MFW_NUMITEMS; PartIdx++)
	{
		if (!Minifig.PieceData[PartIdx])
			continue;

		std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(Minifig.PieceData[PartIdx]);

		Piece->Initialize(Minifig.Matrices[PartIdx], 1);
		Piece->SetColorIndex(Minifig.ColorIndices[PartIdx]);
		Piece->UpdatePosition(1);
		AddPiece(std::move(Piece));
	}
}

void lcModel::SetPreviewPieceData(lcPieceData* PieceData, int ColorIndex)
{
	lcPieceDataRef Definition(PieceData);
	DeleteModel();

	std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(nullptr);
	Piece->SetPieceData(std::move(Definition), QString(), false, true);

	Piece->Initialize(lcMatrix44Identity(), 1);
	Piece->SetColorIndex(ColorIndex);
	Piece->UpdatePosition(1);
	AddPiece(std::move(Piece));

	SetCurrentStep(LC_STEP_MAX, false);
}

void lcModel::UpdateInterface()
{
	if (!gMainWindow)
		return;

	gMainWindow->UpdateTimeline(true, false);
	gMainWindow->UpdateUndoRedo(!mUndoHistory.empty() ? mUndoHistory[0]->Description : nullptr, !mRedoHistory.empty() ? mRedoHistory[0]->Description : nullptr);
	gMainWindow->UpdatePaste(!gApplication->mClipboard.Data.isEmpty());
	gMainWindow->UpdateCategories();
	gMainWindow->UpdateTitle();
	gMainWindow->SetTool(gMainWindow->GetTool());

	gMainWindow->UpdateSelectedObjects(true);
	gMainWindow->SetTransformType(gMainWindow->GetTransformType());
	gMainWindow->UpdateLockSnap();
	gMainWindow->UpdateSnap();
	gMainWindow->UpdateModels();
	gMainWindow->UpdateShadingMode();
	gMainWindow->UpdateCurrentStep();
	gMainWindow->UpdateSelectionMode();
}
