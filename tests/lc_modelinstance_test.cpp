#include "lc_global.h"
#include "lc_application.h"
#include "lc_export.h"
#include "lc_assetloader.h"
#include "lc_blenderpreferences.h"
#include "lc_commandline.h"
#include "lc_colors.h"
#include "lc_placement.h"
#include "lc_connectionloader.h"
#include "lc_context.h"
#include "lc_findreplacewidget.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_partselectionwidget.h"
#include "lc_partselectionpopup.h"
#include "lc_profile.h"
#include "lc_qutils.h"
#include "lc_model.h"
#include "lc_modelhistory.h"
#include "lc_meshloader.h"
#include "lc_file.h"
#include "lc_piecedata.h"
#include "lc_previewwidget.h"
#include "lc_rendertarget.h"
#include "lc_scene.h"
#include "lc_selectdialog.h"
#include "lc_shortcuts.h"
#include "lc_thumbnailmanager.h"
#include "lc_texture.h"
#include "lc_traintrack.h"
#include "lc_view.h"
#include "lc_viewwidget.h"
#include "lc_zipfile.h"
#include "camera.h"
#include "light.h"
#include "piece.h"
#include "project.h"
#include <QtTest/QtTest>

class lcScopedTestProject
{
public:
	explicit lcScopedTestProject(std::shared_ptr<Project> Project)
		: mPrevious(gApplication->GetProject())
	{
		gApplication->SetProject(std::move(Project));
	}

	~lcScopedTestProject()
	{
		gApplication->SetProject(std::move(mPrevious));
	}

	lcScopedTestProject(const lcScopedTestProject&) = delete;
	lcScopedTestProject& operator=(const lcScopedTestProject&) = delete;

private:
	std::shared_ptr<Project> mPrevious;
};

class lcModelInstanceTestScene : public lcScene
{
public:
	size_t GetTranslucentMeshCount() const
	{
		return mTranslucentMeshes.size();
	}

	const std::vector<lcRenderMesh>& GetMeshes() const
	{
		return mRenderMeshes;
	}

	const std::vector<const lcObject*>& GetInterfaceObjects() const
	{
		return mInterfaceObjects;
	}
};

class lcModelInstanceTestContext : public lcContext
{
public:
	const lcMatrix44& GetWorldMatrix() const
	{
		return mWorldMatrix;
	}
};

class lcModelInstanceTestTrackInfo : public lcTrainTrackInfo
{
public:
	using lcTrainTrackInfo::mSleepers;
};

struct lcModelInstanceTestSleepers
{
	std::map<size_t, lcPieceData*> Previous = lcModelInstanceTestTrackInfo::mSleepers;
	~lcModelInstanceTestSleepers() { lcModelInstanceTestTrackInfo::mSleepers = std::move(Previous); }
};

static std::optional<lcPreviewInsertPieceInfo> UpdateInsertPreview(lcMainWindow* Window, lcView* View, lcModel* Model, const lcPieceDataRef& PieceData)
{
	Window->SetInsertPieceData(PieceData.Get());
	View->UpdatePiecePreview();
	const std::vector<lcPreviewInsertPieceInfo>& Preview = Model->GetPreviewInsertPieceInfo();
	return Preview.empty() ? std::nullopt : std::optional<lcPreviewInsertPieceInfo>(Preview.back());
}

static std::optional<lcPreviewInsertPieceInfo> UpdateInsertPreview(lcMainWindow& Window, lcView* View, lcModel* Model, const lcPieceDataRef& PieceData)
{
	return UpdateInsertPreview(&Window, View, Model, PieceData);
}

static bool HasConnectionPlacement(const std::optional<lcPreviewInsertPieceInfo>& Placement)
{
	return Placement && !lcMatrix33Similar(lcMatrix33(Placement->Transform), lcMatrix33Identity());
}

class lcModelInstanceTests : public QObject
{
	Q_OBJECT

private slots:
	void cleanup()
	{
		// A watched project left active can trigger a reload dialog in the next test.
		QVERIFY(!gApplication->GetProject());
		QVERIFY(!gMainWindow);

		// Release deferred asset references before the next fixture replaces the library.
		QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);
	}

	void ProjectOperations_data();
	void ProjectOperations();
	void ProjectPrompts();
	void ProjectWatcherSwitch();
	void ProjectSynthNotifications();
	void TransformSampling();
	void CameraParameterSampling();
	void ConnectionCompatibility();
	void PlacementResultsPreservePrimaryAndPreviewOrder();
	void ConnectionPlacementRefreshesPublishedConnections();
	void FileIntegerWriteCounts();
	void FileStringRejectsTruncatedPayload();
	void AxleConnectionPlacementThroughBore();
	void TechnicPinConnectionPlacementThroughBore();
	void PatternConnectionsPublishWithMesh();
	void ConnectionsPublishWithMesh();
	void ConnectionsWithCachedMesh();
	void ConnectionsRejectInvalidCache();
	void BlindBoreRequiresVisibleOpening();
	void ConnectionsWithArchiveCacheInvalidation();
	void ConnectionsNestedIncludes();
	void ConnectionsLargeGrid();
	void ConnectionsDeepReferences();
	void StudDragAcceptance_data();
	void StudDragAcceptance();
	void TerminalStudPlacement();
	void ConnectedSelectionModes();
	void SubmodelConnectionPlacement();
	void ConnectedSelectionExternalProject();
	void StudDragOccupiedContact();
	void StudDragIncludesSelectedPieceOutsideStep();
	void ConnectionInsertionTracksEditorVisibility();
	void ConnectionInsertionRefreshesAfterMergedMoves();
	void StudDragShallowViewRetention();
	void StudDragTurnsForMoreContacts();
	void StudTurnAcrossPieces();
	void StudDragTurnRetainsInAngledView();
	void StudDragBaseplateBenchmark();
	void StudDragBaseplateViewBenchmark();
	void AssetLoaderIndependentBuilds();
	void AssetLoaderCancelPreparedBuild();
	void LibraryReloadOwnership();
	void AssetBuildException();
	void StudStyleReplacesPendingNotification();
	void PreviewAssetChanges();
	void AssetUpdateThrottle();
	void ArchiveSubpartPrecedence();
	void LgeoLongColorTokens();
	void RenderCameraExport();
	void CurrentStepExport();
	void ZipExtractionIntegrity_data();
	void ZipExtractionIntegrity();
#if !LC_DISABLE_BLENDER
	void BlenderRenderControls();
	void AddonExtraction_data();
	void AddonExtraction();
#endif
	void TexmapFallbackBranches();
	void TexmapFallbackLoading();
	void TexmapFallbackIncludes();
	void MeshCacheValidation_data();
	void MeshCacheValidation();
	void MeshCacheBackgroundWrite();
	void MeshSectionCountOverflow();
	void HeaderBeforeEmbeddedData();
	void EmbeddedDataAfterLastPieceDeletion();
	void AssetSourcePathsStayInMemory();
	void ModelTerminatorsAndClipboardIdentity();
	void PasteUndoRestoresCleanProject();
	void MergeIdenticalEmbeddedData();
	void MergeAfterFinalNoFile();
	void AxisAlignedRotations_data();
	void AxisAlignedRotations();
	void AxisAlignedRotationTolerance();
	void TrainTrackConnections_data();
	void TrainTrackConnections();
	void TrainTrackFocusBeforeDraw();
	void TrainTrackConnectionVisibility();
	void TrainTrackInsertionSection_data();
	void TrainTrackInsertionSection();
	void TrainTrackDragSnap_data();
	void TrainTrackDragSnap();
	void TrainTrackScreenSnap_data();
	void TrainTrackScreenSnap();
	void TrainTrackSnapDepth_data();
	void TrainTrackSnapDepth();
	void TrainTrackDragPlacementSubmodelRotation();
	void FreeMovePlacementModes();
	void TrainTrackDragMovement();
	void TrainTrackDragView_data();
	void TrainTrackDragView();
	void TrainTrackSideViewDrag_data();
	void TrainTrackSideViewDrag();
	void TrainTrackDragSleepers_data();
	void TrainTrackDragSleepers();
	void KeyboardRotationAxes_data();
	void KeyboardRotationAxes();
	void RotateToolMouseShortcuts_data();
	void RotateToolMouseShortcuts();
	void RepeatedInstances();
	void InterfaceTransforms();
	void CommandLineBackground_data();
	void CommandLineBackground();
	void GradientBackground();
	void RenderTargetPreservesViewAndGLState();
	void RenderTargetValidatesTiles();
	void SaveDialogSuffix();
	void CommandLineOptions();
	void CommandLineParsing_data();
	void CommandLineParsing();
	void CommandLineColors_data();
	void CommandLineColors();
	void CommandLineColorValidation_data();
	void CommandLineColorValidation();
	void EditGroupThumbnailRollback();
	void PartsInUseRefresh();
	void ThumbnailShading();
	void TranslucentThumbnails_data();
	void TranslucentThumbnails();
	void TextureDecalAlpha();
	void TextureMipmaps();
	void ImplicitModelLibraryCollision();
	void RejectDroppedPlacements();
	void ProjectLoadErrors();
	void ProjectLegacyFormats_data();
	void ProjectLegacyFormats();
	void WavefrontSaveFailures();
	void CompletedGeometrySamplesSharedModels();
	void EmptyCompletedGeometryBounds();
	void InlineSelectedModelsSamplesCompletedChild();
	void PropertyEditHistory();
	void SubmodelHistoryCycles();
	void AddKeysAnimatedProperties();
	void ObjectTransformEdits();
	void SelectionHistory();
	void EditActionUpdates();
	void AddKeysApplicationSync();
	void DocumentSaveUsesFinalKeyedPose();
	void StepImagesAndZoomRestoreModelSteps();
	void StepSceneSampling();
	void DegenerateCameraMatrices();
	void FadedFixedColorMesh();
	void OutputZoomSampling();
	void MoveSelectionToModelPreservesPlacement_data();
	void MoveSelectionToModelPreservesPlacement();
	void CompletedExportEvaluatesExternalModels();
	void ImportInventoryKeepsMissingParts();
	void SaveRejectsReferenceCollisions();
	void ReorderSubmodels();
	void SaveAfterSubmodelDeletionAndMerge();
	void CircularPasteLeavesProjectUnchanged();
	void ProjectFilesCategory();
	void ProjectFilesRecoveryAndCycles();
	void ProjectFilePopupOwnership();
	void ProjectFileInsertionValidation();
	void FindReplaceViewIsolation();
	void TexturedDirectGeometry3DS();

private:
	static QByteArray CreateAddonArchive(const QByteArray& Name, const QByteArray& Data, quint32 Mode, quint32 DeclaredSize, bool BadCrc, bool Deflated);
	static QByteArray CreateArchive(const std::map<QByteArray, QByteArray>& Files);
	static void SetLogicalViewSize(lcView* View, int Width, int Height);
	void SeparateRotations(lcMainWindow* Window, lcModel* Model);
	void CameraContexts(lcMainWindow* Window, lcView* View, lcModel* Main, lcModel* A, lcModel* B);
};

QByteArray lcModelInstanceTests::CreateAddonArchive(const QByteArray& Name, const QByteArray& Data, quint32 Mode, quint32 DeclaredSize, bool BadCrc, bool Deflated)
{
	quint32 Crc = 0xffffffff;
	for (unsigned char Byte : Data)
	{
		Crc ^= Byte;
		for (int Bit = 0; Bit < 8; Bit++)
			Crc = (Crc >> 1) ^ (0xedb88320u & (0u - (Crc & 1u)));
	}
	Crc ^= 0xffffffff;
	if (BadCrc)
		Crc ^= 1;

	QByteArray Compressed = Data;
	if (Deflated)
	{
		const QByteArray Zlib = qCompress(Data);
		Compressed = Zlib.mid(6, Zlib.size() - 10);
	}
	const quint16 Method = Deflated ? 8 : 0;
	QByteArray Zip;
	QDataStream Stream(&Zip, QIODevice::WriteOnly);
	Stream.setByteOrder(QDataStream::LittleEndian);
	Stream << quint32(0x04034b50) << quint16(20) << quint16(0) << Method << quint32(0)
		<< Crc << quint32(Compressed.size()) << DeclaredSize << quint16(Name.size()) << quint16(0);
	Stream.writeRawData(Name.constData(), Name.size());
	Stream.writeRawData(Compressed.constData(), Compressed.size());
	const quint32 CentralOffset = static_cast<quint32>(Zip.size());
	Stream << quint32(0x02014b50) << quint16(0x0314) << quint16(20) << quint16(0) << Method << quint32(0)
		<< Crc << quint32(Compressed.size()) << DeclaredSize << quint16(Name.size()) << quint16(0)
		<< quint16(0) << quint16(0) << quint16(0) << quint32(Mode << 16) << quint32(0);
	Stream.writeRawData(Name.constData(), Name.size());
	const quint32 CentralSize = static_cast<quint32>(Zip.size()) - CentralOffset;
	Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(1) << quint16(1)
		<< CentralSize << CentralOffset << quint16(0);
	return Zip;
}

QByteArray lcModelInstanceTests::CreateArchive(const std::map<QByteArray, QByteArray>& Files)
{
	struct Entry
	{
		QByteArray Name;
		QByteArray Data;
		quint32 Crc;
		quint32 Offset;
	};

	QByteArray Zip;
	QDataStream Stream(&Zip, QIODevice::WriteOnly);
	Stream.setByteOrder(QDataStream::LittleEndian);
	std::vector<Entry> Entries;

	for (const auto& [Name, Data] : Files)
	{
		quint32 Crc = 0xffffffff;
		for (unsigned char Byte : Data)
		{
			Crc ^= Byte;
			for (int Bit = 0; Bit < 8; Bit++)
				Crc = (Crc >> 1) ^ (0xedb88320u & (0u - (Crc & 1u)));
		}
		Crc ^= 0xffffffff;

		const quint32 Offset = static_cast<quint32>(Zip.size());
		Stream << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
			<< Crc << quint32(Data.size()) << quint32(Data.size()) << quint16(Name.size()) << quint16(0);
		Stream.writeRawData(Name.constData(), Name.size());
		Stream.writeRawData(Data.constData(), Data.size());
		Entries.push_back({ Name, Data, Crc, Offset });
	}

	const quint32 CentralOffset = static_cast<quint32>(Zip.size());
	for (const Entry& Item : Entries)
	{
		Stream << quint32(0x02014b50) << quint16(0x0314) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
			<< Item.Crc << quint32(Item.Data.size()) << quint32(Item.Data.size()) << quint16(Item.Name.size())
			<< quint16(0) << quint16(0) << quint16(0) << quint16(0) << (quint32(0100644) << 16) << Item.Offset;
		Stream.writeRawData(Item.Name.constData(), Item.Name.size());
	}

	const quint32 CentralSize = static_cast<quint32>(Zip.size()) - CentralOffset;
	Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(Entries.size()) << quint16(Entries.size())
		<< CentralSize << CentralOffset << quint16(0);
	return Zip;
}

void lcModelInstanceTests::PlacementResultsPreservePrimaryAndPreviewOrder()
{
	std::vector<lcPlacementPieceInfo> OrderedPieces
	{
		{ nullptr, lcMatrix44Translation(lcVector3(1, 0, 0)), 11 },
		{ nullptr, lcMatrix44Translation(lcVector3(2, 0, 0)), 22 },
		{ nullptr, lcMatrix44Translation(lcVector3(3, 0, 0)), 33 }
	};
	const std::optional<lcPlacementResult> Placement = lcPlacementResult::FromOrderedPieces(std::move(OrderedPieces), lcPlacementResultMode::TrainTrackConnection);
	QVERIFY(Placement);
	QCOMPARE(Placement->PrimaryPiece.ColorIndex, 33);
	QCOMPARE(Placement->PrimaryPiece.Transform.GetTranslation().x, 3.0f);
	QCOMPARE(Placement->AdditionalPieces.size(), size_t(2));
	QCOMPARE(Placement->AdditionalPieces[0].ColorIndex, 11);
	QCOMPARE(Placement->AdditionalPieces[1].ColorIndex, 22);
	QCOMPARE(Placement->GetPreviewPieces(false).size(), size_t(2));
	QCOMPARE(Placement->GetPreviewPieces(true).size(), size_t(3));
	const std::vector<lcPlacementPieceInfo> InsertPreview = Placement->GetPreviewPieces(true);
	QCOMPARE(InsertPreview[0].ColorIndex, 11);
	QCOMPARE(InsertPreview[1].ColorIndex, 22);
	QCOMPARE(InsertPreview[2].ColorIndex, 33);
	QVERIFY(!lcPlacementResult::FromOrderedPieces({}, lcPlacementResultMode::TrainTrackConnection));
}

void lcModelInstanceTests::ConnectionCompatibility()
{
	using Profile = lcCylinderConnection::SectionProfile;
	using Caps = lcCylinderConnection::CylinderCaps;

	const auto Check = [](const lcConnection& First, const lcConnection& Second, bool Expected)
	{
		QCOMPARE(First.IsCompatibleWith(Second), Expected);
		QCOMPARE(Second.IsCompatibleWith(First), Expected);
	};
	lcConnection Male, Female;
	Male.Shape = lcCylinderConnection{ { { Profile::Round, 8, 2 }, { Profile::Round, 6, 16 }, { Profile::FlexPrevious, 6.25f, 2 } },
		lcConnectionGender::Male, Caps::A };
	Female.Shape = lcCylinderConnection{ { { Profile::Round, 8, 2 }, { Profile::Round, 6, 16 }, { Profile::Round, 8, 2 } },
		lcConnectionGender::Female, Caps::None, true, true };
	Check(Male, Female, true);

	lcConnection Axle;
	Axle.Shape = lcCylinderConnection{ { { Profile::Axle, 6, 80 } }, lcConnectionGender::Male, Caps::None, true, true };
	Check(Axle, Female, true);
	const std::vector<lcConnectionMating> AxleMatings = Axle.GetMatings(Female);
	QCOMPARE(AxleMatings.size(), size_t(2));
	for (const lcConnectionMating& Mating : AxleMatings)
	{
		QVERIFY(Mating.TravelOnFirst);
		QCOMPARE(Mating.Travel, 30.0f);
	}
	std::get<lcCylinderConnection>(Female.Shape).Sections[0].Radius = 5.5f;
	Check(Axle, Female, false);
	std::get<lcCylinderConnection>(Female.Shape).Sections[0].Radius = 8.0f;
	std::get<lcCylinderConnection>(Female.Shape).Sections[1].Radius = 7.0f;
	Check(Axle, Female, false);
	std::get<lcCylinderConnection>(Female.Shape).Sections[1].Radius = 6.0f;

	std::get<lcCylinderConnection>(Female.Shape).Sections[1].Profile = Profile::Axle;
	Check(Male, Female, false);
	std::get<lcCylinderConnection>(Female.Shape).Sections[1].Profile = Profile::Round;
	Female.Scale.z = 1.2f;
	Check(Male, Female, false);
	Female.Scale.z = 1.0f;

	lcConnection ShortBore = Female;
	std::get<lcCylinderConnection>(ShortBore.Shape).Sections.pop_back();
	Check(Male, ShortBore, true); // The tip can also expand beyond an open exit.

	std::get<lcCylinderConnection>(Female.Shape).Caps = Caps::Both;
	Check(Male, Female, false);
	Check(Male, Male, false);

	Male.Shape = lcCylinderConnection{ { { Profile::Round, 6, 4 } }, lcConnectionGender::Male, Caps::A };
	Female.Shape = lcCylinderConnection{ { { Profile::Square, 6, 20 } }, lcConnectionGender::Female, Caps::B };
	Check(Male, Female, true);
	Female.Scale.x = 0.9f;
	Check(Male, Female, false);
	Female.Scale.x = 1.0f;

	lcConnection Clip, Bar;
	Clip.Shape = lcClipConnection{ 4, 8, true, true };
	Bar.Shape = lcCylinderConnection{ { { Profile::Round, 5, 2 }, { Profile::Round, 4, 80 }, { Profile::Round, 5, 2 } },
		lcConnectionGender::Male, Caps::Both, true };
	Check(Clip, Bar, true);
	std::get<lcCylinderConnection>(Bar.Shape).Sections[1].Length = 7;
	Check(Clip, Bar, false);
	std::get<lcCylinderConnection>(Bar.Shape).Sections[1].Length = 80;
	std::get<lcCylinderConnection>(Bar.Shape).Gender = lcConnectionGender::Female;
	Check(Clip, Bar, false);
	Check(Clip, Clip, false);

	lcConnection Fork, Finger;
	Fork.Group = Finger.Group = "lckHng";
	Fork.Shape = lcFingersConnection{ { 4.5f, 8, 4.5f }, 6 };
	Finger.Shape = lcFingersConnection{ { 8 }, 6 };
	Check(Fork, Finger, true);
	std::get<lcFingersConnection>(Finger.Shape).Widths.front() = 7;
	Check(Fork, Finger, false);
	std::get<lcFingersConnection>(Finger.Shape).Widths.front() = 8;
	Finger.Group = "other";
	Check(Fork, Finger, false);
	Check(Fork, Male, false);
	Check(Fork, Clip, false);

	using Bounds = lcGenericConnection::Bounds;
	lcConnection Ball, Socket;
	Ball.Group = Socket.Group = "techBallJnt";
	Ball.Shape = lcGenericConnection{ Bounds::Sphere, lcVector3(12.7f, 0, 0), lcConnectionGender::Male, "shape", "free" };
	Socket.Shape = lcGenericConnection{ Bounds::Sphere, lcVector3(12.7f, 0, 0), lcConnectionGender::Female, "size", "free" };
	// Authored frames do not affect compatibility.
	Ball.Frame = lcMatrix44Translation(lcVector3(300, -100, 90));
	Check(Ball, Socket, true);
	std::get<lcGenericConnection>(Socket.Shape).Dimensions.x = 8;
	Check(Ball, Socket, false);
	std::get<lcGenericConnection>(Socket.Shape).MatchRule = "shape";
	Check(Ball, Socket, true);
	std::get<lcGenericConnection>(Socket.Shape).BoundsShape = Bounds::Cube;
	Check(Ball, Socket, false);
	std::get<lcGenericConnection>(Socket.Shape).MatchRule = "group";
	std::get<lcGenericConnection>(Ball.Shape).MatchRule = "group";
	Check(Ball, Socket, true);
	Socket.Group = "other";
	Check(Ball, Socket, false);
	Check(Ball, Male, false);
	Check(Ball, Clip, false);
	Check(Ball, Fork, false);
}

void lcModelInstanceTests::PatternConnectionsPublishWithMesh()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	const QByteArray Geometry = "0 Connection test\n3 16 0 0 0 1 0 0 0 1 0\n";
	const QByteArray Reference = "1 16 12 0 0 1 0 0 0 1 0 0 0 1 body.dat\n";
	const QByteArray Patch = "0 !LDCAD SNAP_CYL [secs=R 6 4]\n";
	const std::map<QString, QByteArray> Files = {
		{ "parts/3009.dat", Geometry + Reference },
		{ "parts/3009p01.dat", Geometry },
		{ "parts/3009p01d01.dat", Geometry + Reference },
		{ "p/body.dat", Geometry },
		{ "shadow.bin", CreateAddonArchive("p/body.dat", Patch, 0100644, Patch.size(), false, false) }
	};
	for (const auto& [Name, Content] : Files)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Content), static_cast<qint64>(Content.size()));
	}

	lcPiecesLibrary* Library = Scope.Library.get();
	QVERIFY(Library->Load(Directory.path(), false, false));
	const lcPieceData* Base = Library->FindPieceData("3009.dat", nullptr);
	const lcPieceDataRef Variant = Library->AcquirePieceData("3009p01d01.dat", nullptr, lcAcquirePieceDataFlag::None);
	const lcPieceDataRef Parent = Library->AcquirePieceData("3009p01.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Base && Parent && Variant);
	QVERIFY(Variant->GetConnections().empty());
	QVERIFY(Library->WaitForPieceData(Variant));
	QCOMPARE(Variant->GetConnections().size(), size_t(1));
	QCOMPARE(Variant->GetConnections().front().Frame.GetTranslation().x, 12.0f);

	QVERIFY(Library->WaitForPieceData(Parent));
	QVERIFY(Parent->GetMesh());
	QVERIFY(Parent->GetConnections().empty());
	QVERIFY(!Base->GetMesh());
}

void lcModelInstanceTests::ConnectionsPublishWithMesh()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts/s"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	const QByteArray Patch = "0 !LDCAD SNAP_CYL [id=pin] [gender=F] [caps=one] [scale=YOnly] [secs=R 6 4 _L 6.25 2] [pos=1 0 0]\n";
	const std::map<QString, QByteArray> Files = {
		{ "parts/shape.dat", "0 Shadow test\n"
			"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 shadow-test.png\n"
			"0 !: 1 16 10 0 0 1 0 0 0 1 0 0 0 1 s\\body.dat\n"
			"0 !TEXMAP FALLBACK\n"
			"1 16 70 0 0 1 0 0 0 1 0 0 0 1 s\\body.dat\n"
			"0 !TEXMAP END\n"
			"0 !LDCAD SNAP_CLEAR [id=discard]\n"
			"0 !LDCAD SNAP_INCL [ref=pin.dat] [id=duplicate] [grid=C 2 1 20 0]\n"
			"0 !LDCAD SNAP_CLEAR [id=duplicate]\n"
			"0 !LDCAD SNAP_INCL [ref=pin.dat] [scale=0 1 1] [grid=C 10000 1 20 0]\n"
			"0 !LDCAD SNAP_INCL [ref=pin.dat] [pos=0 10 0] [ori=0 1 0 -1 0 0 0 0 1] [grid=1 C 2 1 0 6 0] [slide=true]\n"
			"0 !LDCAD SNAP_FGR [genderOfs=F] [seq=4.5 8 4.5]\n"
			"0 !LDCAD SNAP_GEN [group=joint] [bounding=sph 8] [match=size] [placement=free]\n"
			"0 !LDCAD SNAP_GEN [bounding=box 1 2 3]\n" },
		{ "parts/s/body.dat", "0 Body\n1 16 0 4 0 -1 0 0 0 2 0 0 0 1 pin.dat\n"
			"0 !LDCAD SNAP_CLP [radius=4] [length=8] [center=true] [ori=-1 0 0 0 0 1 0 -1 0]\n" },
		{ "p/pin.dat", "0 Pin\n3 16 0 0 0 1 0 0 0 1 0\n"
			"0 !LDCAD SNAP_CYL [id=discard] [scale=YOnly] [secs=R 2 3]\n" },
		{ "shadow.bin", CreateAddonArchive("p/pin.dat", Patch, 0100644, Patch.size(), false, false) }
	};

	for (const auto& [Name, Content] : Files)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Content), static_cast<qint64>(Content.size()));
	}

	lcPiecesLibrary* Library = Scope.Library.get();
	QVERIFY(Library->Load(Directory.path(), false, false));
	lcDiskFile PreferredFile(Directory.filePath("parts/shape.dat"));
	QVERIFY(PreferredFile.Open(QIODevice::ReadOnly));
	const lcConnections Preferred = lcConnectionLoader(*Library).Load(PreferredFile, QStringLiteral("parts/shape.dat"), {});
	QCOMPARE(Preferred.size(), size_t(7));
	QCOMPARE(Preferred.front().Frame.GetTranslation().x, 9.0f);

	const lcPieceDataRef Piece = Library->AcquirePieceData("shape.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);
	QVERIFY(Library->WaitForPieceData(Piece));

	// The primary branch is at X=10. Only the fallback at X=70 is rendered.
	QVERIFY(Piece->GetBoundingBox().Min.x > 60.0f);
	const lcConnections& Connections = Piece->GetConnections();
	QCOMPARE(static_cast<int>(Connections.size()), 7);
	const lcConnection& Inherited = Connections[0];
	QCOMPARE(Inherited.Frame.GetTranslation().x, 69.0f);
	QCOMPARE(Inherited.Frame.GetTranslation().z, -4.0f);
	QCOMPARE(Inherited.Frame.Determinant(), 1.0f);
	QCOMPARE(Inherited.Scale.y, 1.0f);
	QCOMPARE(Inherited.Scale.z, 2.0f);
	const lcCylinderConnection* Cylinder = std::get_if<lcCylinderConnection>(&Inherited.Shape);
	QVERIFY(Cylinder);
	QCOMPARE(Cylinder->Gender, lcConnectionGender::Female);
	QCOMPARE(Cylinder->Caps, lcCylinderConnection::CylinderCaps::B);
	QCOMPARE(static_cast<int>(Cylinder->Sections.size()), 2);
	QCOMPARE(Cylinder->Sections[1].Profile, lcCylinderConnection::SectionProfile::FlexPrevious);
	QCOMPARE(Cylinder->Sections[1].Radius, 6.25f);

	const lcConnection& Clip = Connections[1];
	QVERIFY(std::get<lcClipConnection>(Clip.Shape).Centered);
	QCOMPARE(Clip.Frame.Determinant(), -1.0f);
	QCOMPARE(Clip.Frame.GetTranslation().x, 70.0f);
	QCOMPARE(Connections[2].Frame.GetTranslation().x, -3.0f);
	QCOMPARE(Connections[3].Frame.GetTranslation().x, 3.0f);
	QCOMPARE(Connections[2].Frame.GetTranslation().z, -9.0f);
	QCOMPARE(Connections[3].Frame.GetTranslation().z, -9.0f);
	QVERIFY(std::get<lcCylinderConnection>(Connections[2].Shape).Sliding);
	const lcFingersConnection& Fingers = std::get<lcFingersConnection>(Connections[4].Shape);
	QVERIFY(Fingers.Centered);
	QCOMPARE(Fingers.FirstGender, lcConnectionGender::Female);
	QCOMPARE(Fingers.Widths[1], 8.0f);
	const lcGenericConnection& Generic = std::get<lcGenericConnection>(Connections[5].Shape);
	QCOMPARE(Generic.BoundsShape, lcGenericConnection::Bounds::Sphere);
	QCOMPARE(Generic.Dimensions.x, 8.0f);
	QCOMPARE(Generic.MatchRule, std::string("size"));
	QCOMPARE(Generic.PlacementMode, std::string("free"));
	const lcGenericConnection& Box = std::get<lcGenericConnection>(Connections[6].Shape);
	QCOMPARE(Box.BoundsShape, lcGenericConnection::Bounds::Box);
	QCOMPARE(Box.Dimensions.x, 1.0f);
	QCOMPARE(Box.Dimensions.y, 3.0f);
	QCOMPARE(Box.Dimensions.z, 2.0f);
}

void lcModelInstanceTests::ConnectionsWithCachedMesh()
{
	class CacheLibrary : public lcPiecesLibrary
	{
	public:
		explicit CacheLibrary(const QString& CachePath) : lcPiecesLibrary(lcStudStyle::Plain, false)
		{
			mCachePath = CachePath;
		}

		using lcPiecesLibrary::SaveBuiltPieceDataCache;
		using lcPiecesLibrary::mCacheWrites;
		using lcPiecesLibrary::BuildPieceData;
		using lcPiecesLibrary::SnapshotPieceDataSource;
		using lcPiecesLibrary::Unload;
	};

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("cache"));

	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<CacheLibrary> Library;
		explicit ScopedLibrary(const QString& CachePath) : Library(std::make_unique<CacheLibrary>(CachePath)) { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope(Directory.filePath("cache"));

	const QByteArray Geometry = "0 Root\n3 16 0 0 0 1 0 0 0 1 0\n";
	const QByteArray Patch =
		"0 !LDCAD SNAP_CYL [secs=R 6 4] [pos=0 8 3]\n"
		"0 !LDCAD SNAP_CYL [secs=R 4 16] [pos=11.822 8.408 1.576] [ori=0.215 -0.911 0.308 0.951 0.288 0.111 0.275 -0.308 -0.911]\n";
	const std::map<QString, QByteArray> Archives = {
		{ "library.bin", CreateAddonArchive("ldraw/parts/root.dat", Geometry, 0100644, Geometry.size(), false, false) },
		{ "shadow.bin", CreateAddonArchive("parts/root.dat", Patch, 0100644, Patch.size(), false, false) }
	};
	for (const auto& [Name, Bytes] : Archives)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Bytes), static_cast<qint64>(Bytes.size()));
	}

	const QString Path = Directory.filePath("library.bin");
	QVERIFY(Scope.Library->Load(Path, false, true));
	{
		const lcPieceDataRef Piece = Scope.Library->AcquirePieceData("root.dat", nullptr, lcAcquirePieceDataFlag::None);
		QVERIFY(Piece);
		QVERIFY(Scope.Library->WaitForPieceData(Piece));
		QCOMPARE(static_cast<int>(Piece->GetConnections().size()), 2);
	}
	Scope.Library->Unload();

	QVERIFY(Scope.Library->Load(Path, false, true));
	const lcPieceData* Piece = Scope.Library->FindPieceData("root.dat", nullptr);
	QVERIFY(Piece);
	const lcPieceBuildResult Cached = Scope.Library->BuildPieceData(Scope.Library->SnapshotPieceDataSource(Piece));
	QVERIFY(Cached.FromCache);
	QCOMPARE(static_cast<int>(Cached.Connections.size()), 2);
	const lcMatrix44& Frame = Cached.Connections.front().Frame;
	QCOMPARE(Frame.GetTranslation().y, 3.0f);
	QCOMPARE(Frame.GetTranslation().z, -8.0f);
	QCOMPARE(Frame[2][0], 0.0f);
	QCOMPARE(Frame[2][1], 0.0f);
	QCOMPARE(Frame[2][2], 1.0f);
	const lcConnection& Skewed = Cached.Connections.back();
	QCOMPARE(Skewed.Frame.GetTranslation().x, 11.822f);
	const lcVector3 Axial = lcVector3(Skewed.Frame[2]) * Skewed.Scale.z;
	QCOMPARE(Axial.x, 0.911f);
	QCOMPARE(Axial.y, 0.308f);
	QCOMPARE(Axial.z, 0.288f);

	// A well-formed cache envelope can still contain an invalid connector.
	const auto Source = Scope.Library->SnapshotPieceDataSource(Piece);
	lcConnections Invalid = Cached.Connections;
	Invalid.back().Scale.x = 0.0f;
	Scope.Library->SaveBuiltPieceDataCache(Source, *Cached.Mesh, Invalid);
	QVERIFY(!Scope.Library->mCacheWrites.empty());
	Scope.Library->mCacheWrites.back().waitForFinished();
	const lcPieceBuildResult Rebuilt = Scope.Library->BuildPieceData(Source);
	QVERIFY(!Rebuilt.FromCache);
	QCOMPARE(Rebuilt.Connections.size(), Cached.Connections.size());
	QCOMPARE(Rebuilt.Connections.back().Scale.x, Skewed.Scale.x);
}

void lcModelInstanceTests::ConnectionsRejectInvalidCache()
{
	auto Reject = [](const lcConnection& Invalid)
	{
		lcConnection Valid;
		Valid.Shape = lcClipConnection();
		lcMemFile File;
		QVERIFY(lcSaveConnections(File, { Valid, Invalid }));
		File.Seek(0, SEEK_SET);
		lcConnections Loaded;
		QVERIFY(!lcLoadConnections(File, Loaded));
		QVERIFY(Loaded.empty());
	};

	lcConnection Connection;
	Reject(Connection); // Empty cylinder profile.
	Connection.Shape = lcClipConnection();
	Connection.Scale.z = 0.0f;
	Reject(Connection);
	Connection.Scale.z = 1.0f;
	Connection.Frame[0] = Connection.Frame[2];
	Reject(Connection);
	Connection.Frame = lcMatrix44Identity();
	Connection.Frame[3].x = std::numeric_limits<float>::quiet_NaN();
	Reject(Connection);
	Connection.Frame = lcMatrix44Identity();
	std::get<lcClipConnection>(Connection.Shape).Length = std::numeric_limits<float>::infinity();
	Reject(Connection);
	Connection.Shape = lcFingersConnection{ { 4.0f, 0.0f } };
	Reject(Connection);
	Connection.Shape = lcGenericConnection();
	std::get<lcGenericConnection>(Connection.Shape).Dimensions.x = -1.0f;
	Reject(Connection);
	lcCylinderConnection Cylinder;
	Cylinder.Sections.push_back({ lcCylinderConnection::SectionProfile::Round, -1.0f, 4.0f });
	Connection.Shape = Cylinder;
	Reject(Connection);

	lcMemFile File;
	File.WriteU32(lcMaxConnectionsPerPart + 1);
	File.SetLength(128 * (lcMaxConnectionsPerPart + 1));
	File.Seek(0, SEEK_SET);
	lcConnections Loaded;
	QVERIFY(!lcLoadConnections(File, Loaded));
	QCOMPARE(File.GetPosition(), 4L);
}

void lcModelInstanceTests::ConnectionsWithArchiveCacheInvalidation()
{
	class CacheLibrary : public lcPiecesLibrary
	{
	public:
		explicit CacheLibrary(const QString& CachePath) : lcPiecesLibrary(lcStudStyle::Plain, false) { mCachePath = CachePath; }
		using lcPiecesLibrary::BuildPieceData;
		using lcPiecesLibrary::SnapshotPieceDataSource;
		using lcPiecesLibrary::Unload;
	};

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("cache"));

	const QByteArray BrickGeometry =
		"0 Brick 2 x 4\n"
		"1 16 -20 0 0 1 0 0 0 1 0 0 0 1 stug-2x2.dat\n"
		"1 16 20 0 0 1 0 0 0 1 0 0 0 1 stug-2x2.dat\n";
	const QByteArray StudSubpart =
		"1 16 10 0 10 1 0 0 0 1 0 0 0 1 stud.dat\n"
		"1 16 -10 0 10 1 0 0 0 1 0 0 0 1 stud.dat\n"
		"1 16 10 0 -10 1 0 0 0 1 0 0 0 1 stud.dat\n"
		"1 16 -10 0 -10 1 0 0 0 1 0 0 0 1 stud.dat\n";
	const QByteArray Triangle = "0 Test piece\n3 16 0 0 0 1 0 0 0 1 0\n";
	const QByteArray OfficialArchive = CreateArchive({
		{ "ldraw/parts/studfixture.dat", BrickGeometry },
		{ "ldraw/p/stug-2x2.dat", StudSubpart },
		{ "ldraw/p/stud.dat", Triangle },
		{ "ldraw/parts/3701.dat", Triangle },
		{ "ldraw/parts/cachefixture.dat", Triangle }
	});

	auto MakeShadowArchive = [](bool ChangedStud, const char* StudPath = "p/stud.dat")
	{
		const QByteArray Stud = ChangedStud
			? "0 Stud primitive\n0 !LDCAD SNAP_CYL [id=stud] [gender=M] [caps=one] [secs=R 7 4]\n"
			: "0 Stud primitive\n0 !LDCAD SNAP_CYL [id=stud] [gender=M] [caps=one] [secs=R 6 4]\n";
		const QByteArray Hole = "0 !LDCAD SNAP_CYL [id=hole] [gender=F] [caps=none] [secs=R 8 2 R 6 16 R 8 2] [center=true] [slide=true]\n";
		const QByteArray Brick3701 =
			"0 LDCad shadow info for Technic Brick 1 x 4 with Holes\n"
			"0 !LDCAD SNAP_INCL [ref=connhole.dat] [pos=0 10 0] [ori=1 0 0 0 0 1 0 -1 0] [grid=C 3 1 20 0]\n"
			"0 !LDCAD SNAP_CYL [gender=F] [caps=one] [secs=S 6 4] [pos=0 24 0] [grid=C 4 1 20 0]\n";
		const QByteArray CacheFixture =
			"0 Cache-focused connections\n"
			"0 !LDCAD SNAP_CYL [id=removed] [secs=R 2 3] [pos=1 0 0]\n"
			"0 !LDCAD SNAP_CLEAR [id=removed]\n"
			"0 !LDCAD SNAP_CYL [id=kept] [secs=R 6 4] [pos=0 8 0]\n"
			"0 !LDCAD SNAP_INCL [ref=scaled.dat] [pos=10 0 0] [ori=-1 0 0 0 1 0 0 0 1] [scale=2 1 2] [grid=2 1 20 0]\n";
		const QByteArray Scaled = "0 !LDCAD SNAP_CYL [secs=R 6 4] [scale=ROnly] [pos=1 0 0]\n";
		return CreateArchive({
			{ StudPath, Stud },
			{ "parts/3701.dat", Brick3701 },
			{ "p/connhole.dat", Hole },
			{ "parts/cachefixture.dat", CacheFixture },
			{ "p/scaled.dat", Scaled }
		});
	};

	const QString LibraryPath = Directory.filePath("library.bin");
	const QString ShadowPath = Directory.filePath("shadow.bin");
	auto Write = [](const QString& Path, const QByteArray& Data)
	{
		QFile File(Path);
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};
	QVERIFY(Write(LibraryPath, OfficialArchive));
	QVERIFY(Write(ShadowPath, MakeShadowArchive(false)));

	lcPiecesLibrary* PreviousLibrary = gApplication->mLibrary;
	CacheLibrary Library(Directory.filePath("cache"));
	gApplication->mLibrary = &Library;
	struct RestoreLibrary
	{
		lcPiecesLibrary*& Slot;
		lcPiecesLibrary* Previous;
		~RestoreLibrary() { Slot = Previous; }
	} Restore{ gApplication->mLibrary, PreviousLibrary };

	const std::array<const char*, 3> PieceNames = { "studfixture.dat", "3701.dat", "cachefixture.dat" };
	std::map<std::string, lcConnections> ColdConnections;

	QVERIFY(Library.Load(LibraryPath, false, true));
	QCOMPARE(Library.GetLibraryPath(), LibraryPath);
	QCOMPARE(Library.GetLibraryDirectory(), QFileInfo(LibraryPath).absolutePath());
	for (const char* Name : PieceNames)
	{
		const lcPieceDataRef Piece = Library.AcquirePieceData(Name, nullptr, lcAcquirePieceDataFlag::None);
		QVERIFY(Piece);
		QVERIFY(Library.WaitForPieceData(Piece));
		ColdConnections[Name] = Piece->GetConnections();
	}
	QCOMPARE(ColdConnections["studfixture.dat"].size(), size_t(8));
	QCOMPARE(ColdConnections["3701.dat"].size(), size_t(7));

	const lcConnections& FixtureConnections = ColdConnections["cachefixture.dat"];
	QCOMPARE(FixtureConnections.size(), size_t(3));
	QCOMPARE(std::get<lcCylinderConnection>(FixtureConnections[0].Shape).Sections.front().Radius, 6.0f);
	QCOMPARE(FixtureConnections[1].Scale.x, 2.0f);
	QCOMPARE(FixtureConnections[1].Scale.y, 2.0f);
	QVERIFY(fabsf(FixtureConnections[1].Frame.Determinant() - 1.0f) < 0.001f);
	QVERIFY(fabsf(FixtureConnections[1].Frame.GetTranslation().x - FixtureConnections[2].Frame.GetTranslation().x) > 19.0f);

	Library.Unload();
	QVERIFY(QFileInfo(Directory.filePath("cache/studfixture.dat")).exists());
	QVERIFY(Library.Load(LibraryPath, false, true));
	for (const char* Name : PieceNames)
	{
		const lcPieceData* Piece = Library.FindPieceData(Name, nullptr);
		QVERIFY(Piece);
		const lcPieceBuildResult Warm = Library.BuildPieceData(Library.SnapshotPieceDataSource(Piece));
		QVERIFY2(Warm.FromCache, Name);
		lcMemFile Serialized;
		QVERIFY(lcSaveConnections(Serialized, Warm.Connections));
		const QByteArray WarmBytes(reinterpret_cast<const char*>(Serialized.mBuffer), static_cast<int>(Serialized.GetLength()));
		lcMemFile ColdSerialized;
		QVERIFY(lcSaveConnections(ColdSerialized, ColdConnections[Name]));
		const QByteArray ColdBytes(reinterpret_cast<const char*>(ColdSerialized.mBuffer), static_cast<int>(ColdSerialized.GetLength()));
		QCOMPARE(WarmBytes, ColdBytes);
	}

	Library.Unload();
	const QByteArray ChangedArchive = MakeShadowArchive(true);
	const QDateTime ShadowModified = QFileInfo(ShadowPath).lastModified();
	// A ZIP comment changes the archive size without changing any indexed entries.
	QByteArray Commented = MakeShadowArchive(false);
	Commented[Commented.size() - 2] = 1;
	Commented.append('x');
	QVERIFY(Write(ShadowPath, Commented));
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
	{
		QFile File(ShadowPath);
		QVERIFY(File.open(QIODevice::ReadWrite));
		QVERIFY(File.setFileTime(ShadowModified.addSecs(-60), QFileDevice::FileModificationTime));
	}
#endif
	QVERIFY(Library.Load(LibraryPath, false, true));
	const lcPieceData* Unchanged = Library.FindPieceData("studfixture.dat", nullptr);
	QVERIFY(Unchanged);
	QVERIFY(Library.BuildPieceData(Library.SnapshotPieceDataSource(Unchanged)).FromCache);
	Library.Unload();

	auto ReplaceShadow = [&](const QByteArray& Bytes)
	{
		QFile File(ShadowPath);
		if (!File.open(QIODevice::WriteOnly) || File.write(Bytes) != Bytes.size() || !File.flush())
			return false;

#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
		return File.setFileTime(ShadowModified, QFileDevice::FileModificationTime);
#else
		Q_UNUSED(ShadowModified);
		return true;
#endif
	};
	// A valid replacement can preserve both the archive size and timestamp.
	QCOMPARE(ChangedArchive.size(), MakeShadowArchive(false).size());
	QVERIFY(ReplaceShadow(ChangedArchive));
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
	QCOMPARE(QFileInfo(ShadowPath).lastModified(), ShadowModified);
#endif
	QVERIFY(Library.Load(LibraryPath, false, true));
	const lcPieceData* Brick = Library.FindPieceData("studfixture.dat", nullptr);
	QVERIFY(Brick);
	const lcPieceBuildResult Invalidated = Library.BuildPieceData(Library.SnapshotPieceDataSource(Brick));
	QVERIFY(!Invalidated.FromCache);
	QCOMPARE(Invalidated.Connections.size(), size_t(8));
	QCOMPARE(std::get<lcCylinderConnection>(Invalidated.Connections.front().Shape).Sections.front().Radius, 7.0f);

	// Renaming an entry preserves all individual CRCs, their order and the archive size.
	Library.Unload();
	const QByteArray RenamedArchive = MakeShadowArchive(false, "p/stux.dat");
	QCOMPARE(RenamedArchive.size(), ChangedArchive.size());
	QVERIFY(ReplaceShadow(RenamedArchive));
	QVERIFY(Library.Load(LibraryPath, false, true));
	Brick = Library.FindPieceData("studfixture.dat", nullptr);
	QVERIFY(Brick);
	const lcPieceBuildResult Renamed = Library.BuildPieceData(Library.SnapshotPieceDataSource(Brick));
	QVERIFY(!Renamed.FromCache);
	QVERIFY(Renamed.Connections.empty());

	Library.Unload();
	QVERIFY(ReplaceShadow(QByteArray(ChangedArchive.size(), 'x')));
	QVERIFY(Library.Load(LibraryPath, false, true));
	{
		const lcPieceDataRef Piece = Library.AcquirePieceData("studfixture.dat", nullptr, lcAcquirePieceDataFlag::None);
		QVERIFY(Piece);
		QVERIFY(Library.WaitForPieceData(Piece));
		QCOMPARE(Piece->GetConnections().size(), size_t(8));
		QCOMPARE(std::get<lcCylinderConnection>(Piece->GetConnections().front().Shape).Sections.front().Radius, 6.0f);
	}
	Library.Unload();

	QVERIFY(Library.Load(LibraryPath, false, true));
	Brick = Library.FindPieceData("studfixture.dat", nullptr);
	QVERIFY(Brick);
	const lcPieceBuildResult CachedFallback = Library.BuildPieceData(Library.SnapshotPieceDataSource(Brick));
	QVERIFY(CachedFallback.FromCache);
	QCOMPARE(CachedFallback.Connections.size(), size_t(8));
	QCOMPARE(std::get<lcCylinderConnection>(CachedFallback.Connections.front().Shape).Sections.front().Radius, 6.0f);
	Library.Unload();

	QVERIFY(ReplaceShadow(ChangedArchive));
	QCOMPARE(QFileInfo(ShadowPath).size(), static_cast<qint64>(ChangedArchive.size()));
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
	QCOMPARE(QFileInfo(ShadowPath).lastModified(), ShadowModified);
#endif
	QVERIFY(Library.Load(LibraryPath, false, true));
	Brick = Library.FindPieceData("studfixture.dat", nullptr);
	QVERIFY(Brick);
	const lcPieceBuildResult Recovered = Library.BuildPieceData(Library.SnapshotPieceDataSource(Brick));
	QVERIFY(!Recovered.FromCache);
	QCOMPARE(Recovered.Connections.size(), size_t(8));
	QCOMPARE(std::get<lcCylinderConnection>(Recovered.Connections.front().Shape).Sections.front().Radius, 7.0f);

	const QString UnpackedPath = Directory.filePath("unpacked");
	QVERIFY(QDir().mkpath(QDir(UnpackedPath).filePath("parts")));
	QVERIFY(QDir().mkpath(QDir(UnpackedPath).filePath("p")));
	const QByteArray UnpackedStud = "0 !LDCAD SNAP_CYL [id=stud] [gender=M] [caps=one] [secs=R 6 4]\n";
	QVERIFY(Write(QDir(UnpackedPath).filePath("parts/studfixture.dat"), BrickGeometry));
	QVERIFY(Write(QDir(UnpackedPath).filePath("p/stug-2x2.dat"), StudSubpart));
	QVERIFY(Write(QDir(UnpackedPath).filePath("p/stud.dat"), Triangle + UnpackedStud));
	QVERIFY(Write(QDir(UnpackedPath).filePath("shadow.bin"), CreateArchive({ { "parts/unrelated.dat", "0 unrelated\n" } })));
	QVERIFY(Library.Load(UnpackedPath, false, false));
	QCOMPARE(Library.GetLibraryPath(), UnpackedPath);
	QCOMPARE(Library.GetLibraryDirectory(), UnpackedPath);
	{
		const lcPieceDataRef Piece = Library.AcquirePieceData("studfixture.dat", nullptr, lcAcquirePieceDataFlag::None);
		QVERIFY(Piece);
		QVERIFY(Library.WaitForPieceData(Piece));
		QCOMPARE(Piece->GetConnections().size(), size_t(8));
		QCOMPARE(std::get<lcCylinderConnection>(Piece->GetConnections().front().Shape).Sections.front().Radius, 6.0f);
	}
	Library.Unload();
	const QByteArray ModifiedUnpackedStud = Triangle + "0 !LDCAD SNAP_CYL [id=stud] [gender=M] [caps=one] [secs=R 7 4]\n0 edited dependency\n";
	QVERIFY(Write(QDir(UnpackedPath).filePath("p/stud.dat"), ModifiedUnpackedStud));
	QVERIFY(Library.Load(UnpackedPath, false, false));
	{
		const lcPieceDataRef Piece = Library.AcquirePieceData("studfixture.dat", nullptr, lcAcquirePieceDataFlag::None);
		QVERIFY(Piece);
		QVERIFY(Library.WaitForPieceData(Piece));
		QCOMPARE(Piece->GetConnections().size(), size_t(8));
		QCOMPARE(std::get<lcCylinderConnection>(Piece->GetConnections().front().Shape).Sections.front().Radius, 7.0f);
	}
}

void lcModelInstanceTests::ConnectionsNestedIncludes()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	std::map<QByteArray, QByteArray> Shadow = {
		{ "parts/60475b.dat", "0 !LDCAD SNAP_CLP\n"
			"0 !LDCAD SNAP_INCL [ref=60475a.dat] [pos=10 0 0]\n"
			"0 !LDCAD SNAP_INCL [ref=parts/60475a.dat] [pos=20 0 0]\n" },
		{ "parts/60475a.dat", "0 !LDCAD SNAP_CLEAR\n"
			"0 !LDCAD SNAP_INCL [ref=s/3005s01.dat] [pos=2 0 0]\n" },
		{ "parts/s/3005s01.dat", "0 !LDCAD SNAP_CYL [gender=F] [secs=R 6 4]\n"
			"0 !LDCAD SNAP_INCL [ref=60475b.dat]\n" },
		{ "p/pin.dat", "0 !LDCAD SNAP_CLP\n0 !LDCAD SNAP_INCL [ref=pin.dat]\n" },
		{ "parts/empty16.dat", "0 Empty\n" }
	};

	constexpr int Depth = 300;
	for (int Index = 0; Index < Depth; Index++)
		Shadow["parts/link" + QByteArray::number(Index) + ".dat"] =
			"0 !LDCAD SNAP_INCL [ref=link" + QByteArray::number(Index + 1) + ".dat] [pos=1 0 0]\n";
	Shadow["parts/link" + QByteArray::number(Depth) + ".dat"] = "0 !LDCAD SNAP_CLP\n";

	// Repeated empty includes must consume the budget even without record copies.
	for (int Index = 0; Index < 16; Index++)
	{
		const QByteArray Include = "0 !LDCAD SNAP_INCL [ref=empty" + QByteArray::number(Index + 1) + ".dat]\n";
		Shadow["parts/empty" + QByteArray::number(Index) + ".dat"] = Include + Include;
	}
	Shadow["parts/empty0.dat"] += "0 !LDCAD SNAP_CLP\n";

	QFile Part(Directory.filePath("parts/60475b.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	QVERIFY(Part.write("0 Test part\n") > 0);
	Part.close();
	QFile Archive(Directory.filePath("shadow.bin"));
	QVERIFY(Archive.open(QIODevice::WriteOnly));
	const QByteArray Data = CreateArchive(Shadow);
	QCOMPARE(Archive.write(Data), static_cast<qint64>(Data.size()));
	Archive.close();

	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	QVERIFY(Library.Load(Directory.path(), false, false));
	lcConnectionLoader Loader(Library);
	lcMemFile Geometry;
	QVERIFY(Loader.Load(Geometry, QStringLiteral("parts/empty0.dat"), {}).empty());
	QCOMPARE(Loader.Load(Geometry, QStringLiteral("p/pin.dat"), {}).size(), size_t(1));

	const lcConnections Deep = Loader.Load(Geometry, QStringLiteral("parts/link0.dat"), {});
	QCOMPARE(Deep.size(), size_t(1));
	QCOMPARE(Deep.front().Frame.GetTranslation().x, static_cast<float>(Depth));

	const lcConnections Connections = Loader.Load(Geometry, QStringLiteral("parts/60475b.dat"), {});
	QCOMPARE(Connections.size(), size_t(3));
	QVERIFY(std::holds_alternative<lcClipConnection>(Connections[0].Shape));
	QCOMPARE(Connections[1].Frame.GetTranslation().x, 12.0f);
	QCOMPARE(Connections[2].Frame.GetTranslation().x, 22.0f);
}

void lcModelInstanceTests::ConnectionsLargeGrid()
{
	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	const QByteArray Grid = "0 !LDCAD SNAP_CLP [id=grid] [grid=100001 1 20 0]\n";
	const QByteArray ClearGrid =
		"0 !LDCAD SNAP_CYL [secs=R 6 4]\n"
		"0 !LDCAD SNAP_CLEAR [id=grid]\n";
	lcMemFile File;
	File.WriteBuffer(Grid.constData(), Grid.size());
	File.WriteBuffer(Grid.constData(), Grid.size());
	{
		lcConnections Connections = lcConnectionLoader(Library).Load(File, QStringLiteral("parts/grid.dat"), {});
		QCOMPARE(Connections.size(), size_t(100001));
		QCOMPARE(Connections.back().Frame.GetTranslation().x, 2000000.0f);
	}

	File.Seek(0, SEEK_END);
	File.WriteBuffer(ClearGrid.constData(), ClearGrid.size());
	lcConnections Cleared = lcConnectionLoader(Library).Load(File, QStringLiteral("parts/grid.dat"), {});
	QCOMPARE(Cleared.size(), size_t(1));
	QVERIFY(std::holds_alternative<lcCylinderConnection>(Cleared.front().Shape));

	// The grid fits the record count limit, but each cell owns a large profile.
	const QByteArray Profile = "0 !LDCAD SNAP_CYL [secs=" + QByteArray("R 4 1 ").repeated(400);
	const QByteArray Huge = Profile + "] [grid=100000 1 20 0]\n";
	lcMemFile Oversized;
	Oversized.WriteBuffer(Huge.constData(), Huge.size());
	lcConnectionLoader Loader(Library);
	QVERIFY(Loader.Load(Oversized, QStringLiteral("parts/grid.dat"), {}).empty());

	// Clearing individual grids must not reset the cumulative expansion budget.
	const QByteArray Repeated = (Profile + "] [grid=2000 1 20 0]\n0 !LDCAD SNAP_CLEAR\n").repeated(16) +
		"0 !LDCAD SNAP_CLP\n";
	lcMemFile Cumulative;
	Cumulative.WriteBuffer(Repeated.constData(), Repeated.size());
	QVERIFY(Loader.Load(Cumulative, QStringLiteral("parts/grid.dat"), {}).empty());
	QCOMPARE(Loader.Load(File, QStringLiteral("parts/grid.dat"), {}).size(), size_t(1));
}

void lcModelInstanceTests::ConnectionsDeepReferences()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts/s"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	constexpr int Depth = 300;

	for (int Index = 0; Index <= Depth; Index++)
	{
		const QString Name = Index == 0 ? QStringLiteral("parts/root.dat") : QStringLiteral("parts/s/link%1.dat").arg(Index);
		const QByteArray Reference = Index == Depth ? QByteArray("root.dat") : "s/link" + QByteArray::number(Index + 1) + ".dat";
		QByteArray Data = "0 Deep reference test\n1 16 1 0 0 1 0 0 0 1 0 0 0 1 " + Reference + '\n';
		if (Index == Depth)
			Data += "0 !LDCAD SNAP_CYL [secs=R 6 4]\n";

		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Data), static_cast<qint64>(Data.size()));
	}

	QVERIFY(Scope.Library->Load(Directory.path(), false, false));
	lcDiskFile File(Directory.filePath("parts/root.dat"));
	QVERIFY(File.Open(QIODevice::ReadOnly));
	lcConnections Connections = lcConnectionLoader(*Scope.Library).Load(File, QStringLiteral("parts/root.dat"), {});
	QCOMPARE(Connections.size(), size_t(1));
	QCOMPARE(Connections.front().Frame.GetTranslation().x, static_cast<float>(Depth));
}

static std::vector<lcPieceDataRef> LoadStudFixtures()
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	if (!Library->FindPieceData("4186.dat", nullptr) && !Library->LoadBuiltinPieceLibrary())
		return {};

	const std::array<std::tuple<const char*, int, int>, 4> Parts = {{
		{ "3005.dat", 1, 1 }, { "3004.dat", 2, 1 }, { "3001.dat", 4, 2 }, { "4186.dat", 48, 48 }
	}};
	std::vector<lcPieceDataRef> Refs;
	for (const auto& [Name, Width, Height] : Parts)
	{
		const lcPieceDataRef Piece = Library->AcquirePieceData(Name, nullptr, lcAcquirePieceDataFlag::None);
		if (!Piece || !Library->WaitForPieceData(Piece))
			return {};

		const QByteArray Grid = " [grid=C " + QByteArray::number(Width) + " C " + QByteArray::number(Height) + " 20 20]\n";
		QByteArray Shadow = "0 !LDCAD SNAP_CYL [secs=R 6 4]" + Grid;
		if (Width != 48)
			Shadow += "0 !LDCAD SNAP_CYL [gender=F] [secs=S 6 20] [pos=0 24 0]" + Grid;

		lcMemFile File;
		File.WriteBuffer(Shadow.constData(), Shadow.size());
		lcConnections Connections = lcConnectionLoader(*Library).Load(File, QString::fromLatin1(Name), {});
		Piece->SetConnections(std::move(Connections));
		Refs.push_back(Piece);
	}
	return Refs;
}

struct lcModelInstanceTestStudProject
{
	lcMainWindow* PreviousWindow = gMainWindow;
	lcMouseShortcuts PreviousShortcuts = gMouseShortcuts;
	lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
	Project& Current = *lcGetActiveProject();

	lcModelInstanceTestStudProject()
	{
		gMouseShortcuts.Reset();
	}

	~lcModelInstanceTestStudProject()
	{
		gMainWindow = PreviousWindow;
		gMouseShortcuts = PreviousShortcuts;
	}
};

void lcModelInstanceTests::ConnectionPlacementRefreshesPublishedConnections()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	const QByteArray Geometry = "0 Placement test\n4 16 -10 0 -10 10 0 -10 10 0 10 -10 0 10\n";
	const QByteArray ClipGeometry = "0 Open clip\n"
		"4 16 -10 0 -10 -5 0 -10 -5 0 10 -10 0 10\n"
		"4 16 5 0 -10 10 0 -10 10 0 10 5 0 10\n"
		"0 !LDCAD SNAP_CLP [center=true]\n";
	// The bar lies along LeoCAD X, and the clip's authored axis is +Z.
	const QByteArray Patch = "0 !LDCAD SNAP_CYL [secs=R 4 80] [caps=two] [center=true] [slide=true] [ori=0 -1 0 1 0 0 0 0 1]\n";
	const std::map<QString, QByteArray> Files = {
		{ "parts/bar.dat", Geometry + "4 16 -40 0 -10 -15 0 -10 -15 0 10 -40 0 10\n" },
		{ "parts/plain.dat", Geometry },
		{ "parts/late.dat", Geometry },
		{ "parts/unused.dat", Geometry + "0 !LDCAD SNAP_GEN [group=unused]\n" },
		{ "parts/clip.dat", ClipGeometry },
		{ "parts/covered.dat", ClipGeometry +
			"4 16 -10 -10 -10 10 -10 -10 10 -10 10 -10 -10 10\n"
			"4 16 -10 -10 -5.5 10 -10 -5.5 10 10 -5.5 -10 10 -5.5\n" },
		{ "shadow.bin", CreateAddonArchive("parts/bar.dat", Patch, 0100644, Patch.size(), false, false) }
	};
	for (const auto& [Name, Content] : Files)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Content), static_cast<qint64>(Content.size()));
	}

	QVERIFY(Scope.Library->Load(Directory.path(), false, false));
	const lcPieceDataRef Clip = Scope.Library->AcquirePieceData("clip.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Clip && Scope.Library->WaitForPieceData(Clip));

	lcModelInstanceTestStudProject ProjectScope;
	lcModel* Model = ProjectScope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 bar.dat\n"
		"1 16 80 0 0 1 0 0 0 1 0 0 0 1 clip.dat\n"
		"1 16 80 -10 0 1 0 0 0 1 0 0 0 1 plain.dat\n"
		"1 16 160 0 0 1 0 0 0 1 0 0 0 1 covered.dat\n"
		"1 16 -55 0 0 1 0 0 0 1 0 0 0 1 late.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &ProjectScope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(5));
	lcPiece* Bar = Model->GetPieces()[0].get();
	lcPiece* MovingClip = Model->GetPieces()[1].get();
	lcPiece* Blocker = Model->GetPieces()[2].get();
	lcPiece* Late = Model->GetPieces()[4].get();
	Blocker->SetHidden(true);
	MovingClip->SetSelected(true);
	QVERIFY(Bar->mPieceData->GetConnections().empty());

	const lcVector3 Proposal(3, 5, 0);
	const lcPlacementConnectionSnapContext Context{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(200, 200), lcVector3(0, 0, -1), Bar, true
	};
	const lcMatrix44 Move = lcMatrix44Translation(Proposal - MovingClip->mModelWorld.GetTranslation());
	const lcPlacementPieceInfo Insert{ Clip.Get(), lcMatrix44Translation(Proposal), lcGetColorIndex(16) };
	lcPlacementSolver InsertPlacement(nullptr), DragPlacement(nullptr);
	QVERIFY(!InsertPlacement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));
	QVERIFY(!DragPlacement.GetConnectionSnapTransform(*Model, Move, lcMul(MovingClip->mModelWorld, Move), Context, nullptr));
	QVERIFY(Scope.Library->WaitForPieceData(Bar->mPieceData));
	QVERIFY(Model->EnsureAssetsReady());

	const std::optional<lcMatrix44> InsertCorrection = InsertPlacement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert);
	const std::optional<lcMatrix44> DragCorrection = DragPlacement.GetConnectionSnapTransform(*Model, Move, lcMul(MovingClip->mModelWorld, Move), Context, nullptr);
	QVERIFY(InsertCorrection && DragCorrection);
	const lcMatrix44 Seated = lcMul(Insert.Transform, *InsertCorrection);
	QVERIFY(lcLengthSquared(lcMul31(Proposal, *DragCorrection) - Seated.GetTranslation()) < 0.001f);
	QVERIFY(lcLengthSquared(Seated.GetTranslation() - lcVector3(3, 0, 0)) < 0.001f);
	QVERIFY(fabsf(Seated[2].x) > 0.99f);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Window.SetTool(lcTool::Insert);
	lcView* View = Window.GetActiveView();
	View->SetSize(600, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(0, 0, 200), lcVector3(0, 0, 0), lcVector3(0, 1, 0));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);
	auto PointAt = [View](const lcVector3& Position)
	{
		const lcVector3 Point = View->ProjectPoint(Position);
		View->SetMousePosition(qRound(Point.x), qRound(Point.y));
	};

	// The authored bar extends past the test mesh and the clip has an open throat.
	PointAt(lcVector3(25, 2, 0));
	QVERIFY(!View->FindObjectUnderPointer(true, false).Object);
	const std::optional<lcPreviewInsertPieceInfo> ClipOnBar = UpdateInsertPreview(Window, View, Model, Clip);
	QVERIFY(HasConnectionPlacement(ClipOnBar));
	const lcMatrix44& ClipTransform = ClipOnBar->Transform;
	QVERIFY(fabsf(ClipTransform.GetTranslation().x - 25.0f) < 1.0f);
	QVERIFY(fabsf(ClipTransform.GetTranslation().y) < 0.001f);
	QVERIFY(fabsf(ClipTransform[2].x) > 0.99f);

	PointAt(lcVector3(26, 2, 0));
	QVERIFY(!View->FindObjectUnderPointer(true, false).Object);
	const std::optional<lcPreviewInsertPieceInfo> Following = UpdateInsertPreview(Window, View, Model, Clip);
	QVERIFY(HasConnectionPlacement(Following));
	QVERIFY(Following->Transform.GetTranslation().x > ClipTransform.GetTranslation().x + 0.3f);

	PointAt(lcVector3(26, 3.7f, 0));
	QVERIFY(HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Clip)));
	PointAt(lcVector3(26, 4.3f, 0));
	View->EndDrag(false);
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Clip)));
	PointAt(lcVector3(26, 3.7f, 0));
	QVERIFY(HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Clip)));
	PointAt(lcVector3(26, 4.3f, 0));
	const std::optional<lcPreviewInsertPieceInfo> Retained = UpdateInsertPreview(Window, View, Model, Clip);
	QVERIFY(HasConnectionPlacement(Retained));

	const lcPieceDataRef Unused = Scope.Library->AcquirePieceData("unused.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Unused && Scope.Library->WaitForPieceData(Unused));
	QVERIFY(!Unused->GetConnections().empty());
	QVERIFY(HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Clip)));

	QVERIFY(Scope.Library->WaitForPieceData(Late->mPieceData));
	lcConnection LateClip = Clip->GetConnections().front();
	const lcMatrix33 AlongBar = lcMatrix33FromAxisAngle(lcVector3(0, 1, 0), LC_PI * 0.5f);
	LateClip.Frame = lcMatrix44(AlongBar, lcVector3(20, 0, 0));
	Late->mPieceData->SetConnections(lcConnections{ LateClip });
	InsertPlacement.RefreshConnectionPlacement(*Model, Clip.Get());
	const std::optional<lcPreviewInsertPieceInfo> AfterPublication = UpdateInsertPreview(Window, View, Model, Clip);
	QVERIFY(HasConnectionPlacement(AfterPublication));
	QVERIFY(lcLengthSquared(AfterPublication->Transform.GetTranslation() - Retained->Transform.GetTranslation()) < 0.001f);

	LateClip.Frame.SetTranslation(lcVector3(81, 0, 0));
	Late->mPieceData->SetConnections(lcConnections{ LateClip });
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Clip)));
	Late->mPieceData->SetConnections(lcConnections());

	for (const lcVector3& Miss : { lcVector3(45, 0, 0), lcVector3(25, 6, 0) })
	{
		PointAt(Miss);
		View->EndDrag(false);
		QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Clip)));
	}

	PointAt(lcVector3(80, 2, 0));
	QVERIFY(!View->FindObjectUnderPointer(true, false).Object);
	View->EndDrag(false);
	const std::optional<lcPreviewInsertPieceInfo> BarInClip = UpdateInsertPreview(Window, View, Model, Bar->mPieceData);
	QVERIFY(HasConnectionPlacement(BarInClip));
	const lcMatrix44& BarTransform = BarInClip->Transform;
	QVERIFY(fabsf(BarTransform.GetTranslation().x - 80.0f) < 0.001f);
	QVERIFY(fabsf(BarTransform[0].z) > 0.99f);

	PointAt(lcVector3(85.5f, 0, 0));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(MovingClip));
	View->EndDrag(false);
	QVERIFY(HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Bar->mPieceData)));

	PointAt(lcVector3(160, 0, 0));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Model->GetPieces()[3].get()));
	View->EndDrag(false);
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Bar->mPieceData)));

	Camera.SetViewpoint(lcVector3(160, -200, 0), lcVector3(160, 0, 0), lcVector3(0, 0, 1));
	View->SetCamera(&Camera, true);
	PointAt(lcVector3(160, 0, 0));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Model->GetPieces()[3].get()));
	View->EndDrag(false);
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Bar->mPieceData)));
	Camera.SetViewpoint(lcVector3(0, 0, 200), lcVector3(0, 0, 0), lcVector3(0, 1, 0));
	View->SetCamera(&Camera, true);

	PointAt(lcVector3(80, 2, 0));
	Blocker->SetHidden(false);
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Blocker));
	View->EndDrag(false);
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Bar->mPieceData)));
	Blocker->SetHidden(true);

	const lcVector3 Screen = View->ProjectPoint(lcVector3(3, 0, 0));
	View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));

	const lcPieceDataRef Plain = Scope.Library->AcquirePieceData("plain.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Plain && Scope.Library->WaitForPieceData(Plain));
	Window.SetInsertPieceData(Plain.Get());
	View->UpdatePiecePreview();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPreviewInsertPieceInfo().front().Transform), lcMatrix33Identity()));

	Window.SetInsertPieceData(Clip.Get());
	View->OnMouseMove();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	const lcMatrix44 Preview = Model->GetPreviewInsertPieceInfo().front().Transform;
	QVERIFY(fabsf(Preview[2].x) > 0.99f);

	lcConnections Published = Bar->mPieceData->GetConnections();
	Bar->mPieceData->SetConnections(lcConnections());
	View->RefreshConnectionPlacement();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPreviewInsertPieceInfo().front().Transform), lcMatrix33Identity()));

	Bar->mPieceData->SetConnections(std::move(Published));
	View->RefreshConnectionPlacement();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPreviewInsertPieceInfo().front().Transform), lcMatrix33(Preview)));
	QVERIFY(lcLengthSquared(Preview.GetTranslation() - Seated.GetTranslation()) < 1.0f);

	// A palette drag uses the insert preview even with the Select tool active.
	Window.SetTool(lcTool::Select);
	Window.SetInsertPieceData(Clip.Get());
	Published = Bar->mPieceData->GetConnections();
	Bar->mPieceData->SetConnections(lcConnections());
	View->BeginDrag(lcDragState::Piece);
	View->OnMouseMove();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPreviewInsertPieceInfo().front().Transform), lcMatrix33Identity()));
	Bar->mPieceData->SetConnections(std::move(Published));
	View->RefreshConnectionPlacement();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPreviewInsertPieceInfo().front().Transform), lcMatrix33(Preview)));
	// Drop before the next scheduled asset update.
	Published = Bar->mPieceData->GetConnections();
	Bar->mPieceData->SetConnections(lcConnections());
	View->RefreshConnectionPlacement();
	Bar->mPieceData->SetConnections(std::move(Published));
	View->EndDrag(true);
	QCOMPARE(Model->GetPieces().size(), size_t(6));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPieces().back()->mModelWorld), lcMatrix33(Preview)));
	Model->UndoAction();

	Window.SetTool(lcTool::Insert);
	View->OnMouseMove();
	View->OnLeftButtonDown();
	View->OnLeftButtonUp();
	QCOMPARE(Model->GetPieces().size(), size_t(6));
	QVERIFY(lcMatrix33Similar(lcMatrix33(Model->GetPieces().back()->mModelWorld), lcMatrix33(Preview)));

	View->BeginDrag(lcDragState::Piece);
	Window.SetInsertPieceData(Plain.Get());
	View->UpdatePiecePreview();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().front().PieceData.Get(), Plain.Get());
	Window.SetInsertPieceData(Clip.Get());
	View->UpdatePiecePreview();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().front().PieceData.Get(), Clip.Get());
	View->EndDrag(false);

	Model->SetSelectionAndFocusAction({ Bar }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	PointAt(lcVector3(-30, 0, 0));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Bar));
	View->OnMouseMove();
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	PointAt(lcVector3(50, 0, 0));
	QVERIFY(!View->FindObjectUnderPointer(true, true).Object);
	View->OnMouseMove();
	QVERIFY(fabsf(Bar->mModelWorld[0].z) > 0.99f);
	QVERIFY(fabsf(Bar->mModelWorld.GetTranslation().x - 80.0f) < 0.001f);

	PointAt(lcVector3(130, 0, 0));
	View->OnMouseMove();
	QVERIFY(fabsf(Bar->mModelWorld[0].x) > 0.99f);
	View->StopTracking(false);
}

void lcModelInstanceTests::AxleConnectionPlacementThroughBore()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	// Use the authored 3705 and 4019 profiles with simple meshes that leave
	// the bore open and make the shaft easy to grab close to its end.
	const QByteArray Gear = "0 !LDCAD SNAP_CLEAR\n"
		"0 !LDCAD SNAP_CYL [gender=F] [caps=none] [secs=A 6 20] [center=true] [slide=true] [ori=1 0 0 0 0 1 0 -1 0]\n";
	const std::map<QString, QByteArray> Files = {
		{ "parts/4019.dat", "0 Gear with an open bore\n"
			"4 16 -20 -20 -10 20 -20 -10 20 -5 -10 -20 -5 -10\n"
			"4 16 -20 5 -10 20 5 -10 20 20 -10 -20 20 -10\n"
			"4 16 -20 -5 -10 -5 -5 -10 -5 5 -10 -20 5 -10\n"
			"4 16 5 -5 -10 20 -5 -10 20 5 -10 5 5 -10\n" },
		{ "parts/3705.dat", "0 Axle\n"
			"4 16 -40 -3 -3 40 -3 -3 40 3 -3 -40 3 -3\n"
			"0 !LDCAD SNAP_CYL [gender=M] [caps=none] [secs=A 6 80] [center=true] [slide=true] [ori=0 -1 0 1 0 0 0 0 1]\n" },
		{ "parts/blocker.dat", "0 Solid plate\n4 16 -10 -10 0 10 -10 0 10 10 0 -10 10 0\n" },
		{ "shadow.bin", CreateAddonArchive("parts/4019.dat", Gear, 0100644, Gear.size(), false, false) }
	};
	for (const auto& [Name, Data] : Files)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Data), static_cast<qint64>(Data.size()));
	}

	QVERIFY(Scope.Library->Load(Directory.path(), false, false));
	lcModelInstanceTestStudProject ProjectScope;
	lcModel* Model = ProjectScope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 -60 0 1 0 0 0 1 0 0 0 1 4019.dat\n"
		"1 16 65 -60 0 1 0 0 0 1 0 0 0 1 3705.dat\n"
		"1 16 18 -76 -80 1 0 0 0 1 0 0 0 1 blocker.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &ProjectScope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(3));
	QVERIFY(Model->EnsureAssetsReady());
	lcPiece* Shaft = Model->GetPieces()[1].get();
	lcPiece* Blocker = Model->GetPieces()[2].get();
	Blocker->SetHidden(true);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 900);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(45, -200, 100), lcVector3(0, 0, 60), lcVector3(0, 0, 1));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);

	auto PointAt = [View](const lcVector3& Point)
	{
		const lcVector3 Screen = View->ProjectPoint(Point);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	};
	const lcVector3 Bore(0, 0, 60);
	const lcVector3 Axis(0, 1, 0);
	PointAt(Bore);
	QVERIFY(!View->RayTest(true, false).ObjectSection.Object);

	const std::optional<lcPreviewInsertPieceInfo> Preview = UpdateInsertPreview(Window, View, Model, Shaft->mPieceData);
	QVERIFY(HasConnectionPlacement(Preview));
	QVERIFY(lcLengthSquared(Preview->Transform.GetTranslation() - Bore) < 0.01f);
	QVERIFY(fabsf(lcDot(lcVector3(Preview->Transform[0]), Axis)) > 0.999f);

	// A surface behind the opening puts the proposed axle too far away for a nearby snap.
	// Both picks must seat it through the bore ray, including the second pick of the same pair.
	lcPlacementSolver Placement(View);
	Placement.SetInsertOptions(lcPlacementOptions{ Shaft->mPieceData, Shaft->GetColorIndex(), false, true, false });
	lcObjectRayTest BackgroundHit = View->RayTest(true, false);
	const lcVector3 RayDirection = lcNormalize(BackgroundHit.End - BackgroundHit.Start);
	BackgroundHit.Distance = lcDot(Bore - BackgroundHit.Start, RayDirection) + 150.0f;
	BackgroundHit.ObjectSection.Object = Blocker;
	BackgroundHit.PieceRayTest.Transform = lcMatrix44Translation(BackgroundHit.Start + BackgroundHit.Distance * RayDirection);
	BackgroundHit.PieceRayTest.Plane = lcVector3(0, 0, 1);
	for (int Pick = 0; Pick < 2; Pick++)
	{
		const std::optional<lcPlacementResult> Seat = Placement.GetInsertPlacement(BackgroundHit);
		QVERIFY(Seat && Seat->ResultMode == lcPlacementResultMode::Connection);
		QVERIFY(lcLengthSquared(Seat->PrimaryPiece.Transform.GetTranslation() - Bore) < 0.01f);
	}

	// Clip the next ray before the opening so only cursor retention can keep the axle seated.
	View->SetMousePosition(View->GetMouseX() + 2, View->GetMouseY());
	lcObjectRayTest Miss = View->RayTest(true, false);
	QVERIFY(!Miss.ObjectSection.Object);
	Miss.End = Miss.Start + lcNormalize(Miss.End - Miss.Start);
	const std::optional<lcPlacementResult> Retained = Placement.GetInsertPlacement(Miss);
	QVERIFY(Retained && Retained->ResultMode == lcPlacementResultMode::Connection);
	QVERIFY(lcLengthSquared(Retained->PrimaryPiece.Transform.GetTranslation() - Bore) < 0.01f);

	PointAt(Bore + lcVector3(0, 0, 10));
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Shaft->mPieceData)));

	Blocker->SetHidden(false);
	PointAt(Bore);
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Blocker));
	View->EndDrag(false);
	QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Shaft->mPieceData)));
	Blocker->SetHidden(true);

	const lcVector3 Eye(45, -200, 100);
	Camera.SetViewpoint(Bore + (Eye - Bore) * 0.3f, Bore, lcVector3(0, 0, 1));
	View->SetCamera(&Camera, true);
	const lcVector3 NearRim = Bore + lcVector3(0, 0, 3.5f);
	PointAt(NearRim);
	View->EndDrag(false);
	QVERIFY(HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Shaft->mPieceData)));
	Camera.SetViewpoint(Eye, Bore, lcVector3(0, 0, 1));
	View->SetCamera(&Camera, true);

	PointAt(lcVector3(29, -3, 60));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Shaft));
	Model->SetSelectionAndFocusAction({ Shaft }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	View->OnMouseMove();
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());

	PointAt(Bore);
	View->OnMouseMove();
	QVERIFY(fabsf(lcDot(lcVector3(Shaft->mModelWorld[0]), Axis)) > 0.999f);
	const lcVector3 Offset = Shaft->mModelWorld.GetTranslation() - Bore;
	QVERIFY(lcLengthSquared(lcCross(Offset, Axis)) < 0.01f);
	QVERIFY(fabsf(lcDot(Offset, Axis)) <= 30.01f);
	View->StopTracking(false);
}

void lcModelInstanceTests::SetLogicalViewSize(lcView* View, int Width, int Height)
{
	// Match lcViewWidget::resizeGL so the drag point stays clear of the scaled move handles.
	const float Scale = View->GetUIScale();
	View->SetSize(qRound(Width * Scale), qRound(Height * Scale));
}

void lcModelInstanceTests::TechnicPinConnectionPlacementThroughBore()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	// Use the authored alias, axle-pin profile, and seven-hole grid with
	// simple geometry that keeps the bores open to the picking ray.
	QByteArray Brick = "0 Technic Brick 1 x 8 with Holes\n"
		"0 !LDCAD SNAP_INCL [ref=connhole.dat] [pos=0 10 0] [ori=1 0 0 0 0 1 0 -1 0] [grid=C 7 1 20 0]\n";
	for (int Face : { -10, 10 })
	{
		auto Quad = [&Brick, Face](int Left, int Right, int Top, int Bottom)
		{
			const QByteArray X1 = QByteArray::number(Left), X2 = QByteArray::number(Right);
			const QByteArray Y1 = QByteArray::number(Top), Y2 = QByteArray::number(Bottom), Z = QByteArray::number(Face);
			Brick += "4 16 " + X1 + ' ' + Y1 + ' ' + Z + ' ' + X2 + ' ' + Y1 + ' ' + Z + ' ' +
				X2 + ' ' + Y2 + ' ' + Z + ' ' + X1 + ' ' + Y2 + ' ' + Z + '\n';
		};

		Quad(-80, 80, 0, 4);
		Quad(-80, 80, 16, 24);
		Quad(-80, -66, 4, 16);
		for (int X = -60; X < 60; X += 20)
			Quad(X + 6, X + 14, 4, 16);
		Quad(66, 80, 4, 16);
	}

	Brick += "4 16 -80 0 -10 -80 0 10 80 0 10 80 0 -10\n";

	const QByteArray Hole = "0 !LDCAD SNAP_CYL [id=connhole] [gender=F] [caps=none] [secs=R 8 2 R 6 16 R 8 2] [center=true] [slide=true]\n";
	const std::map<QString, QByteArray> Files = {
		{ "parts/3702.dat", Brick },
		{ "parts/6562.dat", "0 =Technic Axle Pin\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3749.dat\n" },
		{ "parts/3705.dat", "0 Technic Axle 4\n"
			"4 16 -40 -3 -3 40 -3 -3 40 3 -3 -40 3 -3\n"
			"0 !LDCAD SNAP_CYL [gender=M] [caps=none] [secs=A 6 80] [center=true] [slide=true] [ori=0 -1 0 1 0 0 0 0 1]\n" },
		{ "parts/3749.dat", "0 Technic Axle Pin\n"
			"4 16 -20 -4 -4 20 -4 -4 20 4 -4 -20 4 -4\n"
			"0 !LDCAD SNAP_CLEAR\n"
			"0 !LDCAD SNAP_CYL [gender=M] [caps=none] [secs=L_ 6.25 2 R 6 16 R 8 2 A 6 20] [center=true] [slide=true] [ori=0 -1 0 1 0 0 0 0 1]\n" },
		{ "shadow.bin", CreateAddonArchive("p/connhole.dat", Hole, 0100644, Hole.size(), false, false) }
	};
	for (const auto& [Name, Data] : Files)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Data), static_cast<qint64>(Data.size()));
	}

	QVERIFY(Scope.Library->Load(Directory.path(), false, false));
	lcModelInstanceTestStudProject ProjectScope;
	lcModel* Model = ProjectScope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 -60 0 1 0 0 0 1 0 0 0 1 3702.dat\n"
		"1 16 105 -50 0 1 0 0 0 1 0 0 0 1 6562.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &ProjectScope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QVERIFY(Model->EnsureAssetsReady());
	lcPiece* Pin = Model->GetPieces()[1].get();
	const std::vector<lcConnection>& Pins = Pin->mPieceData->GetConnections();
	const std::vector<lcConnection>& Holes = Model->GetPieces()[0]->mPieceData->GetConnections();
	QCOMPARE(Pins.size(), size_t(1));
	QCOMPARE(Holes.size(), size_t(7));
	QVERIFY(Pins.front().IsCompatibleWith(Holes.front()));
	const lcPieceDataRef Axle = Scope.Library->AcquirePieceData("3705.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Axle && Scope.Library->WaitForPieceData(Axle));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	SetLogicalViewSize(View, 1200, 900);
	lcCamera Camera(true);
	Camera.SetProjection(lcCameraProjection::Orthographic);
	const lcVector3 Bore(20, 0, 50);

	auto PointAt = [View](const lcVector3& Point)
	{
		const lcVector3 Screen = View->ProjectPoint(Point);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	};
	auto CheckSeat = [&Bore](const lcMatrix44& Transform, float Side, bool AxleOutside)
	{
		const lcVector3 Shoulder = Bore + lcVector3(0, Side * 10.0f, 0);
		const lcVector3 Position = Transform.GetTranslation();
		QVERIFY2(lcLengthSquared(Position - Shoulder) < 0.01f,
			qPrintable(QStringLiteral("Expected side %1, got position (%2, %3, %4)").arg(Side).arg(Position.x).arg(Position.y).arg(Position.z)));
		const float AxleDirection = AxleOutside ? Side : -Side;
		QVERIFY(AxleDirection * Transform[0].y > 0.999f);
	};

	for (float Side : { 1.0f, -1.0f })
	{
		Camera.SetViewpoint(Bore + lcVector3(25, Side * 240, 30), Bore, lcVector3(0, 0, 1));
		View->SetCamera(&Camera, true);
		PointAt(Bore);
		QVERIFY(!View->RayTest(true, false).ObjectSection.Object);

		View->EndDrag(false);
		const std::optional<lcPreviewInsertPieceInfo> Preview = UpdateInsertPreview(Window, View, Model, Pin->mPieceData);
		QVERIFY(HasConnectionPlacement(Preview));
		// With no grabbed end, the round pin seats in the bore.
		CheckSeat(Preview->Transform, Side, true);

		View->EndDrag(false);
		const std::optional<lcPreviewInsertPieceInfo> AxlePreview = UpdateInsertPreview(Window, View, Model, Axle);
		QVERIFY(HasConnectionPlacement(AxlePreview));
		const lcMatrix44 AxleTransform = AxlePreview->Transform;
		QVERIFY(lcLengthSquared(AxleTransform.GetTranslation() - Bore) < 0.1f);
		QVERIFY(fabsf(AxleTransform[0].y) > 0.999f);

		const lcPlacementConnectionSnapContext SlideContext{
			lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
			lcVector2(200, 200), lcVector3(0, 0, -1), Model->GetPieces()[0].get(), true
		};
		lcPlacementPieceInfo Slide{ AxlePreview->PieceData.Get(), AxlePreview->Transform, AxlePreview->ColorIndex };
		const lcVector3 SlidPosition = Bore + lcVector3(0, Side * 17.0f, 0);
		Slide.Transform.SetTranslation(SlidPosition + lcVector3(0, 0, 1));
		lcPlacementSolver Placement(nullptr);
		const std::optional<lcMatrix44> Correction = Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Slide.Transform, SlideContext, &Slide);
		QVERIFY(Correction);
		QVERIFY(lcLengthSquared(lcMul31(Slide.Transform.GetTranslation(), *Correction) - SlidPosition) < 0.01f);
	}

	PointAt(lcVector3(122, -4, 50));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Pin));
	Model->SetSelectionAndFocusAction({ Pin }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	View->OnMouseMove();
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	QVERIFY(View->ShouldDrawInsertPreview());
	PointAt(Bore);
	View->OnMouseMove();
	// Dragging from the axle half gives that end priority.
	CheckSeat(Pin->mModelWorld, -1.0f, false);
	View->StopTracking(false);

	// The solid top obscures the side openings from above.
	for (float Side : { 0.0f, 25.0f, -25.0f })
	{
		Camera.SetViewpoint(Bore + lcVector3(0, Side, 240), Bore, lcVector3(0, 1, 0));
		View->SetCamera(&Camera, true);
		PointAt(Bore);
		QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Model->GetPieces()[0].get()));
		View->EndDrag(false);
		QVERIFY(!HasConnectionPlacement(UpdateInsertPreview(Window, View, Model, Pin->mPieceData)));
	}
}

void lcModelInstanceTests::TerminalStudPlacement()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	const QByteArray Shadow = "0 !LDCAD SNAP_CLEAR\n"
		"0 !LDCAD SNAP_CYL [gender=F] [caps=one] [secs=R 6 4] [pos=0 8 0] [grid=C 2 C 2 20 20]\n"
		"0 !LDCAD SNAP_CYL [gender=M] [caps=one] [secs=R 6 4.5 R 4 104.5 R 7.5 3 R 6 4] [slide=true]\n";
	const std::map<QString, QByteArray> Files = {
		{ "parts/98549.dat", "0 Bar with terminal stud\n"
			"4 16 -20 8 -20 20 8 -20 20 8 20 -20 8 20\n"
			"4 16 -6 -116 -6 -6 -116 6 6 -116 6 6 -116 -6\n" },
		{ "parts/3005.dat", "0 Brick with square receiver\n"
			"4 16 -10 24 -10 10 24 -10 10 24 10 -10 24 10\n"
			"4 16 -10 0 -10 -10 0 10 10 0 10 10 0 -10\n"
			"0 !LDCAD SNAP_CYL [gender=F] [secs=S 6 20] [pos=0 24 0]\n" },
		{ "parts/clip.dat", "0 Clip\n"
			"4 16 -5 -5 0 5 -5 0 5 5 0 -5 5 0\n"
			"0 !LDCAD SNAP_CLP [radius=4] [length=4] [center=true] [slide=true]\n" },
		{ "shadow.bin", CreateAddonArchive("parts/98549.dat", Shadow, 0100644, Shadow.size(), false, false) }
	};
	for (const auto& [Name, Data] : Files)
	{
		QFile File(Directory.filePath(Name));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Data), static_cast<qint64>(Data.size()));
	}
	QVERIFY(Scope.Library->Load(Directory.path(), false, false));
	const lcPieceDataRef Clip = Scope.Library->AcquirePieceData("clip.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Clip && Scope.Library->WaitForPieceData(Clip));

	lcModelInstanceTestStudProject ProjectScope;
	lcModel* Model = ProjectScope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 98549.dat\n"
		"1 16 -80 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 120 0 0 0 -1 0 1 0 0 0 0 1 98549.dat\n"
		"1 16 0 -114 0 1 0 0 0 1 0 0 0 1 clip.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &ProjectScope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(4));
	const lcResult<void> Ready = Model->EnsureAssetsReady();
	QVERIFY2(Ready, Ready ? "" : qPrintable(Ready.error()));

	lcPiece* Bar = Model->GetPieces()[0].get();
	lcPiece* Brick = Model->GetPieces()[1].get();
	lcPiece* RotatedBar = Model->GetPieces()[2].get();
	lcPiece* TipClip = Model->GetPieces()[3].get();
	TipClip->SetHidden(true);
	const lcConnections& Connections = Bar->mPieceData->GetConnections();
	QCOMPARE(Connections.size(), size_t(6));
	const lcConnection& Shaft = Connections[4];
	const lcConnection& Tip = Connections[5];
	QCOMPARE(std::get<lcCylinderConnection>(Shaft.Shape).Sections.size(), size_t(3));
	QCOMPARE(Shaft.GetAxialReach(), 112.0f);
	const lcCylinderConnection& Stud = std::get<lcCylinderConnection>(Tip.Shape);
	QCOMPARE(Stud.Sections.size(), size_t(1));
	QVERIFY(Stud.StudType == lcStudType::Male);
	QCOMPARE(Tip.GetAxialReach(), 4.0f);
	QCOMPARE(Tip.Frame.GetTranslation().z, 112.0f);

	lcConnection Invalid = Shaft;
	lcCylinderConnection& Cylinder = std::get<lcCylinderConnection>(Invalid.Shape);
	Cylinder.Sections.push_back(Stud.Sections.front());
	Cylinder.Caps = lcCylinderConnection::CylinderCaps::Both;
	QVERIFY(!Invalid.ExtractTerminalStud());
	Cylinder.Caps = lcCylinderConnection::CylinderCaps::A;
	Cylinder.Sections.back().Length = 4.5f;
	QVERIFY(!Invalid.ExtractTerminalStud());
	QCOMPARE(Cylinder.Sections.size(), size_t(4));

	Cylinder.Sections.back().Length = 4.0f;
	Cylinder.Centered = true;
	const std::optional<lcConnection> CenteredTip = Invalid.ExtractTerminalStud();
	QVERIFY(CenteredTip);
	QCOMPARE(CenteredTip->Frame.GetTranslation().z, 54.0f);
	QCOMPARE(Invalid.Frame.GetTranslation().z, -2.0f);
	QCOMPARE(Invalid.GetAxialReach(), 56.0f);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(-40, 0, 420), lcVector3(-40, 0, 0), lcVector3(0, 1, 0));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);
	const auto PointAt = [View](const lcVector3& Position)
	{
		const lcVector3 Screen = View->ProjectPoint(Position);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	};

	Window.SetTool(lcTool::Insert);
	PointAt(lcVector3(2, 0, 116));
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Bar));
	const std::optional<lcPreviewInsertPieceInfo> Preview = UpdateInsertPreview(Window, View, Model, Brick->mPieceData);
	QVERIFY(Preview);
	const lcVector3 Seated(0, 0, 136);
	QVERIFY(lcLength(Preview->Transform.GetTranslation() - Seated) < 0.01f);

	Model->SetSelectionAndFocusAction({ Brick }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	lcPlacementSolver Drag(View);
	const lcPlacementOptions Options{ Brick->mPieceData, lcGetColorIndex(16), false, true, false };
	Drag.BeginDrag(Brick, Brick->mModelWorld, lcVector3(-3, 0, 0), std::nullopt, Options);
	PointAt(lcVector3(5, 0, 116));
	const std::optional<lcPlacementResult> Dragged = Drag.GetDragPlacement(View->RayTest(true, true));
	QVERIFY(Dragged);
	QVERIFY(Dragged->ResultMode == lcPlacementResultMode::Connection);
	QVERIFY(lcLength(Dragged->PrimaryPiece.Transform.GetTranslation() - Seated) < 0.01f);
	Brick->SetPosition(Seated, Model->GetCurrentStep(), false);
	Brick->UpdatePosition(Model->GetCurrentStep());
	Brick->SetSelected(false);

	const auto Snap = [&](const lcPiece* Target, const lcPieceDataRef& Part, const lcVector3& Position)
	{
		const lcMatrix44& TargetTransform = Target->mModelWorld;
		const lcPlacementConnectionSnapContext Context{
			lcMul(lcMul(lcMatrix44AffineInverse(TargetTransform), lcMatrix44Translation(lcVector3(0, 0, -200))),
				lcMatrix44Ortho(-100, 100, -100, 100, 1, 300)),
			lcVector2(200, 200), -lcVector3(TargetTransform[2]), Target, true
		};
		const lcPlacementPieceInfo Insert{ Part.Get(), lcMul(lcMatrix44Translation(Position), TargetTransform), lcGetColorIndex(16) };
		lcPlacementSolver Placement(nullptr);
		return Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert);
	};

	QVERIFY(!Snap(Bar, Brick->mPieceData, Seated + lcVector3(2, 0, 0)));
	const std::optional<lcMatrix44> Rotated = Snap(RotatedBar, Brick->mPieceData, Seated + lcVector3(2, 0, 0));
	QVERIFY(Rotated);
	QVERIFY(lcLength(Rotated->GetTranslation() + 2.0f * lcVector3(RotatedBar->mModelWorld[0])) < 0.01f);
	QVERIFY(Snap(Bar, Clip, lcVector3(2, 0, 60)));

	lcConnections ClipConnections = Clip->GetConnections();
	QCOMPARE(ClipConnections.size(), size_t(1));
	std::get<lcClipConnection>(ClipConnections.front().Shape).Radius = 6.0f;
	Clip->SetConnections(std::move(ClipConnections));
	QVERIFY(Snap(RotatedBar, Clip, lcVector3(2, 0, 114)));
	QVERIFY(!Snap(Bar, Clip, lcVector3(2, 0, 114)));
	Brick->SetHidden(true);
	QVERIFY(Snap(Bar, Brick->mPieceData, Seated + lcVector3(2, 0, 0)));
	TipClip->SetHidden(false);
	QVERIFY(!Snap(Bar, Brick->mPieceData, Seated + lcVector3(2, 0, 0)));
}

void lcModelInstanceTests::StudDragAcceptance_data()
{
	QTest::addColumn<QByteArray>("TargetMatrix");
	QTest::addColumn<float>("GrabOffset");
	QTest::addColumn<float>("TargetHeight");
	QTest::addColumn<bool>("ExpectSnap");
	QTest::addColumn<QString>("Finish");

	QTest::newRow("grab-at-end") << QByteArray("1 0 0 0 1 0 0 0 1") << 18.0f << 0.0f << true << QStringLiteral("undo");
	QTest::newRow("anchor-near-stud-with-no-hit") << QByteArray("1 0 0 0 1 0 0 0 1") << -18.0f << 0.0f << true << QStringLiteral("cancel");
	QTest::newRow("tilted-target-without-snap-preserves-rotation") << QByteArray("0.866025 -0.5 0 0.5 0.866025 0 0 0 1") << 18.0f << 0.0f << false << QStringLiteral("cancel");
	QTest::newRow("release-stud-snap") << QByteArray("1 0 0 0 1 0 0 0 1") << -18.0f << 0.0f << true << QStringLiteral("release");
	QTest::newRow("tilted-target-rotates-on-snap") << QByteArray("0.866025 -0.5 0 0.5 0.866025 0 0 0 1") << 18.0f << 0.0f << true << QStringLiteral("release");
	QTest::newRow("raised-snap-retains-depth-beyond-edge") << QByteArray("1 0 0 0 1 0 0 0 1") << 18.0f << 24.0f << true << QStringLiteral("cross-edge");
	QTest::newRow("raised-snap-revalidates-over-lower-face") << QByteArray("1 0 0 0 1 0 0 0 1") << 18.0f << 24.0f << true << QStringLiteral("lower-face");
	QTest::newRow("mixed-orientations-try-tilted-pose") << QByteArray("0.866025 -0.5 0 0.5 0.866025 0 0 0 1") << 18.0f << 0.0f << true << QStringLiteral("mixed-orientation");
}

void lcModelInstanceTests::StudDragAcceptance()
{
	QFETCH(QByteArray, TargetMatrix);
	QFETCH(float, GrabOffset);
	QFETCH(float, TargetHeight);
	QFETCH(bool, ExpectSnap);
	QFETCH(QString, Finish);

	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	const bool MixedOrientation = Finish == QStringLiteral("mixed-orientation");
	const bool LowerFace = Finish == QStringLiteral("lower-face");
	QByteArray ModelData = "1 16 0 " + QByteArray::number(-TargetHeight) + " 0 " + TargetMatrix + " 3005.dat\n"
		"1 16 -80 -24 0 1 0 0 0 1 0 0 0 1 3004.dat\n";

	if (MixedOrientation)
		ModelData += "1 16 -160 -24 0 " + TargetMatrix + " 3005.dat\n";
	if (LowerFace)
		ModelData += "1 16 20 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n";

	QBuffer Buffer(&ModelData);
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), MixedOrientation || LowerFace ? size_t(3) : size_t(2));
	lcPiece* Moving = Model->GetPieces()[1].get();
	QVERIFY(!Moving->mPieceData->GetConnections().empty());
	QVERIFY(Model->EnsureAssetsReady());

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	SetLogicalViewSize(View, 1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(-40, 0, 420), lcVector3(-40, 0, 0), lcVector3(0, 1, 0));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);
	std::vector<lcObject*> Selection { Moving };
	if (MixedOrientation)
		Selection.push_back(Model->GetPieces()[2].get());
	Model->SetSelectionAndFocusAction(Selection, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	Window.SetMoveXYSnapIndex(9);
	Window.SetMoveZSnapIndex(0);

	const lcMatrix44 Start = Moving->mModelWorld;
	auto PointAt = [View](const lcVector3& Point)
	{
		const lcVector3 Screen = View->ProjectPoint(Point);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	};

	PointAt(lcVector3(-80.0f + GrabOffset, 7, 24));
	View->OnMouseMove();
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Moving));
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	QVERIFY(View->ShouldDrawInsertPreview());

	PointAt(lcVector3(ExpectSnap ? -10.0f + GrabOffset : -8.0f, 7, TargetHeight));
	QCOMPARE(View->FindObjectUnderPointer(true, true).Object != nullptr, GrabOffset > 0.0f);
	View->OnMouseMove();
	const lcMatrix44 Target = Model->GetPieces()[0]->mModelWorld;
	const lcVector3 Seated = lcMul31(lcVector3(-10, 0, 24), Target);
	const lcVector3 Actual = Moving->mModelWorld.GetTranslation();
	QVERIFY2((lcLength(Actual - Seated) < 0.01f) == ExpectSnap,
		qPrintable(QStringLiteral("Unexpected placement (%1, %2, %3)").arg(Actual.x).arg(Actual.y).arg(Actual.z)));
	QVERIFY(lcMatrix33Similar(lcMatrix33(ExpectSnap ? Target : Start), lcMatrix33(Moving->mModelWorld)));

	if (Finish == QStringLiteral("release"))
	{
		PointAt(lcVector3(90, 40, 0));
		View->OnMouseMove();
		QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - Seated) > 20.0f);
		QVERIFY(lcMatrix33Similar(lcMatrix33(Start), lcMatrix33(Moving->mModelWorld)));
	}

	if (Finish == QStringLiteral("cross-edge"))
	{
		PointAt(lcVector3(11, 7, TargetHeight));
		QVERIFY(!View->FindObjectUnderPointer(true, true).Object);
		View->OnMouseMove();
		QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - Seated) < 0.01f);
	}

	if (LowerFace)
	{
		PointAt(lcVector3(11, 7, 0));
		QCOMPARE(View->FindObjectUnderPointer(true, true).Object, static_cast<lcObject*>(Model->GetPieces()[2].get()));
		View->OnMouseMove();
		QVERIFY(Moving->mModelWorld.GetTranslation().z < Seated.z - 8.0f);
	}

	if (Finish != QStringLiteral("undo"))
		View->StopTracking(false);
	else
	{
		View->OnLeftButtonUp();
		QVERIFY(lcLength(Model->GetPieces()[1]->mModelWorld.GetTranslation() - Seated) < 0.01f);
		Model->UndoAction();
	}

	QVERIFY(!View->IsTracking());
	QVERIFY(lcLength(Model->GetPieces()[1]->mModelWorld.GetTranslation() - Start.GetTranslation()) < 0.01f);
}

void lcModelInstanceTests::ConnectedSelectionModes()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	QTemporaryFile File(QDir::temp().filePath("leocad-connections-XXXXXX.mpd"));
	QVERIFY(File.open());
	const QByteArray Contents =
		"0 FILE main.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 0 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 0 -40 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
		"1 16 0 -72 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 0 -72.5 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"0 FILE child.ldr\n"
		"1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3005.dat\n";
	QCOMPARE(File.write(Contents), Contents.size());
	File.close();

	lcModelInstanceTestStudProject Scope;
	QVERIFY(Scope.Current.Load(File.fileName()));
	lcModel* Model = Scope.Current.GetMainModel();
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	QCOMPARE(Pieces.size(), size_t(5));
	QVERIFY(Pieces[2]->mPieceData->IsModel());
	Pieces[0]->SetSelected(true);
	Pieces[3]->SetHidden(true);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);

	lcModel* Child = Pieces[2]->mPieceData->GetModel();
	lcPiece* ChildPiece = Child->GetPieces().front().get();
	const lcVector3 FinalPosition = ChildPiece->GetWorldMatrixAtStep(LC_STEP_MAX).GetTranslation();
	const lcVector3 EarlyPosition = FinalPosition + lcVector3(100, 0, 0);
	ChildPiece->SetPosition(EarlyPosition, 1, true);
	ChildPiece->SetPosition(FinalPosition, 2, true);
	Child->SetCurrentStep(1, false);
	QVERIFY(ChildPiece->mModelWorld.GetTranslation() == EarlyPosition);

	Window.HandleCommand(LC_EDIT_SELECTION_ADJACENT);
	QCOMPARE(Window.GetSelectionMode(), lcSelectionMode::Adjacent);
	QVERIFY(!Pieces[1]->IsSelected());

	Model->SetSelectionAndFocusAction({}, Pieces[0].get(), LC_PIECE_SECTION_POSITION, Window.GetSelectionMode());
	QVERIFY(Pieces[0]->IsSelected());
	QVERIFY(Pieces[1]->IsSelected());
	QVERIFY(!Pieces[2]->IsSelected());

	Model->SetSelectionAndFocusAction({}, Pieces[2].get(), LC_PIECE_SECTION_POSITION, Window.GetSelectionMode());
	QVERIFY(!Pieces[0]->IsSelected());
	QVERIFY(Pieces[1]->IsSelected());
	QVERIFY(Pieces[2]->IsSelected());
	QVERIFY(!Pieces[3]->IsSelected());
	QVERIFY(!Pieces[4]->IsSelected());

	Window.HandleCommand(LC_EDIT_SELECTION_CONNECTED);
	QCOMPARE(Window.GetSelectionMode(), lcSelectionMode::Connected);
	QVERIFY(!Pieces[0]->IsSelected());

	Model->SetSelectionAndFocusAction({}, Pieces[0].get(), LC_PIECE_SECTION_POSITION, Window.GetSelectionMode());
	QVERIFY(Pieces[0]->IsSelected());
	QVERIFY(Pieces[1]->IsSelected());
	QVERIFY(Pieces[2]->IsSelected());
	QVERIFY(!Pieces[3]->IsSelected());
	QVERIFY(!Pieces[4]->IsSelected());
	QVERIFY(ChildPiece->mModelWorld.GetTranslation() == EarlyPosition);
}

void lcModelInstanceTests::SubmodelConnectionPlacement()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));
	QTemporaryFile File(QDir::temp().filePath("leocad-snap-XXXXXX.mpd"));
	QVERIFY(File.open());
	File.write("0 FILE main.ldr\n"
			   "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
			   "1 16 0 -16 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
			   "1 16 60 -16 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
			   "0 FILE child.ldr\n"
			   "1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
			   "1 16 0 -32 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	File.close();

	lcModelInstanceTestStudProject Scope;
	QVERIFY(Scope.Current.Load(File.fileName()));
	lcModel* Model = Scope.Current.GetMainModel();
	Model->WaitForAssets();
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	QCOMPARE(Pieces.size(), size_t(3));
	lcModel* Child = Pieces[1]->mPieceData->GetModel();
	QVERIFY(Child);
	lcPiece* Top = Child->GetPieces().back().get();
	Top->SetPosition(lcVector3(100, 0, 32), 1, true);
	Top->SetPosition(lcVector3(0, 0, 32), 2, true);
	Child->SetCurrentStep(1, false);

	lcPlacementSolver Placement(nullptr);
	const auto Snap = [&](size_t Target, float X, float Z, size_t Source)
	{
		const lcPlacementConnectionSnapContext Context
		{
			lcMul(lcMatrix44Translation(lcVector3(0, 0, -120)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 240)),
			lcVector2(600, 600), lcVector3(0, 0, -1), Pieces[Target].get(), true
		};
		const lcPlacementPieceInfo Insert{ Pieces[Source]->mPieceData.Get(), lcMatrix44Translation(lcVector3(X + 1, 0, Z)), gDefaultColor };
		return Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert);
	};

	QVERIFY(Snap(1, 0, 72, 0));
	QVERIFY(Snap(2, 60, 72, 0));
	QVERIFY(!Snap(0, 0, 24, 0)); // Occupied by the child.
	QVERIFY(!Snap(1, 0, 48, 0)); // Occupied inside the child.
	QVERIFY(Top->mModelWorld.GetTranslation() == lcVector3(100, 0, 32));

	// The lower receiver of an inserted child is 16 units below its origin.
	QVERIFY(Snap(2, 60, 64, 1));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Child, false);
	Top->SetSelected(true);
	Child->HideSelectedPieces();
	QVERIFY(!Placement.IsConnectionPlacementCurrent(*Model, Pieces[1]->mPieceData.Get()));
	QVERIFY(Snap(2, 60, 48, 0));
	QVERIFY(!Snap(2, 60, 72, 0));
}

void lcModelInstanceTests::ConnectedSelectionExternalProject()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile Child(Directory.filePath("child.ldr"));
	QVERIFY(Child.open(QIODevice::WriteOnly));
	Child.write("0 Child\n1 16 0 -8 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	Child.close();

	QFile Parent(Directory.filePath("main.ldr"));
	QVERIFY(Parent.open(QIODevice::WriteOnly));
	Parent.write("0 Main\n"
				 "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
				 "1 16 0 -16 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
				 "1 16 0 -48 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	Parent.close();

	lcModelInstanceTestStudProject Scope;
	QVERIFY(Scope.Current.Load(Parent.fileName()));
	lcModel* Model = Scope.Current.GetMainModel();
	Model->WaitForAssets();
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	QCOMPARE(Pieces.size(), size_t(3));
	QVERIFY(Pieces[1]->mPieceData->IsProject());
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);

	Model->SetSelectionAndFocusAction({}, Pieces[0].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Adjacent);
	QVERIFY(Pieces[1]->IsSelected());
	QVERIFY(!Pieces[2]->IsSelected());
	Model->SetSelectionAndFocusAction({}, Pieces[0].get(), LC_PIECE_SECTION_POSITION, lcSelectionMode::Connected);
	QVERIFY(Pieces[1]->IsSelected());
	QVERIFY(Pieces[2]->IsSelected());
}

void lcModelInstanceTests::StudDragOccupiedContact()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	Project Project;
	lcModel* Model = Project.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"1 16 30 -24 -10 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 100 -24 -10 1 0 0 0 1 0 0 0 1 3004.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Project));
	QCOMPARE(Model->GetPieces().size(), size_t(3));
	Model->GetPieces()[2]->SetSelected(true);

	const lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(1200, 1200), lcVector3(0, 0, -1), nullptr, false
	};
	lcPlacementSolver Placement(nullptr);
	const lcMatrix44 FirstMove = lcMatrix44Translation(lcVector3(-80, 0, 0));
	const lcMatrix44 StartTransform = Model->GetPieces()[2]->mModelWorld;
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, FirstMove, lcMul(StartTransform, FirstMove), Context, nullptr));

	const lcMatrix44 Move = lcMatrix44Translation(lcVector3(-100, 0, 0));
	const std::optional<lcMatrix44> FreePair = Placement.GetConnectionSnapTransform(*Model, Move, lcMul(StartTransform, Move), Context, nullptr);
	QVERIFY(FreePair);
	QVERIFY(lcLength(FreePair->GetTranslation()) < 0.001f);
}

void lcModelInstanceTests::StudDragIncludesSelectedPieceOutsideStep()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	Project Project;
	lcModel* Model = Project.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 100 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Project));
	QCOMPARE(Model->GetPieces().size(), size_t(2));

	lcPiece* Moving = Model->GetPieces()[1].get();
	Moving->SetStepShow(Model->GetCurrentStep() + 1);
	Moving->SetSelected(true);
	QVERIFY(!Moving->IsVisible(Model->GetCurrentStep()));

	const lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(600, 600), lcVector3(0, 0, -1), Model->GetPieces()[0].get(), true
	};
	const lcMatrix44 Proposed = lcMatrix44Translation(lcVector3(-99, 0, 0));
	lcPlacementSolver Placement(nullptr);
	const lcMatrix44 ProposedAbsolute = lcMul(Moving->mModelWorld, Proposed);
	const std::optional<lcMatrix44> Correction = Placement.GetConnectionSnapTransform(*Model, Proposed, ProposedAbsolute, Context, nullptr);
	QVERIFY(Correction);
	QVERIFY(lcLengthSquared(Correction->GetTranslation() - lcVector3(-1, 0, 0)) < 0.001f);

	Moving->SetSelected(false);
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, Proposed, ProposedAbsolute, Context, nullptr));
}

void lcModelInstanceTests::BlindBoreRequiresVisibleOpening()
{
	const auto Parts = LoadStudFixtures();
	QCOMPARE(Parts.size(), size_t(4));
	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	lcPiece* Target = Model->GetPieces().front().get();

	lcConnection Pin;
	auto& Cylinder = std::get<lcCylinderConnection>(Pin.Shape);
	Cylinder.Sections.push_back({ lcCylinderConnection::SectionProfile::Round, 4.0f, 8.0f });
	Parts[1]->SetConnections({ Pin });
	Cylinder.Gender = lcConnectionGender::Female;
	Cylinder.Caps = lcCylinderConnection::CylinderCaps::B;
	Target->mPieceData->SetConnections({ Pin });

	lcPlacementConnectionSnapContext Context{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(600, 600), lcVector3(0, 0, -1), Target, true
	};
	Context.Cursor = lcVector2(300, 300);
	Context.PlacementRay = lcPlacementConnectionSnapRay{ lcVector3(0, 0, 99), lcVector3(0, 0, -100),
		lcVector3(0, 0, 8), 91, Target, false };
	lcPlacementPieceInfo Insert{ Parts[1].Get(), lcMatrix44Translation(lcVector3(0, 0, 8)), 16 };
	lcPlacementSolver Solver(nullptr);
	QVERIFY(!Solver.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));

	// The same pin still seats from the open end.
	Context.ViewDirection = lcVector3(0, 0, 1);
	Context.PlacementRay = lcPlacementConnectionSnapRay{ lcVector3(0, 0, -99), lcVector3(0, 0, 100),
		lcVector3(0, 0, 0), 107, Target, false };
	Insert.Transform = lcMatrix44Identity();
	QVERIFY(Solver.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));
}

void lcModelInstanceTests::ConnectionInsertionTracksEditorVisibility()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 0 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));

	lcPiece* Target = Model->GetPieces()[0].get();
	lcPiece* Occupant = Model->GetPieces()[1].get();
	const lcStep NextStep = Model->GetCurrentStep() + 1;
	Target->SetStepShow(NextStep);
	Occupant->SetStepShow(NextStep);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);

	const lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(600, 600), lcVector3(0, 0, -1), Target, true
	};
	const lcPlacementPieceInfo Insert{ Target->mPieceData.Get(), lcMatrix44Translation(lcVector3(0, 0, 24)), lcGetColorIndex(16) };
	lcPlacementSolver Placement(nullptr);
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));

	Model->SetSelectionAndFocusAction({ Target }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	QVERIFY(!Placement.IsConnectionPlacementCurrent(*Model, Insert.PieceData));
	QVERIFY(Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));

	Model->AddToSelectionAction({ Occupant });
	QVERIFY(!Placement.IsConnectionPlacementCurrent(*Model, Insert.PieceData));
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));

	Model->RemoveFromSelectionAction({ Occupant });
	QVERIFY(Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));

	Model->ClearSelectionAction();
	QVERIFY(!Placement.IsConnectionPlacementCurrent(*Model, Insert.PieceData));
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert));
}

void lcModelInstanceTests::ConnectionInsertionRefreshesAfterMergedMoves()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(1));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcPiece* Target = Model->GetPieces()[0].get();
	const lcPieceData* InsertData = Target->mPieceData.Get();
	Target->SetSelected(true);
	const lcModelTransformFlags Flags = lcModelTransformFlag::Checkpoint | lcModelTransformFlag::FirstMove;

	Model->MoveSelectedObjects(lcVector3(0, 10, 0), Flags, lcModelHistoryEditMerge::KeyboardMove);
	lcPlacementSolver Placement(nullptr);
	Placement.RefreshConnectionPlacement(*Model, InsertData);
	QVERIFY(Placement.IsConnectionPlacementCurrent(*Model, InsertData));

	Model->MoveSelectedObjects(lcVector3(0, 50, 0), Flags, lcModelHistoryEditMerge::KeyboardMove);
	QVERIFY(!Placement.IsConnectionPlacementCurrent(*Model, InsertData));
	Placement.RefreshConnectionPlacement(*Model, InsertData);
	QVERIFY(Placement.IsConnectionPlacementCurrent(*Model, InsertData));

	Model->UndoAction();
	QCOMPARE(Target->mModelWorld.GetTranslation().y, 0.0f);
	Model->RedoAction();
	QCOMPARE(Target->mModelWorld.GetTranslation().y, 60.0f);

	// A keyboard move after undo must start a new entry at the branch point.
	Model->MoveSelectedObjects(lcVector3(0, 20, 0), Flags, lcModelHistoryEditMerge::None);
	Model->UndoAction();
	QCOMPARE(Target->mModelWorld.GetTranslation().y, 60.0f);
	Model->MoveSelectedObjects(lcVector3(0, 10, 0), Flags, lcModelHistoryEditMerge::KeyboardMove);
	Model->UndoAction();
	QCOMPARE(Target->mModelWorld.GetTranslation().y, 60.0f);
	Model->RedoAction();
	QCOMPARE(Target->mModelWorld.GetTranslation().y, 70.0f);
}

void lcModelInstanceTests::StudDragShallowViewRetention()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	Project Project;
	lcModel* Model = Project.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
		"1 16 100 -48 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Project));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	Model->GetPieces()[1]->SetSelected(true);

	const lcVector3 Eye(-100, 0, 44);
	const lcVector3 Target(0, 0, 24);
	lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44LookAt(Eye, Target, lcVector3(0, 0, 1)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(600, 600), lcNormalize(Target - Eye), Model->GetPieces()[0].get(), true
	};

	lcPlacementSolver Placement(nullptr), OtherPlacement(nullptr);
	const lcMatrix44 InitialMove = lcMatrix44Translation(lcVector3(-100, 0, 0));
	const lcMatrix44 StartTransform = Model->GetPieces()[1]->mModelWorld;
	QVERIFY(Placement.GetConnectionSnapTransform(*Model, InitialMove, lcMul(StartTransform, InitialMove), Context, nullptr));
	Context.SurfacePiece = nullptr;
	Context.HasSurfaceHit = false;

	// Ten units along the mating plane exceed the camera-depth limit in this view.
	const lcMatrix44 AlongPlane = lcMatrix44Translation(lcVector3(-90, 0, 0));
	const lcMatrix44 AlongPlaneAbsolute = lcMul(StartTransform, AlongPlane);
	const std::optional<lcMatrix44> Retained = Placement.GetConnectionSnapTransform(*Model, AlongPlane, AlongPlaneAbsolute, Context, nullptr);
	QVERIFY(Retained);
	QVERIFY(lcLength(Retained->GetTranslation() - lcVector3(-10, 0, 0)) < 0.001f);

	QVERIFY(!OtherPlacement.GetConnectionSnapTransform(*Model, AlongPlane, AlongPlaneAbsolute, Context, nullptr));
	QVERIFY(Placement.GetConnectionSnapTransform(*Model, AlongPlane, AlongPlaneAbsolute, Context, nullptr));
	const lcMatrix44 OutsideMove = lcMatrix44Translation(lcVector3(-79, 0, 0));
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, OutsideMove, lcMul(StartTransform, OutsideMove), Context, nullptr));

	QVERIFY(Placement.GetConnectionSnapTransform(*Model, InitialMove, lcMul(StartTransform, InitialMove), Context, nullptr));
	Context.HasSurfaceHit = true;
	QVERIFY(!Placement.GetConnectionSnapTransform(*Model, AlongPlane, AlongPlaneAbsolute, Context, nullptr));
}

void lcModelInstanceTests::StudDragTurnsForMoreContacts()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	// The two bricks from snap.ldr, with the red one offset so it can be grabbed clear of the target.
	QBuffer Buffer;
	Buffer.setData("1 7 190 -24 60 0.5 0 -0.866026 0 1 0 0.866025 0 0.5 3001.dat\n"
		"1 4 296.3398 -48 49.0192 1 0 0 0 1 0 0 0 1 3001.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QVERIFY(Model->EnsureAssetsReady());
	const lcPiece* Target = Model->GetPieces()[0].get();
	const lcMatrix44 TargetTransform = Target->mModelWorld;
	lcPiece* Moving = Model->GetPieces()[1].get();
	const std::vector<lcConnection>& Connections = Moving->mPieceData->GetConnections();

	auto CountContacts = [&](const lcMatrix44& Pose)
	{
		int Count = 0;
		for (const lcConnection& Connection : Connections)
		{
			const lcCylinderConnection* Receiver = std::get_if<lcCylinderConnection>(&Connection.Shape);
			if (!Receiver || Receiver->StudType != lcStudType::Female)
				continue;

			for (const lcConnection& Other : Connections)
			{
				const lcCylinderConnection* Stud = std::get_if<lcCylinderConnection>(&Other.Shape);
				if (Stud && Stud->StudType == lcStudType::Male &&
					lcLengthSquared(lcMul31(Connection.Frame.GetTranslation(), Pose) - lcMul31(Other.Frame.GetTranslation(), TargetTransform)) < 0.0001f)
				{
					Count++;
					break;
				}
			}
		}
		return Count;
	};

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(240, 50, 420), lcVector3(240, 50, 0), lcVector3(0, 1, 0));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);
	Model->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);

	auto PointAt = [View](const lcVector3& Point)
	{
		const lcVector3 Screen = View->ProjectPoint(Point);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	};

	const lcMatrix44 Start = Moving->mModelWorld;
	const lcVector3 SavedPosition = Start.GetTranslation() - lcVector3(100, 0, 0);
	const lcVector3 GrabOffset(-3, -7, 0);
	QCOMPARE(CountContacts(lcMatrix44(lcMatrix33(Start), SavedPosition)), 1);
	PointAt(Start.GetTranslation() + GrabOffset);
	View->OnMouseMove();
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Moving));
	View->OnLeftButtonDown();
	QVERIFY(View->ShouldDrawInsertPreview());

	PointAt(SavedPosition + GrabOffset);
	QCOMPARE(View->FindObjectUnderPointer(true, true).Object, static_cast<const lcObject*>(Target));
	View->OnMouseMove();
	const lcMatrix44 Snapped = Moving->mModelWorld;
	QVERIFY(CountContacts(Snapped) >= 4);
	QVERIFY(!lcMatrix33Similar(lcMatrix33(Snapped), lcMatrix33(Start)));

	PointAt(SavedPosition + GrabOffset + lcVector3(1, 0, 0));
	View->OnMouseMove();
	QVERIFY(lcLengthSquared(Moving->mModelWorld.GetTranslation() - Snapped.GetTranslation()) < 0.0001f);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), lcMatrix33(Snapped)));

	PointAt(SavedPosition + lcVector3(80, 80, 0));
	View->OnMouseMove();
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), lcMatrix33(Start)));
	View->StopTracking(false);
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QVERIFY(lcLengthSquared(Model->GetPieces()[1]->mModelWorld.GetTranslation() - Start.GetTranslation()) < 0.0001f);

	// Reacquire the same stud turn beyond its normal radius. The following off-face
	// pick can keep the pose only if the new acquisition has its own release radius.
	const float Scale = View->GetUIScale();
	const lcPlacementPieceInfo Insert{ Moving->mPieceData.Get(), lcMatrix44(lcMatrix33(Start), SavedPosition), Moving->GetColorIndex() };
	const lcVector3 Grip = SavedPosition + GrabOffset;
	lcPlacementConnectionSnapContext TurnContext{
		lcMul(View->GetWorldViewMatrix(), View->GetProjectionMatrix()),
		lcVector2(View->GetWidth() / Scale, View->GetHeight() / Scale), lcVector3(0, 0, -1), Target, true,
		lcPlacementStudTurnContext{ Grip, TargetTransform.GetTranslation(), lcVector3(0, 0, 1), lcStudType::Male }
	};
	lcPlacementSolver TurnPlacement(View);
	TurnPlacement.SetInsertOptions(lcPlacementOptions{ Moving->mPieceData, Moving->GetColorIndex(), false, true, false });
	auto PickTurn = [&]()
	{
		TurnContext.Cursor = lcVector2(View->GetMouseX() / Scale, View->GetMouseY() / Scale);
		return TurnPlacement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, TurnContext, &Insert);
	};

	PointAt(Grip);
	const std::optional<lcMatrix44> FirstTurn = PickTurn();
	QVERIFY(FirstTurn && !lcMatrix33Similar(lcMatrix33(*FirstTurn), lcMatrix33Identity()));
	const lcVector3 SeatedGrip = lcMul31(Grip, *FirstTurn);
	PointAt(SeatedGrip);
	QVERIFY(PickTurn()); // Settle inside the normal release radius.
	const lcVector3 Screen = View->ProjectPoint(SeatedGrip);
	View->SetMousePosition(qRound(Screen.x + 18.0f * Scale), qRound(Screen.y));
	const std::optional<lcMatrix44> Reacquired = PickTurn();
	QVERIFY(Reacquired && lcMatrix33Similar(lcMatrix33(*Reacquired), lcMatrix33(*FirstTurn)));
	QVERIFY(lcLengthSquared(Reacquired->GetTranslation() - FirstTurn->GetTranslation()) < 0.0001f);

	View->SetMousePosition(qRound(Screen.x + 19.0f * Scale), qRound(Screen.y));
	lcObjectRayTest Miss{};
	Miss.Start = lcVector3(0, 0, 1000);
	Miss.End = lcVector3(0, 0, 999);
	const std::optional<lcPlacementResult> Held = TurnPlacement.GetInsertPlacement(Miss);
	QVERIFY(Held && Held->ResultMode == lcPlacementResultMode::Connection);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Held->PrimaryPiece.Transform), lcMatrix33(lcMul(Insert.Transform, *FirstTurn))));

	const lcMatrix44 Seated = lcMul(lcMatrix44Translation(lcVector3(0, 0, 24)), TargetTransform);
	QCOMPARE(CountContacts(Seated), 8);
	const lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44LookAt(lcVector3(190, 60, 300), lcVector3(190, 60, 0), lcVector3(0, 1, 0)),
			lcMatrix44Ortho(-100, 100, -100, 100, 1, 400)),
		lcVector2(600, 600), lcVector3(0, 0, -1), Model->GetPieces()[0].get(), true,
		lcPlacementStudTurnContext{ Seated.GetTranslation(), TargetTransform.GetTranslation(), lcVector3(0, 0, 1), lcStudType::Male },
		lcVector2(300, 300)
	};
	Model->GetPieces()[1]->SetSelected(true);
	lcPlacementSolver Placement(nullptr);
	const lcMatrix44 MovingToSeated = lcMul(lcMatrix44AffineInverse(Start), Seated);
	const std::optional<lcMatrix44> Correction = Placement.GetConnectionSnapTransform(*Model, MovingToSeated, Seated, Context, nullptr);
	QVERIFY(Correction);
	QVERIFY(lcMatrix33Similar(lcMatrix33(*Correction), lcMatrix33Identity()));
	QVERIFY(lcLengthSquared(Correction->GetTranslation()) < 0.0001f);
}

void lcModelInstanceTests::StudTurnAcrossPieces()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));
	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	// Drag two 1x1 bricks onto two adjacent 1x1 bricks rotated by 30 degrees.
	QBuffer Buffer;
	Buffer.setData("1 4 -8.660254 0 5 0.866025 0 0.5 0 1 0 -0.5 0 0.866025 3005.dat\n"
				   "1 4 8.660254 0 -5 0.866025 0 0.5 0 1 0 -0.5 0 0.866025 3005.dat\n"
				   "1 1 90 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
				   "1 1 110 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	QCOMPARE(Pieces.size(), size_t(4));
	Pieces[2]->SetSelected(true);
	Pieces[3]->SetSelected(true);
	const lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -100)), lcMatrix44Ortho(-100, 100, -100, 100, 1, 200)),
		lcVector2(400, 400), lcVector3(0, 0, -1), Pieces[0].get(), true,
		lcPlacementStudTurnContext{ lcVector3(0, 0, 24), lcVector3(0, 0, 0), lcVector3(0, 0, 1), lcStudType::Male },
		lcVector2(200, 200)
	};
	const lcMatrix44 Move = lcMatrix44Translation(lcVector3(-100, 0, 0));
	lcPlacementSolver Placement(nullptr);
	const std::optional<lcMatrix44> Correction = Placement.GetConnectionSnapTransform(*Model, Move, lcMul(Pieces[2]->mModelWorld, Move), Context, nullptr);
	QVERIFY(Correction);
	QVERIFY(lcMatrix33Similar(lcMatrix33(*Correction), lcMatrix33(Pieces[0]->mModelWorld)));
	QVERIFY(lcLengthSquared(Correction->GetTranslation()) < 0.0001f);
}

void lcModelInstanceTests::StudDragTurnRetainsInAngledView()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 7 0 0 0 1 0 0 0 1 0 0 0 1 4186.dat\n"
		"1 4 100 -100 -100 0.866025 0 -0.5 0 1 0 0.5 0 0.866025 3001.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QVERIFY(Model->EnsureAssetsReady());
	const lcPiece* Baseplate = Model->GetPieces()[0].get();
	lcPiece* Moving = Model->GetPieces()[1].get();

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	const float DeviceScale = View->GetUIScale();
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(0, -990, 570) / DeviceScale, lcVector3(0, 0, 0), lcVector3(0, 0, 1));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);
	Model->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);

	auto PointAt = [View](const lcVector3& Point)
	{
		const lcVector3 Screen = View->ProjectPoint(Point);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	};

	const lcMatrix44 Start = Moving->mModelWorld;
	PointAt(lcMul31(lcVector3(-8, -7, 0), Start));
	View->OnMouseMove();
	const lcObjectRayTest GrabRay = View->RayTest(true, false);
	QCOMPARE(GrabRay.ObjectSection.Object, static_cast<lcObject*>(Moving));
	const lcVector3 GrabPoint = GrabRay.Start + lcNormalize(GrabRay.End - GrabRay.Start) * GrabRay.Distance;
	const lcVector3 LocalGrab = lcMul31(GrabPoint, lcMatrix44AffineInverse(Start));
	View->OnLeftButtonDown();
	QVERIFY(View->ShouldDrawInsertPreview());

	const lcVector3 HoverPoint(92, -7, 0);
	PointAt(HoverPoint);
	QCOMPARE(View->FindObjectUnderPointer(true, true).Object, static_cast<const lcObject*>(Baseplate));
	View->OnMouseMove();
	const lcMatrix44 Snapped = Moving->mModelWorld;
	QVERIFY(!lcMatrix33Similar(lcMatrix33(Snapped), lcMatrix33(Start)));

	const lcVector3 SeatedGrab = lcMul31(LocalGrab, Snapped);
	const lcVector3 HoverScreen = View->ProjectPoint(HoverPoint);
	const lcVector3 GrabScreen = View->ProjectPoint(SeatedGrab);
	QVERIFY(fabsf(GrabScreen.y - HoverScreen.y) / DeviceScale > 16.0f);

	PointAt(SeatedGrab);
	QCOMPARE(View->FindObjectUnderPointer(true, true).Object, static_cast<const lcObject*>(Baseplate));
	View->OnMouseMove();
	QVERIFY(lcLengthSquared(Moving->mModelWorld.GetTranslation() - Snapped.GetTranslation()) < 0.0001f);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), lcMatrix33(Snapped)));

	View->OnMouseWheel(8.0f / DeviceScale);
	QVERIFY(View->IsTracking());
	const lcVector3 ZoomedGrabScreen = View->ProjectPoint(SeatedGrab);
	QVERIFY(fabsf(ZoomedGrabScreen.x - GrabScreen.x) / DeviceScale > 16.0f);
	PointAt(SeatedGrab);
	QCOMPARE(View->FindObjectUnderPointer(true, true).Object, static_cast<const lcObject*>(Baseplate));
	View->OnMouseMove();
	QVERIFY(lcLengthSquared(Moving->mModelWorld.GetTranslation() - Snapped.GetTranslation()) < 0.0001f);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), lcMatrix33(Snapped)));

	// Eighteen logical pixels clears the normal radius while staying over the same face.
	View->SetMousePosition(qRound(ZoomedGrabScreen.x + 18.0f * DeviceScale), qRound(ZoomedGrabScreen.y));
	QCOMPARE(View->FindObjectUnderPointer(true, true).Object, static_cast<const lcObject*>(Baseplate));
	View->OnMouseMove();
	QVERIFY(lcLengthSquared(Moving->mModelWorld.GetTranslation() - Snapped.GetTranslation()) > 0.0001f);
	View->StopTracking(false);
}

void lcModelInstanceTests::StudDragBaseplateBenchmark()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	Project Project;
	lcModel* Model = Project.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 4186.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Project));
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	lcPiece* Baseplate = Model->GetPieces()[0].get();
	const std::vector<lcConnection>& Connections = Baseplate->mPieceData->GetConnections();
	QCOMPARE(Connections.size(), size_t(2304));
	lcPieceData* Brick = FixtureParts[0].Get();
	QVERIFY(Brick);

	const lcPlacementConnectionSnapContext Context
	{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -1000)), lcMatrix44Ortho(-700, 700, -700, 700, 1, 2000)),
		lcVector2(1400, 1400), lcVector3(0, 0, -1), Baseplate, true
	};
	lcPlacementSolver Placement(nullptr);
	lcPlacementPieceInfo Insert { Brick, lcMatrix44Identity(), lcGetColorIndex(16) };
	size_t Matches = 0;
	constexpr size_t Samples = 100;
	QBENCHMARK
	{
		Matches = 0;
		for (size_t Index = 0; Index < Samples; Index++)
		{
			const lcVector3 Position = Connections[Index * 23].Frame.GetTranslation();
			Insert.Transform.SetTranslation(Position + lcVector3(0.5f, 0, 24));
			Placement.Reset();
			Matches += Placement.GetConnectionSnapTransform(*Model, lcMatrix44Identity(), Insert.Transform, Context, &Insert).has_value();
		}
	}
	QCOMPARE(Matches, Samples);
}

void lcModelInstanceTests::StudDragBaseplateViewBenchmark()
{
	const std::vector<lcPieceDataRef> FixtureParts = LoadStudFixtures();
	QCOMPARE(FixtureParts.size(), size_t(4));

	lcModelInstanceTestStudProject Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 4186.dat\n"
		"1 16 -560 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QCOMPARE(Model->GetPieces()[0]->mPieceData->GetConnections().size(), size_t(2304));
	QVERIFY(Model->EnsureAssetsReady());
	lcPiece* Moving = Model->GetPieces()[1].get();

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(0, 0, 2500), lcVector3(0, 0, 0), lcVector3(0, 1, 0));
	Camera.SetProjection(lcCameraProjection::Orthographic);
	View->SetCamera(&Camera, true);
	Model->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	Window.SetMoveXYSnapIndex(0);
	Window.SetMoveZSnapIndex(0);

	const lcVector3 Start = View->ProjectPoint(lcVector3(-560, 0, 24));
	View->SetMousePosition(qRound(Start.x), qRound(Start.y));
	View->OnMouseMove();
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Moving));
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	QVERIFY(View->ShouldDrawInsertPreview());

	std::array<QPoint, 100> CursorPositions;
	for (size_t Index = 0; Index < CursorPositions.size(); Index++)
	{
		const lcVector3 Screen = View->ProjectPoint(Model->GetPieces()[0]->mPieceData->GetConnections()[Index * 23].Frame.GetTranslation());
		CursorPositions[Index] = QPoint(qRound(Screen.x), qRound(Screen.y));
	}

	// Measure the complete drag update, including picking, but exclude repainting.
	QBENCHMARK
	{
		for (const QPoint& Cursor : CursorPositions)
		{
			View->SetMousePosition(Cursor.x(), Cursor.y());
			View->OnMouseMove();
		}
	}

	const lcVector3 Opening = lcMul31(lcVector3(0, 0, -24), Moving->mModelWorld);
	const std::vector<lcConnection>& Connections = Model->GetPieces()[0]->mPieceData->GetConnections();
	QVERIFY(std::any_of(Connections.begin(), Connections.end(), [&Opening](const lcConnection& Connection)
	{
		return lcLengthSquared(Opening - Connection.Frame.GetTranslation()) < 0.0001f;
	}));
	View->StopTracking(false);
}

void lcModelInstanceTests::ZipExtractionIntegrity_data()
{
	QTest::addColumn<bool>("Deflated");
	QTest::addColumn<bool>("BadCrc");
	QTest::addColumn<int>("ExtraBytes");
	QTest::addColumn<quint32>("Limit");
	QTest::addColumn<bool>("Accepted");
	for (bool Deflated : { false, true })
	{
		const QByteArray Prefix = Deflated ? "deflated-" : "stored-";
		QTest::newRow((Prefix + "valid").constData()) << Deflated << false << 0 << quint32(100) << true;
		QTest::newRow((Prefix + "prefix").constData()) << Deflated << false << 0 << quint32(3) << true;
		QTest::newRow((Prefix + "bad-crc").constData()) << Deflated << true << 0 << quint32(100) << false;
		QTest::newRow((Prefix + "truncated").constData()) << Deflated << false << 10 << quint32(100) << false;
	}
}

void lcModelInstanceTests::ZipExtractionIntegrity()
{
	QFETCH(bool, Deflated);
	QFETCH(bool, BadCrc);
	QFETCH(int, ExtraBytes);
	QFETCH(quint32, Limit);
	QFETCH(bool, Accepted);
	const QByteArray Data("payload");
	const QByteArray Zip = CreateAddonArchive("test", Data, 0100644, Data.size() + ExtraBytes, BadCrc, Deflated);
	std::unique_ptr<lcMemFile> Source = std::make_unique<lcMemFile>();
	Source->WriteBuffer(Zip.constData(), Zip.size());
	lcZipFile Archive;
	QVERIFY(Archive.OpenRead(std::move(Source)));
	lcMemFile Output;
	QCOMPARE(Archive.ExtractFile("test", Output, Limit), Accepted);
	if (Accepted)
		QCOMPARE(QByteArray(reinterpret_cast<const char*>(Output.mBuffer), Output.GetLength()), Data.left(Limit));
}

#if !LC_DISABLE_BLENDER
void lcModelInstanceTests::BlenderRenderControls()
{
	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(lcGetActiveProject()->GetMainModel(), false);
	lcRenderScope Scope = lcRenderScope::Model;
	int Camera = 0;
	Window.GetCurrentTabModel()->AddCamera(std::make_unique<lcCamera>(false));

	// The crop preview cannot create an image without a shared OpenGL context.
	QTimer::singleShot(0, &Window, []()
	{
		if (QMessageBox* Message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
		{
			const QString Text = Message->text();
			Message->accept();
			QCOMPARE(Text, QStringLiteral("Error creating images."));
		}
	});
	lcBlenderPreferencesDialog Dialog(1280, 720, 1.0, &Scope, &Camera, &Window);
	QPushButton* Apply = Dialog.findChild<QPushButton*>("ApplyButton");
	QComboBox* ScopeBox = Dialog.findChild<QComboBox*>("RenderScopeComboBox");
	QComboBox* CameraBox = Dialog.findChild<QComboBox*>("RenderCameraComboBox");
	QVERIFY(Apply && ScopeBox && CameraBox);
	Apply->setEnabled(false);
	ScopeBox->setCurrentIndex(1);
	QVERIFY(Apply->isEnabled());
	Apply->setEnabled(false);
	QCOMPARE(CameraBox->count(), 2);
	CameraBox->setCurrentIndex(1);
	QVERIFY(Apply->isEnabled());
	QCOMPARE(Scope, lcRenderScope::Model);
	QCOMPARE(Camera, 0);
	Dialog.done(QDialog::Accepted);
	QCOMPARE(Scope, lcRenderScope::CurrentStep);
	QCOMPARE(Camera, 1);
}

void lcModelInstanceTests::AddonExtraction_data()
{
	QTest::addColumn<QByteArray>("Name");
	QTest::addColumn<quint32>("Mode");
	QTest::addColumn<int>("ExistingLink");
	QTest::addColumn<int>("ExtraBytes");
	QTest::addColumn<bool>("BadCrc");
	QTest::addColumn<bool>("Accepted");
	QTest::addColumn<QByteArray>("Data");
	QTest::newRow("normal") << QByteArray("addons/test.py") << quint32(0100644) << 0 << 0 << false << true << QByteArray("payload");
	QTest::newRow("empty-file") << QByteArray("addons/empty.py") << quint32(0100644) << 0 << 0 << false << true << QByteArray();
	QTest::newRow("directory") << QByteArray("addons/") << quint32(0040755) << 0 << 0 << false << true << QByteArray();
	for (const QByteArray& Name : { QByteArray("../victim"), QByteArray("addons/../../victim"),
		QByteArray("addons\\..\\..\\victim"), QByteArray("/victim"), QByteArray("C:/victim"),
		QByteArray("\\\\server\\share"), QByteArray("addons/file:stream"), QByteArray("addons/.. /victim"),
		QByteArray("addons./victim"), QByteArray("./victim"), QByteArray(), QByteArray(256, 'A'), QByteArray("victim\0suffix", 13) })
		QTest::newRow(qPrintable(QString::fromLatin1(Name.toHex()))) << Name << quint32(0100644) << 0 << 0 << false << false << QByteArray("payload");
	QTest::newRow("archive-symlink") << QByteArray("addons/link") << quint32(0120777) << 0 << 0 << false << false << QByteArray("payload");
	QTest::newRow("bad-crc") << QByteArray("addons/test.py") << quint32(0100644) << 0 << 0 << true << false << QByteArray("payload");
	QTest::newRow("truncated") << QByteArray("addons/test.py") << quint32(0100644) << 0 << 10 << false << false << QByteArray("payload");
#ifdef Q_OS_UNIX
	QTest::newRow("parent-symlink") << QByteArray("addons/victim") << quint32(0100644) << 1 << 0 << false << false << QByteArray("payload");
	QTest::newRow("leaf-symlink") << QByteArray("victim") << quint32(0100644) << 2 << 0 << false << false << QByteArray("payload");
#endif
}

void lcModelInstanceTests::AddonExtraction()
{
	QFETCH(QByteArray, Name);
	QFETCH(quint32, Mode);
	QFETCH(int, ExistingLink);
	QFETCH(int, ExtraBytes);
	QFETCH(bool, BadCrc);
	QFETCH(bool, Accepted);
	QFETCH(QByteArray, Data);
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkdir("extract"));
	const QString Root = Directory.filePath("extract");
	QFile Victim(Directory.filePath("victim"));
	QVERIFY(Victim.open(QIODevice::WriteOnly));
	Victim.write("original");
	Victim.close();
	if (ExistingLink == 1)
		QVERIFY(QFile::link(Directory.path(), QDir(Root).filePath("addons")));
	else if (ExistingLink == 2)
		QVERIFY(QFile::link(Victim.fileName(), QDir(Root).filePath("victim")));

	const quint32 DeclaredSize = ExtraBytes > 0 ? Data.size() + ExtraBytes : Data.size();
	const QByteArray Zip = CreateAddonArchive(Name, Data, Mode, DeclaredSize, BadCrc, false);
	QFile Archive(QDir(Root).filePath("addon.zip"));
	QVERIFY(Archive.open(QIODevice::WriteOnly));
	QCOMPARE(Archive.write(Zip), qint64(Zip.size()));
	Archive.close();

	class TestPreferences : public lcBlenderPreferences
	{
	public:
		using lcBlenderPreferences::ExtractAddon;
	};
	QString Result;
	QCOMPARE(TestPreferences::ExtractAddon(Archive.fileName(), Result), Accepted);
	QVERIFY(Victim.open(QIODevice::ReadOnly));
	QCOMPARE(Victim.readAll(), QByteArray("original"));
	if (Accepted)
	{
		const QString OutputPath = QDir(Root).filePath(QString::fromUtf8(Name));
		if ((Mode & 0170000) == 0040000)
			QVERIFY(QFileInfo(OutputPath).isDir());
		else
		{
			QFile Output(OutputPath);
			QVERIFY(Output.open(QIODevice::ReadOnly));
			QCOMPARE(Output.readAll(), Data);
		}
	}
	else
	{
		QVERIFY(!Result.isEmpty());
		QVERIFY(!QFileInfo(QDir(Root).filePath("addons/test.py")).exists());
	}
}
#endif

void lcModelInstanceTests::LgeoLongColorTokens()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile Elements(Directory.filePath("lg_elements.lst"));
	QVERIFY(Elements.open(QIODevice::WriteOnly));
	Elements.close();
	QFile Colors(Directory.filePath("lg_colors.lst"));
	QVERIFY(Colors.open(QIODevice::WriteOnly));
	Colors.write("7 safe_color L\n");
	Colors.write("7 " + QByteArray(1800, 'A') + " L\n");
	Colors.write("7 color " + QByteArray(1800, 'B') + "\n");
	Colors.write(QByteArray(1800, '9') + " color L\n");
	Colors.write("4294967303 wrapped_code L\n");
	Colors.write("-4294967289 wrapped_code L\n");
	Colors.write("7x invalid_code L\n");
	Colors.close();
	QFile ModelFile(Directory.filePath("model.ldr"));
	QVERIFY(ModelFile.open(QIODevice::WriteOnly));
	ModelFile.write("0 LGEO test\n0 !LEOCAD POV_RAY USE_LGEO\n"
					"3 4 0 0 0 10 0 0 0 10 0\n"
					"3 47 0 0 0 0 10 0 0 0 10\n");
	ModelFile.close();

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		QString PreviousLgeoPath = lcGetProfileString(LC_PROFILE_POVRAY_LGEO_PATH);
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
			lcSetProfileString(LC_PROFILE_POVRAY_LGEO_PATH, PreviousLgeoPath);
		}
	} Scope;
	lcSetProfileString(LC_PROFILE_POVRAY_LGEO_PATH, Directory.path());
	lcLoadDefaultColors(lcStudStyle::Plain);
	QVERIFY(Scope.Current.Load(ModelFile.fileName()));
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Scope.Current.GetMainModel(), false);
	QVERIFY(Scope.Current.ExportPOVRay(Directory.filePath("model.pov"), Scope.Current.GetMainModel(), lcRenderScope::Model, nullptr));
	QFile Output(Directory.filePath("model.pov"));
	QVERIFY(Output.open(QIODevice::ReadOnly));
	const QByteArray Scene = Output.readAll();
	QVERIFY(Scene.contains("safe_color"));
	QVERIFY(Scene.contains("#declare lc_Red = OpaqueColor("));
	QVERIFY(Scene.contains("#macro TranslucentColor("));
	QVERIFY(Scene.contains("#declare lc_Trans_Clear = TranslucentColor("));
	QVERIFY(Scene.contains("material { lc_Red }"));
	QVERIFY(Scene.contains("material { lc_Trans_Clear }"));

	lcSetProfileString(LC_PROFILE_POVRAY_LGEO_PATH, QString());
	QFile PlainOutput(Directory.filePath("plain.pov"));
	QVERIFY(Scope.Current.ExportPOVRay(PlainOutput.fileName(), Scope.Current.GetMainModel(), lcRenderScope::Model, nullptr));
	QVERIFY(PlainOutput.open(QIODevice::ReadOnly));
	const QByteArray PlainScene = PlainOutput.readAll();
	QVERIFY(PlainScene.contains("material { texture { lc_Red "));
	QVERIFY(PlainScene.contains("material { lc_Trans_Clear }"));
}

void lcModelInstanceTests::CurrentStepExport()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile Input(Directory.filePath("steps.mpd"));
	QVERIFY(Input.open(QIODevice::WriteOnly));
	QImage Texture(1, 1, QImage::Format_RGB32);
	Texture.fill(Qt::red);
	QBuffer Buffer;
	QVERIFY(Buffer.open(QIODevice::WriteOnly));
	QVERIFY(Texture.save(&Buffer, "PNG"));
	Input.write("0 FILE main.ldr\n0 Main\n"
	            "1 16 0 0 0 1 0 0 0 1 0 0 0 1 tab.ldr\n"
	            "0 FILE tab.ldr\n0 Tab\n"
	            "0 !LEOCAD PIECE STEP_HIDE 2\n"
	            "1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
	            "1 16 10 0 0 1 0 0 0 1 0 0 0 1 moving.dat\n"
	            "0 STEP\n"
	            "1 16 30 0 0 1 0 0 0 1 0 0 0 1 later.dat\n"
	            "0 FILE child.ldr\n0 Child\n"
	            "1 16 20 0 0 1 0 0 0 1 0 0 0 1 first.dat\n"
	            "0 STEP\n"
	            "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 image.png\n"
	            "3 16 0 0 0 1 0 0 0 1 0\n0 !TEXMAP END\n"
	            "1 16 40 0 0 1 0 0 0 1 0 0 0 1 last.dat\n"
	            "0 NOFILE\n0 !DATA image.png\n0 !: " + Buffer.data().toBase64() + "\n");
	Input.close();

	Project Document;
	QVERIFY(Document.Load(Input.fileName()));
	QCOMPARE(Document.GetModels().size(), size_t(3));
	lcModel* Tab = Document.GetModels()[1].get();
	QCOMPARE(Tab->GetPieces().size(), size_t(3));
	lcPiece* Moving = Tab->GetPieces()[1].get();
	Moving->SetPosition(lcVector3(10, 0, 0), 1, true);
	Moving->SetPosition(lcVector3(90, 0, 0), 2, true);
	Tab->SetCurrentStep(1, false);
	QFile Output(Directory.filePath("export.ldr"));
	QVERIFY(Document.ExportMainModel(Output.fileName(), Tab, Tab->GetCurrentStep(), nullptr));
	QVERIFY(Output.open(QIODevice::ReadOnly));
	const QByteArray Current = Output.readAll();
	QVERIFY(Current.startsWith("0 FILE tab.ldr"));
	QVERIFY(Current.contains("1 16 10 0 0 1 0 0 0 1 0 0 0 1 moving.dat"));
	QVERIFY(!Current.contains("later.dat"));
	QVERIFY(Current.contains("0 FILE child.ldr"));
	QVERIFY(Current.contains("last.dat"));
	QVERIFY(Current.contains("0 !DATA image.png"));
	Output.close();

	QVERIFY(Document.ExportMainModel(Output.fileName(), Document.GetMainModel(), 0, nullptr));
	QVERIFY(Output.open(QIODevice::ReadOnly));
	const QByteArray Complete = Output.readAll();
	QVERIFY(Complete.startsWith("0 FILE main.ldr"));
	QVERIFY(Complete.contains("1 16 90 0 0 1 0 0 0 1 0 0 0 1 moving.dat"));
	QVERIFY(Complete.contains("later.dat"));
	QVERIFY(!Complete.contains("child.ldr"));
	QCOMPARE(Tab->GetCurrentStep(), lcStep(1));
}

void lcModelInstanceTests::RenderCameraExport()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile ModelFile(Directory.filePath("main.mpd"));
	QVERIFY(ModelFile.open(QIODevice::WriteOnly));
	ModelFile.write("0 FILE main.ldr\n0 Main\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
	                "0 FILE child.ldr\n0 Child\n3 4 0 0 0 10 0 0 0 10 0\n");
	ModelFile.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	lcLoadDefaultColors(lcStudStyle::Plain);
	QVERIFY(Document.Load(ModelFile.fileName()));
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Document.GetMainModel(), false);
	lcCamera Camera(true);
	Camera.SetName(QLatin1String("Alternate"));
	Camera.SetViewpoint(lcVector3(100, 25, 200), lcVector3(0, 0, 0), lcVector3(0, 0, 1));

	const QString ProjectsPath = lcGetProfileString(LC_PROFILE_PROJECTS_PATH);
	QFile ExportFile(Directory.filePath("completed.mpd"));
	QVERIFY(Document.ExportMainModel(ExportFile.fileName(), Document.GetMainModel(), 0, &Camera));
	QCOMPARE(lcGetProfileString(LC_PROFILE_PROJECTS_PATH), ProjectsPath);
	QVERIFY(ExportFile.open(QIODevice::ReadOnly));
	QVERIFY(ExportFile.readLine().startsWith("0 FILE "));
	QVERIFY(ExportFile.readLine().startsWith("0 !LEOCAD CAMERA FOV "));
	QVERIFY(ExportFile.readAll().contains("0 !LEOCAD CAMERA NAME Alternate"));

	for (lcCameraProjection Projection : { lcCameraProjection::Orthographic, lcCameraProjection::Perspective })
	{
		Camera.SetProjection(Projection);
		lcCamera* ViewCamera = Window.GetActiveView()->GetCamera();
		ViewCamera->CopyPosition(&Camera);
		ViewCamera->SetName(Camera.GetName());

		QFile Render(Directory.filePath("render.pov"));
		QFile Export(Directory.filePath("export.pov"));
		QVERIFY(Document.ExportPOVRay(Render.fileName(), Document.GetMainModel(), lcRenderScope::Model, &Camera));
		QVERIFY(Document.ExportPOVRay(Export.fileName(), Document.GetMainModel(), lcRenderScope::Model, nullptr));
		QVERIFY(Render.open(QIODevice::ReadOnly));
		QVERIFY(Export.open(QIODevice::ReadOnly));
		const QByteArray Scene = Render.readAll();
		QVERIFY(Scene.contains("#declare CameraLocation = <1, 4, 8>"));
		if (Projection == lcCameraProjection::Orthographic)
			QVERIFY(Scene.contains("#ifndef (SkipAlternate)\n  camera {\n    orthographic"));
		else
			QVERIFY(Scene.contains("angle degrees(2 * atan(tan(radians(CameraAngle) / 2) * image_width / image_height))"));

		QCOMPARE(Export.readAll(), Scene);
	}
}

void lcModelInstanceTests::SaveDialogSuffix()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	struct RestoreDialogAttribute
	{
		const bool Previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
		~RestoreDialogAttribute() { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, Previous); }
	} RestoreDialogs;
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);

	// selectFile() can leave a focused filename field unchanged on macOS.
	const auto EnterFileName = [](QFileDialog* Dialog, const QString& Name)
	{
		QTimer::singleShot(5000, Dialog, &QDialog::reject);
		QLineEdit* Edit = Dialog->findChild<QLineEdit*>("fileNameEdit");
		if (!Edit)
		{
			Dialog->reject();
			return false;
		}

		Edit->setText(Name);
		return true;
	};

	const QString Filter = QStringLiteral("Images (*.bmp *.png *.jpg);;JPEG (*.jpg);;All Files (*)");
	for (int Case = 0; Case < 4; Case++)
	{
		QTimer::singleShot(0, [&, Case]()
		{
			QFileDialog* Dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
			QVERIFY(Dialog);

			if (Case == 2)
			{
				Dialog->selectNameFilter(QStringLiteral("JPEG (*.jpg)"));
				QMetaObject::invokeMethod(Dialog, "filterSelected", Q_ARG(QString, QStringLiteral("JPEG (*.jpg)")));
			}

			QVERIFY(EnterFileName(Dialog, Case == 1 ? QStringLiteral("model.custom") : QStringLiteral("model")));
			QMetaObject::invokeMethod(Dialog, Case == 3 ? "reject" : "accept");
		});

		const QString Result = lcGetSaveFileName(nullptr, QStringLiteral("Save"), Directory.path(), Filter, QStringLiteral("png"));
		QString Expected;
		if (Case == 0)
			Expected = Directory.filePath(QStringLiteral("model.png"));
		else if (Case == 1)
			Expected = Directory.filePath(QStringLiteral("model.custom"));
		else if (Case == 2)
			Expected = Directory.filePath(QStringLiteral("model.jpg"));
		QCOMPARE(Result, Expected);
	}

	QFile Existing(Directory.filePath(QStringLiteral("existing.obj")));
	QVERIFY(Existing.open(QIODevice::WriteOnly));
	Existing.close();
	bool OverwritePrompted = false;
	QTimer::singleShot(0, [&]()
	{
		QFileDialog* Dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
		QVERIFY(Dialog);
		QVERIFY(EnterFileName(Dialog, QStringLiteral("existing")));
		// accept() can process events before the overwrite prompt becomes modal.
		QTimer AnswerPrompt;
		connect(&AnswerPrompt, &QTimer::timeout, Dialog, [&OverwritePrompted]()
		{
			QMessageBox* Prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
			if (Prompt)
			{
				OverwritePrompted = true;
				Prompt->done(QMessageBox::No);
			}
		});
		AnswerPrompt.start(10);
		QMetaObject::invokeMethod(Dialog, "accept");
		if (Dialog->isVisible())
			Dialog->reject();
	});
	QVERIFY(lcGetSaveFileName(nullptr, QStringLiteral("Save"), Directory.path(), QStringLiteral("Wavefront (*.obj);;All Files (*)"), QStringLiteral("obj")).isEmpty());
	QVERIFY(OverwritePrompted);
}

void lcModelInstanceTests::ArchiveSubpartPrecedence()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
		ScopedLibrary() { gApplication->mLibrary = Library.get(); }
		~ScopedLibrary()
		{
			Library.reset();
			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	const QByteArray Data = "0 Fixture\n3 16 0 0 0 1 0 0 0 1 0\n";
	quint32 Crc = 0xffffffff;

	for (unsigned char Byte : Data)
	{
		Crc ^= Byte;

		for (int Bit = 0; Bit < 8; Bit++)
			Crc = (Crc >> 1) ^ (0xedb88320u & (0u - (Crc & 1u)));
	}

	Crc ^= 0xffffffff;

	for (bool SubpartFirst : { false, true })
	{
		std::vector<QByteArray> Names = { "ldraw/parts/root.dat", "ldraw/p/s/test.dat", "ldraw/parts/s/test.dat" };

		if (SubpartFirst)
			std::swap(Names[1], Names[2]);

		// A small stored ZIP fixture lets the test control central-directory order.
		QByteArray Zip;
		QDataStream Stream(&Zip, QIODevice::WriteOnly);
		Stream.setByteOrder(QDataStream::LittleEndian);
		std::vector<quint32> Offsets;

		for (const QByteArray& Name : Names)
		{
			Offsets.push_back(static_cast<quint32>(Zip.size()));
			Stream << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
				<< Crc << quint32(Data.size()) << quint32(Data.size()) << quint16(Name.size()) << quint16(0);
			QCOMPARE(Stream.writeRawData(Name.constData(), Name.size()), qint64(Name.size()));
			QCOMPARE(Stream.writeRawData(Data.constData(), Data.size()), qint64(Data.size()));
		}

		const quint32 CentralOffset = static_cast<quint32>(Zip.size());

		for (size_t Index = 0; Index < Names.size(); Index++)
		{
			const QByteArray& Name = Names[Index];
			Stream << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
				<< Crc << quint32(Data.size()) << quint32(Data.size()) << quint16(Name.size()) << quint16(0)
				<< quint16(0) << quint16(0) << quint16(0) << quint32(0) << Offsets[Index];
			QCOMPARE(Stream.writeRawData(Name.constData(), Name.size()), qint64(Name.size()));
		}

		const quint32 CentralSize = static_cast<quint32>(Zip.size()) - CentralOffset;
		Stream << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(Names.size())
			<< quint16(Names.size()) << CentralSize << CentralOffset << quint16(0);
		QCOMPARE(Stream.status(), QDataStream::Ok);

		const QString Path = Directory.filePath(SubpartFirst ? "subpart-first.zip" : "primitive-first.zip");
		QFile File(Path);
		QVERIFY(File.open(QIODevice::WriteOnly));
		QCOMPARE(File.write(Zip), qint64(Zip.size()));
		File.close();

		for (int Pass = 0; Pass < 2; Pass++)
		{
			QVERIFY(Scope.Library->Load(Path, false, false));
			lcLibraryPrimitive* Primitive = Scope.Library->FindPrimitive("S/TEST.DAT");
			QVERIFY(Primitive);
			QVERIFY(Primitive->mSubFile);
			const lcResult<lcOpenedLibraryFile> Include = Scope.Library->OpenPieceDataFile("S/TEST.DAT");
			QVERIFY(Include);
			QVERIFY(Include.value().Source == Primitive->mSource);
		}
	}
}

void lcModelInstanceTests::TexmapFallbackBranches()
{
	const QByteArray Start = "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n";
	const QByteArray Triangle = "3 16 0 0 0 1 0 0 0 1 0\n";
	const QByteArray Fallback = "0 !TEXMAP FALLBACK\n3 4 20 0 0 21 0 0 20 1 0\n";
	const QByteArray End = "0 !TEXMAP END\n";

	const auto Build = [](const QByteArray& Text, const std::set<std::string>& Unavailable, bool Expected, bool Textured, float Maximum)
	{
		lcMemFile File;

		File.WriteBuffer(Text.constData(), Text.size());
		File.Seek(0, SEEK_SET);

		lcLibraryMeshData Data;
		lcMeshLoader Loader(Data, nullptr, lcMeshLoaderFlag::RequireAllIncludes);

		Loader.SetUnavailableTextures(Unavailable);

		QCOMPARE(Loader.LoadMesh(File, LC_MESHDATA_SHARED), Expected);

		if (!Expected)
		{
			QVERIFY(!Loader.GetError().isEmpty());

			return;
		}

		std::unique_ptr<lcMesh> Mesh(Data.CreateMesh(nullptr));

		QVERIFY(Mesh);
		QCOMPARE(Data.mHasTexturedGeometry, Textured);
		QCOMPARE(Mesh->mBoundingBox.Max.x, Maximum);
	};

	Build(Start + Triangle + Fallback + End, {}, true, true, 1);
	Build(Start + Triangle + Fallback + End, { "MISSING" }, true, false, 21);
	Build(Start + Triangle + End, { "MISSING" }, false, false, 0);

	// An inactive outer branch must suppress nested maps and their diagnostics.
	const QByteArray Nested = "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 nested.png\n";

	Build(Start + Nested + Triangle + End + Fallback + End, { "MISSING", "NESTED" }, true, false, 21);
	Build(Start + Triangle + "0 !TEXMAP FALLBACK\n" + Nested + Triangle + End + End, { "NESTED" }, true, true, 1);

	// Available mappings remain textured beside a selected fallback.
	Build(Start + Triangle + Fallback + End + Nested + Triangle + End, { "MISSING" }, true, true, 21);
	Build("0 !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n" + Triangle + Triangle, {}, true, true, 1);
	Build("0 !TEXMAP NEXT PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n" + Triangle, { "MISSING" }, false, false, 0);
}

void lcModelInstanceTests::AssetLoaderIndependentBuilds()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	for (int Index = 0; Index < 200; Index++)
	{
		QFile File(Directory.filePath(QString("parts/backlog%1.dat").arg(Index)));
		QVERIFY(File.open(QIODevice::WriteOnly));
		QVERIFY(File.write("0 Backlog test\n3 16 0 0 0 1 0 0 0 1 0\n") > 0);
	}

	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	QVERIFY(Library->Load(Directory.path(), false, false));
	std::vector<lcPieceDataRef> Pieces;

	for (int Index = 0; Index < 200; Index++)
		Pieces.push_back(Library->AcquirePieceData(QString("backlog%1.dat").arg(Index).toLatin1().constData(), nullptr, lcAcquirePieceDataFlag::None));

	// Exercise the loader through its public scheduling and readiness interfaces.
	lcAssetLoader Loader(Library);
	qRegisterMetaType<lcPieceData*>("lcPieceData*");
	QSignalSpy Loaded(Library, &lcPiecesLibrary::PartLoaded);

	for (const lcPieceDataRef& Piece : Pieces)
	{
		QVERIFY(Piece);
		Piece->SetAssetState(lcAssetState::Loading);
		Loader.RequestPieceLoad(Piece.Get(), lcLoadPriority::Normal);
	}

	// Joining the pool does not pump UI events. Once workers finish, hide their sources:
	// readiness can succeed only if every queued build already produced its private result.
	QVERIFY(QThreadPool::globalInstance()->waitForDone(10000));
	QCOMPARE(Loaded.count(), 0);
	QDir Root(Directory.path());
	QVERIFY(Root.rename("parts", "built-parts"));

	// Pause consumes worker results without public callbacks.
	Loader.PauseQueuedWork();
	Loader.ResumeQueuedWork();
	std::vector<lcPieceData*> Required;
	for (const lcPieceDataRef& Piece : Pieces)
		Required.push_back(Piece.Get());
	QVERIFY(Loader.WaitForPieces(Required));
	QVERIFY(!Loader.HasPendingWork());
	QCOMPARE(Loaded.count(), 0); // Scoped waits defer public callbacks.
	for (const lcPieceDataRef& Piece : Pieces)
		QCOMPARE(Piece->GetAssetState(), lcAssetState::Loaded);

	QVERIFY(Root.rename("built-parts", "parts"));
	QTRY_COMPARE(Loaded.count(), 200);

	// Teardown must also drain outstanding results and discard prepared/cancelled jobs.
	{
		lcAssetLoader CancelledLoader(Library);
		for (const lcPieceDataRef& Piece : Pieces)
		{
			Piece->SetAssetState(lcAssetState::Loading);
			CancelledLoader.RequestPieceLoad(Piece.Get(), lcLoadPriority::Normal);
		}
		CancelledLoader.InvalidatePieceLoad(Pieces.front().Get());
	}
	QCOMPARE(Loaded.count(), 200);
}

void lcModelInstanceTests::AssetLoaderCancelPreparedBuild()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts/textures"));
	QFile TextureFile(Directory.filePath("parts/textures/cancel.png"));
	QVERIFY(TextureFile.open(QIODevice::WriteOnly));
	TextureFile.close();
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	QFile File(Directory.filePath("parts/cancel.dat"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Cancellation test\n3 16 0 0 0 1 0 0 0 1 0\n");
	File.close();
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	QVERIFY(Library->Load(Directory.path(), false, false));

	// Keep prepared jobs in the queue so releasing a consumer cannot race a build.
	struct BlockPool
	{
		QThreadPool* Pool = QThreadPool::globalInstance();
		int PreviousMaximum = Pool->maxThreadCount();
		QSemaphore Started;
		QSemaphore Release;
		QFuture<void> Future;
		BlockPool()
		{
			Pool->setMaxThreadCount(1);
			Future = QtConcurrent::run([this]() { Started.release(); Release.acquire(); });
			Started.acquire();
		}
		~BlockPool()
		{
			Release.release();
			Pool->waitForDone();
			Pool->setMaxThreadCount(PreviousMaximum);
		}
	} Blocker;

	lcPieceDataRef Piece = Library->AcquirePieceData("cancel.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);
	Library->RequestPieceDataLoad(Piece.Get(), lcLoadPriority::Normal);
	QCOMPARE(Piece->GetAssetState(), lcAssetState::Loading);
	Piece.Reset();
	Piece = Library->AcquirePieceData("cancel.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);
	QCOMPARE(Piece->GetAssetState(), lcAssetState::Unloaded);

	lcTextureRef Texture = Library->AcquireTexture("cancel", nullptr, false);
	QVERIFY(Texture);
	lcTextureRef Shared = Texture;
	Library->RequestTextureLoad(Texture.Get(), lcLoadPriority::Normal);
	Texture.Reset();
	QCOMPARE(Shared->mState, lcAssetState::Loading);
	Shared.Reset();
	Texture = Library->AcquireTexture("cancel", nullptr, false);
	QVERIFY(Texture);
	QCOMPARE(Texture->mState, lcAssetState::Unloaded);
}

void lcModelInstanceTests::LibraryReloadOwnership()
{
	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts/textures"));
	QFile Part(Directory.filePath("parts/test.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	Part.write("0 Test\n3 16 0 0 0 1 0 0 0 1 0\n");
	Part.close();
	QImage Image(1, 1, QImage::Format_RGB888);
	Image.fill(Qt::red);
	QVERIFY(Image.save(Directory.filePath("parts/textures/test.png")));

	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	QVERIFY(Library->Load(Directory.path(), false, false));
	lcPieceDataRef Piece = Library->AcquirePieceData("test.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);
	QVERIFY(!Library->LoadBuiltinPieceLibrary());
	QCOMPARE(Library->FindPieceData("test.dat", nullptr), Piece.Get());
	QVERIFY(Library->WaitForPieceData(Piece));
	Piece.Reset();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);

	lcTextureRef Texture = Library->AcquireTexture("test", nullptr, false);
	QVERIFY(Texture);
	QVERIFY(!Library->Load(Directory.path(), false, false));
	QCOMPARE(Library->AcquireTexture("test", nullptr, false).Get(), Texture.Get());

	// Drop the consumer after decoding but before publication. No upload retry may retain it.
	Library->RequestTextureLoad(Texture.Get(), lcLoadPriority::Normal);
	QVERIFY(QThreadPool::globalInstance()->waitForDone(10000));
	Texture.Reset();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);
	QVERIFY(Library->Load(Directory.path(), false, false));
}

void lcModelInstanceTests::AssetBuildException()
{
	struct TestLibrary : lcPiecesLibrary
	{
		using lcPiecesLibrary::lcPiecesLibrary;
		using lcPiecesLibrary::mCachePath;
		using lcPiecesLibrary::OpenArchive;
	};

	struct TestFile : lcMemFile
	{
		bool Fail = false;

		size_t ReadBuffer(void* Buffer, size_t Bytes) override
		{
			if (std::exchange(Fail, false))
				throw std::runtime_error("test read failure");

			return lcMemFile::ReadBuffer(Buffer, Bytes);
		}
	};

	QTemporaryDir Cache;
	QVERIFY(Cache.isValid());
	QScopedValueRollback<lcPiecesLibrary*> Restore(gApplication->mLibrary);
	TestLibrary Library(lcStudStyle::Plain, false);
	Library.mCachePath = Cache.path();
	gApplication->mLibrary = &Library;

	const auto AddFile = [&Library](lcZipFileType Type, const QByteArray& Name, const QByteArray& Data)
	{
		const QByteArray Bytes = CreateAddonArchive(Name, Data, 0100644, Data.size(), false, false);
		std::unique_ptr<TestFile> File = std::make_unique<TestFile>();
		File->WriteBuffer(Bytes.constData(), Bytes.size());
		TestFile* Source = File.get();
		if (!Library.OpenArchive(std::move(File), Type))
			return false;
		Source->Fail = true;
		return true;
	};

	QVERIFY(AddFile(lcZipFileType::Official, "ldraw/parts/throwtest.dat", "0 Test\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.dat\n"));
	QVERIFY(AddFile(lcZipFileType::Unofficial, "p/child.dat", "0 Child\n3 16 0 0 0 1 0 0 0 1 0\n"));
	lcPieceDataRef Piece = Library.AcquirePieceData("throwtest.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);

	// The part read throws first, then the nested primitive read. Both must settle.
	for (int Attempt = 0; Attempt < 2; Attempt++)
	{
		QVERIFY(!Library.WaitForPieceData(Piece));
		QCOMPARE(Piece->GetAssetState(), lcAssetState::Failed);
		Library.InvalidatePieceDataLoad(Piece.Get());
	}
	QVERIFY(Library.WaitForPieceData(Piece));
}

void lcModelInstanceTests::StudStyleReplacesPendingNotification()
{
	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	QFile Part(Directory.filePath("parts/test.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	Part.write("0 Test\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 wrapper.dat\n");
	Part.close();
	QFile Stud(Directory.filePath("p/stud.dat"));
	QVERIFY(Stud.open(QIODevice::WriteOnly));
	Stud.write("0 Stud\n3 16 0 0 0 1 0 0 0 1 0\n");
	Stud.close();

	// Only the fallback branch of the nested primitive uses a styled stud.
	QFile Wrapper(Directory.filePath("p/wrapper.dat"));
	QVERIFY(Wrapper.open(QIODevice::WriteOnly));
	Wrapper.write("0 Wrapper\n0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n"
	              "3 16 0 0 0 1 0 0 0 1 0\n0 !TEXMAP FALLBACK\n"
	              "1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\n0 !TEXMAP END\n");
	Wrapper.close();

	QScopedValueRollback<lcPiecesLibrary*> Restore(gApplication->mLibrary);
	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	gApplication->mLibrary = &Library;
	QVERIFY(Library.Load(Directory.path(), false, false));
	const lcPieceDataRef Piece = Library.AcquirePieceData("test.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);
	qRegisterMetaType<lcPieceData*>("lcPieceData*");
	QSignalSpy Loaded(&Library, &lcPiecesLibrary::PartLoaded);
	QVERIFY(Library.WaitForPieceData(Piece));
	QCOMPARE(Loaded.count(), 0);

	// Both builds finish before the UI delivers any notifications.
	Library.UpdateStudStyleAndColors(lcStudStyle::Plain, true);
	QVERIFY(Piece->IsLoading());
	QVERIFY(Library.WaitForPieceData(Piece));
	QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);
	QCOMPARE(Loaded.count(), 1);
}

void lcModelInstanceTests::PreviewAssetChanges()
{
	class TestPreview : public lcPreviewDockWidget
	{
	public:
		TestPreview() : lcPreviewDockWidget(nullptr) {}
		using lcPreviewDockWidget::mLabel;
		using lcPreviewDockWidget::mViewWidget;
	};

	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	QFile Part(Directory.filePath("parts/test.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	Part.write("0 Test\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 stud.dat\n");
	Part.close();
	QFile Stud(Directory.filePath("p/stud.dat"));
	QVERIFY(Stud.open(QIODevice::WriteOnly));
	Stud.write("0 Stud\n3 16 0 0 0 1 0 0 0 1 0\n");
	Stud.close();

	QScopedValueRollback<lcPiecesLibrary*> Restore(gApplication->mLibrary);
	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	gApplication->mLibrary = &Library;
	QVERIFY(Library.Load(Directory.path(), false, false));
	const lcPieceDataRef Piece = Library.AcquirePieceData("test.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);

	TestPreview Preview;
	QVERIFY(!Preview.isVisible());
	QVERIFY(Preview.SetCurrentPiece(Piece.Get(), 16));
	// Publication requires the UI thread, even if the worker already finished.
	QVERIFY(Piece->IsLoading());
	QCOMPARE(Preview.mLabel->text(), QString("Loading..."));
	QTRY_COMPARE(Preview.mLabel->text(), QString("Test"));
	QVERIFY(!Preview.mViewWidget->isHidden());

	// A selection change must also leave deferred model geometry asynchronous.
	QFile ModelFile(Directory.filePath("model.ldr"));
	QVERIFY(ModelFile.open(QIODevice::WriteOnly));
	ModelFile.write("0 Model\n3 16 0 0 0 10 0 0 0 10 0\n");
	ModelFile.close();
	Project Source(true);
	QVERIFY(Source.Load(ModelFile.fileName()));
	lcPieceData* ModelData = Source.GetMainModel()->GetPieceData();
	QVERIFY(Preview.SetCurrentPiece(ModelData, 16));
	QVERIFY(ModelData->IsLoading());
	QVERIFY(Preview.SetCurrentPiece(Piece.Get(), 16));
	QTRY_COMPARE(ModelData->GetAssetState(), lcAssetState::Loaded);
	QCOMPARE(Preview.mLabel->text(), QString("Test"));

	Library.UpdateStudStyleAndColors(lcStudStyle::Plain, true);
	QCOMPARE(Preview.mLabel->text(), QString("Loading..."));
	QTRY_COMPARE(Preview.mLabel->text(), QString("Test"));

	QVERIFY(Part.remove());
	Library.UpdateStudStyleAndColors(lcStudStyle::Plain, false);
	QCOMPARE(Preview.mLabel->text(), QString("Loading..."));
	QTRY_COMPARE(Preview.mLabel->text(), QString("Preview unavailable"));
	QVERIFY(Preview.mViewWidget->isHidden());
}

void lcModelInstanceTests::AssetUpdateThrottle()
{
	class TestWindow : public lcMainWindow
	{
	public:
		using lcMainWindow::CreateStatusBar;
		using lcMainWindow::mAssetUpdateScheduled;
		using lcMainWindow::mStatusRequiredAssets;
	};
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ nullptr };
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;
	TestWindow Window;
	Window.CreateStatusBar();
	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	QFile File(Directory.filePath("parts/throttle.dat"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Throttle test\n3 16 0 0 0 1 0 0 0 1 0\n");
	File.close();
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	QVERIFY(Library->Load(Directory.path(), false, false));
	lcPieceDataRef Piece = Library->AcquirePieceData("throttle.dat", nullptr, lcAcquirePieceDataFlag::None);
	QVERIFY(Piece);
	Window.mStatusRequiredAssets.insert(Piece.Get());
	Library->RequestPieceDataLoad(Piece.Get(), lcLoadPriority::Normal);
	QVERIFY(Window.mAssetUpdateScheduled);
	QSignalSpy Loaded(Library, &lcPiecesLibrary::PartLoaded);
	Window.ScheduleAssetUpdate();

	// Blocking readiness publishes the mesh without waiting for the UI timer or callbacks.
	QVERIFY(Library->WaitForPieceData(Piece));
	QCOMPARE(Piece->GetAssetState(), lcAssetState::Loaded);
	QVERIFY(Piece->GetMesh());
	QCOMPARE(Loaded.count(), 0);
	QVERIFY(Window.mAssetUpdateScheduled);
	QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);
	QCOMPARE(Loaded.count(), 1);
	QVERIFY(Window.mAssetUpdateScheduled); // Settlement uses the same pending update.
	QTRY_VERIFY(!Window.mAssetUpdateScheduled);

}

void lcModelInstanceTests::TexmapFallbackLoading()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	const QByteArray Start = "0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n";
	const QByteArray Triangle = "3 16 0 0 0 1 0 0 0 1 0\n";
	const QByteArray Fallback = "0 !TEXMAP FALLBACK\n3 4 20 0 0 21 0 0 20 1 0\n";

	for (int Case = 0; Case < 5; Case++)
	{
		if (Case == 1)
		{
			QFile Texture(Directory.filePath("missing.png"));

			QVERIFY(Texture.open(QIODevice::WriteOnly));
			QVERIFY(Texture.write("invalid image") > 0);
		}

		if (Case == 3)
		{
			QImage Image(4, 4, QImage::Format_RGB888);

			Image.fill(Qt::red);
			QVERIFY(Image.save(Directory.filePath("missing.png")));
		}

		QFile File(Directory.filePath(QString("case%1.ldr").arg(Case)));

		QVERIFY(File.open(QIODevice::WriteOnly));

		const QByteArray Text = "0 Fallback test\n" + Start + Triangle + (Case == 2 ? QByteArray() : Fallback) + "0 !TEXMAP END\n";

		QCOMPARE(File.write(Text), qint64(Text.size()));
		File.close();

		Project Document;

		QVERIFY(Document.Load(File.fileName()));

		lcModel* Model = Document.GetMainModel();

		// Repeat the valid image case with only the event loop driving upload retries.
		if (Case == 4)
			QTRY_COMPARE(Model->GetPieceData()->GetAssetState(), lcAssetState::Loaded);
		else
			Model->WaitForAssets();

		lcMesh* Mesh = Model->GetPieceData()->GetMesh();

		if (Case == 2)
		{
			QVERIFY(!Mesh);
			QCOMPARE(Model->GetPieceData()->GetAssetState(), lcAssetState::Failed);
		}
		else
		{
			QVERIFY(Mesh);
			QCOMPARE(Mesh->mNumTexturedVertices, 0);
			QCOMPARE(Mesh->mBoundingBox.Max.x, 21.0f);
		}
	}
}

void lcModelInstanceTests::TexmapFallbackIncludes()
{
	struct ScopedLibrary
	{
		lcPiecesLibrary* Previous = gApplication->mLibrary;
		std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);

		ScopedLibrary() { gApplication->mLibrary = Library.get(); }

		~ScopedLibrary()
		{
			Library.reset();

			gApplication->mLibrary = Previous;
		}
	} Scope;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	const auto Write = [&](const char* Name, const QByteArray& Text)
	{
		QFile File(Directory.filePath(QString::fromLatin1(Name)));

		return File.open(QIODevice::WriteOnly) && File.write(Text) == Text.size();
	};

	QVERIFY(Write("parts/test.dat",
		"0 Test\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 mapped.dat\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 edgeparent.dat\n"));
	QVERIFY(Write("p/edgeparent.dat", "0 Shared parent\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 edges.dat\n"));
	QVERIFY(Write("p/edges.dat",
		"0 Edge-only primitive\n"
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n"
		"2 24 30 0 0 31 0 0\n"
		"0 !LDCAD SNAP_CLP [pos=30 0 0]\n"
		"0 !TEXMAP FALLBACK\n"
		"2 24 60 0 0 61 0 0\n"
		"0 !LDCAD SNAP_CLP [pos=60 0 0]\n"
		"0 !TEXMAP END\n"));
	const QByteArray Shadow = "0 Shadow test\n";
	QVERIFY(Write("shadow.bin", CreateAddonArchive("parts/test.dat", Shadow, 0100644, Shadow.size(), false, false)));
	QVERIFY(Write("p/mapped.dat",
		"0 Mapped primitive\n"
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n"
		"3 16 0 0 0 1 0 0 0 1 0\n"
		"0 !TEXMAP FALLBACK\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 fallback.dat\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 fallback.dat\n"
		"0 !TEXMAP END\n"));
	QVERIFY(Write("p/fallback.dat", "0 Fallback primitive\n0 !TEXMAP END\n3 4 20 0 0 21 0 0 20 1 0\n"));

	QVERIFY(Write("parts/cycle.dat", "0 Cycle test\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 loop.dat\n"));
	QVERIFY(Write("p/loop.dat",
		"0 Loop primitive\n"
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 missing.png\n"
		"3 16 0 0 0 1 0 0 0 1 0\n"
		"0 !TEXMAP FALLBACK\n"
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 available.png\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 loop.dat\n"
		"0 !TEXMAP END\n"
		"0 !TEXMAP END\n"));

	// A primitive and a part may share a name. TEXMAP file lookup selects the part.
	QVERIFY(Write("parts/same.dat", "0 Same-name part\n3 16 0 0 0 1 0 0 0 1 0\n"));
	QVERIFY(Write("p/same.dat",
		"0 Same-name primitive\n"
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 available.png\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 same.dat\n"
		"0 !TEXMAP END\n"));
	QVERIFY(Write("parts/collision.dat",
		"0 Source folder collision\n"
		"0 !TEXMAP START PLANAR 0 0 0 1 0 0 0 1 0 other.png\n"
		"3 16 0 0 0 1 0 0 0 1 0\n"
		"0 !TEXMAP FALLBACK\n"
		"3 16 0 0 0 1 0 0 0 1 0\n"
		"0 !TEXMAP END\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 same.dat\n"));

	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	QVERIFY(Library->Load(Directory.path(), false, false));

	lcPieceDataRef Piece = Library->AcquirePieceData("test.dat", nullptr, lcAcquirePieceDataFlag::None);

	QVERIFY(Piece);
	QVERIFY(Library->EnsurePieceDataAssetsReady(Piece));
	QVERIFY(Piece->GetMesh());
	QCOMPARE(Piece->GetMesh()->mNumTexturedVertices, 0);
	QCOMPARE(Piece->GetMesh()->mBoundingBox.Max.x, 21.0f);
	const lcMesh* Mesh = Piece->GetMesh();
	float MaxVertexX = 0.0f;
	for (int Index = 0; Index < Mesh->mNumVertices; Index++)
		MaxVertexX = lcMax(MaxVertexX, static_cast<const lcVertex*>(Mesh->mVertexData)[Index].Position.x);
	QCOMPARE(MaxVertexX, 61.0f);
	QCOMPARE(Piece->GetConnections().size(), size_t(1));
	QCOMPARE(Piece->GetConnections().front().Frame.GetTranslation().x, 60.0f);

	// The shared primitive cache must still hold its original textured branch.
	lcLibraryPrimitive* Primitive = Library->FindPrimitive("MAPPED.DAT");

	QVERIFY(Primitive);
	QVERIFY(Primitive->mMeshData.mHasTexturedGeometry);

	lcPieceDataRef Cycle = Library->AcquirePieceData("cycle.dat", nullptr, lcAcquirePieceDataFlag::None);

	QVERIFY(Cycle);
	QVERIFY(!Library->EnsurePieceDataAssetsReady(Cycle));
	QVERIFY(Library->GetPieceDataLoadError(Cycle.Get()).contains("Circular include"));

	lcLibraryPrimitive* SamePrimitive = Library->FindPrimitive("SAME.DAT");
	QVERIFY(SamePrimitive);
	const lcResult<lcOpenedLibraryFile> PrimitiveFile = Library->OpenPrimitiveFile(SamePrimitive);
	QVERIFY(PrimitiveFile);
	QVERIFY(PrimitiveFile.value().Source == SamePrimitive->mSource);
	QCOMPARE(PrimitiveFile.value().Source.FilePath, QFileInfo(Directory.filePath("p/same.dat")).canonicalFilePath());
	const lcResult<lcOpenedLibraryFile> SameFile = Library->OpenPieceDataFile("SAME.DAT");
	QVERIFY(SameFile);
	QVERIFY(SameFile.value().Source != PrimitiveFile.value().Source);
	QCOMPARE(SameFile.value().Source.FilePath, QFileInfo(Directory.filePath("parts/same.dat")).canonicalFilePath());
	const lcResult<lcOpenedLibraryFile> AliasFile = Library->OpenPieceDataFile("../parts/same.dat");
	QVERIFY(AliasFile);
	QVERIFY(AliasFile.value().Source == SameFile.value().Source);
	const lcResult<lcOpenedLibraryFile> CollisionFile = Library->OpenPieceDataFile("COLLISION.DAT");
	QVERIFY(CollisionFile);
	lcLibraryMeshData CollisionData;
	lcMeshLoader CollisionLoader(CollisionData, nullptr, lcMeshLoaderFlag::Optimize | lcMeshLoaderFlag::RequireAllIncludes);
	CollisionLoader.SetUnavailableTextures({ "OTHER" });
	QVERIFY(CollisionLoader.LoadMesh(*CollisionFile.value().File, LC_MESHDATA_SHARED));
	QVERIFY(CollisionLoader.GetError().isEmpty());
	QVERIFY(!CollisionData.IsEmpty());

	Cycle.Reset();
	Piece.Reset();
}

void lcModelInstanceTests::MeshCacheBackgroundWrite()
{
	lcLoadDefaultColors(lcStudStyle::Plain);

	class CacheLibrary : public lcPiecesLibrary
	{
	public:
		CacheLibrary() : lcPiecesLibrary(lcStudStyle::Plain, false) {}
		bool ReadArchiveCacheFile(const QString& FileName, lcMemFile& CacheFile)
		{
			return ReadCacheFile(FileName, CacheFile, CacheType::Archive);
		}

		using lcPiecesLibrary::SaveBuiltPieceDataCache;
		using lcPiecesLibrary::mArchiveCheckSum;
		using lcPiecesLibrary::mCacheWrites;
		void SetArchiveCheckSum(quint32 Value)
		{
			mArchiveCheckSum = { Value, Value, Value, Value, Value, Value };
		}
		void SetOfficialArchiveSize(qint64 Value) { mArchiveCheckSum.OfficialSize = Value; }
	};

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QSemaphore Started, Resume;
	CacheLibrary Library;
	Library.SetArchiveCheckSum(17);

	// Hold the writer to prove queuing neither compresses nor writes on the caller.
	QThreadPool* Pool = QThreadPool::globalInstance();
	const int MaxThreadCount = Pool->maxThreadCount();
	Pool->setMaxThreadCount(1);
	QFuture<void> Blocker = QtConcurrent::run([&Started, &Resume]()
	{
		Started.release();
		Resume.acquire();
	});
	Started.acquire();
	struct ResumeOnExit
	{
		QSemaphore& Semaphore;
		QFuture<void>& Blocker;
		QThreadPool* Pool;
		int MaxThreadCount;
		~ResumeOnExit()
		{
			Semaphore.release();
			Blocker.waitForFinished();
			Pool->setMaxThreadCount(MaxThreadCount);
		}
	} ResumeGuard{ Resume, Blocker, Pool, MaxThreadCount };

	lcPieceSourceSnapshot Source;
	Source.ZipFileType = lcZipFileType::Official;
	Source.StudStyle = lcStudStyle::Plain;
	Source.CachePath = Directory.filePath("mesh.cache");
	QFile Existing(Source.CachePath);
	QVERIFY(Existing.open(QIODevice::WriteOnly));
	QCOMPARE(Existing.write("previous cache"), qint64(14));
	Existing.close();

	{
		lcMesh Mesh;
		Mesh.CreateBox();
		Library.SaveBuiltPieceDataCache(Source, Mesh);
		QCOMPARE(Library.mCacheWrites.size(), size_t(1));
	}

	QVERIFY(Existing.open(QIODevice::ReadOnly));
	QCOMPARE(Existing.readAll(), QByteArray("previous cache"));
	Existing.close();

	// The job owns serialized bytes and a checksum snapshot, not the live mesh/library data.
	Library.SetOfficialArchiveSize(18);
	Resume.release();
	Library.mCacheWrites.front().waitForFinished();
	lcMemFile Data;
	QVERIFY(!Library.ReadArchiveCacheFile(Source.CachePath, Data));
	Library.SetOfficialArchiveSize(17);
	QVERIFY(Library.ReadArchiveCacheFile(Source.CachePath, Data));
	quint32 MeshSettings;
	QVERIFY(Data.ReadU32(MeshSettings)); // Mesh settings precede the existing mesh file format.
	lcMesh Restored;
	QVERIFY(Restored.FileLoad(Data));
	lcConnections RestoredConnections;
	QVERIFY(lcLoadConnections(Data, RestoredConnections));
	QVERIFY(RestoredConnections.empty());
	QCOMPARE(Restored.mNumVertices, quint32(24));
	Restored.FinalizeSections();

	// Destruction drains queued writes without needing the UI event loop.
	{
		CacheLibrary DrainingLibrary;
		DrainingLibrary.SetArchiveCheckSum(17);
		Source.CachePath = Directory.filePath("drained.cache");
		DrainingLibrary.SaveBuiltPieceDataCache(Source, Restored);
	}
	QVERIFY(Library.ReadArchiveCacheFile(Source.CachePath, Data));
}

void lcModelInstanceTests::FileIntegerWriteCounts()
{
	const std::array<quint32, 2> Values32 = { 0x12345678u, 0x9abcdef0u };
	const std::array<quint64, 2> Values64 = { 0x0123456789abcdefull, 0xfedcba9876543210ull };
	lcMemFile File;
	QCOMPARE(File.WriteU32(Values32.data(), Values32.size()), Values32.size());
	QCOMPARE(File.WriteU64(Values64.data(), Values64.size()), Values64.size());
	File.Seek(0, SEEK_SET);
	std::array<quint32, 2> Read32{};
	std::array<quint64, 2> Read64{};
	QCOMPARE(File.ReadU32(Read32.data(), Read32.size()), Read32.size());
	QCOMPARE(File.ReadU64(Read64.data(), Read64.size()), Read64.size());
	QCOMPARE(Read32[0], Values32[0]);
	QCOMPARE(Read32[1], Values32[1]);
	QCOMPARE(Read64[0], Values64[0]);
	QCOMPARE(Read64[1], Values64[1]);
}

void lcModelInstanceTests::FileStringRejectsTruncatedPayload()
{
	lcMemFile File;
	File.WriteU32(4);
	File.WriteBuffer("abc", 3);
	File.Seek(0, SEEK_SET);

	std::string Value = "previous";
	QVERIFY(!File.ReadString(Value));
	QVERIFY(Value == "previous");
}

void lcModelInstanceTests::MeshCacheValidation_data()
{
	QTest::addColumn<bool>("WideIndices");
	QTest::addColumn<quint16>("Primitive");
	QTest::addColumn<quint32>("Offset");
	QTest::addColumn<quint32>("Count");
	QTest::addColumn<quint32>("VertexIndex");
	QTest::addColumn<bool>("Accepted");

	for (bool Wide : { false, true })
	{
		const QByteArray Prefix = Wide ? "wide-" : "short-";
		const quint32 ElementSize = Wide ? 4 : 2;
		const auto Row = [&](const char* Name, quint16 Primitive, quint32 Offset, quint32 Count, quint32 VertexIndex, bool Accepted)
		{
			QTest::newRow((Prefix + Name).constData()) << Wide << Primitive << Offset << Count << VertexIndex << Accepted;
		};

		Row("triangles", LC_MESH_TRIANGLES, 3 * ElementSize, 3, 2, true);
		Row("lines", LC_MESH_LINES, 0, 6, 2, true);
		Row("textured", LC_MESH_TEXTURED_TRIANGLES, 0, 6, 2, true);
		Row("conditional", LC_MESH_CONDITIONAL_LINES, 0, 2, 0, true);
		Row("empty", LC_MESH_TRIANGLES, 6 * ElementSize, 0, 0, true);
		Row("offset", LC_MESH_TRIANGLES, 1000, 3, 0, false);
		Row("alignment", LC_MESH_TRIANGLES, 1, 3, 0, false);
		Row("count", LC_MESH_TRIANGLES, 0, 999, 0, false);
		Row("triangle-count", LC_MESH_TRIANGLES, 0, 2, 0, false);
		Row("line-count", LC_MESH_LINES, 0, 3, 0, false);
		Row("vertex", LC_MESH_TRIANGLES, 0, 3, Wide ? 65536 : 3, false);
		Row("textured-vertex", LC_MESH_TEXTURED_TRIANGLES, 0, 3, 3, false);
		Row("conditional-offset", LC_MESH_CONDITIONAL_LINES, 2, 2, 0, false);
		Row("conditional-count", LC_MESH_CONDITIONAL_LINES, 0, 1, 0, false);
		Row("primitive", 3, 0, 0, 0, false);
		Row("signed-offset", LC_MESH_TRIANGLES, 0xffffffff, 0, 0, false);
		Row("signed-count", LC_MESH_TRIANGLES, 0, 0xffffffff, 0, false);
	}
}

void lcModelInstanceTests::MeshCacheValidation()
{
	QFETCH(bool, WideIndices);
	QFETCH(quint16, Primitive);
	QFETCH(quint32, Offset);
	QFETCH(quint32, Count);
	QFETCH(quint32, VertexIndex);
	QFETCH(bool, Accepted);

	lcMemFile File;
	File.WriteU32(LC_FOURCC('M', 'E', 'S', 'H'));
	File.WriteU32(0x0123);
	File.WriteU32(0);
	for (int Index = 0; Index < 7; Index++)
		File.WriteFloat(0);

	const quint32 VertexCount = WideIndices ? 65536 : 3;
	File.WriteU32(VertexCount);
	File.WriteU32(3);
	File.WriteU32(2);
	File.WriteU32(6);
	File.WriteU16(LC_NUM_MESH_LODS);
	File.WriteU16(1);
	File.WriteU16(0);
	File.WriteU32(16);
	File.WriteU32(Offset);
	File.WriteU32(Count);
	File.WriteU16(Primitive);
	for (int Index = 0; Index < 7; Index++)
		File.WriteFloat(0);
	File.WriteU16(0);

	const QByteArray Vertices(VertexCount * sizeof(lcVertex) + 3 * sizeof(lcVertexTextured) + 2 * sizeof(lcVertexConditional), 0);
	File.WriteBuffer(Vertices.constData(), Vertices.size());
	for (int Index = 0; Index < 6; Index++)
	{
		if (WideIndices)
			File.WriteU32(VertexIndex);
		else
			File.WriteU16(VertexIndex);
	}
	File.Seek(0, SEEK_SET);

	lcMesh Mesh;
	QCOMPARE(Mesh.FileLoad(File), Accepted);
}

void lcModelInstanceTests::MeshSectionCountOverflow()
{
	lcLibraryMeshData Data;
	Data.mData[LC_MESHDATA_HIGH].mVertices.resize(2);
	for (lcMeshLoaderVertex& Vertex : Data.mData[LC_MESHDATA_HIGH].mVertices)
	{
		Vertex.Position = lcVector3(0, 0, 0);
		Vertex.Normal = lcVector3(0, 0, 1);
		Vertex.NormalWeight = 1;
	}

	std::vector<lcMeshLoaderMaterial> Materials(65536);
	for (size_t Index = 0; Index < Materials.size(); Index++)
	{
		Materials[Index].Color = static_cast<quint32>(Index);
		std::unique_ptr<lcMeshLoaderSection> Section(new lcMeshLoaderSection(LC_MESH_LINES, &Materials[Index]));
		Section->mIndices = { 0, 1 };
		Data.mData[LC_MESHDATA_HIGH].mSections.push_back(std::move(Section));
	}

	std::unique_ptr<lcMesh> Mesh(Data.CreateMesh(nullptr));
	QVERIFY(!Mesh);
}

void lcModelInstanceTests::HeaderBeforeEmbeddedData()
{
	QTemporaryDir Directory;
	const QByteArray Header = "0 Title\n0 Author: X\n";
	const QByteArray Data = "0 !DATA image.png\n0 !: YQ==\n";
	const QByteArray Explicit = "0 FILE main.ldr\n0 Main\n0 NOFILE\n";

	for (const QByteArray& Suffix : { QByteArray(), Explicit })
	{
		QFile File(Directory.filePath("header.ldr"));
		QVERIFY(File.open(QIODevice::WriteOnly));
		File.write(Header + Data + Suffix);
		File.close();

		Project Document;
		QVERIFY(Document.Load(File.fileName()));
		QCOMPARE(Document.GetModels().size(), size_t(1));
		QCOMPARE(Document.GetMainModel()->GetFileName(), Suffix.isEmpty() ? QString("header.ldr") : QString("main.ldr"));
		if (Suffix.isEmpty())
			QCOMPARE(Document.GetMainModel()->GetProperties().mAuthor, QString("X"));
		QCOMPARE(Document.GetEmbeddedData().size(), size_t(1));
		QVERIFY(Document.Save(File.fileName()));
		QVERIFY(File.open(QIODevice::ReadOnly));
		QCOMPARE(File.readAll(), Header + Data + Suffix);
	}
}

void lcModelInstanceTests::EmbeddedDataAfterLastPieceDeletion()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	const QByteArray DataBlock = "0 !DATA unused.bin\n0 !: YQ==\n";
	const QByteArray Fixture =
		"0 Ordinary model\n"
		"0 !LEOCAD CAMERA POSITION -500 0 0\n"
		"0 !LEOCAD CAMERA TARGET_POSITION -500 0 -100\n"
		"0 !LEOCAD CAMERA UP_VECTOR 0 1 0\n"
		"0 !LEOCAD CAMERA NAME Saved camera\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n" + DataBlock;
	QFile File(Directory.filePath("implicit.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	Project Document(true);
	QVERIFY(Document.Load(File.fileName()));
	QVERIFY(Document.Save(File.fileName()).has_value());
	QVERIFY(File.open(QIODevice::ReadOnly));
	QCOMPARE(File.readAll(), Fixture);
	File.close();

	lcModel* Model = Document.GetMainModel();
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	QCOMPARE(Model->GetCameras().size(), size_t(1));
	Model->GetPieces().front()->SetSelected(true);
	Model->DeleteSelectedObjects();
	QVERIFY(Model->GetPieces().empty());
	QVERIFY(Document.Save(File.fileName()).has_value());

	Project Reloaded(true);
	QVERIFY(Reloaded.Load(File.fileName()));
	QCOMPARE(Reloaded.GetModels().size(), size_t(1));
	QVERIFY(Reloaded.GetMainModel()->GetPieces().empty());
	QCOMPARE(Reloaded.GetMainModel()->GetCameras().size(), size_t(1));
	QCOMPARE(Reloaded.GetEmbeddedData().size(), size_t(1));
	QCOMPARE(Reloaded.GetEmbeddedData().front()->RawBlock, DataBlock);
}

void lcModelInstanceTests::AssetSourcePathsStayInMemory()
{
	QTemporaryDir Original, Destination;
	QVERIFY(Original.isValid());
	QVERIFY(Destination.isValid());
	const QByteArray Fixture =
		"0 FILE main.ldr\r\n0 Main\r\n0 NOFILE\r\n"
		"0 !DATA unused.bin\r\n0 !: YQ==\r\n";
	QFile Input(Original.filePath("main.mpd"));
	QVERIFY(Input.open(QIODevice::WriteOnly));
	QCOMPARE(Input.write(Fixture), qint64(Fixture.size()));
	Input.close();

	Project Document;
	QVERIFY(Document.Load(Input.fileName()));
	lcModel* Main = Document.GetMainModel();
	QVERIFY(Main->GetAssetSourceState().Directories.empty());
	QVERIFY(Main->GetAssetSourceState().PreferCurrentDirectory);
	QFile Saved(Destination.filePath("copy.mpd"));
	QVERIFY(Document.Save(Saved.fileName()));
	QVERIFY(Saved.open(QIODevice::ReadOnly));
	QCOMPARE(Saved.readAll(), Fixture);
	Saved.close();
	const std::vector<QString> SaveAsOrder{ Destination.path(), Original.path() };
	QVERIFY(Main->GetAssetSearchDirectories() == SaveAsOrder);

	Project Reloaded;
	QVERIFY(Reloaded.Load(Saved.fileName()));
	QVERIFY(Reloaded.GetMainModel()->GetAssetSourceState().Directories.empty());

	QFile ChildFile(Original.filePath("child.ldr"));
	QVERIFY(ChildFile.open(QIODevice::WriteOnly));
	ChildFile.write("0 Child\n");
	ChildFile.close();
	Project Source;
	QVERIFY(Source.Load(ChildFile.fileName()));
	QVERIFY(Document.Merge({ &Source }));
	lcModel* Child = Document.GetModel("child.ldr");
	QVERIFY(Child);
	const std::vector<QString> MergeOrder{ Original.path(), Destination.path() };
	QVERIFY(Child->GetAssetSearchDirectories() == MergeOrder);
	const lcResult<QByteArray> Clipboard = Document.SerializeModel(Child, true, 0, lcModelSaveMode::Document);
	QVERIFY(Clipboard);
	QVERIFY(!Clipboard.value().contains("MODEL ASSET_SOURCE"));
	QVERIFY(Document.Save(Saved.fileName()));
	QVERIFY(Saved.open(QIODevice::ReadOnly));
	QVERIFY(!Saved.readAll().contains("MODEL ASSET_SOURCE"));
}

void lcModelInstanceTests::ModelTerminatorsAndClipboardIdentity()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	const QByteArray Main =
		"0 FILE main.ldr\n0 Main\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n";
	const QByteArray Child = "0 FILE child.ldr\n0 Child";
	const QByteArray Fixture = Main + Child;
	const QByteArray Expected = Main + "0 NOFILE\n" + Child + "\n0 NOFILE\n";
	QFile File(Directory.filePath("model.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	Project Document;
	QVERIFY(Document.Load(File.fileName()));
	QVERIFY(Document.Save(File.fileName()));
	QVERIFY(File.open(QIODevice::ReadOnly));
	QCOMPARE(File.readAll(), Expected);
	File.close();

	Project Other;
	QVERIFY(Other.Load(File.fileName()));
	QByteArray RoundTrip;
	QTextStream Stream(&RoundTrip, QIODevice::WriteOnly);
	QVERIFY(Other.Save(Stream));
	QCOMPARE(RoundTrip, Expected);

	lcModel* Root = Document.GetMainModel();
	const lcResult<QByteArray> Export = Document.SerializeModel(Root, false, 0, lcModelSaveMode::CompletedModel);
	QVERIFY(Export);
	QCOMPARE(int(Export.value().count("0 NOFILE")), 2);
	QCOMPARE(Root->GetPieces().size(), size_t(1));
	Root->GetPieces().front()->SetSelected(true);
	const lcResult<QByteArray> Selection = Document.SerializeModel(Root, true, 0, lcModelSaveMode::Document);
	QVERIFY(Selection);
	QVERIFY(Selection.value().startsWith("0 FILE main.ldr\n"));
	QCOMPARE(int(Selection.value().count("0 NOFILE")), 2);
	QVERIFY(!Selection.value().contains("CLIPBOARD"));
	QVERIFY(!Selection.value().contains(Document.GetClipboardIdentity().toString().toUtf8()));

	const lcClipboardData Copy{ Selection.value(), Document.GetClipboardIdentity() };
	const std::unique_ptr<QMimeData> MimeData(Copy.ToMimeData());
	QCOMPARE(MimeData->data("application/vnd.leocad-clipboard"), Selection.value());
	const lcClipboardData Clipboard = lcClipboardData::FromMimeData(MimeData.get());
	QCOMPARE(Clipboard.ProjectId, Document.GetClipboardIdentity());
	QCOMPARE(Clipboard.Data, Selection.value());

	for (Project* Target : { &Document, &Other })
	{
		const lcResult<lcModel*> Imported = Target->ImportClipboard(Clipboard, *Target->GetMainModel());
		QVERIFY(Imported);
		const std::unique_ptr<lcModel> Wrapper(Imported.value());
		QVERIFY(Wrapper);
		QCOMPARE(Wrapper->GetPieces().size(), size_t(1));
		const lcModel* ImportedChild = Wrapper->GetPieces().front()->mPieceData->GetModel();
		QVERIFY(ImportedChild);
		QCOMPARE(ImportedChild == Target->GetModel("child.ldr"), Target == &Document);
		QCOMPARE(Target->GetModels().size(), Target == &Document ? size_t(2) : size_t(3));
	}

	MimeData->removeFormat("application/vnd.leocad-clipboard-project");
	QVERIFY(lcClipboardData::FromMimeData(MimeData.get()).ProjectId.isNull());

	Project Plain;
	const lcResult<QByteArray> Single = Plain.SerializeModel(Plain.GetMainModel(), false, 0, lcModelSaveMode::Document);
	QVERIFY(Single);
	QVERIFY(!Single.value().contains("0 FILE "));
	QVERIFY(!Single.value().contains("0 NOFILE"));
}

void lcModelInstanceTests::PasteUndoRestoresCleanProject()
{
	QTemporaryDir Directory;
	QFile File(Directory.filePath("host.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE host.ldr\n0 Host\n0 NOFILE\n0 FILE child.ldr\n0 Child\n0 NOFILE\n");
	File.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	const QScopedValueRollback<lcClipboardData> RestoreClipboard(gApplication->mClipboard, lcClipboardData());
	QVERIFY(Document.Load(File.fileName()));
	lcModel* Main = Document.GetMainModel();
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Main, false);
	gApplication->mClipboard.ProjectId = Document.GetClipboardIdentity();
	gApplication->mClipboard.Data = "0 FILE wrapper.ldr\n0 Wrapper\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n0 FILE child.ldr\n0 Child\n";
	QVERIFY(Main->Paste(false));
	QVERIFY(Document.IsModified());
	QCOMPARE(Main->GetPieces().size(), size_t(1));
	Main->UndoAction();
	QVERIFY(Main->GetPieces().empty());
	QVERIFY(!Document.IsModified());

	// A definition imported from another project survives undo of its placement.
	gApplication->mClipboard.ProjectId = QUuid();
	QVERIFY(Main->Paste(false));
	Main->UndoAction();
	QCOMPARE(Document.GetModels().size(), size_t(3));
	QVERIFY(Document.IsModified());
}

void lcModelInstanceTests::MergeIdenticalEmbeddedData()
{
	QTemporaryDir Directory;
	QFile File(Directory.filePath("host.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE host.ldr\n0 Host\n0 NOFILE\n0 !DATA image.png\n0 !: YWJj\n");
	File.close();
	Project Document;
	QVERIFY(Document.Load(File.fileName()));

	File.setFileName(Directory.filePath("child.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE child.ldr\n0 Child\n0 NOFILE\n0 !DATA image.png\n0 !: YWJj\n0 !DATA other.png\n0 !: YWJj\n");
	File.close();
	Project Source;
	QVERIFY(Source.Load(File.fileName()));
	QVERIFY(Document.Merge({ &Source }));
	QCOMPARE(Document.GetEmbeddedData().size(), size_t(2));
	QByteArray Saved;
	QTextStream Stream(&Saved, QIODevice::WriteOnly);
	QVERIFY(Document.Save(Stream));
	QCOMPARE(int(Saved.count("0 !DATA image.png")), 1);
	QCOMPARE(int(Saved.count("0 !DATA other.png")), 1);
}

void lcModelInstanceTests::MergeAfterFinalNoFile()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	const QByteArray First = "0 FILE first.ldr\n0 First\n0 NOFILE";
	const QByteArray Second = "0 Incoming preamble\n0 FILE second.ldr\n0 Second\n0 NOFILE";
	QFile File(Directory.filePath("first.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	QCOMPARE(File.write(First), qint64(First.size()));
	File.close();
	Project Document;
	QVERIFY(Document.Load(File.fileName()));

	File.setFileName(Directory.filePath("second.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	QCOMPARE(File.write(Second), qint64(Second.size()));
	File.close();
	Project Source;
	QVERIFY(Source.Load(File.fileName()));
	QVERIFY(Document.Merge({ &Source }));
	QByteArray Saved;
	QTextStream Stream(&Saved, QIODevice::WriteOnly);
	QVERIFY(Document.Save(Stream));
	QCOMPARE(Saved, First + "\r\n" + Second);
}

void lcModelInstanceTests::ImportInventoryKeepsMissingParts()
{
	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	QFile Part(Directory.filePath("parts/3001.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	Part.write("0 Brick\n3 16 0 0 0 10 0 0 0 10 0\n");
	Part.close();

	QScopedValueRollback<lcPiecesLibrary*> Restore(gApplication->mLibrary);
	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	gApplication->mLibrary = &Library;
	QVERIFY(Library.Load(Directory.path(), false, false));

	Project Document;
	QVERIFY(Document.ImportInventory({ { "3847a", 2, 4 }, { "3001", 1, 1 } }, "inventory.ldr", QString()));
	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Document.GetMainModel()->GetPieces();
	QCOMPARE(Pieces.size(), size_t(3));

	for (size_t Index = 0; Index < 2; Index++)
	{
		QCOMPARE(Pieces[Index]->GetID(), QString("3847a.dat"));
		QCOMPARE(Pieces[Index]->GetColorCode(), 4u);
		QCOMPARE(Pieces[Index]->mPieceData->GetAssetState(), lcAssetState::Failed);
		QCOMPARE(Pieces[Index]->mPieceData->GetDisplayMesh(), Library.GetLoadingMesh());
		QVERIFY(Pieces[Index]->GetWorldMatrix().GetTranslation().y < Pieces[Index + 1]->GetWorldMatrix().GetTranslation().y);
	}

	QCOMPARE(Pieces[2]->mPieceData->GetAssetState(), lcAssetState::Loaded);
}

void lcModelInstanceTests::SaveRejectsReferenceCollisions()
{
	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("new"));
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	const QByteArray Triangle = "0 Triangle\n3 16 0 0 0 10 0 0 0 10 0\n";
	QFile Part(Directory.filePath("parts/3001.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	Part.write(Triangle);
	Part.close();
	QFile Child(Directory.filePath("child.ldr"));
	QVERIFY(Child.open(QIODevice::WriteOnly));
	const QByteArray ChildData = "0 Child\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 leaf.ldr\n";
	Child.write(ChildData);
	Child.close();
	QFile Leaf(Directory.filePath("leaf.ldr"));
	QVERIFY(Leaf.open(QIODevice::WriteOnly));
	Leaf.write(Triangle);
	Leaf.close();
	QFile Host(Directory.filePath("host.ldr"));
	QVERIFY(Host.open(QIODevice::WriteOnly));
	Host.write("0 Host\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n");
	Host.close();

	QScopedValueRollback<lcPiecesLibrary*> Restore(gApplication->mLibrary);
	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	gApplication->mLibrary = &Library;
	QVERIFY(Library.Load(Directory.path(), false, false));
	Project Document;
	QVERIFY(Document.Load(Host.fileName()));
	QCOMPARE(Document.GetMainModel()->GetPieces().size(), size_t(2));
	QVERIFY(!Document.Save(Directory.filePath("new/3001.DAT")));
	QVERIFY(!Document.Save(Directory.filePath("new/child.ldr")));
	QVERIFY(!QFileInfo::exists(Directory.filePath("new/3001.DAT")));
	QVERIFY(!QFileInfo::exists(Directory.filePath("new/child.ldr")));
	QVERIFY(!Document.Save(Child.fileName()));
	QVERIFY(!Document.Save(Leaf.fileName()));
	QCOMPARE(Document.GetFileName(), Host.fileName());
	QVERIFY(!Document.IsModified());
	QVERIFY(Child.open(QIODevice::ReadOnly));
	QCOMPARE(Child.readAll(), ChildData);
	QVERIFY(Document.Save(Directory.filePath("copy.ldr")));
	Project Reloaded;
	QVERIFY(Reloaded.Load(Document.GetFileName()));
	QCOMPARE(Reloaded.GetMainModel()->GetPieces().size(), size_t(2));

	// An explicit FILE keeps its own name regardless of the destination.
	QFile Explicit(Directory.filePath("explicit.mpd"));
	QVERIFY(Explicit.open(QIODevice::WriteOnly));
	Explicit.write("0 FILE main.ldr\n0 Main\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	Explicit.close();
	Project Named;
	QVERIFY(Named.Load(Explicit.fileName()));
	QVERIFY(Named.Save(Directory.filePath("new/3001.dat")));
	Project Reopened;
	QVERIFY(Reopened.Load(Named.GetFileName()));
	QCOMPARE(Reopened.GetMainModel()->GetPieces().size(), size_t(1));

	// An external file in the destination folder would resolve to the MPD itself.
	QFile External(Directory.filePath("external.mpd"));
	QVERIFY(External.open(QIODevice::WriteOnly));
	External.write("0 FILE main.ldr\n0 Main\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n");
	External.close();
	Project Referencing;
	QVERIFY(Referencing.Load(External.fileName()));
	QVERIFY(!Referencing.Save(Directory.filePath("new/child.ldr")));
	QVERIFY(!QFileInfo::exists(Directory.filePath("new/child.ldr")));
}

void lcModelInstanceTests::ReorderSubmodels()
{
	QTemporaryDir Directory;
	QFile Host(Directory.filePath("host.mpd"));
	QVERIFY(Host.open(QIODevice::WriteOnly));
	Host.write("0 FILE first.ldr\n0 First\n0 FILE second.ldr\n0 Second\n");
	Host.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	QVERIFY(Document.Load(Host.fileName()));
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Document.GetMainModel(), false);
	QVERIFY(!Document.IsModified());
	QTimer::singleShot(0, []()
	{
		QDialog* Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
		QVERIFY(Dialog);
		QListWidget* List = Dialog->findChild<QListWidget*>("ModelList");
		if (!List || List->count() != 2)
		{
			Dialog->reject();
			QFAIL("Expected two submodels");
		}

		List->insertItem(0, List->takeItem(1));
		Dialog->accept();
	});
	Document.ShowModelListDialog();
	QCOMPARE(Document.GetMainModel()->GetFileName(), QString("second.ldr"));
	QVERIFY(Document.IsModified());
	QVERIFY(Document.Save(Host.fileName()));
	QVERIFY(!Document.IsModified());
	Project Reloaded;
	QVERIFY(Reloaded.Load(Host.fileName()));
	QCOMPARE(Reloaded.GetMainModel()->GetFileName(), QString("second.ldr"));
}

void lcModelInstanceTests::SaveAfterSubmodelDeletionAndMerge()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile Host(Directory.filePath("host.mpd"));
	QFile Incoming(Directory.filePath("incoming.mpd"));
	QVERIFY(Host.open(QIODevice::WriteOnly));
	QVERIFY(Incoming.open(QIODevice::WriteOnly));
	Host.write("0 FILE main.ldr\n0 Main\n");

	// Exercise allocator reuse between deleting the old models and loading replacements.
	for (int Index = 0; Index < 32; Index++)
	{
		Host.write("0 FILE old" + QByteArray::number(Index) + ".ldr\n0 Old\n");
		Incoming.write("0 FILE new" + QByteArray::number(Index) + ".ldr\n0 New\n");
	}
	Host.close();
	Incoming.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	QVERIFY(Document.Load(Host.fileName()));
	QCOMPARE(Document.GetModels().size(), size_t(33));
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Document.GetMainModel(), false);
	QTimer::singleShot(0, []()
	{
		QDialog* Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
		QVERIFY(Dialog);
		QListWidget* List = Dialog->findChild<QListWidget*>("ModelList");
		if (!List)
		{
			Dialog->reject();
			QFAIL("Missing submodel list");
		}
		while (List->count() > 1)
			delete List->takeItem(1);
		Dialog->accept();
	});
	Document.ShowModelListDialog();
	QCOMPARE(Document.GetModels().size(), size_t(1));

	Project Source;
	QVERIFY(Source.Load(Incoming.fileName()));
	QVERIFY(Document.Merge({ &Source }));
	QVERIFY(Document.Save(Host.fileName()));
	Project Reloaded;
	QVERIFY(Reloaded.Load(Host.fileName()));
	QCOMPARE(Reloaded.GetModels().size(), size_t(33));
	QCOMPARE(Reloaded.GetMainModel()->GetFileName(), QString("main.ldr"));
	for (int Index = 0; Index < 32; Index++)
		QCOMPARE(Reloaded.GetModels()[Index + 1]->GetFileName(), QString("new%1.ldr").arg(Index));
}

void lcModelInstanceTests::CircularPasteLeavesProjectUnchanged()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("host.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	const QByteArray Original("0 FILE host.ldr\n0 Host\n0 NOFILE\n0 FILE child.ldr\n0 Child\n0 NOFILE\n");
	QCOMPARE(File.write(Original), qint64(Original.size()));
	File.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcClipboardData> RestoreClipboard(gApplication->mClipboard, lcClipboardData());
	QVERIFY(Document.Load(File.fileName()));
	lcModel* Child = Document.GetModel("child.ldr");
	QVERIFY(Child);
	QVERIFY(!Document.IsModified());
	gApplication->mClipboard.Data =
		"0 FILE wrapper.ldr\n0 Wrapper\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 other.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
		"0 FILE other.ldr\n0 Other\n"
		"0 !DATA unused.png\n0 !: YWJj\n";

	const lcResult<void> Result = Child->Paste(false);
	QVERIFY(!Result);
	QVERIFY(Result.error().contains("circular"));
	QVERIFY(!Document.IsModified());
	QCOMPARE(Document.GetModels().size(), size_t(2));
	QVERIFY(Document.GetEmbeddedData().empty());
	QVERIFY(Child->GetPieces().empty());
	QByteArray Saved;
	QTextStream Stream(&Saved, QIODevice::WriteOnly);
	QVERIFY(Document.Save(Stream));
	QCOMPARE(Saved, Original);
}

void lcModelInstanceTests::ProjectFilesCategory()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	const auto WriteFile = [&Directory](const QString& Name, const QByteArray& Data)
	{
		QFile File(Directory.filePath(Name));
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};

	QVERIFY(WriteFile("host.mpd", "0 FILE host.ldr\n0 Host\n0 FILE embedded.ldr\n0 Embedded child\n"));
	QVERIFY(WriteFile("child.ldr", "0 External child\n3 16 0 0 0 10 0 0 0 10 0\n"));
	QVERIFY(WriteFile("embedded.ldr", "0 Shadowed external child\n3 16 0 0 0 10 0 0 0 10 0\n"));
	QVERIFY(WriteFile("part.DAT", "0 Local part\n3 16 0 0 0 20 0 0 0 20 0\n"));
	QVERIFY(WriteFile("notes.txt", "Not a model"));
	QVERIFY(QDir(Directory.path()).mkdir("nested"));
	QVERIFY(WriteFile("nested/hidden.ldr", "0 Nested model\n"));
#ifdef Q_OS_UNIX
	QVERIFY(QFile::link(Directory.filePath("host.mpd"), Directory.filePath("alias.mpd")));
#endif

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;

	lcMainWindow Window;
	lcPartSelectionWidget Widget(false, nullptr);
	Widget.SetCategory(lcPartCategoryType::Files, 0);
	lcPartSelectionListModel* List = Widget.findChild<lcPartSelectionListModel*>();
	QVERIFY(List);
	QCOMPARE(List->rowCount(), 0);

	QVERIFY(Scope.Current.Load(Directory.filePath("host.mpd")));
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	QVERIFY(!Library->AcquirePieceData("child.ldr", &Scope.Current, lcAcquirePieceDataFlag::None));
	Widget.UpdateProjectCategories();
	QCOMPARE(List->rowCount(), 2);
	QCOMPARE(List->data(List->index(0, 0), Qt::DisplayRole).toString(), QString("child.ldr"));
	QVERIFY(List->GetPieceData(0)->IsProject());
	QCOMPARE(QFileInfo(List->GetPieceData(0)->GetProject()->GetFileName()).canonicalFilePath(),
		QFileInfo(Directory.filePath("child.ldr")).canonicalFilePath());
	QVERIFY(List->GetPieceData(0) != Scope.Current.GetModels()[1]->GetPieceData());

	// Case-sensitive filesystems can contain distinct files sharing one registry key.
	if (!QFileInfo(Directory.filePath("CHILD.ldr")).exists())
	{
		QVERIFY(WriteFile("CHILD.ldr", "0 Different child\n3 16 0 0 0 30 0 0 0 30 0\n"));
		Widget.UpdateProjectCategories();
		QCOMPARE(List->rowCount(), 2);

		for (int Row = 0; Row < List->rowCount(); Row++)
		{
			const QString FileName = List->data(List->index(Row, 0), Qt::DisplayRole).toString();
			QCOMPARE(QFileInfo(List->GetPieceData(Row)->GetProject()->GetFileName()).canonicalFilePath(),
				QFileInfo(Directory.filePath(FileName)).canonicalFilePath());
		}

		QVERIFY(QFile::remove(Directory.filePath("CHILD.ldr")));
		Widget.UpdateProjectCategories();
	}

	QTreeWidget* Categories = Widget.findChild<QTreeWidget*>();
	QVERIFY(Categories);
	QCOMPARE(Categories->topLevelItem(2)->text(0), QString("Submodels"));
	QCOMPARE(Categories->topLevelItem(3)->text(0), QString("Files"));

	// References selected from Files keep their relative disk identity on save/reload.
	std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(lcPieceDataRef(List->GetPieceData(0)));
	Piece->Initialize(lcMatrix44Identity(), 1);
	Scope.Current.GetMainModel()->AddPiece(std::move(Piece));
	QCOMPARE(Scope.Current.GetMainModel()->GetPieces()[0]->GetID(), QString("child.ldr"));
	QVERIFY(Scope.Current.Save(Directory.filePath("host.mpd")));
	QFile SavedFile(Directory.filePath("host.mpd"));
	QVERIFY(SavedFile.open(QIODevice::ReadOnly));
	const QByteArray SavedData = SavedFile.readAll();
	QVERIFY(SavedData.contains(" child.ldr"));
	QVERIFY(!SavedData.contains("./"));
	Project Reloaded;
	QVERIFY(Reloaded.Load(Directory.filePath("host.mpd")));
	QCOMPARE(Reloaded.GetMainModel()->GetPieces().size(), size_t(1));
	QVERIFY(Reloaded.GetMainModel()->GetPieces()[0]->mPieceData->IsProject());
	QCOMPARE(Reloaded.GetMainModel()->GetPieces()[0]->GetID(), QString("child.ldr"));

	QVERIFY(WriteFile("new.mpd", "0 New file\n3 16 0 0 0 30 0 0 0 30 0\n"));
	QTRY_COMPARE(List->rowCount(), 3);
	QVERIFY(QFile::remove(Directory.filePath("new.mpd")));
	QTRY_COMPARE(List->rowCount(), 2);

	QTemporaryDir OtherDirectory;
	QVERIFY(OtherDirectory.isValid());
	QVERIFY(Scope.Current.Save(OtherDirectory.filePath("host.mpd")));
	Widget.UpdateProjectCategories();
	QCOMPARE(List->rowCount(), 0);
}

void lcModelInstanceTests::ProjectFilesRecoveryAndCycles()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkdir("nested"));

	const auto WriteFile = [&Directory](const QString& Name, const QByteArray& Data)
	{
		QFile File(Directory.filePath(Name));
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};

	QVERIFY(WriteFile("host.mpd", "0 FILE host.ldr\n0 Host\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 recovered.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 blocked.ldr\n"));
	QVERIFY(WriteFile("direct.ldr", "0 Direct cycle\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 host.mpd\n"));
	QVERIFY(WriteFile("indirect.mpd", "0 FILE root.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 branch.ldr\n0 FILE branch.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 nested/intermediate.ldr\n"));
	QVERIFY(WriteFile("nested/intermediate.ldr", "0 Intermediate\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 ../host.mpd\n"));
	QVERIFY(WriteFile("safe.ldr", "0 Safe\n3 16 0 0 0 10 0 0 0 10 0\n"));

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;

	QVERIFY(Scope.Current.Load(Directory.filePath("host.mpd")));
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	lcPieceData* Missing = Scope.Current.GetMainModel()->GetPieces()[0]->mPieceData.Get();
	lcPieceData* Blocked = Scope.Current.GetMainModel()->GetPieces()[1]->mPieceData.Get();
	QCOMPARE(Missing->GetAssetState(), lcAssetState::Failed);
	QCOMPARE(Blocked->GetAssetState(), lcAssetState::Failed);

	// The cycle check must also apply to identities already loaded in the project.
	lcPieceDataRef Cached = Library->AcquirePieceData("direct.ldr", &Scope.Current, lcAcquirePieceDataFlag::SearchProjectFolder);
	QVERIFY(Cached && Cached->IsProject());
	QVERIFY(!Library->AcquirePieceData("direct.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly));
	QVERIFY(!Library->AcquirePieceData("indirect.mpd", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly));

	lcMainWindow Window;
	lcPartSelectionWidget Widget(false, nullptr);
	Widget.SetCategory(lcPartCategoryType::Files, 0);
	lcPartSelectionListModel* List = Widget.findChild<lcPartSelectionListModel*>();
	QVERIFY(List);
	QCOMPARE(List->rowCount(), 1);
	QCOMPARE(QString::fromLatin1(List->GetPieceData(0)->mFileName), QString("safe.ldr"));

	QVERIFY(WriteFile("recovered.ldr", "0 Recovered\n3 16 0 0 0 20 0 0 0 20 0\n"));
	QVERIFY(WriteFile("blocked.ldr", "0 Blocked cycle\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 host.mpd\n"));
	QTRY_COMPARE(List->rowCount(), 2);
	QVERIFY(Missing->IsProject());
	QCOMPARE(Scope.Current.GetMainModel()->GetPieces()[0]->mPieceData.Get(), Missing);
	QCOMPARE(List->GetPieceData(0), Missing);
	QCOMPARE(Missing->GetAssetState(), lcAssetState::Loaded);
	QVERIFY(!Blocked->IsProject());
	QCOMPARE(Blocked->GetAssetState(), lcAssetState::Failed);

	// Retained identities must reload changed root files before checking dependencies.
	lcPieceDataRef Safe = Library->AcquirePieceData("safe.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly);
	QVERIFY(Safe);
	const Project* OriginalProject = Safe->GetProject();
	QVERIFY(WriteFile("safe.ldr", "0 Changed safe file\n3 16 0 0 0 30 0 0 0 30 0\n"));
	lcPieceDataRef Updated = Library->AcquirePieceData("safe.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly);
	QCOMPARE(Updated, Safe);
	QVERIFY(Updated->GetProject() != OriginalProject);
	QVERIFY(!Updated->GetProject()->HasFileChangedOnDisk());
	QVERIFY(WriteFile("safe.ldr", "0 Changed to cycle\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 host.mpd\n"));
	QVERIFY(!Library->AcquirePieceData("safe.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly));

	// An unchanged root can acquire a cycle through a changed external dependency.
	QVERIFY(WriteFile("reload.ldr", "0 Reload\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 nested/leaf.ldr\n"));
	QVERIFY(WriteFile("nested/leaf.ldr", "0 Leaf\n3 16 0 0 0 10 0 0 0 10 0\n"));
	lcPieceDataRef Root = Library->AcquirePieceData("reload.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly);
	QVERIFY(Root);
	QVERIFY(WriteFile("nested/leaf.ldr", "0 Changed leaf\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 ../host.mpd\n"));
	QVERIFY(!Library->AcquirePieceData("reload.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly));

	// Dependencies that were missing at load time must be revalidated when they appear.
	QVERIFY(WriteFile("missing-root.ldr", "0 Missing dependency\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 nested/new-leaf.ldr\n"));
	lcPieceDataRef MissingRoot = Library->AcquirePieceData("missing-root.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly);
	QVERIFY(MissingRoot);
	QVERIFY(WriteFile("nested/new-leaf.ldr", "0 New cycle\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 ../host.mpd\n"));
	QVERIFY(!Library->AcquirePieceData("missing-root.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly));
}

void lcModelInstanceTests::ProjectFilePopupOwnership()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile HostFile(Directory.filePath("host.ldr"));
	QVERIFY(HostFile.open(QIODevice::WriteOnly));
	HostFile.write("0 Host\n");
	HostFile.close();
	QFile ChildFile(Directory.filePath("child.ldr"));
	QVERIFY(ChildFile.open(QIODevice::WriteOnly));
	ChildFile.write("0 Child\n3 16 0 0 0 10 0 0 0 10 0\n");
	ChildFile.close();

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;
	QVERIFY(Scope.Current.Load(HostFile.fileName()));
	lcMainWindow Window;
	bool Picked = false;
	QTimer::singleShot(0, [&Picked]()
	{
		QMenu* Menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
		QVERIFY(Menu);
		lcPartSelectionPopup* Popup = Menu->findChild<lcPartSelectionPopup*>();
		QVERIFY(Popup);
		lcPartSelectionWidget* Picker = Popup->GetPartSelectionWidget();
		Picker->SetCategory(lcPartCategoryType::Files, 0);
		lcPartSelectionListModel* List = Picker->findChild<lcPartSelectionListModel*>();
		QCOMPARE(List->rowCount(), 1);
		Picker->SetCurrentPart(List->GetPieceData(0));
		Picked = QMetaObject::invokeMethod(Popup, "Accept", Qt::DirectConnection);
	});

	std::optional<lcPieceDataRef> Result = lcShowPartSelectionPopup(nullptr, {}, gDefaultColor, &Window, QPoint(0, 0));
	QVERIFY(Picked);
	QVERIFY(Result && Result.value());
	QVERIFY(Result.value()->IsProject());
	QCOMPARE(lcGetPiecesLibrary()->FindPieceData("child.ldr", &Scope.Current), Result.value().Get());
	QCOMPARE(Result.value()->GetProject()->GetFileName(), ChildFile.fileName());

	// Find/Replace keeps ownership after the popup result itself is released.
	lcFindReplaceParams Params;
	Params.ReplacePieceData = Result.value();
	Result.reset();
	QVERIFY(Params.ReplacePieceData->IsProject());
	QCOMPARE(lcGetPiecesLibrary()->FindPieceData("child.ldr", &Scope.Current), Params.ReplacePieceData.Get());
}

void lcModelInstanceTests::ProjectFileInsertionValidation()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(QDir(Directory.path()).mkdir("nested"));
	const auto WriteFile = [&Directory](const QString& Name, const QByteArray& Data)
	{
		QFile File(Directory.filePath(Name));
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};
	QVERIFY(WriteFile("host.mpd", "0 FILE host.ldr\n0 Host\n"));
	QVERIFY(WriteFile("child.ldr", "0 Child\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 nested/leaf.ldr\n"));
	QVERIFY(WriteFile("nested/leaf.ldr", "0 Leaf\n3 16 0 0 0 10 0 0 0 10 0\n"));

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;
	QVERIFY(Scope.Current.Load(Directory.filePath("host.mpd")));
	lcModel* Model = Scope.Current.GetMainModel();
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcPieceDataRef Data = lcGetPiecesLibrary()->AcquirePieceData("child.ldr", &Scope.Current, lcAcquirePieceDataFlag::ProjectFileOnly);
	QVERIFY(Data);
	const Project* Original = Data->GetProject();

	Model->SetPreviewInsertPieceInfo({ { Data.Get(), lcMatrix44Identity(), gDefaultColor } });
	QVERIFY(WriteFile("nested/leaf.ldr", "0 Updated leaf\n3 16 0 0 0 20 0 0 0 20 0\n"));
	QVERIFY(Model->InsertPieceToolClicked());
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	QCOMPARE(Model->GetPieces()[0]->mPieceData, Data);
	QVERIFY(Data->GetProject() != Original);

	// Edit the dependency after creating the preview, without refreshing the category.
	Model->SetPreviewInsertPieceInfo({ { Data.Get(), lcMatrix44Identity(), gDefaultColor } });
	QVERIFY(WriteFile("nested/leaf.ldr", "0 Cycle\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 ../host.mpd\n"));
	QVERIFY(!Model->InsertPieceToolClicked());
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	QVERIFY(Model->GetPreviewInsertPieceInfo().empty());
	QVERIFY(!Model->AddPieceAction(Data.Get(), LC_PIECE_SECTION_INVALID));
	QCOMPARE(Model->GetPieces().size(), size_t(1));

	// Keyboard insertion also reloads valid edits, and rejects a deleted file.
	QVERIFY(WriteFile("child.ldr", "0 Changed child\n3 16 0 0 0 30 0 0 0 30 0\n"));
	QVERIFY(Model->AddPieceAction(Data.Get(), LC_PIECE_SECTION_INVALID));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	Model->SetPreviewInsertPieceInfo({ { Data.Get(), lcMatrix44Identity(), gDefaultColor } });
	QVERIFY(QFile::remove(Directory.filePath("child.ldr")));
	QVERIFY(!Model->InsertPieceToolClicked());
	QVERIFY(!Model->AddPieceAction(Data.Get(), LC_PIECE_SECTION_INVALID));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
}

void lcModelInstanceTests::FindReplaceViewIsolation()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("host.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Host\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 alpha.dat\n"
		"1 16 50 0 0 1 0 0 0 1 0 0 0 1 beta.dat\n");
	File.close();

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;
	QVERIFY(Scope.Current.Load(File.fileName()));
	lcModel* Model = Scope.Current.GetMainModel();
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Window.mActions[LC_VIEW_SPLIT_HORIZONTAL]->trigger();
	const std::vector<lcView*> Views = lcView::GetModelViews(Model);
	QCOMPARE(Views.size(), size_t(2));
	lcView* First = Views[0];
	lcView* Second = Views[1];
	First->ShowFindReplaceWidget(true);
	Second->ShowFindReplaceWidget(true);
	QPointer<lcFindReplaceWidget> FirstWidget = First->GetWidget()->findChild<lcFindReplaceWidget*>();
	QPointer<lcFindReplaceWidget> SecondWidget = Second->GetWidget()->findChild<lcFindReplaceWidget*>();
	QVERIFY(FirstWidget && SecondWidget);
	QVERIFY(FirstWidget != SecondWidget);
	QVERIFY(&First->GetFindReplaceParams() != &Second->GetFindReplaceParams());
	QVERIFY(QMetaObject::invokeMethod(FirstWidget, "FindTextEdited", Qt::DirectConnection, Q_ARG(QString, QString("alpha"))));
	QVERIFY(QMetaObject::invokeMethod(SecondWidget, "FindTextEdited", Qt::DirectConnection, Q_ARG(QString, QString("beta"))));
	First->GetFindReplaceParams().FindColorIndex = lcGetColorIndex(LC_COLOR_NOCOLOR);
	Second->GetFindReplaceParams().FindColorIndex = lcGetColorIndex(LC_COLOR_NOCOLOR);
	First->GetFindReplaceParams().ReplaceColorIndex = lcGetColorIndex(4);
	Second->GetFindReplaceParams().ReplaceColorIndex = lcGetColorIndex(1);
	First->SetFocus(true);
	Second->SetFocus(true);
	QVERIFY(FirstWidget && SecondWidget);
	QCOMPARE(First->GetFindReplaceParams().FindString, QString("alpha"));
	QCOMPARE(Second->GetFindReplaceParams().FindString, QString("beta"));

	const auto FindAction = [](lcFindReplaceWidget* Widget, QAction* Source) -> QAction*
	{
		for (QAction* Action : Widget->findChildren<QAction*>(QString(), Qt::FindDirectChildrenOnly))
			if (Action->text() == Source->text())
				return Action;

		return nullptr;
	};

	// A button in the first view must use its owner even while the second is active.
	QAction* FirstFind = FindAction(FirstWidget, Window.mActions[LC_EDIT_FIND_ALL]);
	QVERIFY(FirstFind);
	FirstFind->trigger();
	QVERIFY(Model->GetPieces()[0]->IsSelected());
	QVERIFY(!Model->GetPieces()[1]->IsSelected());
	QCOMPARE(Window.GetActiveView(), First);
	Second->SetFocus(true);
	Window.mActions[LC_EDIT_FIND_ALL]->trigger();
	QVERIFY(!Model->GetPieces()[0]->IsSelected());
	QVERIFY(Model->GetPieces()[1]->IsSelected());

	QAction* FirstReplace = FindAction(FirstWidget, Window.mActions[LC_EDIT_REPLACE_ALL]);
	QVERIFY(FirstReplace);
	FirstReplace->trigger();
	QCOMPARE(Model->GetPieces()[0]->GetColorCode(), quint32(4));
	QCOMPARE(Model->GetPieces()[1]->GetColorCode(), quint32(16));
	Second->SetFocus(true);
	Window.mActions[LC_EDIT_REPLACE_ALL]->trigger();
	QCOMPARE(Model->GetPieces()[0]->GetColorCode(), quint32(4));
	QCOMPARE(Model->GetPieces()[1]->GetColorCode(), quint32(1));

	Second->GetFindReplaceParams().FindString.clear();
	Window.mActions[LC_EDIT_FIND_NEXT]->trigger();
	QCOMPARE(Model->GetFocusObject(), Model->GetPieces()[0].get());
	Window.mActions[LC_EDIT_FIND_NEXT]->trigger();
	QCOMPARE(Model->GetFocusObject(), Model->GetPieces()[1].get());
	Window.mActions[LC_EDIT_FIND_PREVIOUS]->trigger();
	QCOMPARE(Model->GetFocusObject(), Model->GetPieces()[0].get());
	Second->GetFindReplaceParams().ReplaceColorIndex = lcGetColorIndex(14);
	Window.mActions[LC_EDIT_REPLACE_NEXT]->trigger();
	QCOMPARE(Model->GetPieces()[0]->GetColorCode(), quint32(14));
	QCOMPARE(Model->GetPieces()[1]->GetColorCode(), quint32(1));
	QCOMPARE(Model->GetFocusObject(), Model->GetPieces()[1].get());

	// Reopening one view's panel leaves the other view's parameters untouched.
	Second->ShowFindReplaceWidget(false);
	QVERIFY(FirstWidget);
	QCOMPARE(First->GetFindReplaceParams().FindString, QString("alpha"));
	QCOMPARE(First->GetFindReplaceParams().ReplaceColorIndex, lcGetColorIndex(4));

	{
		lcView Temporary(lcViewType::PartsList, Model);
		Temporary.GetFindReplaceParams().ReplacePieceData = lcGetPiecesLibrary()->AcquirePieceData(
			"find-view-temporary.dat", &Scope.Current, lcAcquirePieceDataFlag::CreateMissing);
		QVERIFY(lcGetPiecesLibrary()->FindPieceData("find-view-temporary.dat", &Scope.Current));
	}
	QVERIFY(!lcGetPiecesLibrary()->FindPieceData("find-view-temporary.dat", &Scope.Current));
}

void lcModelInstanceTests::WavefrontSaveFailures()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	lcLoadDefaultColors(lcStudStyle::Plain);
	Project Model;
	const QString OBJPath = Directory.filePath("model.obj");
	QFile OBJFile(OBJPath);
	QVERIFY(OBJFile.open(QIODevice::WriteOnly));
	QCOMPARE(OBJFile.write("existing OBJ"), qint64(12));
	OBJFile.close();

	const QString MaterialPath = Directory.filePath("model.mtl");
	QVERIFY(QDir().mkdir(MaterialPath));
	const lcResult<void> Result = Model.ExportWavefront(OBJPath);
	QVERIFY(!Result);
	QVERIFY(Result.error().contains(MaterialPath));
	QVERIFY(OBJFile.open(QIODevice::ReadOnly));
	QCOMPARE(OBJFile.readAll(), QByteArray("existing OBJ"));
	OBJFile.close();

	QVERIFY(QDir().rmdir(MaterialPath));
	QVERIFY(Model.ExportWavefront(OBJPath));
	QVERIFY(OBJFile.open(QIODevice::ReadOnly));
	QVERIFY(OBJFile.readAll().contains("mtllib model.mtl"));
	QFile MaterialFile(MaterialPath);
	QVERIFY(MaterialFile.open(QIODevice::ReadOnly));
	QVERIFY(MaterialFile.readAll().contains("newmtl"));
}

void lcModelInstanceTests::ImplicitModelLibraryCollision()
{
	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));

	for (const QString& Name : { QStringLiteral("3001.dat"), QStringLiteral("3002.dat") })
	{
		QFile Part(Directory.filePath("parts/" + Name));
		QVERIFY(Part.open(QIODevice::WriteOnly));
		Part.write("0 Brick\n3 16 0 0 0 1 0 0 0 1 0\n");
	}

	QScopedValueRollback<lcPiecesLibrary*> Restore(gApplication->mLibrary);
	lcPiecesLibrary Library(lcStudStyle::Plain, false);
	gApplication->mLibrary = &Library;
	QVERIFY(Library.Load(Directory.path(), false, false));

	QFile File(Directory.filePath("3001.dat"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Top\n0 Name: 3001.dat\n0 !LEOCAD GROUP BEGIN Bricks\n"
	           "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 !LEOCAD GROUP END\n"
	           "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3002.dat\n");
	File.close();

	Project Document;
	QVERIFY(Document.Load(File.fileName()));
	lcModel* Model = Document.GetMainModel();
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QVERIFY(Model->GetPieces()[0]->mPieceData->IsLibraryPiece());
	QCOMPARE(Library.FindPieceData("3001.dat", &Document), Model->GetPieces()[0]->mPieceData.Get());
	Model->GetPieces()[1]->SetColorCode(4);
	QVERIFY(Document.Save(File.fileName()));
	QVERIFY(File.open(QIODevice::ReadOnly));
	const QByteArray Saved = File.readAll();
	QVERIFY(!Saved.contains("0 FILE "));
	QVERIFY(Saved.contains("0 Name: 3001.dat"));
	File.close();

	Project Reopened;
	QVERIFY(Reopened.Load(File.fileName()));
	QCOMPARE(Reopened.GetMainModel()->GetPieces().size(), size_t(2));
	QVERIFY(Reopened.GetMainModel()->GetPieces()[0]->mPieceData->IsLibraryPiece());
	QCOMPARE(Reopened.GetMainModel()->GetPieces()[1]->GetColorCode(), quint32(4));

	// An explicit FILE really does define this name and cannot include itself.
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE 3001.dat\n0 Top\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	File.close();
	Project Explicit;
	QVERIFY(!Explicit.Load(File.fileName()));
}

void lcModelInstanceTests::RejectDroppedPlacements()
{
	QTemporaryDir Directory;
	QFile File(Directory.filePath("test.mpd"));
	const QByteArray Reference = "1 16 0 0 0 1 0 0 0 1 0 0 0 1 ";
	const std::vector<QByteArray> Cases =
	{
		"0 FILE a.ldr\n" + Reference + "b.ldr\n0 FILE b.ldr\n" + Reference + "a.ldr\n",
		"0 FILE a.ldr\n0 A\n0 FILE A.ldr\n" + Reference + "brick.dat\n",
		"0 Main\n" + Reference + "\n",
		"0 Main\n1 16 0 0 0 broken.dat\n",
		"0 Main\n" + Reference + "brick.dat\n0 FILE other.ldr\n0 Other\n",
		"0 FILE main.ldr\n0 Main\n0 NOFILE\n" + Reference + "brick.dat\n",
		"0 FILE main.ldr\n0 Main\n0 !DATA image.png\n0 !: YWJj\n" + Reference + "brick.dat\n"
	};

	for (const QByteArray& Data : Cases)
	{
		QVERIFY(File.open(QIODevice::WriteOnly));
		File.write(Data);
		File.close();
		Project Document;
		const lcResult<void> Result = Document.Load(File.fileName());
		QVERIFY2(!Result, Data.constData());
		QVERIFY(Result.error().contains(File.fileName()));
	}

	Project Target;
	const lcResult<lcModel*> Imported = Target.ImportClipboard(lcClipboardData{ Cases.front(), QUuid() }, *Target.GetMainModel());
	QVERIFY(!Imported);
	QVERIFY(!Target.IsModified());

	// An unavailable part is still a valid placement.
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Main\n" + Reference + "unknown-part.dat\n");
	File.close();
	Project Missing;
	QVERIFY(Missing.Load(File.fileName()));
	QCOMPARE(Missing.GetMainModel()->GetPieces().size(), size_t(1));
	QCOMPARE(Missing.GetMainModel()->GetPieces().front()->GetID(), QString("unknown-part.dat"));

	const QString BrokenLDD = QStringLiteral("<LXFML><Bricks><Brick><Part designID='3001'><Bone transformation='1,0,0,0,1,0,0,0,1,0,0,0'/></Part>"
	                                         "<Part designID='3002'><Bone transformation='1,0,0'/></Part></Brick></Bricks></LXFML>");
	Project LDD;
	QVERIFY(!LDD.GetMainModel()->LoadLDD(BrokenLDD));
	QVERIFY(LDD.GetMainModel()->GetPieces().empty());
}

void lcModelInstanceTests::ProjectLoadErrors()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	Project Model;
	const QString MissingPath = Directory.filePath("missing.ldr");
	const lcResult<void> Missing = Model.Load(MissingPath);
	QVERIFY(!Missing);
	QVERIFY(Missing.error().contains(MissingPath));
	QVERIFY(Missing.error().contains("Error reading"));

	const QString InvalidPath = Directory.filePath("invalid.lcd");
	QFile InvalidFile(InvalidPath);
	QVERIFY(InvalidFile.open(QIODevice::WriteOnly));
	QCOMPARE(InvalidFile.write("invalid binary file"), qint64(19));
	InvalidFile.close();
	const lcResult<void> Invalid = Model.Load(InvalidPath);
	QVERIFY(!Invalid);
	QVERIFY(Invalid.error().contains(InvalidPath));
	QVERIFY(Invalid.error().contains("older version of LeoCAD"));
}

void lcModelInstanceTests::ProjectLegacyFormats_data()
{
	QTest::addColumn<QString>("FileName");
	QTest::addColumn<QByteArray>("Data");
	QTest::addColumn<bool>("Supported");

	const QByteArray LDraw = "0 Test model\n3 16 0 0 0 10 0 0 0 10 0\n";
	const QByteArray Binary = QByteArray("LeoCAD 0.4") + QByteArray(256, '\0');
	for (const QString& Extension : { QString("ldr"), QString("dat"), QString("mpd"), QString("bin"), QString() })
	{
		const QString FileName = Extension.isEmpty() ? QString("model") : QString("model.") + Extension;
		QTest::newRow(qPrintable(FileName + "-text")) << FileName << LDraw << true;
		QTest::newRow(qPrintable(FileName + "-binary")) << FileName << Binary << false;
	}
	for (const QString& Extension : { QString("lcd"), QString("leocad"), QString("LCD"), QString("LEOCAD") })
	{
		const QString FileName = "model." + Extension;
		QTest::newRow(qPrintable(FileName + "-text")) << FileName << LDraw << false;
		QTest::newRow(qPrintable(FileName + "-binary")) << FileName << Binary << false;
		QTest::newRow(qPrintable(FileName + "-empty")) << FileName << QByteArray() << false;
	}
	QTest::newRow("truncated-magic") << QString("model.ldr") << QByteArray("LeoCAD ") << false;
}

void lcModelInstanceTests::ProjectLegacyFormats()
{
	QFETCH(QString, FileName);
	QFETCH(QByteArray, Data);
	QFETCH(bool, Supported);
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile InitialFile(Directory.filePath("initial.ldr"));
	QVERIFY(InitialFile.open(QIODevice::WriteOnly));
	InitialFile.write("0 Original model\n");
	InitialFile.close();
	Project Model;
	QVERIFY(Model.Load(InitialFile.fileName()));
	lcModel* InitialModel = Model.GetMainModel();

	QFile File(Directory.filePath(FileName));
	QVERIFY(File.open(QIODevice::WriteOnly));
	QCOMPARE(File.write(Data), qint64(Data.size()));
	File.close();
	const lcResult<void> Result = Model.Load(File.fileName());
	QCOMPARE(Result.has_value(), Supported);
	if (!Supported)
	{
		QVERIFY(Result.error().contains(File.fileName()));
		QVERIFY(Result.error().contains("older version of LeoCAD"));
		QVERIFY(Result.error().contains("LDraw format (.ldr or .mpd)"));
		QCOMPARE(Model.GetMainModel(), InitialModel);
		QCOMPARE(Model.GetFileName(), InitialFile.fileName());
	}
	else
		QCOMPARE(Model.GetModels().size(), size_t(1));
}

void lcModelInstanceTests::CompletedGeometrySamplesSharedModels()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	QFile File(Directory.filePath("shared.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 shared.ldr\n"
		"1 16 1000 0 0 1 0 0 0 1 0 0 0 1 shared.ldr\n"
		"0 FILE shared.ldr\n"
		"1 16 100 0 0 1 0 0 0 1 0 0 0 1 nested.ldr\n"
		"0 FILE nested.ldr\n"
		"1 16 10 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"
		"0 !LEOCAD PIECE STEP_HIDE 2\n"
		"1 16 -200 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"
		"0 !LEOCAD PIECE HIDDEN\n"
		"1 16 -400 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n";
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	Project Project;
	QVERIFY(Project.Load(File.fileName()));
	lcModel* Main = Project.GetMainModel();
	lcModel* Shared = Project.GetModels()[1].get();
	lcModel* Nested = Project.GetModels()[2].get();
	lcPiece* SecondInstance = Main->GetPieces()[1].get();
	lcPiece* NestedInstance = Shared->GetPieces()[0].get();
	lcPiece* Leaf = Nested->GetPieces()[0].get();
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	Leaf->mPieceData->SetMesh(Mesh);
	Leaf->mPieceData->SetAssetState(lcAssetState::Loaded);

	Leaf->SetFocused(LC_PIECE_SECTION_POSITION, true);
	Main->WaitForAssets();

	// Introduce final keys after the aggregate bounds were built at the initial transforms.
	SecondInstance->SetPosition(lcVector3(1000, 0, 0), 1, true);
	SecondInstance->SetPosition(lcVector3(2000, 0, 0), 2, true);
	NestedInstance->SetPosition(lcVector3(100, 0, 0), 1, true);
	NestedInstance->SetPosition(lcVector3(300, 0, 0), 2, true);
	const lcMatrix33 FinalRotation(lcMatrix44RotationZ(LC_PI / 2));
	NestedInstance->SetRotation(lcMatrix33Identity(), 1, true);
	NestedInstance->SetRotation(FinalRotation, 2, true);
	Leaf->SetPosition(lcVector3(10, 0, 0), 1, true);
	Leaf->SetPosition(lcVector3(40, 0, 0), 2, true);

	std::vector<lcModel*> UpdatedModels;
	Main->UpdatePieceData(UpdatedModels);

	const auto CheckHit = [Leaf](const lcModel* Model, lcPiece* ExpectedPiece, float X, float Y, const lcMatrix33& Rotation)
	{
		lcObjectRayTest Ray{};
		Ray.PiecesOnly = true;
		Ray.Start = lcVector3(X, Y, 100);
		Ray.End = lcVector3(X, Y, -100);
		Model->RayTest(Ray);
		QCOMPARE(Ray.ObjectSection.Object, static_cast<lcObject*>(ExpectedPiece));
		if (ExpectedPiece)
		{
			QCOMPARE(Ray.PieceRayTest.PieceData, Leaf->mPieceData.Get());
			QVERIFY(lcLength(Ray.PieceRayTest.Transform.GetTranslation() - lcVector3(X, Y, 0)) < 0.001f);
			QVERIFY(lcMatrix33Similar(lcMatrix33(Ray.PieceRayTest.Transform), Rotation));
			QCOMPARE(Ray.Distance, 96.0f);
		}

		lcObjectBoxTest Box{};
		Box.Planes[0] = lcVector4(-1, 0, 0, X - 5);
		Box.Planes[1] = lcVector4(1, 0, 0, -X - 5);
		Box.Planes[2] = lcVector4(0, -1, 0, Y - 5);
		Box.Planes[3] = lcVector4(0, 1, 0, -Y - 5);
		Box.Planes[4] = lcVector4(0, 0, -1, -50);
		Box.Planes[5] = lcVector4(0, 0, 1, -50);
		Model->BoxTest(Box);
		const std::vector<lcObject*> Expected = ExpectedPiece ? std::vector<lcObject*>{ ExpectedPiece } : std::vector<lcObject*>();
		QCOMPARE(Box.Objects, Expected);
	};

	lcPieceData* SharedData = Shared->GetPieceData();
	const lcBoundingBox InitialBounds = SharedData->GetBoundingBox();
	CheckHit(Main, SecondInstance, 1300, 40, FinalRotation);
	QCOMPARE(SharedData->GetBoundingBox().Min, InitialBounds.Min);
	QCOMPARE(SharedData->GetBoundingBox().Max, InitialBounds.Max);
	CheckHit(Main, nullptr, 1110, 0, lcMatrix33Identity());
	CheckHit(Main, nullptr, 1300, -200, FinalRotation);
	CheckHit(Main, nullptr, 1300, -400, FinalRotation);
	CheckHit(Nested, Leaf, 10, 0, lcMatrix33Identity());

	QVERIFY(lcLength(SharedData->GetBoundingBox().Min - lcVector3(290, 30, -24)) < 0.001f);
	QVERIFY(lcLength(SharedData->GetBoundingBox().Max - lcVector3(310, 50, 4)) < 0.001f);

	lcVector3 Min, Max;
	QVERIFY(Main->GetVisiblePiecesBoundingBox(Min, Max));
	QVERIFY(lcLength(Min - lcVector3(290, 30, -24)) < 0.001f);
	QVERIFY(lcLength(Max - lcVector3(1310, 50, 4)) < 0.001f);

	for (lcGeometryBoundsMode Mode : { lcGeometryBoundsMode::IncludeFallback, lcGeometryBoundsMode::AvailableOnly })
	{
		const std::vector<lcVector3> Points = Main->GetPiecesBoundingBoxPoints(Mode);
		QCOMPARE(Points.size(), size_t(16));
		lcVector3 PointsMin = Points.front(), PointsMax = Points.front();

		for (const lcVector3& Point : Points)
		{
			PointsMin = lcMin(PointsMin, Point);
			PointsMax = lcMax(PointsMax, Point);
		}

		QCOMPARE(PointsMin, Min);
		QCOMPARE(PointsMax, Max);
	}

	const std::vector<lcVector3> StepTwoPoints = Main->GetPiecesBoundingBoxPointsAtStep(2, lcGeometryBoundsMode::AvailableOnly);
	QCOMPARE(StepTwoPoints.size(), size_t(16));
	QVERIFY(std::find(StepTwoPoints.begin(), StepTwoPoints.end(), lcVector3(2310, 50, 4)) != StepTwoPoints.end());
	QCOMPARE(SecondInstance->GetWorldMatrix().GetTranslation(), lcVector3(1000, 0, 0));
	QCOMPARE(Leaf->GetWorldMatrix().GetTranslation(), lcVector3(10, 0, 0));

	SecondInstance->SetStepShow(2);
	Main->SetCurrentStep(1, true);
	const std::vector<lcModelPartsEntry> CurrentStepParts = Main->GetModelParts(lcRenderScope::CurrentStep);
	QCOMPARE(CurrentStepParts.size(), size_t(1));
	Main->SetCurrentStep(2, true);
	QCOMPARE(Main->GetModelParts(lcRenderScope::CurrentStep).size(), size_t(2));
	Main->SetCurrentStep(1, true);

	const std::vector<lcModelPartsEntry> Parts = Main->GetModelParts(lcRenderScope::Model);

	QCOMPARE(Parts.size(), size_t(2));
	QCOMPARE(Shared->GetModelParts(lcRenderScope::Model).size(), size_t(1));

	for (size_t Index = 0; Index < Parts.size(); Index++)
	{
		const lcModelPartsEntry& Part = Parts[Index];
		QCOMPARE(Part.PieceData, Leaf->mPieceData.Get());
		QVERIFY(lcLength(Part.WorldMatrix.GetTranslation() - lcVector3(Index == 0 ? 300 : 2300, 40, 0)) < 0.001f);
		QVERIFY(lcMatrix33Similar(lcMatrix33(Part.WorldMatrix), FinalRotation));
	}

	// A transient editor transform would be lost if export reevaluated the cached step.
	SecondInstance->mModelWorld.SetTranslation(lcVector3(1100, 0, 0));
	QVERIFY(Project.ExportWavefront(Directory.filePath("shared.obj")));
	QCOMPARE(SecondInstance->GetWorldMatrix().GetTranslation(), lcVector3(1100, 0, 0));
	QCOMPARE(NestedInstance->GetWorldMatrix().GetTranslation(), lcVector3(100, 0, 0));
	QCOMPARE(Leaf->GetWorldMatrix().GetTranslation(), lcVector3(10, 0, 0));
	QVERIFY(Leaf->IsFocused());

	for (const lcModel* Model : { Main, Shared, Nested })
		QCOMPARE(Model->GetCurrentStep(), lcStep(1));
}

void lcModelInstanceTests::EmptyCompletedGeometryBounds()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	QFile ExternalFile(Directory.filePath("external.ldr"));
	QVERIFY(ExternalFile.open(QIODevice::WriteOnly));
	const QByteArray ExternalFixture =
		"0 External\n"
		"0 !LEOCAD PIECE HIDDEN\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n";
	QCOMPARE(ExternalFile.write(ExternalFixture), qint64(ExternalFixture.size()));
	ExternalFile.close();

	QFile MainFile(Directory.filePath("empty.mpd"));
	QVERIFY(MainFile.open(QIODevice::WriteOnly));
	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 nested.ldr\n"
		"1 16 100 0 0 1 0 0 0 1 0 0 0 1 external.ldr\n"
		"0 FILE nested.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 empty.ldr\n"
		"0 !LEOCAD PIECE STEP_HIDE 2\n"
		"1 16 30 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"
		"0 FILE empty.ldr\n"
		"0 No geometry\n";
	QCOMPARE(MainFile.write(Fixture), qint64(Fixture.size()));
	MainFile.close();

	Project Project;
	const lcModel* NewModel = Project.GetMainModel();
	QCOMPARE(NewModel->GetPieceData()->GetModel(), NewModel);
	QCOMPARE(NewModel->GetPieceData()->GetBoundingBox().Min, lcVector3(0, 0, 0));
	QCOMPARE(NewModel->GetPieceData()->GetBoundingBox().Max, lcVector3(0, 0, 0));
	QVERIFY(Project.Load(MainFile.fileName()));
	const lcModel* Main = Project.GetMainModel();
	const lcModel* Nested = Project.GetModels()[1].get();
	lcPieceData* ExternalData = Main->GetPieces()[1]->mPieceData.Get();
	QVERIFY(ExternalData->IsProject());
	lcPiece* Leaf = ExternalData->GetProject()->GetMainModel()->GetPieces()[0].get();
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	Leaf->mPieceData->SetMesh(Mesh);
	Leaf->mPieceData->SetAssetState(lcAssetState::Loaded);
	Main->WaitForAssets();

	const lcVector3 Zero(0, 0, 0);
	for (const lcPieceData* PieceData : { Main->GetPieceData(), Nested->GetPieceData(), Project.GetModels()[2]->GetPieceData(), ExternalData })
	{
		QCOMPARE(PieceData->GetBoundingBox().Min, Zero);
		QCOMPARE(PieceData->GetBoundingBox().Max, Zero);
	}

	lcVector3 Min, Max;
	QVERIFY(!Main->GetVisiblePiecesBoundingBox(Min, Max));
	QCOMPARE(Min, Zero);
	QCOMPARE(Max, Zero);
	const lcBoundingBox All = Main->GetAllPiecesBoundingBox();
	QCOMPARE(All.Min, Zero);
	QCOMPARE(All.Max, Zero);
	QVERIFY(Main->GetPiecesBoundingBoxPoints(lcGeometryBoundsMode::IncludeFallback).empty());
	QVERIFY(Main->GetPiecesBoundingBoxPoints(lcGeometryBoundsMode::AvailableOnly).empty());
	QVERIFY(Main->GetPiecesBoundingBoxPointsAtStep(2, lcGeometryBoundsMode::IncludeFallback).empty());
	QVERIFY(Main->GetPiecesBoundingBoxPointsAtStep(2, lcGeometryBoundsMode::AvailableOnly).empty());

	lcObjectBoxTest Box{};
	Box.Planes[0] = lcVector4(-1, 0, 0, -200);
	Box.Planes[1] = lcVector4(1, 0, 0, -200);
	Box.Planes[2] = lcVector4(0, -1, 0, -200);
	Box.Planes[3] = lcVector4(0, 1, 0, -200);
	Box.Planes[4] = lcVector4(0, 0, -1, -200);
	Box.Planes[5] = lcVector4(0, 0, 1, -200);
	Main->BoxTest(Box);
	QVERIFY(Box.Objects.empty());

	Leaf->SetHidden(false);
	Main->WaitForAssets();
	QVERIFY(Main->GetVisiblePiecesBoundingBox(Min, Max));
	QCOMPARE(Min, lcVector3(90, -10, -24));
	QCOMPARE(Max, lcVector3(110, 10, 4));
	Main->BoxTest(Box);
	QCOMPARE(Box.Objects.size(), size_t(1));
	QCOMPARE(Box.Objects[0], static_cast<lcObject*>(Main->GetPieces()[1].get()));

	lcObjectRayTest Ray{};
	Ray.PiecesOnly = true;
	Ray.Start = lcVector3(100, 0, 100);
	Ray.End = lcVector3(100, 0, -100);
	Main->RayTest(Ray);
	QCOMPARE(Ray.ObjectSection.Object, static_cast<lcObject*>(Main->GetPieces()[1].get()));

	QCOMPARE(ExternalData->GetBoundingBox().Min, lcVector3(-10, -10, -24));
	QCOMPARE(ExternalData->GetBoundingBox().Max, lcVector3(10, 10, 4));

	Leaf->SetHidden(true);
	Main->WaitForAssets();
	Box.Objects.clear();
	Main->BoxTest(Box);
	QVERIFY(Box.Objects.empty());
	Ray.Distance = FLT_MAX;
	Ray.ObjectSection = lcObjectSection();
	Main->RayTest(Ray);
	QVERIFY(!Ray.ObjectSection.Object);
	QCOMPARE(ExternalData->GetBoundingBox().Min, Zero);
	QCOMPARE(ExternalData->GetBoundingBox().Max, Zero);
}

void lcModelInstanceTests::InlineSelectedModelsSamplesCompletedChild()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("inline.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"1 2 0 0 0 1 0 0 0 1 0 0 0 1 before.dat\n"
		"0 STEP\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 100 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 3 400 0 0\n"
		"1 4 100 0 0 0 0 -1 0 1 0 1 0 0 child.ldr\n"
		"1 2 0 0 0 1 0 0 0 1 0 0 0 1 after.dat\n"
		"0 FILE child.ldr\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 10 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 3 20 30 40\n"
		"0 !LEOCAD PIECE ROTATION_KEY 1 1 0 0 0 1 0 0 0 1\n"
		"0 !LEOCAD PIECE ROTATION_KEY 3 1 0 0 0 0 1 0 -1 0\n"
		"1 16 10 0 0 1 0 0 0 1 0 0 0 1 keyed.dat\n"
		"0 STEP\n"
		"0 !LEOCAD PIECE HIDDEN\n"
		"0 !LEOCAD PIECE STEP_HIDE 3\n"
		"1 1 0 0 0 1 0 0 0 1 0 0 0 1 hidden.dat\n";
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);

	lcLoadDefaultColors(lcStudStyle::Plain);
	QVERIFY(Document.Load(File.fileName()));
	QCOMPARE(Document.GetModels().size(), size_t(2));
	lcModel* Main = Document.GetMainModel();
	lcModel* Child = Document.GetModels()[1].get();
	QCOMPARE(Main->GetPieces().size(), size_t(3));
	QCOMPARE(Child->GetPieces().size(), size_t(2));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Main, false);
	Child->SetCurrentStep(1, false);

	lcPiece* Parent = Main->GetPieces()[1].get();
	const lcMatrix44 ParentWorld = Parent->GetWorldMatrix();
	QCOMPARE(ParentWorld.GetTranslation(), lcVector3(100, 0, 0));
	QCOMPARE(Parent->GetWorldMatrixAtStep(LC_STEP_MAX).GetTranslation(), lcVector3(400, 0, 0));
	const lcPiece* Keyed = Child->GetPieces()[0].get();
	const lcMatrix44 EarlyWorld = lcMatrix44Translation(lcVector3(10, 0, 0));
	QCOMPARE(Keyed->GetWorldMatrix(), EarlyWorld);
	QVERIFY(Child->GetPieces()[1]->IsHidden());
	QCOMPARE(Child->GetPieces()[1]->GetStepHide(), lcStep(3));

	Parent->SetSelected(true);
	Main->InlineSelectedModels();

	const auto CheckInlined = [&]()
	{
		const std::vector<std::unique_ptr<lcPiece>>& Pieces = Main->GetPieces();
		QCOMPARE(Pieces.size(), size_t(4));
		QCOMPARE(Pieces[0]->GetID(), QString("before.dat"));
		QCOMPARE(Pieces[1]->GetID(), QString("keyed.dat"));
		QCOMPARE(Pieces[2]->GetID(), QString("hidden.dat"));
		QCOMPARE(Pieces[3]->GetID(), QString("after.dat"));
		const lcMatrix33 CombinedRotation(lcVector3(0, 1, 0), lcVector3(0, 0, 1), lcVector3(1, 0, 0));
		QCOMPARE(Pieces[1]->GetWorldMatrix(), lcMatrix44(CombinedRotation, lcVector3(70, 20, 40)));
		QCOMPARE(Pieces[2]->GetWorldMatrix(), ParentWorld);
		QCOMPARE(Pieces[1]->GetColorIndex(), lcGetColorIndex(4));
		QCOMPARE(Pieces[2]->GetColorIndex(), lcGetColorIndex(1));

		for (size_t Index : { 1, 2 })
		{
			QCOMPARE(Pieces[Index]->GetStepShow(), lcStep(2));
			QCOMPARE(Pieces[Index]->GetStepHide(), LC_STEP_MAX);
			QVERIFY(!Pieces[Index]->IsHidden());
			QVERIFY(Pieces[Index]->IsSelected());
		}

		QCOMPARE(Main->GetCurrentStep(), lcStep(2));
		QCOMPARE(Child->GetCurrentStep(), lcStep(1));
		QCOMPARE(Keyed->GetWorldMatrix(), EarlyWorld);
	};

	CheckInlined();
	Main->UndoAction();
	QCOMPARE(Main->GetPieces().size(), size_t(3));
	const lcPiece* RestoredParent = Main->GetPieces()[1].get();
	QCOMPARE(RestoredParent->mPieceData->GetModel(), Child);
	QCOMPARE(RestoredParent->GetWorldMatrix(), ParentWorld);
	QCOMPARE(RestoredParent->GetWorldMatrixAtStep(LC_STEP_MAX).GetTranslation(), lcVector3(400, 0, 0));
	Main->RedoAction();
	CheckInlined();
}

void lcModelInstanceTests::SubmodelHistoryCycles()
{
	lcLoadDefaultColors(lcStudStyle::Plain);
	QTemporaryFile File(QDir::temp().filePath("leocad-history-XXXXXX.mpd"));
	QVERIFY(File.open());
	const QByteArray Fixture =
		"0 FILE A.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 B.ldr\n"
		"0 FILE B.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 C.ldr\n"
		"0 FILE C.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	Project Document;
	QVERIFY(Document.Load(File.fileName()));
	lcModel* A = Document.GetMainModel();
	lcModel* B = Document.GetModels()[1].get();
	lcModel* C = Document.GetModels()[2].get();
	lcPiece* First = A->GetPieces().front().get();
	lcPiece* Last = C->GetPieces().front().get();
	const QVariant Brick = QVariant::fromValue<void*>(Last->mPieceData.Get());
	const QVariant Parent = QVariant::fromValue<void*>(A->GetPieceData());

	QVERIFY(A->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(A->SetObjectsProperty({ First }, lcObjectPropertyId::PieceId, Brick, lcModelHistoryEditMerge::None));
	QVERIFY(A->SetSelectionAndFocusAction({}, First, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single));
	A->EndEdit("Replace and select");
	QVERIFY(C->SetObjectsProperty({ Last }, lcObjectPropertyId::PieceId, Parent, lcModelHistoryEditMerge::None));

	// Restoring A -> B now would close A -> B -> C -> A. Leave the selection untouched too.
	const quint64 Revision = A->GetCurrentHistoryHeadRevision();
	A->UndoAction();
	QCOMPARE(A->GetCurrentHistoryHeadRevision(), Revision);
	QCOMPARE(A->GetPieces().size(), size_t(1));
	QCOMPARE(A->GetPieces().front().get(), First);
	QVERIFY(First->IsFocused());
	QCOMPARE(First->GetID(), QString("3001.dat"));
	QVERIFY(A->IsModified());

	C->UndoAction();
	A->UndoAction();
	QCOMPARE(First->mPieceData.Get(), B->GetPieceData());
	QVERIFY(!First->IsSelected());
	QVERIFY(!Document.IsModified());

	// Redo in the wrong order must fail without consuming C's redo entry.
	C->RedoAction();
	QCOMPARE(C->GetPieces().size(), size_t(1));
	QCOMPARE(C->GetPieces().front().get(), Last);
	QCOMPARE(Last->GetID(), QString("3001.dat"));
	QVERIFY(!Document.IsModified());

	A->RedoAction();
	C->RedoAction();
	QCOMPARE(First->GetID(), QString("3001.dat"));
	QVERIFY(First->IsFocused());
	QCOMPARE(Last->mPieceData.Get(), A->GetPieceData());
	QVERIFY(A->IsModified() && C->IsModified());
}

void lcModelInstanceTests::PropertyEditHistory()
{
	lcLoadDefaultColors(lcStudStyle::Plain);
	Project Document;
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"1 16 80 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetPieces().size(), size_t(2));

	lcPiece* First = Model->GetPieces()[0].get();
	lcPiece* Second = Model->GetPieces()[1].get();
	const std::vector<lcObject*> Batch{ First, Second };
	const lcObjectPropertyId Color = lcObjectPropertyId::PieceColor;

	const bool OriginalAddKeys = gApplication->GetAddKeys();
	gApplication->SetAddKeys(false);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, true));
	QVERIFY(Model->GetAddKeysForEdit());
	QVERIFY(!gApplication->GetAddKeys());
	Model->CancelEdit();
	QVERIFY(!Model->GetAddKeysForEdit());

	gApplication->SetAddKeys(true);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, false));
	QVERIFY(!Model->GetAddKeysForEdit());
	QVERIFY(gApplication->GetAddKeys());
	Model->CancelEdit();
	QVERIFY(Model->GetAddKeysForEdit());

	gApplication->SetAddKeys(false);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(!Model->GetAddKeysForEdit());
	gApplication->SetAddKeys(true);
	QVERIFY(Model->GetAddKeysForEdit());
	Model->CancelEdit();
	gApplication->SetAddKeys(OriginalAddKeys);

	// A batch is one action. A non-mergeable write separates adjacent UI edits.
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(1), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(2), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(4), lcModelHistoryEditMerge::None));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(14), lcModelHistoryEditMerge::PropertiesEdit));
	Model->UndoAction();
	QCOMPARE(First->GetColorCode(), 4u);
	QCOMPARE(Second->GetColorCode(), 4u);
	Model->UndoAction();
	QCOMPARE(First->GetColorCode(), 2u);
	QCOMPARE(Second->GetColorCode(), 2u);
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(2), lcModelHistoryEditMerge::None));
	Model->RedoAction();
	QCOMPARE(First->GetColorCode(), 4u);
	QCOMPARE(Second->GetColorCode(), 4u);
	Model->UndoAction();
	Model->UndoAction();
	QCOMPARE(First->GetColorCode(), 16u);
	QCOMPARE(Second->GetColorCode(), 16u);
	QVERIFY(!Model->IsModified());

	// A property editor opening mid-group must not replace or finish the group's snapshot.
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(1), lcModelHistoryEditMerge::None));
	Model->BeginPropertyEdit(Color, static_cast<uint32_t>(First->GetId()));
	Model->EndPropertyEdit(Color, true);
	QVERIFY(Model->IsBatchEditActive());
	Model->CancelEdit();
	QCOMPARE(First->GetColorCode(), 16u);
	QCOMPARE(Second->GetColorCode(), 16u);
	QVERIFY(!Model->IsModified());
	Model->RedoAction();
	QCOMPARE(First->GetColorCode(), 2u);
	Model->UndoAction();

	// Both policies join an explicit group. A no-op must leave it open.
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(1), lcModelHistoryEditMerge::None));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(1), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(Model->SetObjectsProperty({ First }, Color, lcGetColorIndex(2), lcModelHistoryEditMerge::PropertiesEdit));
	Model->EndEdit("Batch");
	QCOMPARE(First->GetColorCode(), 2u);
	QCOMPARE(Second->GetColorCode(), 1u);
	Model->UndoAction();
	QCOMPARE(First->GetColorCode(), 16u);
	QCOMPARE(Second->GetColorCode(), 16u);
	QVERIFY(!Model->IsModified());

	// Opposite property edits merge away without leaving a revision behind.
	const quint64 BeforeMerge = Model->GetCurrentHistoryHeadRevision();
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(1), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(Model->SetObjectsProperty(Batch, Color, lcGetColorIndex(16), lcModelHistoryEditMerge::PropertiesEdit));
	QCOMPARE(Model->GetCurrentHistoryHeadRevision(), BeforeMerge);
	QVERIFY(!Model->IsModified());
}

void lcModelInstanceTests::AddKeysAnimatedProperties()
{
	const bool OriginalAddKeys = gApplication->GetAddKeys();
	Project Document;
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	               "0 !LEOCAD CAMERA NAME Test camera\n"
	               "0 !LEOCAD LIGHT TYPE POINT NAME Test light\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetCameras().size(), size_t(1));
	QCOMPARE(Model->GetLights().size(), size_t(1));
	lcLight* Light = Model->GetLights().front().get();
	const lcObjectPropertyId ColorProperty = lcObjectPropertyId::LightColor;
	const lcStep EditStep = 2;
	const lcVector3 OriginalColor = Light->GetColorAtStep(EditStep);
	const lcVector3 KeyedColor(0.25f, 0.5f, 0.75f);
	const lcVector3 UnkeyedColor(0.75f, 0.5f, 0.25f);
	Model->SetCurrentStep(EditStep, false);

	// The override adds a missing key even when the global setting is off.
	gApplication->SetAddKeys(false);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, true));
	QVERIFY(Model->SetObjectsProperty({ Light }, ColorProperty, QVariant::fromValue(KeyedColor), lcModelHistoryEditMerge::None));
	QVERIFY(Light->HasKeyFrame(ColorProperty, EditStep));
	Model->EndEdit("Key light color");
	Model->UndoAction();
	QVERIFY(!Light->HasKeyFrame(ColorProperty, EditStep));
	QCOMPARE(Light->GetColorAtStep(EditStep), OriginalColor);
	Model->RedoAction();
	QVERIFY(Light->HasKeyFrame(ColorProperty, EditStep));
	QCOMPARE(Light->GetColorAtStep(EditStep), KeyedColor);
	Model->UndoAction();

	// An explicit off override writes the value without adding a key.
	gApplication->SetAddKeys(true);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, false));
	QVERIFY(Model->SetObjectsProperty({ Light }, ColorProperty, QVariant::fromValue(UnkeyedColor), lcModelHistoryEditMerge::None));
	QVERIFY(!Light->HasKeyFrame(ColorProperty, EditStep));
	Model->EndEdit("Set light color without key");
	QCOMPARE(Light->GetColorAtStep(EditStep), UnkeyedColor);
	Model->UndoAction();
	QCOMPARE(Light->GetColorAtStep(EditStep), OriginalColor);

	// Inherited groups observe global changes made while the group is open.
	gApplication->SetAddKeys(false);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->SetObjectsProperty({ Light }, ColorProperty, QVariant::fromValue(UnkeyedColor), lcModelHistoryEditMerge::None));
	QVERIFY(!Light->HasKeyFrame(ColorProperty, EditStep));
	gApplication->SetAddKeys(true);
	QVERIFY(Model->SetObjectsProperty({ Light }, ColorProperty, QVariant::fromValue(KeyedColor), lcModelHistoryEditMerge::None));
	QVERIFY(Light->HasKeyFrame(ColorProperty, EditStep));
	Model->EndEdit("Inherit changing global setting");
	Model->UndoAction();
	QVERIFY(!Light->HasKeyFrame(ColorProperty, EditStep));
	QCOMPARE(Light->GetColorAtStep(EditStep), OriginalColor);
	Model->RedoAction();
	QVERIFY(Light->HasKeyFrame(ColorProperty, EditStep));
	QCOMPARE(Light->GetColorAtStep(EditStep), KeyedColor);
	Model->UndoAction();

	// A same-value write inserts a missing key for an animated property.
	const lcStep LaterStep = 3;
	Model->SetCurrentStep(LaterStep, false);
	QVERIFY(!Light->HasKeyFrame(ColorProperty, LaterStep));
	QVERIFY(Model->SetObjectsProperty({ Light }, ColorProperty, QVariant::fromValue(OriginalColor), lcModelHistoryEditMerge::None));
	QVERIFY(Light->HasKeyFrame(ColorProperty, LaterStep));
	Model->UndoAction();
	QVERIFY(!Light->HasKeyFrame(ColorProperty, LaterStep));
	Model->RedoAction();
	QVERIFY(Light->HasKeyFrame(ColorProperty, LaterStep));
	Model->UndoAction();

	// Unkeyed same-value writes remain no-ops with Add Keys enabled.
	gApplication->SetAddKeys(true);
	Model->SetCurrentStep(EditStep, false);
	Model->SetSaved();
	lcPiece* Piece = Model->GetPieces().front().get();
	lcCamera* Camera = Model->GetCameras().front().get();

	const auto CheckUnkeyed = [Model, EditStep](lcObject* Object, lcObjectPropertyId Property)
	{
		QVERIFY(!lcObject::SupportsKeyFrames(Property));
		const QVariant Value = Object->GetPropertyValue(Property, EditStep);
		QVERIFY(Value.isValid());
		QVERIFY(Model->SetObjectsProperty({ Object }, Property, Value, lcModelHistoryEditMerge::None));
	};

	CheckUnkeyed(Piece, lcObjectPropertyId::PieceColor);
	CheckUnkeyed(Camera, lcObjectPropertyId::CameraName);
	CheckUnkeyed(Camera, lcObjectPropertyId::CameraProjection);
	CheckUnkeyed(Camera, lcObjectPropertyId::CameraFOV);
	CheckUnkeyed(Camera, lcObjectPropertyId::CameraNear);
	CheckUnkeyed(Camera, lcObjectPropertyId::CameraFar);
	CheckUnkeyed(Light, lcObjectPropertyId::LightName);
	CheckUnkeyed(Light, lcObjectPropertyId::LightType);
	CheckUnkeyed(Light, lcObjectPropertyId::LightCastShadow);
	CheckUnkeyed(Light, lcObjectPropertyId::LightAreaShape);
	QVERIFY(!Model->IsModified());

	// A cancelled group restores the keyed state and clears its override.
	gApplication->SetAddKeys(false);
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, true));
	QVERIFY(Model->SetObjectsProperty({ Light }, ColorProperty, QVariant::fromValue(KeyedColor), lcModelHistoryEditMerge::None));
	Model->CancelEdit();
	QVERIFY(!Light->HasKeyFrame(ColorProperty, EditStep));
	QVERIFY(!Model->GetAddKeysForEdit());
	gApplication->SetAddKeys(OriginalAddKeys);
}

void lcModelInstanceTests::ObjectTransformEdits()
{
	Project Document;
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("0 !LEOCAD CAMERA POSITION 0 -100 0\n"
	               "0 !LEOCAD CAMERA TARGET_POSITION 0 0 0\n"
	               "0 !LEOCAD CAMERA UP_VECTOR 0 0 1\n"
	               "0 !LEOCAD CAMERA NAME Test camera\n"
	               "0 !LEOCAD LIGHT BLENDER_POWER_KEY 1 10\n"
	               "0 !LEOCAD LIGHT BLENDER_POWER_KEY 2 20\n"
	               "0 !LEOCAD LIGHT TYPE POINT NAME Test light\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	Model->SetCurrentStep(2, false);

	// A different cached step must not suppress a write at the model's current step.
	lcLight* Light = Model->GetLights().front().get();
	const lcObjectPropertyId Power = lcObjectPropertyId::LightBlenderPower;
	Light->UpdatePosition(1);
	QCOMPARE(Light->GetPropertyValue(Power, 2).toFloat(), 20.0f);
	QCOMPARE(Light->GetPropertyValue(Power, std::nullopt).toFloat(), 10.0f);
	QVERIFY(Model->SetObjectsProperty({ Light }, Power, 10.0f, lcModelHistoryEditMerge::None));
	QCOMPARE(Light->GetPropertyValue(Power, 2).toFloat(), 10.0f);
	Model->UndoAction();
	QCOMPARE(Light->GetPropertyValue(Power, 2).toFloat(), 20.0f);

	// Rotate around the eye by changing target and up in a single edit.
	lcCamera* Camera = Model->GetCameras().front().get();
	const lcCameraHistoryState Before = Camera->GetHistoryState();
	const lcVector3 Target(0, -100, 100);
	const lcVector3 Up(0, -1, 0);
	QVERIFY(Model->SetObjectTransform(*Camera, nullptr, &Target, &Up));
	QCOMPARE(Camera->GetPositionAtStep(2), lcVector3(0, -100, 0));
	QCOMPARE(Camera->GetTargetPositionAtStep(2), Target);
	QCOMPARE(Camera->GetUpVectorAtStep(2), Up);
	QVERIFY(!Camera->HasKeyFrame(lcObjectPropertyId::CameraPositionX, 2));
	Model->UndoAction();
	QVERIFY(Camera->GetHistoryState() == Before);
	Model->RedoAction();
	QCOMPARE(Camera->GetTargetPositionAtStep(2), Target);
	QCOMPARE(Camera->GetUpVectorAtStep(2), Up);
}

void lcModelInstanceTests::SelectionHistory()
{
	lcLoadDefaultColors(lcStudStyle::Plain);
	Project Document;
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("0 !LEOCAD GROUP BEGIN Pair\n"
	               "1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	               "1 16 80 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	               "0 !LEOCAD GROUP END\n"
	               "0 !LEOCAD CAMERA NAME Test camera\n"
	               "0 !LEOCAD LIGHT TYPE POINT NAME Test light\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	lcPiece* Piece = Model->GetPieces().front().get();
	lcPiece* Sibling = Model->GetPieces()[1].get();
	QVERIFY(Piece->GetTopGroup() && Piece->GetTopGroup() == Sibling->GetTopGroup());
	lcCamera* Camera = Model->GetCameras().front().get();
	lcLight* Light = Model->GetLights().front().get();
	Model->SetSaved();

	QVERIFY(Model->SetSelectionAndFocusAction({}, Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single));
	QVERIFY(Piece->IsFocused() && Sibling->IsSelected());
	QVERIFY(Model->SetSelectionAndFocusAction({ Sibling }, Piece, LC_OBJECT_SECTION_INVALID, lcSelectionMode::Single));
	QVERIFY(Piece->IsFocused() && Sibling->IsSelected());
	QVERIFY(Model->RemoveFromSelectionAction({ Sibling }));
	QVERIFY(!Piece->IsSelected() && !Sibling->IsSelected() && !Model->GetFocusObject());
	Model->UndoAction();
	QVERIFY(Piece->IsFocused() && Sibling->IsSelected());
	Model->RedoAction();
	QVERIFY(!Piece->IsSelected() && !Sibling->IsSelected() && !Document.IsModified());

	Model->SetSelectionAndFocusAction({ Piece, Camera }, Camera, LC_CAMERA_SECTION_TARGET, lcSelectionMode::Single);
	QVERIFY(Piece->IsSelected() && Camera->IsSelected() && Camera->IsFocused());
	QVERIFY(!Light->IsSelected() && !Document.IsModified());
	QCOMPARE(Camera->GetFocusSection(), quint32(LC_CAMERA_SECTION_TARGET));

	Model->UndoAction();
	QVERIFY(!Piece->IsSelected() && !Camera->IsSelected() && Model->GetFocusObject() == nullptr);
	QVERIFY(!Document.IsModified());
	Model->RedoAction();
	QCOMPARE(Model->GetFocusObject(), static_cast<lcObject*>(Camera));
	QCOMPARE(Camera->GetFocusSection(), quint32(LC_CAMERA_SECTION_TARGET));

	Model->AddToSelectionAction({ Light });
	QVERIFY(Light->IsSelected() && Model->GetFocusObject() == Camera);
	Model->UndoAction();
	QVERIFY(!Light->IsSelected() && Model->GetFocusObject() == Camera);
	Model->RedoAction();
	QVERIFY(Light->IsSelected() && Model->GetFocusObject() == Camera);

	Model->RemoveFromSelectionAction({ Camera });
	QVERIFY(!Camera->IsSelected() && Model->GetFocusObject() == nullptr);
	Model->UndoAction();
	QVERIFY(Camera->IsSelected() && Model->GetFocusObject() == Camera);
	QCOMPARE(Camera->GetFocusSection(), quint32(LC_CAMERA_SECTION_TARGET));

	// The UI can explicitly move focus between sections of the same camera.
	Model->SetSelectionAndFocusAction({ Camera, Light }, Camera, LC_CAMERA_SECTION_POSITION, lcSelectionMode::Single);
	QCOMPARE(Camera->GetFocusSection(), quint32(LC_CAMERA_SECTION_POSITION));
	Model->UndoAction();
	QCOMPARE(Camera->GetFocusSection(), quint32(LC_CAMERA_SECTION_TARGET));

	// Replacing the selection can preserve the current focus section.
	QVERIFY(Model->SetSelectionAndFocusAction({ Camera, Light }, Camera, LC_OBJECT_SECTION_INVALID, lcSelectionMode::Single));
	QCOMPARE(Camera->GetFocusSection(), quint32(LC_CAMERA_SECTION_TARGET));
	QVERIFY(!Piece->IsSelected() && Light->IsSelected());

	const quint64 BeforeSelection = Model->GetCurrentHistoryHeadRevision();
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->AddToSelectionAction({ Piece }));
	QVERIFY(Model->FocusOrDeselectObjectAction(Light, 0, lcSelectionMode::Single));
	Model->EndEdit("Selection only");
	QVERIFY(!Document.IsModified());
	QVERIFY(Piece->IsSelected() && Light->IsFocused());
	Model->UndoAction();
	QCOMPARE(Model->GetCurrentHistoryHeadRevision(), BeforeSelection);
	QVERIFY(!Piece->IsSelected() && Camera->IsFocused(LC_CAMERA_SECTION_TARGET));

	// A net no-op must not consume the pending redo.
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->AddToSelectionAction({ Piece }));
	QVERIFY(Model->RemoveFromSelectionAction({ Piece }));
	Model->EndEdit("Unchanged");
	QCOMPARE(Model->GetCurrentHistoryHeadRevision(), BeforeSelection);
	Model->RedoAction();
	QVERIFY(Piece->IsSelected() && Light->IsFocused() && !Document.IsModified());
	Model->UndoAction();

	Model->BeginPropertyEdit(lcObjectPropertyId::PieceColor, static_cast<uint32_t>(Piece->GetId()));
	QVERIFY(Model->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(4), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(!Model->ClearSelectionAction());
	QVERIFY(!Model->AddToSelectionAction({ Piece }));
	QVERIFY(!Model->FocusOrDeselectObjectAction(Light, 0, lcSelectionMode::Single));
	QVERIFY(!Piece->IsSelected() && Camera->IsFocused(LC_CAMERA_SECTION_TARGET));
	Model->EndPropertyEdit(lcObjectPropertyId::PieceColor, false);
	QCOMPARE(Piece->GetColorCode(), 16u);
	QCOMPARE(Model->GetCurrentHistoryHeadRevision(), BeforeSelection);

	const quint32 OriginalColor = Piece->GetColorCode();
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->FocusOrDeselectObjectAction(Piece, 0, lcSelectionMode::Single));
	QVERIFY(Model->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(1), lcModelHistoryEditMerge::None));
	Model->CancelEdit();
	QVERIFY(!Piece->IsSelected() && Camera->IsFocused(LC_CAMERA_SECTION_TARGET));
	QCOMPARE(Piece->GetColorCode(), OriginalColor);
	QVERIFY(!Document.IsModified());

	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->FocusOrDeselectObjectAction(Piece, 0, lcSelectionMode::Single));
	QVERIFY(Model->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(1), lcModelHistoryEditMerge::None));
	Model->EndEdit("Mixed selection and property");
	QVERIFY(Piece->IsFocused() && Camera->IsSelected());
	QCOMPARE(Piece->GetColorCode(), 1u);
	QVERIFY(Document.IsModified());

	Model->UndoAction();
	QVERIFY(!Piece->IsSelected() && Camera->IsFocused(LC_CAMERA_SECTION_TARGET));
	QCOMPARE(Piece->GetColorCode(), OriginalColor);
	QVERIFY(!Document.IsModified());
	Model->RedoAction();
	QVERIFY(Piece->IsFocused() && Camera->IsSelected());
	QCOMPARE(Piece->GetColorCode(), 1u);

	// Restore selection after restoring objects, including a recreated focus target.
	const quint64 BeforeInsert = Model->GetCurrentHistoryHeadRevision();
	Model->InsertLightToolClicked(lcVector3(10, 20, 30), lcLightType::Point);
	QCOMPARE(Model->GetLights().size(), size_t(2));
	QVERIFY(Model->GetLights().back()->IsFocused() && !Camera->IsSelected());
	Model->UndoAction();
	QCOMPARE(Model->GetCurrentHistoryHeadRevision(), BeforeInsert);
	QCOMPARE(Model->GetLights().size(), size_t(1));
	QVERIFY(Piece->IsFocused() && Camera->IsSelected());
	Model->RedoAction();
	QVERIFY(Model->GetLights().back()->IsFocused() && !Piece->IsSelected());
	Model->EraserToolClicked(Model->GetLights().back().get());
	QVERIFY(!Model->GetFocusObject());
	Model->UndoAction();
	QVERIFY(Model->GetLights().back()->IsFocused());

	Model->SetSelectionAndFocusAction({}, nullptr, 0, lcSelectionMode::Single);
	QVERIFY(Model->GetFocusObject() == nullptr && !Piece->IsSelected() && !Camera->IsSelected() && !Light->IsSelected());
}

void lcModelInstanceTests::EditActionUpdates()
{
	lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project* Document = lcGetActiveProject();
	lcModel* Model = Document->GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	               "1 16 80 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, Document));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcPiece* First = Model->GetPieces().front().get();
	QVERIFY(Model->SetSelectionAndFocusAction({}, First, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single));
	QVERIFY(!Window.mActions[LC_PIECE_UNHIDE_ALL]->isEnabled());

	// Hiding another piece changes the available commands without changing focus.
	Model->HideUnselectedPieces();
	QVERIFY(First->IsFocused());
	QVERIFY(Window.mActions[LC_PIECE_UNHIDE_ALL]->isEnabled());
	Model->UnhideAllPieces();
	QVERIFY(!Window.mActions[LC_PIECE_UNHIDE_ALL]->isEnabled());
	Model->UndoAction();
	QVERIFY(Window.mActions[LC_PIECE_UNHIDE_ALL]->isEnabled());
	Model->RedoAction();
	QVERIFY(!Window.mActions[LC_PIECE_UNHIDE_ALL]->isEnabled());

	QVERIFY(!Window.mActions[LC_VIEW_TIME_LAST]->isEnabled());
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->SetPieceStep(*Model->GetPieces().back(), lcObjectPropertyId::PieceStepShow, 2));
	QVERIFY(!Window.mActions[LC_VIEW_TIME_LAST]->isEnabled());
	Model->EndEdit("Move to step 2");
	QVERIFY(Window.mActions[LC_VIEW_TIME_LAST]->isEnabled());
	Model->UndoAction();
	QVERIFY(!Window.mActions[LC_VIEW_TIME_LAST]->isEnabled());
}

void lcModelInstanceTests::AddKeysApplicationSync()
{
	const bool OriginalAddKeys = gApplication->GetAddKeys();
	gApplication->SetAddKeys(false);

	lcMainWindow Window;
	Window.CreateWidgets();
	QVERIFY(Window.mActions[LC_VIEW_TIME_ADD_KEYS]);
	QVERIFY(!Window.mActions[LC_VIEW_TIME_ADD_KEYS]->isChecked());

	gApplication->SetAddKeys(true);
	QVERIFY(Window.mActions[LC_VIEW_TIME_ADD_KEYS]->isChecked());
	Window.HandleCommand(LC_VIEW_TIME_ADD_KEYS);
	QVERIFY(!gApplication->GetAddKeys());
	QVERIFY(!Window.mActions[LC_VIEW_TIME_ADD_KEYS]->isChecked());

	gApplication->SetAddKeys(OriginalAddKeys);
}

void lcModelInstanceTests::DocumentSaveUsesFinalKeyedPose()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("document.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	const QByteArray EarlyLine = "1 16 10.25 0 0 1 0 0 0 1 0 0 0 1 keyed.dat";
	const QByteArray FinalLine = "1 4 20 -40 30 1 0 0 0 0 -1 0 1 0 keyed.dat";
	const QByteArray FinalPositionLine = "1 16 20 -40 30 0 0 -1 0 1 0 1 0 0 position.dat";
	const QByteArray FinalRotationLine = "1 16 7.25 -9 8 1 0 0 0 0 -1 0 1 0 rotation.dat";
	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
		"0 NOFILE\n"
		"0 FILE child.ldr\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 10.25 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 3 20 30 40\n"
		"0 !LEOCAD PIECE ROTATION_KEY 1 1 0 0 0 1 0 0 0 1\n"
		"0 !LEOCAD PIECE ROTATION_KEY 3 1 0 0 0 0 1 0 -1 0\n" + EarlyLine + '\n' +
		"0 !LEOCAD PIECE POSITION_KEY 1 10.25 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 3 20 30 40\n"
		"1 16 10.25 0 0 0 0 -1 0 1 0 1 0 0 position.dat\n"
		"0 !LEOCAD PIECE ROTATION_KEY 1 1 0 0 0 1 0 0 0 1\n"
		"0 !LEOCAD PIECE ROTATION_KEY 3 1 0 0 0 0 1 0 -1 0\n"
		"1 16 7.25 -9 8 1 0 0 0 1 0 0 0 1 rotation.dat\n"
		"0 !LEOCAD CAMERA POSITION_KEY 1 0 -300 100\n"
		"0 !LEOCAD CAMERA POSITION_KEY 3 100 -300 100\n"
		"0 !LEOCAD CAMERA TARGET_POSITION 0 0 0\n"
		"0 !LEOCAD CAMERA UP_VECTOR 0 0 1\n"
		"0 !LEOCAD CAMERA NAME Animated camera\n"
		"0 !LEOCAD LIGHT POSITION_KEY 1 0 0 100\n"
		"0 !LEOCAD LIGHT POSITION_KEY 3 100 0 100\n"
		"0 !LEOCAD LIGHT TYPE POINT NAME Animated light\n"
		"0 NOFILE\n";
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);

	QVERIFY(Document.Load(File.fileName()));
	QCOMPARE(Document.GetModels().size(), size_t(2));
	lcModel* Main = Document.GetMainModel();
	lcModel* Child = Document.GetModels()[1].get();
	QCOMPARE(Child->GetPieces().size(), size_t(3));
	QCOMPARE(Child->GetCameras().size(), size_t(1));
	QCOMPARE(Child->GetLights().size(), size_t(1));
	lcPiece* Keyed = Child->GetPieces().front().get();
	const lcCamera* Camera = Child->GetCameras().front().get();
	const lcLight* Light = Child->GetLights().front().get();
	const lcMatrix44 EarlyWorld = lcMatrix44Translation(lcVector3(10.25f, 0, 0));
	const lcMatrix33 FinalRotation(lcVector3(1, 0, 0), lcVector3(0, 0, 1), lcVector3(0, -1, 0));
	const lcMatrix44 FinalWorld(FinalRotation, lcVector3(20, 30, 40));
	const lcMatrix33 UnkeyedRotation(lcVector3(0, 1, 0), lcVector3(-1, 0, 0), lcVector3(0, 0, 1));
	const lcVector3 UnkeyedPosition(7.25f, 8, 9);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Main, false);

	for (lcModel* Model : { Child, Main })
	{
		Window.SetCurrentModelTab(Model, false);
		QFile UnchangedFile(Directory.filePath("unchanged.mpd"));
		QVERIFY(Document.Save(UnchangedFile.fileName()));
		QVERIFY(UnchangedFile.open(QIODevice::ReadOnly));
		QCOMPARE(UnchangedFile.readAll(), Fixture);
	}

	Window.SetCurrentModelTab(Child, false);
	QVERIFY(Child->SetObjectsProperty({ Keyed }, lcObjectPropertyId::PieceColor, lcGetColorIndex(4), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(Child->IsModified());

	QByteArray FirstSave;
	const auto CheckSave = [&](const QString& Name, lcStep SelectedStep, const lcMatrix44& CachedWorld)
	{
		QCOMPARE(Child->GetCurrentStep(), SelectedStep);
		QCOMPARE(Keyed->GetWorldMatrix(), CachedWorld);
		QCOMPARE(Camera->GetWorldView(), Camera->GetParametersAtStep(SelectedStep).ViewMatrix);
		const lcMatrix44 CachedLightWorld = Light->GetWorldMatrix();
		QFile SavedFile(Directory.filePath(Name));
		QVERIFY(Document.Save(SavedFile.fileName()));
		QCOMPARE(Child->GetCurrentStep(), SelectedStep);
		QCOMPARE(Keyed->GetWorldMatrix(), CachedWorld);
		QCOMPARE(Camera->GetWorldView(), Camera->GetParametersAtStep(SelectedStep).ViewMatrix);
		QCOMPARE(Light->GetWorldMatrix(), CachedLightWorld);
		QVERIFY(SavedFile.open(QIODevice::ReadOnly));
		const QByteArray Saved = SavedFile.readAll();
		SavedFile.close();

		// A reader that ignores LeoCAD key records sees only this type-1 placement.
		const QByteArray Normalized = QByteArray(Saved).replace("\r\n", "\n");
		for (const QByteArray& Line : { FinalLine, FinalPositionLine, FinalRotationLine })
			QVERIFY(Normalized.contains(Line + '\n'));
		QVERIFY(!Normalized.contains(EarlyLine + '\n'));

		if (FirstSave.isEmpty())
			FirstSave = Saved;
		else
			QCOMPARE(Saved, FirstSave);

		Project Reloaded;
		QVERIFY(Reloaded.Load(SavedFile.fileName()));
		QCOMPARE(Reloaded.GetModels().size(), size_t(2));
		const lcModel* ReloadedChild = Reloaded.GetModels()[1].get();
		const std::vector<std::unique_ptr<lcPiece>>& Pieces = ReloadedChild->GetPieces();
		QCOMPARE(Pieces.size(), size_t(3));
		for (lcStep Step : { 1, 3 })
		{
			QVERIFY(Pieces[0]->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, Step));
			QVERIFY(Pieces[0]->HasKeyFrame(lcObjectPropertyId::ObjectRotationX, Step));
			QVERIFY(Pieces[1]->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, Step));
			QVERIFY(!Pieces[1]->HasKeyFrame(lcObjectPropertyId::ObjectRotationX, Step));
			QVERIFY(!Pieces[2]->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, Step));
			QVERIFY(Pieces[2]->HasKeyFrame(lcObjectPropertyId::ObjectRotationX, Step));
		}
		QCOMPARE(Pieces[0]->GetWorldMatrix(), EarlyWorld);
		QCOMPARE(Pieces[0]->GetWorldMatrixAtStep(2), EarlyWorld);
		QCOMPARE(Pieces[0]->GetWorldMatrixAtStep(3), FinalWorld);
		QCOMPARE(Pieces[1]->GetWorldMatrix(), lcMatrix44(UnkeyedRotation, EarlyWorld.GetTranslation()));
		QCOMPARE(Pieces[1]->GetWorldMatrixAtStep(3), lcMatrix44(UnkeyedRotation, FinalWorld.GetTranslation()));
		QCOMPARE(Pieces[2]->GetWorldMatrix(), lcMatrix44Translation(UnkeyedPosition));
		QCOMPARE(Pieces[2]->GetWorldMatrixAtStep(3), lcMatrix44(FinalRotation, UnkeyedPosition));
	};

	QCOMPARE(Document.GetActiveModel(), Child);
	{
		// A transient edit cache can differ even on a channel with no keys.
		lcPiece* RotationOnly = Child->GetPieces()[2].get();
		const lcVector3 TransientPosition(99, 8, 9);
		const QScopedValueRollback<lcMatrix44> RestoreCache(RotationOnly->mModelWorld, lcMatrix44Translation(TransientPosition));
		CheckSave("child-active.mpd", 1, EarlyWorld);
		QCOMPARE(RotationOnly->GetWorldMatrix().GetTranslation(), TransientPosition);
	}

	Window.SetCurrentModelTab(Main, false);
	QCOMPARE(Document.GetActiveModel(), Main);
	CheckSave("child-inactive.mpd", 1, EarlyWorld);

	Window.SetCurrentModelTab(Child, false);
	QCOMPARE(Document.GetActiveModel(), Child);
	CheckSave("child-reactivated.mpd", 1, EarlyWorld);
	Child->SetCurrentStep(3, true);
	CheckSave("child-at-final-step.mpd", 3, FinalWorld);
}

void lcModelInstanceTests::StepImagesAndZoomRestoreModelSteps()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test step images and zoom.");

	QVERIFY(lcContext::InitializeRenderer(true));
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("image.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
		"0 FILE child.ldr\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 40 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 0 0 0\n"
		"1 4 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"
		"0 !LEOCAD CAMERA FOV 30 ZNEAR 1 ZFAR 1000\n"
		"0 !LEOCAD CAMERA POSITION_KEY 1 0 0 200\n"
		"0 !LEOCAD CAMERA POSITION_KEY 2 500 0 200\n"
		"0 !LEOCAD CAMERA TARGET_POSITION_KEY 1 0 0 0\n"
		"0 !LEOCAD CAMERA TARGET_POSITION_KEY 2 500 0 0\n"
		"0 !LEOCAD CAMERA UP_VECTOR 0 1 0\n"
		"0 !LEOCAD CAMERA NAME Nested camera\n";
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	lcLoadDefaultColors(lcStudStyle::Plain);
	QVERIFY(Document.Load(File.fileName()));
	QCOMPARE(Document.GetModels().size(), size_t(2));
	lcModel* Main = Document.GetMainModel();
	lcModel* Child = Document.GetModels()[1].get();
	lcPiece* Leaf = Child->GetPieces().front().get();
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	Leaf->mPieceData->SetMesh(Mesh);
	Leaf->mPieceData->SetAssetState(lcAssetState::Loaded);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Main, false);
	lcView* View = Window.GetActiveView();
	QVERIFY(View);
	Main->GetPieces().front()->SetFocused(LC_PIECE_SECTION_POSITION, true);
	View->SetSelectedSubmodelActive();
	QCOMPARE(View->GetActiveModel(), Child);
	View->SetCameraIndex(0);
	const lcCamera* Camera = Child->GetCameras().front().get();
	QCOMPARE(View->GetCamera(), Camera);

	const QImage FinalCameraImage = Document.GetMainModelImage(64, 64);
	QCOMPARE(FinalCameraImage.size(), QSize(64, 64));
	Child->SetCurrentStep(1, true);
	Leaf->mModelWorld.SetTranslation(lcVector3(60, 0, 0));
	const lcMatrix44 ChildWorld = Leaf->GetWorldMatrix();
	const lcMatrix44 CameraWorldView = Camera->GetWorldView();

	const QImage EarlyCameraImage = Document.GetMainModelImage(64, 64);
	QCOMPARE(EarlyCameraImage.size(), QSize(64, 64));
	QVERIFY(EarlyCameraImage.pixel(32, 32) != FinalCameraImage.pixel(32, 32));
	QCOMPARE(Main->GetCurrentStep(), lcStep(1));
	QCOMPARE(Child->GetCurrentStep(), lcStep(1));
	QCOMPARE(Leaf->GetWorldMatrix(), ChildWorld);
	QCOMPARE(Camera->GetWorldView(), CameraWorldView);
	QCOMPARE(View->GetActiveModel(), Child);

	{
		const QSize PreviousSize(View->GetWidth(), View->GetHeight());
		View->SetSize(96, 64);
		if (!View->mContext->GetGLContext())
			View->SetOffscreenContext();

		lcPreferences& Preferences = lcGetPreferences();
		const QScopedValueRollback<bool> RestoreHighlight(Preferences.mHighlightNewParts, false);
		const QScopedValueRollback<bool> RestoreFade(Preferences.mFadeSteps, false);
		const QScopedValueRollback<bool> RestoreGrid(Preferences.mDrawGridLines, true);
		const lcView& NestedView = *View;
		const QImage GridEnabled = NestedView.GetStepImage(1);
		QVERIFY(!GridEnabled.isNull());
		QCOMPARE(GridEnabled, NestedView.GetStepImage(2));

		Preferences.mDrawGridLines = false;
		QCOMPARE(GridEnabled, NestedView.GetStepImage(1));
		QCOMPARE(Child->GetCurrentStep(), lcStep(1));
		QCOMPARE(Leaf->GetWorldMatrix(), ChildWorld);
		QCOMPARE(Camera->GetWorldView(), CameraWorldView);
		View->SetSize(PreviousSize.width(), PreviousSize.height());
	}

	View->SetTopSubmodelActive();
	QCOMPARE(Document.GetActiveModel(), Main);
	QCOMPARE(View->GetActiveModel(), Main);
	Child->SetCurrentStep(1, false);
	const lcMatrix44 SelectedWorld = Leaf->GetWorldMatrix();
	lcPiece* Instance = Main->GetPieces().front().get();
	Instance->mModelWorld.SetTranslation(lcVector3(60, 0, 0));
	const lcMatrix44 MainWorld = Instance->GetWorldMatrix();

	const auto CheckSteps = [&]()
	{
		QCOMPARE(Main->GetCurrentStep(), lcStep(1));
		QCOMPARE(Instance->GetWorldMatrix(), MainWorld);
		QCOMPARE(Child->GetCurrentStep(), lcStep(1));
		QCOMPARE(Leaf->GetWorldMatrix(), SelectedWorld);
		QCOMPARE(Camera->GetWorldView(), CameraWorldView);
	};

	lcView StepView(lcViewType::View, Child);
	StepView.SetOffscreenContext();
	StepView.MakeCurrent();
	const QSize TiledSize(2051, 64);
	StepView.SetSize(TiledSize.width(), TiledSize.height());
	StepView.SetCameraIndex(0);
	const lcView& ConstStepView = StepView;

	{
		Leaf->mModelWorld.SetTranslation(lcVector3(60, 0, 0));
		StepView.GetCamera()->UpdatePosition(2);
		const lcMatrix44 TransientPiece = Leaf->GetWorldMatrix();
		const lcMatrix44 TransientCamera = Camera->GetWorldView();
		const lcCameraHistoryState TransientCameraState = Camera->GetHistoryState();

		const auto CheckTransientState = [&]()
		{
			QCOMPARE(Child->GetCurrentStep(), lcStep(1));
			QCOMPARE(Leaf->GetWorldMatrix(), TransientPiece);
			QCOMPARE(Camera->GetWorldView(), TransientCamera);
			QVERIFY(Camera->GetHistoryState() == TransientCameraState);
			QCOMPARE(StepView.GetCamera(), Camera);
			QCOMPARE(QSize(StepView.GetWidth(), StepView.GetHeight()), TiledSize);
		};

		const QImage FirstImage = ConstStepView.GetStepImage(1);
		const QImage SecondImage = ConstStepView.GetStepImage(2);
		QCOMPARE(FirstImage.size(), TiledSize);
		QCOMPARE(SecondImage.size(), TiledSize);
		QVERIFY(FirstImage != SecondImage);
		CheckTransientState();

		const QImage Final = ConstStepView.GetStepImage(LC_STEP_MAX);
		QCOMPARE(Final, SecondImage);

		const QString FinalPattern = Directory.filePath("const-image-%1.png");
		QStringList Saved;
		QVERIFY(ConstStepView.SaveStepImages(FinalPattern, true, LC_STEP_MAX, LC_STEP_MAX, [&](const QString& Path) { Saved.append(Path); }));
		QCOMPARE(Saved, QStringList{ Directory.filePath("const-image-4294967295.png") });
		QCOMPARE(QImage(Saved.front()).convertToFormat(Final.format()), Final);
		QVERIFY(!ConstStepView.SaveStepImages(Directory.filePath("missing/image.png"), false, 2, 2, {}));
		QVERIFY(!ConstStepView.SaveStepImages(FinalPattern, true, 2, 1, {}));
		const lcModel& ConstChild = *Child;
		const QImage FirstStep = ConstChild.GetStepImage(64, 64, 1);
		const QImage SecondStep = ConstChild.GetStepImage(64, 64, 2);
		QCOMPARE(FirstStep.size(), QSize(64, 64));
		QCOMPARE(SecondStep.size(), QSize(64, 64));
		QVERIFY(FirstStep != SecondStep);

		const QString ActiveViewPattern = Directory.filePath("active-view-%1.png");
		QVERIFY(ConstChild.SaveStepImages(ActiveViewPattern, true, 64, 64, 1, 2, {}, nullptr));
		QCOMPARE(QImage(Directory.filePath("active-view-01.png")).convertToFormat(FirstStep.format()), FirstStep);
		QCOMPARE(QImage(Directory.filePath("active-view-02.png")).convertToFormat(SecondStep.format()), SecondStep);

		{
			const QScopedValueRollback<lcMainWindow*> WithoutWindow(gMainWindow, nullptr);
			const QString Pattern = Directory.filePath("fitted-%1.png");
			QVERIFY(Child->SaveStepImages(Pattern, true, 64, 64, 1, 2, {}, nullptr));
			const QImage LastFittedStep(Directory.filePath("fitted-02.png"));
			QCOMPARE(LastFittedStep.size(), QSize(64, 64));
			QVERIFY(qAlpha(LastFittedStep.pixel(32, 32)) > 0);
			QVERIFY(!Child->SaveStepImages(Pattern, true, 0, 64, 1, 2, {}, nullptr));
		}

		CheckTransientState();

		Child->SetCurrentStep(1, false);
	}

	StepView.SetSize(64, 64);
	CheckSteps();

	StepView.RemoveCamera();
	StepView.GetCamera()->SetViewpoint(lcVector3(100, 0, 200), lcVector3(100, 0, 0), lcVector3(0, 1, 0));
	StepView.ZoomExtentsAtStep(2, lcGeometryBoundsMode::AvailableOnly, true);
	QCOMPARE(StepView.GetCamera()->GetTargetPositionAtStep(1).x, 0.0f);
	CheckSteps();

	{
		const QScopedValueRollback<lcMainWindow*> WithoutWindow(gMainWindow, nullptr);
		StepView.SetSize(0, 64);
		QVERIFY(ConstStepView.GetStepImage(2).isNull());
		CheckSteps();

		const QString Frame = Directory.filePath("step-%1.png");
		QVERIFY(Child->SaveStepImages(Frame, true, 64, 64, 1, 2, {}, nullptr));
		QCOMPARE(QImage(Directory.filePath("step-01.png")).size(), QSize(64, 64));
		QCOMPARE(QImage(Directory.filePath("step-02.png")).size(), QSize(64, 64));
		const QString FinalFrame = Directory.filePath("model-final-%1.png");
		QVERIFY(Child->SaveStepImages(FinalFrame, true, 64, 64, LC_STEP_MAX, LC_STEP_MAX, {}, nullptr));
		QCOMPARE(QImage(Directory.filePath("model-final-4294967295.png")).size(), QSize(64, 64));
		CheckSteps();
	}

	const QString FailedFrame = Directory.filePath("failed.png");
	QVERIFY(!Child->SaveStepImages(FailedFrame, false, 0, 64, 2, 2, {}, nullptr));
	QVERIFY(!QFile::exists(FailedFrame));
	CheckSteps();
}

void lcModelInstanceTests::DegenerateCameraMatrices()
{
	const auto Finite = [](const lcMatrix44& Matrix)
	{
		for (int Index = 0; Index < 16; Index++)
			if (!std::isfinite(Matrix.GetFloats()[Index]))
				return false;

		return true;
	};

	lcCamera Camera(false);
	const lcVector3 Eye(40, -100, 30);
	Camera.SetPosition(Eye, 1, true);
	Camera.SetTargetPosition(lcVector3(40, -100, 0), 1, true);
	Camera.SetTargetPosition(Eye, 2, true);
	Camera.SetUpVector(lcVector3(0, 0, 1), 1, true);
	Camera.SetUpVector(lcVector3(0, 0, 0), 2, true);

	for (lcCameraProjection Projection : { lcCameraProjection::Perspective, lcCameraProjection::Orthographic })
	{
		Camera.SetProjection(Projection);

		for (lcStep Step : { 1u, 2u })
		{
			// Parallel up at step 1, coincident eye and target at step 2.
			Camera.SetFOV(Step == 1 ? 180.0f : 0.0f);
			Camera.SetNearPlane(10000.0f);
			Camera.SetFarPlane(Step == 1 ? 10000.0f : 10.0f);
			const lcCameraHistoryState Original = Camera.GetHistoryState();
			Camera.UpdatePosition(Step);
			const lcCameraParameters Parameters = Camera.GetParametersAtStep(Step);
			QCOMPARE(Camera.GetWorldView(), Parameters.ViewMatrix);
			QVERIFY(Finite(Parameters.ViewMatrix));
			QVERIFY(Parameters.OrthoHeight > 0.0f);
			QVERIFY(Parameters.NearPlane > 0.0f && Parameters.FarPlane > Parameters.NearPlane);
			QVERIFY(Parameters.Fovy >= lcCamera::MinFOV && Parameters.Fovy <= lcCamera::MaxFOV);
			const lcMatrix44 Full = Parameters.GetProjectionMatrix(800, 600);
			QVERIFY(Finite(Full) && !(Full == lcMatrix44Identity()));
			QVERIFY(Finite(Parameters.GetTileProjectionMatrix(800, 600, 0, 0, 400, 300)));
			QVERIFY(Camera.GetHistoryState() == Original);
		}
	}
}

void lcModelInstanceTests::FadedFixedColorMesh()
{
	lcLoadDefaultColors(lcStudStyle::Plain);
	lcMesh Mesh;
	Mesh.CreateBox();
	Mesh.mFlags = lcMeshFlag::HasSolid | lcMeshFlag::HasLines;
	Mesh.mLods[LC_MESH_LOD_HIGH].Sections[0].ColorIndex = lcGetColorIndex(4);

	lcModelInstanceTestScene Scene;
	const quint32 PreviousColor = lcGetPreferences().mFadeStepsColor;
	lcGetPreferences().mFadeStepsColor = LC_RGBA(128, 128, 128, 128);
	Scene.Begin(lcCameraParameters());
	lcGetPreferences().mFadeStepsColor = PreviousColor;
	Scene.AddMesh(&Mesh, lcMatrix44Identity(), gDefaultColor, lcRenderMeshState::Faded);
	Scene.End();
	QCOMPARE(Scene.GetTranslucentMeshCount(), size_t(1));
}

void lcModelInstanceTests::StepSceneSampling()
{
	lcLoadDefaultColors(lcStudStyle::Plain);
	lcModel Model(QString(), nullptr, true);
	lcPieceDataRef PieceData = lcGetPiecesLibrary()->AcquirePieceData("step-scene-sampling.dat", nullptr, lcAcquirePieceDataFlag::CreateMissing);
	QVERIFY(PieceData);
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	PieceData->SetMesh(Mesh);
	PieceData->SetAssetState(lcAssetState::Loaded);

	std::unique_ptr<lcPiece> First = std::make_unique<lcPiece>(PieceData);
	First->Initialize(lcMatrix44Identity(), 1);
	First->SetPosition(lcVector3(0, 0, 0), 1, true);
	First->SetPosition(lcVector3(100, 0, 0), 2, true);
	First->SetStepHide(3);
	First->mModelWorld.SetTranslation(lcVector3(500, 0, 0));
	const lcPiece* FirstPiece = First.get();
	const lcMatrix44 TransientWorld = First->GetWorldMatrix();
	Model.AddPiece(std::move(First));

	std::unique_ptr<lcPiece> Second = std::make_unique<lcPiece>(PieceData);
	Second->Initialize(lcMatrix44Translation(lcVector3(200, 0, 0)), 2);
	Second->SetSelected(true);
	Model.AddPiece(std::move(Second));

	lcModelInstanceTestScene Scene;
	const auto BuildScene = [&](lcStep Step, bool UseEditorVisibility)
	{
		Scene.Begin(lcCameraParameters());
		Model.GetScene(&Scene, nullptr, Step, true, true, UseEditorVisibility);
		Scene.End();
	};

	BuildScene(1, false);
	QCOMPARE(Scene.GetMeshes().size(), size_t(1));
	QCOMPARE(Scene.GetMeshes()[0].State, lcRenderMeshState::Highlighted);
	QVERIFY(Scene.GetMeshes()[0].WorldMatrix == lcMatrix44Identity());

	BuildScene(2, false);
	QCOMPARE(Scene.GetMeshes().size(), size_t(2));
	QCOMPARE(Scene.GetMeshes()[0].State, lcRenderMeshState::Faded);
	QVERIFY(Scene.GetMeshes()[0].WorldMatrix.GetTranslation() == lcVector3(100, 0, 0));
	QCOMPARE(Scene.GetMeshes()[1].State, lcRenderMeshState::Highlighted);

	BuildScene(3, false);
	QCOMPARE(Scene.GetMeshes().size(), size_t(1));
	QCOMPARE(Scene.GetMeshes()[0].State, lcRenderMeshState::Faded);
	QVERIFY(Scene.GetMeshes()[0].WorldMatrix.GetTranslation() == lcVector3(200, 0, 0));

	BuildScene(1, true);
	QCOMPARE(Scene.GetMeshes().size(), size_t(2));
	QCOMPARE(Model.GetCurrentStep(), lcStep(1));
	QVERIFY(FirstPiece->GetWorldMatrix() == TransientWorld);
}

void lcModelInstanceTests::OutputZoomSampling()
{
	lcLoadDefaultColors(lcStudStyle::Plain);
	lcModel Model(QString(), nullptr, true);
	lcPieceDataRef PieceData = lcGetPiecesLibrary()->AcquirePieceData("output-zoom-sampling.dat", nullptr, lcAcquirePieceDataFlag::CreateMissing);
	QVERIFY(PieceData);
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	PieceData->SetMesh(Mesh);
	PieceData->SetAssetState(lcAssetState::Loaded);

	std::unique_ptr<lcPiece> Visible = std::make_unique<lcPiece>(PieceData);
	Visible->Initialize(lcMatrix44Translation(lcVector3(40, 0, 0)), 1);
	Visible->SetPosition(lcVector3(40, 0, 0), 1, true);
	Visible->SetPosition(lcVector3(120, 0, 0), 2, true);
	Visible->mModelWorld.SetTranslation(lcVector3(810, 0, 0));
	const lcPiece* VisiblePiece = Visible.get();
	const lcMatrix44 CachedWorld = Visible->GetWorldMatrix();
	Model.AddPiece(std::move(Visible));

	std::unique_ptr<lcPiece> Hidden = std::make_unique<lcPiece>(PieceData);
	Hidden->Initialize(lcMatrix44Translation(lcVector3(-900, 0, 0)), 1);
	Hidden->SetHidden(true);
	Hidden->SetSelected(true);
	lcPiece* HiddenPiece = Hidden.get();
	Model.AddPiece(std::move(Hidden));

	std::unique_ptr<lcPiece> Future = std::make_unique<lcPiece>(PieceData);
	Future->Initialize(lcMatrix44Translation(lcVector3(10000, 0, 0)), 3);
	Future->SetSelected(true);
	lcPiece* FuturePiece = Future.get();
	Model.AddPiece(std::move(Future));

	lcCamera NamedCamera(false);
	NamedCamera.SetPosition(lcVector3(0, -200, 100), 2, true);
	NamedCamera.UpdatePosition(2);
	const lcCameraHistoryState NamedState = NamedCamera.GetHistoryState();
	const lcMatrix44 NamedWorldView = NamedCamera.GetWorldView();

	lcView View(lcViewType::PartsList, &Model);
	View.SetSize(320, 180);
	const lcVector3 Position(0, -200, 0), Target(0, 0, 0), Up(0, 0, 1);

	for (lcCameraProjection Projection : { lcCameraProjection::Perspective, lcCameraProjection::Orthographic })
	{
		View.SetViewpoint(Position, Target, Up);
		View.SetCameraProjection(Projection);

		const lcMatrix44 InitialView = View.GetWorldViewMatrix();
		View.ZoomExtentsAtStep(0, lcGeometryBoundsMode::AvailableOnly, false);
		QVERIFY(View.GetWorldViewMatrix() == InitialView);

		View.ZoomExtentsAtStep(1, lcGeometryBoundsMode::AvailableOnly, false);
		QVERIFY(lcLength(View.GetCamera()->GetTargetPositionAtStep(1) - lcVector3(40, 0, -10)) < 0.001f);

		View.ZoomExtentsAtStep(2, lcGeometryBoundsMode::IncludeFallback, false);
		QVERIFY(lcLength(View.GetCamera()->GetTargetPositionAtStep(1) - lcVector3(120, 0, -10)) < 0.001f);
		QCOMPARE(Model.GetCurrentStep(), lcStep(1));
		QVERIFY(VisiblePiece->GetWorldMatrix() == CachedWorld);
		QVERIFY(HiddenPiece->IsSelected() && FuturePiece->IsSelected());
	}

	HiddenPiece->SetSelected(false);
	FuturePiece->SetSelected(false);
	View.ZoomExtents(lcGeometryBoundsMode::AvailableOnly, false);
	QVERIFY(lcLength(View.GetCamera()->GetTargetPositionAtStep(1) - lcVector3(810, 0, -10)) < 0.001f);

	lcPieceDataRef FallbackData = lcGetPiecesLibrary()->AcquirePieceData("output-zoom-fallback.dat", nullptr, lcAcquirePieceDataFlag::CreateMissing);
	QVERIFY(FallbackData);
	FallbackData->SetAssetState(lcAssetState::Failed);
	FallbackData->SetBoundingBox(lcVector3(-10, -10, -24), lcVector3(10, 10, 4));
	std::unique_ptr<lcPiece> Fallback = std::make_unique<lcPiece>(FallbackData);
	Fallback->Initialize(lcMatrix44Translation(lcVector3(600, 0, 0)), 2);
	Model.AddPiece(std::move(Fallback));

	const std::vector<lcVector3> AvailableBounds = Model.GetPiecesBoundingBoxPointsAtStep(2, lcGeometryBoundsMode::AvailableOnly);
	const std::vector<lcVector3> FallbackBounds = Model.GetPiecesBoundingBoxPointsAtStep(2, lcGeometryBoundsMode::IncludeFallback);
	QCOMPARE(AvailableBounds.size(), size_t(8));
	QCOMPARE(FallbackBounds.size(), size_t(16));
	QVERIFY(std::find(FallbackBounds.begin(), FallbackBounds.end(), lcVector3(610, 10, 4)) != FallbackBounds.end());

	View.SetCamera(&NamedCamera, false);
	View.ZoomExtentsAtStep(1, lcGeometryBoundsMode::AvailableOnly, true);
	QVERIFY(NamedCamera.GetHistoryState() == NamedState);
	QVERIFY(NamedCamera.GetWorldView() == NamedWorldView);
}

void lcModelInstanceTests::MoveSelectionToModelPreservesPlacement_data()
{
	QTest::addColumn<bool>("WithGeometry");
	QTest::newRow("empty-selection-bounds") << false;
	QTest::newRow("geometry-bounds") << true;
}

void lcModelInstanceTests::MoveSelectionToModelPreservesPlacement()
{
	QFETCH(bool, WithGeometry);

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("move-selection.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));

	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"1 16 20 30 10 1 0 0 0 1 0 0 0 1 empty.ldr\n"
		"1 16 60 -10 -10 0 0 -1 0 1 0 1 0 0 submodel.ldr\n"
		"0 FILE empty.ldr\n"
		"0 Empty\n"
		"0 FILE submodel.ldr\n"
		"0 !LEOCAD PIECE HIDDEN\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n"
		"0 FILE destination.ldr\n"
		"0 Destination\n";
	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;

	QVERIFY(Scope.Current.Load(File.fileName()));
	QCOMPARE(Scope.Current.GetModels().size(), size_t(4));
	lcModel* Main = Scope.Current.GetMainModel();
	lcModel* Destination = Scope.Current.GetModels()[3].get();
	QCOMPARE(Main->GetPieces().size(), size_t(2));

	if (WithGeometry)
	{
		lcPiece* Leaf = Scope.Current.GetModels()[2]->GetPieces()[0].get();
		lcMesh* Mesh = new lcMesh;
		Mesh->CreateBox();
		Leaf->mPieceData->SetMesh(Mesh);
		Leaf->mPieceData->SetAssetState(lcAssetState::Loaded);
		Leaf->SetHidden(false);
	}

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Main, false);

	const lcStep SourceStep = 1;
	const lcStep DestinationStep = 2;
	for (const std::unique_ptr<lcPiece>& Piece : Main->GetPieces())
	{
		const lcMatrix33 Rotation(Piece->GetWorldMatrix());
		Piece->SetRotation(Rotation, SourceStep, true);
		Piece->SetRotation(lcMul(Rotation, lcMatrix33RotationZ(LC_PI / 2)), DestinationStep, true);
	}

	Main->SetCurrentStep(SourceStep, false);
	Destination->SetCurrentStep(DestinationStep, false);

	std::vector<lcMatrix44> OriginalTransforms;
	for (const std::unique_ptr<lcPiece>& Piece : Main->GetPieces())
	{
		Piece->SetSelected(true);
		OriginalTransforms.emplace_back(Piece->GetWorldMatrix());
	}

	Main->MoveSelectionToModel(Destination);
	QCOMPARE(Main->GetPieces().size(), size_t(1));
	QCOMPARE(Destination->GetPieces().size(), OriginalTransforms.size());
	QCOMPARE(Main->GetPieces()[0]->mPieceData->GetModel(), Destination);
	QCOMPARE(Main->GetCurrentStep(), SourceStep);
	QCOMPARE(Destination->GetCurrentStep(), DestinationStep);

	const lcMatrix44& ModelWorld = Main->GetPieces()[0]->GetWorldMatrix();
	QVERIFY(ModelWorld.GetTranslation().IsFinite());
	QCOMPARE(ModelWorld.GetTranslation(), WithGeometry ? lcVector3(60, -10, -14) : lcVector3(40, 0, -30));

	for (size_t Index = 0; Index < OriginalTransforms.size(); Index++)
	{
		const lcPiece& Piece = *Destination->GetPieces()[Index];
		const lcMatrix44& PieceWorld = Piece.GetWorldMatrix();
		const lcMatrix44 AtSourceStep = Piece.GetWorldMatrixAtStep(SourceStep);
		QVERIFY(PieceWorld.GetTranslation().IsFinite());
		QCOMPARE(PieceWorld, Piece.GetWorldMatrixAtStep(DestinationStep));
		QVERIFY(!(PieceWorld == AtSourceStep));
		QCOMPARE(lcMul(AtSourceStep, ModelWorld), OriginalTransforms[Index]);
	}
}

void lcModelInstanceTests::CompletedExportEvaluatesExternalModels()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	QFile MainFile(Directory.filePath("main.ldr"));
	QVERIFY(MainFile.open(QIODevice::WriteOnly));
	MainFile.write("0 Host\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n");
	MainFile.close();

	QFile ChildFile(Directory.filePath("child.ldr"));
	QVERIFY(ChildFile.open(QIODevice::WriteOnly));
	ChildFile.write("0 Child\n0 !LEOCAD PIECE POSITION_KEY 1 0 0 0\n0 !LEOCAD PIECE POSITION_KEY 2 100 0 0\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat\n");
	ChildFile.close();

	Project Host;
	QVERIFY(Host.Load(MainFile.fileName()));
	lcModel* External = Host.GetMainModel()->GetPieces()[0]->mPieceData->GetProject()->GetMainModel();
	QCOMPARE(External->GetCurrentStep(), lcStep(1));
	QCOMPARE(External->GetLastStep(), lcStep(2));
	lcLoadDefaultColors(lcStudStyle::Plain);
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	External->GetPieces()[0]->mPieceData->SetMesh(Mesh);
	External->GetPieces()[0]->mPieceData->SetAssetState(lcAssetState::Loaded);

	lcPiece* Leaf = External->GetPieces()[0].get();
	const lcVector3 CachedPosition(20, 0, 0);
	Leaf->mModelWorld.SetTranslation(CachedPosition);

	const lcModel* Root = Host.GetMainModel();
	Root->WaitForAssets();
	lcVector3 Min, Max;
	QVERIFY(Root->GetVisiblePiecesBoundingBox(Min, Max));
	QCOMPARE(Min, lcVector3(90, -10, -24));
	QCOMPARE(Max, lcVector3(110, 10, 4));
	const std::vector<lcVector3> Points = Root->GetPiecesBoundingBoxPoints(lcGeometryBoundsMode::IncludeFallback);
	QCOMPARE(Points.size(), size_t(8));
	QVERIFY(std::find(Points.begin(), Points.end(), Max) != Points.end());
	QCOMPARE(Root->GetPiecesBoundingBoxPointsAtStep(1, lcGeometryBoundsMode::AvailableOnly), Points);

	lcObjectRayTest Ray{};
	Ray.PiecesOnly = true;
	Ray.Start = lcVector3(100, 0, 100);
	Ray.End = lcVector3(100, 0, -100);
	Root->RayTest(Ray);
	QCOMPARE(Ray.ObjectSection.Object, static_cast<lcObject*>(Root->GetPieces()[0].get()));
	QCOMPARE(Ray.PieceRayTest.Transform.GetTranslation(), lcVector3(100, 0, 0));

	const QString DocumentName = Directory.filePath("document.ldr");
	QVERIFY(Host.ExportModel(DocumentName, Host.GetMainModel()));
	QFile DocumentFile(DocumentName);
	QVERIFY(DocumentFile.open(QIODevice::ReadOnly));
	QVERIFY(DocumentFile.readAll().contains("1 16 0 0 0 1 0 0 0 1 0 0 0 1 missing.dat"));
	QCOMPARE(Leaf->GetWorldMatrix().GetTranslation(), CachedPosition);

	const QString ExportName = Directory.filePath("completed.ldr");
	QVERIFY(Host.ExportMainModel(ExportName, Host.GetMainModel(), 0, nullptr));

	QFile ExportFile(ExportName);
	QVERIFY(ExportFile.open(QIODevice::ReadOnly));
	QVERIFY(ExportFile.readAll().contains("1 16 100 0 0 1 0 0 0 1 0 0 0 1 missing.dat"));
	QCOMPARE(External->GetCurrentStep(), lcStep(1));
	QCOMPARE(Leaf->GetWorldMatrix().GetTranslation(), CachedPosition);

	const QString OBJName = Directory.filePath("completed.obj");
	QVERIFY(Host.ExportWavefront(OBJName));
	QFile OBJFile(OBJName);
	QVERIFY(OBJFile.open(QIODevice::ReadOnly));
	QVERIFY(OBJFile.readAll().contains("v 90.00 "));
	QCOMPARE(External->GetCurrentStep(), lcStep(1));

	QCOMPARE(Leaf->GetWorldMatrix().GetTranslation(), CachedPosition);

	std::vector<lcModelPartsEntry> Parts = Root->GetModelParts(lcRenderScope::Model);
	QCOMPARE(Parts.size(), size_t(1));
	Parts.front().WorldMatrix.SetTranslation(lcVector3(200, 0, 0));
	QFile CustomOBJ(Directory.filePath("custom.obj"));
	QVERIFY(lcExportWavefront(CustomOBJ.fileName(), Parts));
	QVERIFY(CustomOBJ.open(QIODevice::ReadOnly));
	QVERIFY(CustomOBJ.readAll().contains("v 190.00 "));

	const QString ColladaName = Directory.filePath("completed.dae");
	QFile ColladaFile(ColladaName);
	QVERIFY(ColladaFile.open(QIODevice::WriteOnly));
	QCOMPARE(ColladaFile.write("old contents"), qint64(12));
	ColladaFile.close();
	QVERIFY(Host.ExportCOLLADA(ColladaName));
	QVERIFY(ColladaFile.open(QIODevice::ReadOnly));
	QVERIFY(ColladaFile.readAll().contains("</COLLADA>"));
	QFile CustomCollada(Directory.filePath("custom.dae"));
	QVERIFY(lcExportCOLLADA(CustomCollada.fileName(), Parts));
	QVERIFY(CustomCollada.open(QIODevice::ReadOnly));
	QVERIFY(CustomCollada.readAll().contains("</COLLADA>"));
	const lcResult<void> ColladaError = Host.ExportCOLLADA(Directory.filePath("missing/completed.dae"));
	QVERIFY(!ColladaError);
	QVERIFY(ColladaError.error().contains("completed.dae"));

	const QString CSVName = Directory.filePath("completed.csv");
	QFile CSVFile(CSVName);
	QVERIFY(CSVFile.open(QIODevice::WriteOnly));
	QCOMPARE(CSVFile.write("old contents"), qint64(12));
	CSVFile.close();
	QVERIFY(Host.ExportCSV(CSVName));
	QVERIFY(CSVFile.open(QIODevice::ReadOnly));
	QVERIFY(CSVFile.readAll().startsWith("Part Name,Color,Quantity"));
	QVERIFY(!Host.ExportCSV(Directory.filePath("missing/completed.csv")));

	lcPartsList Inventory;
	QFile CustomCSV(Directory.filePath("custom.csv"));
	QVERIFY(!lcExportCSV(CustomCSV.fileName(), Inventory));
	QVERIFY(!CustomCSV.exists());
	Inventory[Leaf->mPieceData.Get()][lcGetColorIndex(4)] = 7;
	QVERIFY(lcExportCSV(CustomCSV.fileName(), Inventory));
	QVERIFY(CustomCSV.open(QIODevice::ReadOnly));
	QVERIFY(CustomCSV.readAll().contains(",7,missing.dat,4"));
}

void lcModelInstanceTests::TexturedDirectGeometry3DS()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	QFile MainFile(Directory.filePath("main.ldr"));
	QVERIFY(MainFile.open(QIODevice::WriteOnly));
	MainFile.write("0 Direct\n3 16 0 0 0 1 0 0 0 1 0\n");
	MainFile.close();

	Project Host;
	QVERIFY(Host.Load(MainFile.fileName()));
	lcLoadDefaultColors(lcStudStyle::Plain);
	lcModel* Main = Host.GetMainModel();
	QVERIFY(Main->HasDirectGeometry());
	Main->WaitForAssets();
	QVERIFY(Main->GetPieceData()->GetMesh());

	lcMesh* Mesh = new lcMesh;
	quint16 Sections[LC_NUM_MESH_LODS] = { 2, 0 };
	Mesh->Create(Sections, 3, 3, 0, 6);

	lcVertex* Verts = static_cast<lcVertex*>(Mesh->mVertexData);
	Verts[0].Position = lcVector3(0, 0, 0);
	Verts[1].Position = lcVector3(1, 0, 0);
	Verts[2].Position = lcVector3(0, 1, 0);

	lcVertexTextured* TexturedVerts = reinterpret_cast<lcVertexTextured*>(Verts + 3);
	TexturedVerts[0].Position = lcVector3(0, 0, 1);
	TexturedVerts[1].Position = lcVector3(1, 0, 1);
	TexturedVerts[2].Position = lcVector3(0, 1, 1);

	quint16* Indices = static_cast<quint16*>(Mesh->mIndexData);
	for (int Index = 0; Index < 6; Index++)
		Indices[Index] = Index % 3;

	for (int Section = 0; Section < 2; Section++)
	{
		lcMeshSection& MeshSection = Mesh->mLods[LC_MESH_LOD_HIGH].Sections[Section];
		MeshSection.ColorIndex = gDefaultColor;
		MeshSection.DrawOffset = Section * 3 * sizeof(quint16);
		MeshSection.DrawCount = 3;
		MeshSection.PrimitiveType = Section ? LC_MESH_TEXTURED_TRIANGLES : LC_MESH_TRIANGLES;
	}

	Main->GetPieceData()->SetMesh(Mesh);
	Main->GetPieceData()->SetAssetState(lcAssetState::Loaded);

	const QString ExportName = Directory.filePath("direct.3ds");
	QVERIFY(Host.Export3DStudio(ExportName));

	QFile ExportFile(ExportName);
	QVERIFY(ExportFile.open(QIODevice::ReadOnly));
	const QByteArray Bytes = ExportFile.readAll();

	const std::vector<lcModelPartsEntry> Parts = Main->GetModelParts(lcRenderScope::Model);
	const lcVector3 AmbientColor(0.25f, 0.5f, 0.75f);
	QFile CustomFile(Directory.filePath("custom.3ds"));
	QVERIFY(lcExport3DStudio(CustomFile.fileName(), Parts, AmbientColor));
	QVERIFY(CustomFile.open(QIODevice::ReadOnly));
	const QByteArray CustomBytes = CustomFile.readAll();
	const qsizetype AmbientChunk = CustomBytes.indexOf(QByteArray::fromHex("00212a000000100012000000"));
	QVERIFY(AmbientChunk >= 0);
	const QByteArray ExpectedColor = QByteArray::fromHex("0000803e0000003f0000403f");
	QCOMPARE(CustomBytes.mid(AmbientChunk + 12, 12), ExpectedColor);
	QCOMPARE(CustomBytes.mid(AmbientChunk + 30, 12), ExpectedColor);
	QCOMPARE(CustomBytes.mid(AmbientChunk + 42), Bytes.mid(AmbientChunk + 42));

	const auto ReadU16 = [&Bytes](qsizetype Offset)
	{
		return quint16(quint8(Bytes.at(Offset)) | (quint16(quint8(Bytes.at(Offset + 1))) << 8));
	};
	const auto ReadU32 = [&ReadU16](qsizetype Offset)
	{
		return quint32(ReadU16(Offset)) | (quint32(ReadU16(Offset + 2)) << 16);
	};

	const qsizetype PointChunk = Bytes.indexOf(QByteArray::fromHex("1041"));
	QVERIFY(PointChunk >= 0);
	QVERIFY(Bytes.size() >= PointChunk + 8);
	QCOMPARE(ReadU32(PointChunk + 2), quint32(8 + 12 * 6));
	QCOMPARE(ReadU16(PointChunk + 6), quint16(6));

	const qsizetype FaceChunk = Bytes.indexOf(QByteArray::fromHex("2041"), PointChunk + ReadU32(PointChunk + 2));
	QVERIFY(FaceChunk >= 0);
	QVERIFY(Bytes.size() >= FaceChunk + 24);
	QCOMPARE(ReadU16(FaceChunk + 6), quint16(2));
	for (int Index = 0; Index < 3; Index++)
	{
		QCOMPARE(ReadU16(FaceChunk + 8 + Index * 2), quint16(Index));
		QCOMPARE(ReadU16(FaceChunk + 16 + Index * 2), quint16(Index + 3));
	}
}

void lcModelInstanceTests::TrainTrackConnections_data()
{
	QTest::addColumn<int>("FirstSleeper");
	QTest::addColumn<int>("SecondSleeper");
	QTest::addColumn<bool>("SameGroup");
	QTest::addColumn<float>("Roll");
	QTest::addColumn<float>("Offset");
	QTest::addColumn<bool>("Connected");

	for (int First = 0; First < 3; First++)
		for (int Second = 0; Second < 3; Second++)
			for (bool SameGroup : { false, true })
			{
				const bool Compatible = (First == 0 && Second == 0) || (First == 1 && Second == 2) || (First == 2 && Second == 1);
				QTest::newRow(qPrintable(QString("sleepers-%1-%2-group-%3").arg(First).arg(Second).arg(SameGroup)))
					<< First << Second << SameGroup << 0.0f << 0.0f << (SameGroup && Compatible);
			}

	QTest::newRow("upside-down") << 0 << 0 << true << 180.0f << 0.0f << false;
	QTest::newRow("rolled") << 0 << 0 << true << 90.0f << 0.0f << false;
	QTest::newRow("position-tolerance") << 0 << 0 << true << 0.0f << 0.1f << true;
	QTest::newRow("separated") << 0 << 0 << true << 0.0f << 0.4f << false;
}

void lcModelInstanceTests::TrainTrackConnections()
{
	QFETCH(int, FirstSleeper);
	QFETCH(int, SecondSleeper);
	QFETCH(bool, SameGroup);
	QFETCH(float, Roll);
	QFETCH(float, Offset);
	QFETCH(bool, Connected);

	Project Document(true);
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 track-first.dat\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 track-second.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* First = Model->GetPieces()[0].get();
	lcPiece* Second = Model->GetPieces()[1].get();
	First->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({ { lcMatrix44Identity(), { 1, static_cast<lcTrainTrackConnectionSleeper>(FirstSleeper) } } }, 16, true));
	Second->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({ { lcMatrix44Identity(), { SameGroup ? size_t(1) : size_t(2), static_cast<lcTrainTrackConnectionSleeper>(SecondSleeper) } } }, 16, true));

	// Test both ordinary placement and tracks tilted/translated together.
	for (const lcMatrix44& Parent : { lcMatrix44Identity(), lcMatrix44(lcMatrix33RotationY(0.7f), lcVector3(100, -50, 20)) })
	{
		First->Initialize(Parent, 1);
		lcMatrix44 Transform = lcMul(lcMatrix44RotationX(Roll * LC_DTOR), lcMatrix44RotationZ(LC_PI));
		Transform.SetTranslation(lcVector3(Offset, 0, 0));
		Second->Initialize(lcMul(Transform, Parent), 1);
		QCOMPARE(lcTrainTrackInfo::GetPieceConnectionIndex(First, 0, Second), Connected ? 0 : -1);
		QCOMPARE(lcTrainTrackInfo::GetPieceConnectionIndex(Second, 0, First), Connected ? 0 : -1);
	}
}

void lcModelInstanceTests::TrainTrackFocusBeforeDraw()
{
	lcPiece Uninitialized;
	QVERIFY(!Uninitialized.IsTrainTrackConnected(0));
	QVERIFY(!Uninitialized.IsTrainTrackConnected(-1));
	QVERIFY(!Uninitialized.IsTrainTrackConnected(100));

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcMouseShortcuts PreviousShortcuts = gMouseShortcuts;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		ScopedProject()
		{
			gMouseShortcuts.Reset();
		}
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
			gMouseShortcuts = PreviousShortcuts;
		}
	} Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 focus-track.dat\n"
		"1 16 320 0 0 1 0 0 0 1 0 0 0 1 focus-track.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* Piece = Model->GetPieces()[0].get();
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	Mesh->mBoundingBox = { lcVector3(-160, -40, 0), lcVector3(160, 40, 4) };
	lcVertex* Vertices = static_cast<lcVertex*>(Mesh->mVertexData);
	for (int Index = 0; Index < Mesh->mNumVertices; Index++)
	{
		Vertices[Index].Position.x *= 16;
		Vertices[Index].Position.y *= 4;
		Vertices[Index].Position.z = lcMax(0.0f, Vertices[Index].Position.z);
	}
	Piece->mPieceData->SetMesh(Mesh);
	Piece->mPieceData->SetAssetState(lcAssetState::Loaded);
	Piece->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } }
	}, 16, true));
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(0, 0, 1000), lcVector3(0, 0, 0), lcVector3(0, 1, 0));
	View->SetCamera(&Camera, true);
	Window.SetTool(lcTool::Select);
	const lcVector3 Screen = View->ProjectPoint(lcVector3(140, 30, 4));
	View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
	View->OnMouseMove();
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Piece));
	View->OnLeftButtonDown();
	QCOMPARE(Model->GetFocusObject(), static_cast<lcObject*>(Piece));
	// No scene has been drawn: releasing the click must compute occupancy before overlay picking.
	View->OnLeftButtonUp();
	QVERIFY(!View->IsTracking());
	QVERIFY(Piece->IsTrainTrackConnected(0));
	QVERIFY(!Piece->IsTrainTrackConnected(1));
	QVERIFY(!Piece->IsTrainTrackConnected(100));

	// A subsequent geometry change must also be reflected without waiting for a redraw.
	Model->GetPieces()[1]->SetHidden(true);
	View->OnMouseMove();
	QVERIFY(!Piece->IsTrainTrackConnected(0));
	QVERIFY(!Piece->IsTrainTrackConnected(1));

	// Keyboard insertion on a focused track also needs current occupancy without a preceding draw.
	Model->GetPieces()[1]->SetHidden(false);
	Piece->SetTrainTrackConnections({});
	lcPiece* Inserted = Model->AddPieceAction(Piece->mPieceData.Get(), LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST);
	QVERIFY(Inserted);
	QVERIFY(lcLength(Inserted->mModelWorld.GetTranslation() - lcVector3(-320, 0, 0)) < 0.001f);
}

void lcModelInstanceTests::TrainTrackConnectionVisibility()
{
	Project Document(true);
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 track-visibility.dat\n"
		"1 16 320 0 0 1 0 0 0 1 0 0 0 1 track-visibility.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* First = Model->GetPieces()[0].get();
	lcPiece* Second = Model->GetPieces()[1].get();
	First->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } }
	}, 16, true));

	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(First->IsTrainTrackConnected(0));
	QVERIFY(!First->IsTrainTrackConnected(1));
	Second->SetHidden(true);
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(!First->IsTrainTrackConnected(0));
	Second->SetHidden(false);
	Second->SetStepShow(2);
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(!First->IsTrainTrackConnected(0));
	Model->SetCurrentStep(2, false);
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(First->IsTrainTrackConnected(0));
	Second->SetStepHide(3);
	Model->SetCurrentStep(3, false);
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(!First->IsTrainTrackConnected(0));

	Second->SetSelected(true);
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(First->IsTrainTrackConnected(0));
	Model->UpdateTrainTrackConnections(First, true);
	QVERIFY(!First->IsTrainTrackConnected(0));

	Model->SetCurrentStep(2, false);
	Model->UpdateTrainTrackConnections(First, true);
	QVERIFY(!First->IsTrainTrackConnected(0));
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(First->IsTrainTrackConnected(0));
}

void lcModelInstanceTests::TrainTrackInsertionSection_data()
{
	QTest::addColumn<bool>("ExplicitSection");
	QTest::newRow("clicked-endpoint") << true;
	QTest::newRow("focused-endpoint") << false;
}

void lcModelInstanceTests::TrainTrackInsertionSection()
{
	QFETCH(bool, ExplicitSection);
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;

	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 track-insertion.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	lcPiece* First = Model->GetPieces()[0].get();
	First->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } }
	}, 16, true));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Model->SetSelectionAndFocusAction({}, First, LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST, lcSelectionMode::Single);
	Model->UpdateTrainTrackConnections(First, false);
	lcPiece* Inserted = Model->AddPieceAction(First->mPieceData.Get(), ExplicitSection ? LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST + 1 : LC_PIECE_SECTION_INVALID);
	QVERIFY(Inserted);
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	const lcVector3 Expected(ExplicitSection ? -320.0f : 320.0f, 0, 0);
	QVERIFY(lcLength(Inserted->mModelWorld.GetTranslation() - Expected) < 0.001f);
	Model->UpdateTrainTrackConnections(First, false);
	QVERIFY(First->IsTrainTrackConnected(ExplicitSection ? 1 : 0));
}

void lcModelInstanceTests::TrainTrackDragSnap_data()
{
	QTest::addColumn<QString>("Scenario");
	QTest::addColumn<bool>("Snaps");
	for (const QString& Scenario : { QString("right"), QString("left"), QString("nearest"), QString("rotated"), QString("sleeper") })
		QTest::newRow(qPrintable(Scenario)) << Scenario << true;
	for (const QString& Scenario : { QString("distant"), QString("hidden"), QString("future"), QString("incompatible"),
		QString("occupied-target"), QString("occupied-moving"), QString("selected-target"), QString("needs-sleeper"), QString("zero-radius") })
		QTest::newRow(qPrintable(Scenario)) << Scenario << false;
}

void lcModelInstanceTests::TrainTrackDragSnap()
{
	QFETCH(QString, Scenario);
	QFETCH(bool, Snaps);
	Project Document(true);
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 snap-target.dat\n"
		"1 16 -1000 0 0 1 0 0 0 1 0 0 0 1 snap-moving.dat\n"
		"1 16 10000 0 0 1 0 0 0 1 0 0 0 1 snap-other.dat\n"
		"1 16 10000 0 0 1 0 0 0 1 0 0 0 1 snap-blocker.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetPieces().size(), size_t(4));
	lcPiece* Target = Model->GetPieces()[0].get();
	lcPiece* Moving = Model->GetPieces()[1].get();
	lcPiece* Other = Model->GetPieces()[2].get();
	lcPiece* Blocker = Model->GetPieces()[3].get();
	const lcTrainTrackConnectionSleeper TargetSleeper = Scenario == "sleeper" ? lcTrainTrackConnectionSleeper::HasSleeper : lcTrainTrackConnectionSleeper::None;
	lcTrainTrackConnectionSleeper MovingSleeper = lcTrainTrackConnectionSleeper::None;
	if (Scenario == "sleeper" || Scenario == "needs-sleeper")
		MovingSleeper = lcTrainTrackConnectionSleeper::NeedsSleeper;

	for (lcPiece* Piece : { Target, Moving, Other })
	{
		const size_t Group = Piece == Moving && Scenario == "incompatible" ? 2 : 1;
		lcTrainTrackConnectionSleeper Sleeper = Piece == Moving ? MovingSleeper : TargetSleeper;
		if (Scenario == "needs-sleeper")
			Sleeper = lcTrainTrackConnectionSleeper::NeedsSleeper;
		Piece->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
			{ lcMatrix44Translation(lcVector3(160, 0, 0)), { Group, Sleeper } },
			{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { Group, Sleeper } }
		}, 16, true));
	}
	Blocker->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44RotationZ(LC_PI), { 1, lcTrainTrackConnectionSleeper::None } }
	}, 16, true));
	Moving->SetSelected(true);
	Target->SetHidden(Scenario == "hidden");
	Target->SetSelected(Scenario == "selected-target");
	Blocker->SetSelected(Scenario == "occupied-moving");

	for (const lcMatrix44& Parent : { lcMatrix44Identity(), lcMatrix44(lcMatrix33RotationY(0.7f), lcVector3(100, -50, 20)) })
	{
		Target->Initialize(Parent, Scenario == "future" ? 2 : 1);
		Moving->Initialize(lcMul(lcMatrix44Translation(lcVector3(-1000, 0, 0)), Parent), 1);
		Other->Initialize(lcMul(lcMatrix44Translation(lcVector3(Scenario == "nearest" ? 630 : 10000, 0, 0)), Parent), 1);
		lcVector3 BlockerPosition(10000, 0, 0);
		if (Scenario == "occupied-target")
			BlockerPosition.x = 160;
		else if (Scenario == "occupied-moving")
			BlockerPosition.x = -840;
		Blocker->Initialize(lcMul(lcMatrix44Translation(BlockerPosition), Parent), 1);

		lcVector3 ProposedPosition(310, 0, 0);
		float ExpectedX = 320;
		if (Scenario == "left" || Scenario == "occupied-moving")
		{
			ProposedPosition.x = -310;
			ExpectedX = -320;
		}
		else if (Scenario == "distant")
			ProposedPosition.x = 400;
		else if (Scenario == "nearest")
			ExpectedX = 310;
		lcMatrix33 ProposedRotation = lcMatrix33Identity();
		if (Scenario == "rotated")
		{
			ProposedPosition = lcVector3(160, 150, 0);
			ProposedRotation = lcMatrix33RotationZ(LC_PI / 2.0f);
		}

		const lcMatrix44 Before = Moving->mModelWorld;
		const lcMatrix44 Proposed = lcMul(lcMatrix44(ProposedRotation, ProposedPosition), Parent);
		const lcTrainTrackSnapContext SnapContext
		{
			lcMul(lcMatrix44AffineInverse(Parent), lcMul(lcMatrix44Translation(lcVector3(0, 0, -2000)), lcMatrix44Ortho(-1000, 1000, -1000, 1000, 1, 4000))),
			lcVector2(2000, 2000),
			lcMul30(lcVector3(0, 0, -1), Parent)
		};
		lcPlacementSolver Placement(nullptr);
		const std::optional<lcPlacementResult> Snap = Placement.GetTrainTrackSnapPlacement(*Model, Moving, Proposed, SnapContext, Scenario == "zero-radius" ? 0.0f : 20.0f);
		QCOMPARE(Snap.has_value(), Snaps);
		QVERIFY(Moving->mModelWorld == Before);
		if (Snap)
		{
			QVERIFY(lcLength(Snap->PrimaryPiece.Transform.GetTranslation() - lcMul31(lcVector3(ExpectedX, 0, 0), Parent)) < 0.001f);
			Moving->Initialize(Snap->PrimaryPiece.Transform, 1);
			const int MovingConnection = Scenario == "left" || Scenario == "nearest" ? 0 : 1;
			lcPiece* ConnectedTarget = Scenario == "nearest" ? Other : Target;
			QVERIFY(lcTrainTrackInfo::GetPieceConnectionIndex(Moving, MovingConnection, ConnectedTarget) != -1);
		}
	}
}

void lcModelInstanceTests::TrainTrackScreenSnap_data()
{
	QTest::addColumn<bool>("Orthographic");
	QTest::addColumn<float>("CameraDistance");
	QTest::addColumn<int>("DeviceScale");
	QTest::addColumn<int>("PixelGap");
	for (bool Orthographic : { false, true })
		for (float CameraDistance : { 500.0f, 5000.0f, 50000.0f })
			for (int DeviceScale : { 1, 2 })
				for (int PixelGap : { 8, 16 })
					QTest::newRow(qPrintable(QString("ortho-%1-distance-%2-scale-%3-gap-%4").arg(Orthographic).arg(CameraDistance).arg(DeviceScale).arg(PixelGap)))
						<< Orthographic << CameraDistance << DeviceScale << PixelGap;
}

void lcModelInstanceTests::TrainTrackScreenSnap()
{
	QFETCH(bool, Orthographic);
	QFETCH(float, CameraDistance);
	QFETCH(int, DeviceScale);
	QFETCH(int, PixelGap);
	Project Document(true);
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 pixel-target.dat\n"
		"1 16 10000 0 0 1 0 0 0 1 0 0 0 1 pixel-moving.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* Target = Model->GetPieces()[0].get();
	lcPiece* Moving = Model->GetPieces()[1].get();
	Target->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({ { lcMatrix44Identity(), { 1, lcTrainTrackConnectionSleeper::None } } }, 16, true));
	Moving->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({ { lcMatrix44RotationZ(LC_PI), { 1, lcTrainTrackConnectionSleeper::None } } }, 16, true));
	Moving->SetSelected(true);
	const lcMatrix44 ModelToView = lcMatrix44Translation(lcVector3(0, 0, -CameraDistance));
	lcMatrix44 Projection;
	if (Orthographic)
	{
		const float HalfHeight = CameraDistance * tanf(15.0f * LC_DTOR);
		Projection = lcMatrix44Ortho(-2 * HalfHeight, 2 * HalfHeight, -HalfHeight, HalfHeight, 1, 100000);
	}
	else
		Projection = lcMatrix44Perspective(30, 2, 1, 100000);
	const int PhysicalViewport[4] = { 0, 0, 1200 * DeviceScale, 600 * DeviceScale };
	lcVector3 ScreenPoint = lcProjectPoint(lcVector3(0, 0, 0), ModelToView, Projection, PhysicalViewport);
	ScreenPoint.x += PixelGap * DeviceScale;
	const lcVector3 Position = lcUnprojectPoint(ScreenPoint, ModelToView, Projection, PhysicalViewport);
	// Keep exact coplanarity: perspective depth-buffer roundoff is unrelated to the pixel metric.
	const lcMatrix44 Proposed = lcMatrix44Translation(lcVector3(Position.x, Position.y, 0));
	const lcTrainTrackSnapContext SnapContext
	{
		lcMul(ModelToView, Projection),
		lcVector2(PhysicalViewport[2] / DeviceScale, PhysicalViewport[3] / DeviceScale),
		lcVector3(0, 0, -1)
	};
	lcPlacementSolver Placement(nullptr);
	const std::optional<lcPlacementResult> Snap = Placement.GetTrainTrackSnapPlacement(*Model, Moving, Proposed, SnapContext, 12);
	QCOMPARE(Snap.has_value(), PixelGap < 12);
	if (Snap)
	{
		QVERIFY(lcLength(Snap->PrimaryPiece.Transform.GetTranslation()) < 0.001f);
		Moving->Initialize(Snap->PrimaryPiece.Transform, 1);
		QCOMPARE(lcTrainTrackInfo::GetPieceConnectionIndex(Moving, 0, Target), 0);
	}
}

void lcModelInstanceTests::TrainTrackSnapDepth_data()
{
	QTest::addColumn<QString>("Scenario");
	for (const QString& Scenario : { QString("coplanar"), QString("different-height"), QString("different-plane"), QString("upside-down"),
		QString("behind-camera"), QString("near-clipped"), QString("far-clipped"), QString("edge-on-distant"), QString("edge-on-near") })
		QTest::newRow(qPrintable(Scenario)) << Scenario;
}

void lcModelInstanceTests::TrainTrackSnapDepth()
{
	QFETCH(QString, Scenario);
	Project Document(true);
	lcModel* Model = Document.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 depth-target.dat\n"
		"1 16 10000 0 0 1 0 0 0 1 0 0 0 1 depth-moving.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Document));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* Target = Model->GetPieces()[0].get();
	lcPiece* Moving = Model->GetPieces()[1].get();
	Target->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({ { lcMatrix44Identity(), { 1, lcTrainTrackConnectionSleeper::None } } }, 16, true));
	Moving->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({ { lcMatrix44RotationZ(LC_PI), { 1, lcTrainTrackConnectionSleeper::None } } }, 16, true));
	Moving->SetSelected(true);
	lcMatrix44 Proposed = lcMatrix44Identity();
	lcMatrix44 ModelToView = lcMatrix44Translation(lcVector3(0, 0, -1000));
	lcVector3 Direction(0, 0, -1);
	if (Scenario == "different-height")
		Proposed = lcMatrix44Translation(lcVector3(0, 0, 5));
	else if (Scenario == "different-plane")
		Proposed = lcMatrix44RotationX(LC_PI / 2);
	else if (Scenario == "upside-down")
		Proposed = lcMatrix44RotationX(LC_PI);
	else if (Scenario == "behind-camera" || Scenario == "near-clipped" || Scenario == "far-clipped")
	{
		float Height = 2000;
		if (Scenario == "near-clipped")
			Height = 999.5f;
		else if (Scenario == "far-clipped")
			Height = -10000;
		Target->Initialize(lcMatrix44Translation(lcVector3(0, 0, Height)), 1);
		Proposed = Target->mModelWorld;
	}
	else if (Scenario.startsWith("edge-on"))
	{
		ModelToView = lcMatrix44LookAt(lcVector3(0, -1000, 0), lcVector3(0, 0, 0), lcVector3(0, 0, 1));
		Direction = lcVector3(0, 1, 0);
		Proposed = lcMatrix44Translation(lcVector3(0, Scenario == "edge-on-near" ? 10 : 500, 0));
	}
	const lcTrainTrackSnapContext SnapContext
	{
		lcMul(ModelToView, lcMatrix44Perspective(30, 2, 1, 4000)),
		lcVector2(1200, 600), Direction
	};
	lcPlacementSolver Placement(nullptr);
	const std::optional<lcPlacementResult> Snap = Placement.GetTrainTrackSnapPlacement(*Model, Moving, Proposed, SnapContext, 12);
	QCOMPARE(Snap.has_value(), Scenario == "coplanar" || Scenario == "edge-on-near");
}

void lcModelInstanceTests::TrainTrackDragPlacementSubmodelRotation()
{
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;

	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 300 400 0 1 0 0 0 1 0 0 0 1 rotated-submodel-track.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	lcPiece* Moving = Model->GetPieces()[0].get();
	Moving->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } }
	}, 16, true));
	Moving->SetSelected(true);

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Window.SetMoveXYSnapIndex(5);
	Window.SetMoveZSnapIndex(5);

	const lcMatrix44 StartTransform(lcMatrix33Identity(), lcVector3(300, 400, 0));
	Moving->Initialize(StartTransform, 1);
	const lcVector4 TrackPlane(0, 0, 1, 0);
	lcPlacementSolver Placement(nullptr);
	Placement.BeginDrag(Moving, StartTransform, lcVector3(0, 0, 0), TrackPlane, lcPlacementOptions{});

	const lcPlacementRay MouseDownRay{ lcVector3(100, 200, 100), lcVector3(100, 200, -100) };
	const lcPlacementRay CurrentRay{ lcVector3(135, 215, 100), lcVector3(135, 215, -100) };
	const lcMatrix44 ActiveSubmodelTransform(lcMatrix33RotationZ(LC_PI / 4.0f), lcVector3(900, -250, 0));
	const lcTrainTrackSnapContext Context{ lcMatrix44Identity(), lcVector2(100, 100), lcVector3(0, 0, -1) };
	const std::optional<lcPlacementResult> Result = Placement.GetTrainTrackDragPlacement(*Model, CurrentRay, MouseDownRay,
		ActiveSubmodelTransform, Context, 12.0f);
	QVERIFY(Result.has_value());
	QCOMPARE(Result->ResultMode, lcPlacementResultMode::Grid);

	// The ray delta (35, 15, 0), converted by the inverse 45-degree rotation and rounded to 20-unit steps, is (40, -20, 0).
	const lcVector3 ExpectedTranslation(340, 380, 0);
	QVERIFY(lcLength(Result->PrimaryPiece.Transform.GetTranslation() - ExpectedTranslation) < 0.001f);
}

void lcModelInstanceTests::FreeMovePlacementModes()
{
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;

	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 placement-mode.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	lcPiece* Moving = Model->GetPieces()[0].get();

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Window.SetMoveXYSnapIndex(5);
	Window.SetMoveZSnapIndex(5);
	Model->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	const lcMatrix33 StartRotation = lcMatrix33RotationZ(LC_PI / 8.0f);
	const lcMatrix44 StartTransform(StartRotation, lcVector3(13, -7, 3));
	Moving->Initialize(StartTransform, 1);
	QVERIFY(Model->BeginMouseTool(lcTool::Move, Window.GetActiveView()));

	const lcMatrix44 RequestedTransform(lcMatrix33RotationZ(LC_PI / 2.0f), lcVector3(49, 30, 25));
	const lcPlacementResult GridPlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), RequestedTransform, Moving->GetColorIndex() }, lcPlacementResultMode::Grid);
	Model->UpdateFreeMoveTool(Moving, StartTransform, GridPlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - lcVector3(53, 33, 23)) < 0.001f);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), StartRotation));

	const lcPlacementResult RotatedPlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), RequestedTransform, Moving->GetColorIndex() }, lcPlacementResultMode::PlacementTransform);
	Model->UpdateFreeMoveTool(Moving, StartTransform, RotatedPlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - RequestedTransform.GetTranslation()) < 0.001f);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), lcMatrix33(RequestedTransform)));

	const lcPlacementResult RestorePlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), StartTransform, Moving->GetColorIndex() }, lcPlacementResultMode::PlacementTransform);
	Model->UpdateFreeMoveTool(Moving, StartTransform, RestorePlacement, false);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), StartRotation));

	const lcMatrix44 FractionalTransform(StartRotation, lcVector3(17.25f, -2.4f, 3.5f));
	const lcPlacementResult FractionalSurfacePlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), FractionalTransform, Moving->GetColorIndex() }, lcPlacementResultMode::PlacementTransform);
	Model->UpdateFreeMoveTool(Moving, StartTransform, FractionalSurfacePlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - FractionalTransform.GetTranslation()) < 0.001f);
	QVERIFY(lcMatrix33Similar(lcMatrix33(Moving->mModelWorld), StartRotation));
	Model->EndMouseTool(lcTool::Move, Window.GetActiveView(), true);
}

void lcModelInstanceTests::TrainTrackDragMovement()
{
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 drag-moving.dat\n"
		"1 16 -320 0 0 1 0 0 0 1 0 0 0 1 drag-neighbour.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* Moving = Model->GetPieces()[0].get();
	lcPiece* Neighbour = Model->GetPieces()[1].get();
	for (lcPiece* Piece : { Moving, Neighbour })
		Piece->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
			{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } },
			{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } }
		}, 16, true));

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Model->SetSelectionAndFocusAction({ Neighbour }, Moving, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	const lcMatrix44 Start = Moving->mModelWorld;
	const lcVector3 Offset = Neighbour->mModelWorld.GetTranslation() - Start.GetTranslation();
	QVERIFY(Model->BeginMouseTool(lcTool::Move, Window.GetActiveView()));

	// Same-orientation snapping must retain fractional coordinates instead of rounding to the move grid.
	const lcMatrix44 Snapped = lcMatrix44Translation(lcVector3(313.25f, 27.5f, 0));
	const lcPlacementResult SnappedPlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), Snapped, Moving->GetColorIndex() }, lcPlacementResultMode::TrainTrackConnection);
	Model->UpdateFreeMoveTool(Moving, Start, SnappedPlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - Snapped.GetTranslation()) < 0.001f);
	QVERIFY(lcLength(Neighbour->mModelWorld.GetTranslation() - Snapped.GetTranslation() - Offset) < 0.001f);
	const lcMatrix44 Released = lcMatrix44Translation(lcVector3(400, 40, 0));
	const lcPlacementResult GridPlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), Released, Moving->GetColorIndex() }, lcPlacementResultMode::Grid);
	Model->UpdateFreeMoveTool(Moving, Start, GridPlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - Released.GetTranslation()) < 0.001f);
	QVERIFY(lcLength(Neighbour->mModelWorld.GetTranslation() - Released.GetTranslation() - Offset) < 0.001f);

	// Rotating onto a connection moves the selected group as one rigid assembly.
	const lcMatrix44 Rotated(lcMatrix33RotationZ(LC_PI / 2.0f), lcVector3(300, 100, 0));
	const lcPlacementResult RotatedPlacement = lcPlacementResult::FromPrimaryPiece(
		lcPlacementPieceInfo{ Moving->mPieceData.Get(), Rotated, Moving->GetColorIndex() }, lcPlacementResultMode::TrainTrackConnection);
	Model->UpdateFreeMoveTool(Moving, Start, RotatedPlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - Rotated.GetTranslation()) < 0.001f);
	QVERIFY(lcLength(Neighbour->mModelWorld.GetTranslation() - lcMul31(Offset, Rotated)) < 0.001f);
	Model->UpdateFreeMoveTool(Moving, Start, GridPlacement, false);
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - Released.GetTranslation()) < 0.001f);
	QVERIFY(lcLength(Neighbour->mModelWorld.GetTranslation() - Released.GetTranslation() - Offset) < 0.001f);
	Model->EndMouseTool(lcTool::Move, Window.GetActiveView(), true);
}

void lcModelInstanceTests::TrainTrackDragView_data()
{
	QTest::addColumn<float>("GrabX");
	QTest::addColumn<bool>("NeedsSleeper");
	QTest::addColumn<bool>("ConnectionFocused");
	QTest::newRow("grab-right-end") << 140.0f << false << false;
	QTest::newRow("grab-left-end") << -140.0f << false << false;
	QTest::newRow("grab-right-end-with-sleeper") << 140.0f << true << false;
	QTest::newRow("grab-left-end-with-sleeper") << -140.0f << true << false;
	QTest::newRow("focused-connection") << -140.0f << false << true;
	QTest::newRow("focused-connection-with-sleeper") << -140.0f << true << true;
}

void lcModelInstanceTests::TrainTrackDragView()
{
	QFETCH(float, GrabX);
	QFETCH(bool, NeedsSleeper);
	QFETCH(bool, ConnectionFocused);
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcMouseShortcuts PreviousShortcuts = gMouseShortcuts;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		ScopedProject()
		{
			gMouseShortcuts.Reset();
		}
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
			gMouseShortcuts = PreviousShortcuts;
		}
	} Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 3.25 -48 0 1 0 0 0 1 0 0 0 1 drag-view.dat\n"
		"1 16 -1000 -48 0 1 0 0 0 1 0 0 0 1 drag-view.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* Target = Model->GetPieces()[0].get();
	lcPiece* Moving = Model->GetPieces()[1].get();
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	Mesh->mBoundingBox = { lcVector3(-160, -40, 0), lcVector3(160, 40, 4) };
	lcVertex* Vertices = static_cast<lcVertex*>(Mesh->mVertexData);
	for (int VertexIndex = 0; VertexIndex < Mesh->mNumVertices; VertexIndex++)
	{
		Vertices[VertexIndex].Position.x *= 16;
		Vertices[VertexIndex].Position.y *= 4;
		Vertices[VertexIndex].Position.z = lcMax(0.0f, Vertices[VertexIndex].Position.z);
	}
	Target->mPieceData->SetMesh(Mesh);
	Target->mPieceData->SetBoundingBox(Mesh->mBoundingBox.Min, Mesh->mBoundingBox.Max);
	Target->mPieceData->SetAssetState(lcAssetState::Loaded);
	const lcTrainTrackConnectionSleeper SleeperType = NeedsSleeper ? lcTrainTrackConnectionSleeper::NeedsSleeper : lcTrainTrackConnectionSleeper::None;
	Target->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, SleeperType } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, SleeperType } }
	}, 16, true));
	lcPieceDataRef SleeperData;
	lcModelInstanceTestSleepers Sleepers;
	if (NeedsSleeper)
	{
		SleeperData = lcGetPiecesLibrary()->AcquirePieceData("view-sleeper.dat", &Scope.Current, lcAcquirePieceDataFlag::CreateMissing);
		QVERIFY(SleeperData);
		lcMesh* SleeperMesh = new lcMesh;
		SleeperMesh->CreateBox();
		SleeperData->SetMesh(SleeperMesh);
		SleeperData->SetAssetState(lcAssetState::Loaded);
		SleeperData->SetTrainTrackInfo(new lcTrainTrackInfo({
			{ lcMatrix44(lcMatrix33RotationZ(LC_PI / 2), lcVector3(0, 0, 16)), { 1, lcTrainTrackConnectionSleeper::HasSleeper } },
			{ lcMatrix44(lcMatrix33RotationZ(-LC_PI / 2), lcVector3(0, 0, 16)), { 1, lcTrainTrackConnectionSleeper::HasSleeper } }
		}, 0, true));
		lcModelInstanceTestTrackInfo::mSleepers[1] = SleeperData.Get();
	}
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(-400, 0, 2000), lcVector3(-400, 0, 0), lcVector3(0, 1, 0));
	View->SetCamera(&Camera, true);
	if (ConnectionFocused)
		Model->SetSelectionAndFocusAction({}, Moving, LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST, lcSelectionMode::Single);
	else
		Model->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	Window.SetMoveXYSnapIndex(9);
	const lcVector3 Start = View->ProjectPoint(lcVector3(-1000 + GrabX, 30, 52));
	View->SetMousePosition(qRound(Start.x), qRound(Start.y));
	View->OnMouseMove();
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	QVERIFY(Moving->IsFocused(LC_PIECE_SECTION_POSITION));
	QVERIFY(View->ShouldDrawInsertPreview());
	View->OnMouseMove();
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - lcVector3(-1000, 0, 48)) < 0.001f);

	// The grab offset stays fixed; endpoint snapping precedes the coarse 160-unit move grid.
	const lcVector3 End = View->ProjectPoint(lcVector3(316 + GrabX, 30, 52));
	View->SetMousePosition(qRound(End.x), qRound(End.y));
	QVERIFY(!View->FindObjectUnderPointer(true, true).Object);
	View->OnMouseMove();
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), NeedsSleeper ? size_t(1) : size_t(0));
	View->OnLeftButtonUp();
	QVERIFY(!View->IsTracking());
	QVERIFY(!View->ShouldDrawInsertPreview());
	QVERIFY(lcLength(Moving->mModelWorld.GetTranslation() - lcVector3(323.25f, 0, 48)) < 0.001f);
	QCOMPARE(Model->GetPieces().size(), NeedsSleeper ? size_t(3) : size_t(2));
	if (NeedsSleeper)
	{
		lcPiece* Sleeper = Model->GetPieces()[2].get();
		QCOMPARE(Sleeper->mPieceData, SleeperData);
		QVERIFY(lcTrainTrackInfo::GetPieceConnectionIndex(Moving, 1, Sleeper) != -1);
		QVERIFY(lcTrainTrackInfo::GetPieceConnectionIndex(Target, 0, Sleeper) != -1);
	}
	else
		QCOMPARE(lcTrainTrackInfo::GetPieceConnectionIndex(Moving, 1, Target), 0);
	Model->UndoAction();
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	QVERIFY(lcLength(Model->GetPieces()[1]->mModelWorld.GetTranslation() - lcVector3(-1000, 0, 48)) < 0.001f);
	Model->RedoAction();
	QCOMPARE(Model->GetPieces().size(), NeedsSleeper ? size_t(3) : size_t(2));
	QVERIFY(lcLength(Model->GetPieces()[1]->mModelWorld.GetTranslation() - lcVector3(323.25f, 0, 48)) < 0.001f);
}

void lcModelInstanceTests::TrainTrackSideViewDrag_data()
{
	QTest::addColumn<bool>("Orthographic");
	QTest::addColumn<float>("CameraDistance");
	QTest::newRow("perspective") << false << 2000.0f;
	QTest::newRow("perspective-close") << false << 400.0f;
	QTest::newRow("orthographic") << true << 2000.0f;
	QTest::newRow("orthographic-close") << true << 400.0f;
}

void lcModelInstanceTests::TrainTrackSideViewDrag()
{
	QFETCH(bool, Orthographic);
	QFETCH(float, CameraDistance);
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcMouseShortcuts PreviousShortcuts = gMouseShortcuts;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		ScopedProject()
		{
			gMouseShortcuts.Reset();
		}
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
			gMouseShortcuts = PreviousShortcuts;
		}
	} Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 side-track.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	lcPiece* Moving = Model->GetPieces()[0].get();
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	Mesh->mBoundingBox = { lcVector3(-160, -40, 0), lcVector3(160, 40, 40) };
	lcVertex* Vertices = static_cast<lcVertex*>(Mesh->mVertexData);
	for (int Index = 0; Index < Mesh->mNumVertices; Index++)
	{
		Vertices[Index].Position.x *= 16;
		Vertices[Index].Position.y *= 4;
		Vertices[Index].Position.z = Vertices[Index].Position.z < 0 ? 0 : 40;
	}
	Moving->mPieceData->SetMesh(Mesh);
	Moving->mPieceData->SetBoundingBox(Mesh->mBoundingBox.Min, Mesh->mBoundingBox.Max);
	Moving->mPieceData->SetAssetState(lcAssetState::Loaded);
	Moving->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { 1, lcTrainTrackConnectionSleeper::None } }
	}, 16, true));
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(0, -CameraDistance, 30), lcVector3(0, 0, 30), lcVector3(0, 0, 1));
	Camera.SetProjection(Orthographic ? lcCameraProjection::Orthographic : lcCameraProjection::Perspective);
	View->SetCamera(&Camera, true);
	Model->SetSelectionAndFocusAction({ Moving }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	Window.SetTool(lcTool::Select);
	Window.SetMoveXYSnapIndex(0);
	Window.SetMoveZSnapIndex(0);
	const lcVector3 Start = View->ProjectPoint(lcVector3(140, -40, 30));
	View->SetMousePosition(qRound(Start.x), qRound(Start.y));
	View->OnMouseMove();
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Moving));
	const lcObjectRayTest GrabRay = View->RayTest(true, false);
	const lcVector3 GrabPosition = GrabRay.Start + lcNormalize(GrabRay.End - GrabRay.Start) * GrabRay.Distance;
	QVERIFY(!View->ShouldDrawInsertPreview());
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	QVERIFY(View->ShouldDrawInsertPreview());

	// The initial ray is parallel to the track plane. Move above and then below it.
	for (const lcVector3& Point : { lcVector3(150, -40, 40), lcVector3(180, -40, 50), lcVector3(240, -40, 130), lcVector3(340, -40, -70) })
	{
		const lcVector3 Screen = View->ProjectPoint(Point);
		View->SetMousePosition(qRound(Screen.x), qRound(Screen.y));
		View->OnMouseMove();
		const lcVector3 Position = Moving->mModelWorld.GetTranslation();
		QVERIFY(Position.x > Point.x - 160);
		QVERIFY(fabsf(Position.y) < 0.001f);
		if (Point.z > 100)
			QVERIFY(Position.z > 80);
		else if (Point.z < 0)
			QVERIFY(Position.z < -80);

		const lcVector3 GrabbedScreen = View->ProjectPoint(lcMul31(GrabPosition, Moving->mModelWorld));
		const float GrabError = lcLength(lcVector3(GrabbedScreen.x - qRound(Screen.x), GrabbedScreen.y - qRound(Screen.y), 0));
		QVERIFY2(GrabError < 1.0f, qPrintable(QString("Grab point drifts %1 framebuffer pixels from the cursor").arg(GrabError)));
	}
	View->OnLeftButtonUp();
	QVERIFY(!View->IsTracking());
	QVERIFY(!View->ShouldDrawInsertPreview());

	// Deleting the hovered piece leaves the cached hover pointer stale until the next mouse move.
	View->OnMouseMove();
	QCOMPARE(View->FindObjectUnderPointer(true, false).Object, static_cast<lcObject*>(Moving));
	const lcPieceDataRef TrackData = Moving->mPieceData;
	Model->DeleteSelectedObjects();
	QVERIFY(Model->GetPieces().empty());
	QVERIFY(!View->ShouldDrawInsertPreview());

	// Exercise heap reuse while the view still caches the deleted piece's address.
	std::vector<std::unique_ptr<lcPiece>> Allocations;
	for (int Index = 0; Index < 64; Index++)
		Allocations.push_back(std::make_unique<lcPiece>());

	Model->UndoAction();
	QCOMPARE(Model->GetPieces().size(), size_t(1));
	QVERIFY(!View->ShouldDrawInsertPreview());
	lcPiece* Restored = Model->GetPieces()[0].get();
	QCOMPARE(Restored->mPieceData, TrackData);
	QVERIFY(Restored->IsFocused(LC_PIECE_SECTION_POSITION));

	// Recreate the initial unfocused selection so a track handle cannot intercept the drag.
	Model->SetSelectionAndFocusAction({ Restored }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	QVERIFY(Restored->IsSelected() && !Restored->IsFocused());
	const lcMatrix44 Before = Restored->mModelWorld;

	// Start another drag without any intervening mouse movement.
	View->OnLeftButtonDown();
	QVERIFY(View->IsTracking());
	QCOMPARE(Model->GetFocusObject(), static_cast<lcObject*>(Restored));
	View->OnMouseMove();
	QVERIFY(lcLength(Restored->mModelWorld.GetTranslation() - Before.GetTranslation()) < 0.001f);
	const lcVector3 BeforeScreen = View->ProjectPoint(lcMul31(GrabPosition, Before));
	View->SetMousePosition(qRound(BeforeScreen.x) + 10, qRound(BeforeScreen.y) + 5);
	View->OnMouseMove();
	QVERIFY(lcLength(Restored->mModelWorld.GetTranslation() - Before.GetTranslation()) > 0.01f);
	View->OnLeftButtonUp();
	QVERIFY(!View->IsTracking());
	Model->UndoAction();
	QVERIFY(lcLength(Model->GetPieces()[0]->mModelWorld.GetTranslation() - Before.GetTranslation()) < 0.001f);
}

void lcModelInstanceTests::TrainTrackDragSleepers_data()
{
	QTest::addColumn<QString>("Group");
	QTest::addColumn<QString>("Outcome");
	for (const QString& Group : { QString("4.5V"), QString("12V") })
		for (const QString& Outcome : { QString("accept"), QString("cancel"), QString("release-snap"), QString("insert") })
			QTest::newRow(qPrintable(Group + "-" + Outcome)) << Group << Outcome;
}

void lcModelInstanceTests::TrainTrackDragSleepers()
{
	QFETCH(QString, Group);
	QFETCH(QString, Outcome);
	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
		}
	} Scope;
	lcModel* Model = Scope.Current.GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 sleeper-track.dat\n"
		"1 3 -1000 0 0 1 0 0 0 1 0 0 0 1 sleeper-track.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, &Scope.Current));
	QCOMPARE(Model->GetPieces().size(), size_t(2));
	lcPiece* Target = Model->GetPieces()[0].get();
	lcPiece* Moving = Model->GetPieces()[1].get();
	const size_t ConnectionGroup = qHash(Group);
	Target->mPieceData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44Translation(lcVector3(160, 0, 0)), { ConnectionGroup, lcTrainTrackConnectionSleeper::NeedsSleeper } },
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI), lcVector3(-160, 0, 0)), { ConnectionGroup, lcTrainTrackConnectionSleeper::NeedsSleeper } }
	}, 7, true));
	lcPieceDataRef SleeperData = lcGetPiecesLibrary()->AcquirePieceData("drag-sleeper.dat", &Scope.Current, lcAcquirePieceDataFlag::CreateMissing);
	QVERIFY(SleeperData);
	lcMesh* Mesh = new lcMesh;
	Mesh->CreateBox();
	SleeperData->SetMesh(Mesh);
	SleeperData->SetAssetState(lcAssetState::Loaded);
	SleeperData->SetTrainTrackInfo(new lcTrainTrackInfo({
		{ lcMatrix44(lcMatrix33RotationZ(LC_PI / 2), lcVector3(0, 0, 16)), { ConnectionGroup, lcTrainTrackConnectionSleeper::HasSleeper } },
		{ lcMatrix44(lcMatrix33RotationZ(-LC_PI / 2), lcVector3(0, 0, 16)), { ConnectionGroup, lcTrainTrackConnectionSleeper::HasSleeper } }
	}, 0, true));

	lcModelInstanceTestSleepers Sleepers;
	lcModelInstanceTestTrackInfo::mSleepers[ConnectionGroup] = SleeperData.Get();

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	if (Outcome == "insert")
	{
		Model->SetSelectionAndFocusAction({}, Target, LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST, lcSelectionMode::Single);
		Model->UpdateTrainTrackConnections(Target, false);
		QVERIFY(Model->AddPieceAction(Target->mPieceData.Get(), LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST));
		QCOMPARE(Model->GetPieces().size(), size_t(4));
		QCOMPARE(Model->GetPieces()[2]->mPieceData, SleeperData);
		QVERIFY(lcTrainTrackInfo::GetPieceConnectionIndex(Model->GetPieces()[3].get(), 0, Model->GetPieces()[2].get()) != -1);
		Model->UndoAction();
		QCOMPARE(Model->GetPieces().size(), size_t(2));
		Model->RedoAction();
		QCOMPARE(Model->GetPieces().size(), size_t(4));
		return;
	}

	Model->SetSelectionAndFocusAction({}, Moving, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	const lcMatrix44 Start = Moving->mModelWorld;
	QVERIFY(Model->BeginMouseTool(lcTool::Move, Window.GetActiveView()));
	const lcTrainTrackSnapContext SnapContext
	{
		lcMul(lcMatrix44Translation(lcVector3(0, 0, -2000)), lcMatrix44Ortho(-1000, 1000, -1000, 1000, 1, 4000)),
		lcVector2(2000, 2000), lcVector3(0, 0, -1)
	};
	lcPlacementSolver Placement(nullptr);
	std::optional<lcPlacementResult> Snap = Placement.GetTrainTrackSnapPlacement(*Model, Moving, lcMatrix44Translation(lcVector3(310, 0, 0)), SnapContext, 20);
	QVERIFY(Snap);
	QCOMPARE(Snap->AdditionalPieces.size() + 1, size_t(2));
	QCOMPARE(Snap->AdditionalPieces[0].PieceData, SleeperData.Get());
	QCOMPARE(Snap->AdditionalPieces[0].ColorIndex, lcGetColorIndex(0));
	QCOMPARE(Snap->PrimaryPiece.ColorIndex, Moving->GetColorIndex());
	Model->SetPreviewInsertPieceInfo(Snap->GetPreviewPieces(false));
	Model->UpdateFreeMoveTool(Moving, Start, *Snap, false);
	QCOMPARE(Model->GetPreviewInsertPieceInfo().size(), size_t(1));
	QCOMPARE(Model->GetPieces().size(), size_t(2));

	if (Outcome == "release-snap")
	{
		QVERIFY(!Placement.GetTrainTrackSnapPlacement(*Model, Moving, lcMatrix44Translation(lcVector3(500, 0, 0)), SnapContext, 20));
		Model->SetPreviewInsertPieceInfo({});
		const lcMatrix44 Released = lcMatrix44Translation(lcVector3(500, 0, 0));
		const lcPlacementResult GridPlacement = lcPlacementResult::FromPrimaryPiece(
			lcPlacementPieceInfo{ Moving->mPieceData.Get(), Released, Moving->GetColorIndex() }, lcPlacementResultMode::Grid);
		Model->UpdateFreeMoveTool(Moving, Start, GridPlacement, false);
	}
	Model->EndMouseTool(lcTool::Move, Window.GetActiveView(), Outcome != "cancel");
	QVERIFY(Model->GetPreviewInsertPieceInfo().empty());
	if (Outcome == "accept")
	{
		QCOMPARE(Model->GetPieces().size(), size_t(3));
		lcPiece* Sleeper = Model->GetPieces()[2].get();
		QCOMPARE(Sleeper->mPieceData, SleeperData);
		QVERIFY(lcTrainTrackInfo::GetPieceConnectionIndex(Target, 0, Sleeper) != -1);
		QVERIFY(lcTrainTrackInfo::GetPieceConnectionIndex(Moving, 1, Sleeper) != -1);
		Model->UndoAction();
		QCOMPARE(Model->GetPieces().size(), size_t(2));
		QVERIFY(lcLength(Model->GetPieces()[1]->mModelWorld.GetTranslation() - Start.GetTranslation()) < 0.001f);
		Model->RedoAction();
		QCOMPARE(Model->GetPieces().size(), size_t(3));
	}
	else
	{
		QCOMPARE(Model->GetPieces().size(), size_t(2));
		if (Outcome == "cancel")
			QVERIFY(lcLength(Model->GetPieces()[1]->mModelWorld.GetTranslation() - Start.GetTranslation()) < 0.001f);
	}
}

void lcModelInstanceTests::AxisAlignedRotations_data()
{
	QTest::addColumn<int>("Axis");
	QTest::addColumn<int>("Increment");
	QTest::addColumn<bool>("AxisAngle");
	QTest::addColumn<bool>("Relative");

	for (int Axis = 0; Axis < 3; Axis++)
		for (int Increment : { -90, -30, -15, 15, 30, 90 })
			for (bool AxisAngle : { false, true })
				for (bool Relative : { false, true })
					QTest::newRow(qPrintable(QString("%1-%2-%3-%4").arg(Axis).arg(Increment).arg(AxisAngle).arg(Relative))) << Axis << Increment << AxisAngle << Relative;
}

void lcModelInstanceTests::AxisAlignedRotations()
{
	QFETCH(int, Axis);
	QFETCH(int, Increment);
	QFETCH(bool, AxisAngle);
	QFETCH(bool, Relative);

	lcVector3 Unit(0, 0, 0);
	Unit[Axis] = 1.0f;
	lcMatrix33 Rotation;

	if (AxisAngle)
		Rotation = lcMatrix33FromAxisAngle(Unit, Increment * LC_DTOR);
	else if (Axis == 0)
		Rotation = lcMatrix33RotationX(Increment * LC_DTOR);
	else if (Axis == 1)
		Rotation = lcMatrix33RotationY(Increment * LC_DTOR);
	else
		Rotation = lcMatrix33RotationZ(Increment * LC_DTOR);

	const lcVector3 Center(100, 200, 300);
	const lcVector3 Offset(20, 40, 60);
	lcPiece CenterPiece;
	lcPiece OrbitPiece;
	CenterPiece.Initialize(lcMatrix44(lcMatrix33Identity(), Center), 1);
	OrbitPiece.Initialize(lcMatrix44(lcMatrix33Identity(), Center + Offset), 1);
	CenterPiece.SetFocused(LC_PIECE_SECTION_POSITION, true);
	OrbitPiece.SetFocused(LC_PIECE_SECTION_POSITION, true);

	lcMatrix33 Expected = lcMatrix33Identity();
	const int First = (Axis + 1) % 3;
	const int Second = (Axis + 2) % 3;
	Expected[First][First] = 0;
	Expected[Second][Second] = 0;
	Expected[First][Second] = Increment > 0 ? 1.0f : -1.0f;
	Expected[Second][First] = -Expected[First][Second];
	const int StepsPerQuarter = 90 / std::abs(Increment);

	for (int Step = 1; Step <= StepsPerQuarter * 4; Step++)
	{
		for (lcPiece* Piece : { &CenterPiece, &OrbitPiece })
		{
			const lcMatrix33 Orientation(Piece->mModelWorld);
			const lcMatrix33 Frame = Relative ? lcMatrix33AffineInverse(Orientation) : lcMatrix33Identity();
			const lcMatrix33 Delta = Relative ? lcMul(Rotation, Orientation) : Rotation;
			Piece->Rotate(1, false, Delta, Center, Frame);
			Piece->UpdatePosition(1);
		}

		if (Step % StepsPerQuarter != 0)
			continue;

		const int Quarter = Step / StepsPerQuarter;
		lcMatrix33 QuarterRotation = lcMatrix33Identity();

		for (int Turn = 0; Turn < Quarter; Turn++)
			QuarterRotation = lcMul(QuarterRotation, Expected);

		for (lcPiece* Piece : { &CenterPiece, &OrbitPiece })
		{
			for (int Row = 0; Row < 3; Row++)
				for (int Column = 0; Column < 3; Column++)
					QCOMPARE(Piece->mModelWorld[Row][Column], QuarterRotation[Row][Column]);
		}

		const lcVector3 ExpectedPosition = Center + lcMul(Offset, QuarterRotation);

		// Repeated rotations accumulate float rounding in the position, especially
		// on platforms without fused multiply-add. Orientations above remain exact.
		for (int Component = 0; Component < 3; Component++)
		{
			QCOMPARE(CenterPiece.mModelWorld.GetTranslation()[Component], Center[Component]);
			const float Actual = OrbitPiece.mModelWorld.GetTranslation()[Component];
			QVERIFY2(fabsf(Actual - ExpectedPosition[Component]) < 0.001f,
				qPrintable(QString("Step %1, component %2: position %3, expected %4")
					.arg(Step).arg(Component).arg(Actual, 0, 'g', 9).arg(ExpectedPosition[Component], 0, 'g', 9)));
		}

		// Relative grid movement must introduce no fractional coordinates.
		const lcVector3 Distance = lcMul(lcVector3(20, 0, 0), CenterPiece.GetRelativeRotation());
		CenterPiece.MoveSelected(1, false, Distance);
		CenterPiece.UpdatePosition(1);

		for (int Component = 0; Component < 3; Component++)
			QCOMPARE(CenterPiece.mModelWorld.GetTranslation()[Component], Center[Component] + 20 * QuarterRotation[0][Component]);

		CenterPiece.MoveSelected(1, false, -Distance);
		CenterPiece.UpdatePosition(1);
	}

	CenterPiece.ResetPivotPoint();
	for (int Step = 0; Step < StepsPerQuarter; Step++)
		CenterPiece.RotatePivotPoint(Rotation);

	for (int Row = 0; Row < 3; Row++)
		for (int Column = 0; Column < 3; Column++)
			QCOMPARE(CenterPiece.mPivotMatrix[Row][Column], Expected[Row][Column]);
}

void lcModelInstanceTests::AxisAlignedRotationTolerance()
{
	// Check all 48 signed permutations, including mirrored parts.
	for (int First = 0; First < 3; First++)
		for (int Second = 0; Second < 3; Second++)
		{
			if (First == Second)
				continue;

			for (int Signs = 0; Signs < 8; Signs++)
			{
				lcMatrix33 Expected = lcMatrix33Scale(lcVector3(0, 0, 0));
				Expected[0][First] = (Signs & 1) ? -1.0f : 1.0f;
				Expected[1][Second] = (Signs & 2) ? -1.0f : 1.0f;
				Expected[2][3 - First - Second] = (Signs & 4) ? -1.0f : 1.0f;
				lcMatrix33 Perturbed = Expected;

				for (int Row = 0; Row < 3; Row++)
					for (int Column = 0; Column < 3; Column++)
						Perturbed[Row][Column] += 0.0000005f;

				Perturbed.SnapToAxisAligned();

				for (int Row = 0; Row < 3; Row++)
					for (int Column = 0; Column < 3; Column++)
						QCOMPARE(Perturbed[Row][Column], Expected[Row][Column]);
			}
		}

	for (float Degrees : { 0.001f, 15.0f, 30.0f, 45.0f, 89.999f, 90.001f })
	{
		const lcMatrix33 Original = lcMatrix33RotationZ(Degrees * LC_DTOR);
		lcMatrix33 Rotation = Original;
		Rotation.SnapToAxisAligned();

		for (int Row = 0; Row < 3; Row++)
			for (int Column = 0; Column < 3; Column++)
				QCOMPARE(Rotation[Row][Column], Original[Row][Column]);
	}

	// Reject matrices with duplicate axes even if every entry is an integer.
	lcMatrix33 Invalid(lcVector3(1, 0, 0), lcVector3(1, 0, 0), lcVector3(0, 0, 1));
	const lcMatrix33 Original = Invalid;
	Invalid.SnapToAxisAligned();

	for (int Row = 0; Row < 3; Row++)
		for (int Column = 0; Column < 3; Column++)
			QCOMPARE(Invalid[Row][Column], Original[Row][Column]);
}

void lcModelInstanceTests::KeyboardRotationAxes_data()
{
	QTest::addColumn<int>("Axis");
	QTest::addColumn<int>("Sign");
	QTest::addColumn<bool>("Fixed");
	QTest::addColumn<bool>("Relative");
	QTest::addColumn<bool>("Separate");

	for (int Axis = 0; Axis < 3; Axis++)
		for (int Sign : { -1, 1 })
			for (bool Fixed : { false, true })
				for (bool Relative : { false, true })
					for (bool Separate : { false, true })
						QTest::newRow(qPrintable(QString("%1-%2-%3-%4-%5").arg(Axis).arg(Sign).arg(Fixed).arg(Relative).arg(Separate))) << Axis << Sign << Fixed << Relative << Separate;
}

void lcModelInstanceTests::KeyboardRotationAxes()
{
	QFETCH(int, Axis);
	QFETCH(int, Sign);
	QFETCH(bool, Fixed);
	QFETCH(bool, Relative);
	QFETCH(bool, Separate);

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("rotate.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Keyboard rotation\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 alpha.dat\n");
	File.close();

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		bool PreviousFixed = lcGetPreferences().mFixedAxes;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
			lcGetPreferences().mFixedAxes = PreviousFixed;
		}
	} Scope;
	QVERIFY(Scope.Current.Load(File.fileName()));
	lcModel* Model = Scope.Current.GetMainModel();
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	Window.SetRelativeTransform(Relative);
	Window.SetSeparateTransform(Separate);
	Window.SetAngleSnapEnabled(true);
	lcGetPreferences().mFixedAxes = Fixed;
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(400, -500, 300), lcVector3(0, 0, 0), lcVector3(0, 0, 1));
	View->SetCamera(&Camera, true);
	lcPiece* Piece = Model->GetPieces()[0].get();
	const lcMatrix33 Initial = lcMul(lcMatrix33RotationX(LC_PI / 2), lcMatrix33RotationZ(LC_PI / 6));
	Piece->Initialize(lcMatrix44(Initial, lcVector3(0, 0, 0)), 1);
	Model->SetSelectionAndFocusAction({ Piece }, Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	lcVector3 Input(0, 0, 0);
	Input[Axis] = Sign * Window.GetAngleSnap();
	// Capture the camera mapping before rotating; it must remain stable for
	// every command, even when the piece's local axes turn past the camera.
	const lcVector3 Angles = View->GetMoveDirection(Input, false);
	const lcMatrix33 Delta = lcMul(lcMul(lcMatrix33RotationX(Angles.x * LC_DTOR), lcMatrix33RotationY(Angles.y * LC_DTOR)), lcMatrix33RotationZ(Angles.z * LC_DTOR));
	const lcCommandId Commands[3][2] =
	{
		{ LC_PIECE_ROTATE_MINUSX, LC_PIECE_ROTATE_PLUSX },
		{ LC_PIECE_ROTATE_MINUSY, LC_PIECE_ROTATE_PLUSY },
		{ LC_PIECE_ROTATE_MINUSZ, LC_PIECE_ROTATE_PLUSZ }
	};
	lcMatrix33 Expected = Initial;

	for (int Turn = 0; Turn < 24; Turn++)
	{
		Window.HandleCommand(Commands[Axis][Sign > 0 ? 1 : 0]);
		Expected = Fixed && (Relative || Separate) ? lcMul(Delta, Expected) : lcMul(Expected, Delta);

		for (int Row = 0; Row < 3; Row++)
			for (int Column = 0; Column < 3; Column++)
				QVERIFY(fabsf(Piece->mModelWorld[Row][Column] - Expected[Row][Column]) < 0.001f);
	}
}

void lcModelInstanceTests::RotateToolMouseShortcuts_data()
{
	QTest::addColumn<int>("Button");
	QTest::addColumn<bool>("Selected");

	for (bool Selected : { false, true })
	{
		const QByteArray Suffix = Selected ? "-selected" : "-unselected";
		QTest::newRow(("orbit" + Suffix).constData()) << int(Qt::LeftButton) << Selected;
		QTest::newRow(("pan" + Suffix).constData()) << int(Qt::MiddleButton) << Selected;
		QTest::newRow(("zoom" + Suffix).constData()) << int(Qt::RightButton) << Selected;
	}
}

void lcModelInstanceTests::RotateToolMouseShortcuts()
{
	QFETCH(int, Button);
	QFETCH(bool, Selected);

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("rotate.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Rotate shortcuts\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 alpha.dat\n");
	File.close();

	struct ScopedProject
	{
		lcMainWindow* PreviousWindow = gMainWindow;
		lcMouseShortcuts PreviousShortcuts = gMouseShortcuts;
		lcScopedTestProject RestoreProject{ gApplication->CreateProject() };
		Project& Current = *lcGetActiveProject();
		ScopedProject()
		{
			gMouseShortcuts.Reset();
		}
		~ScopedProject()
		{
			gMainWindow = PreviousWindow;
			gMouseShortcuts = PreviousShortcuts;
		}
	} Scope;
	QVERIFY(Scope.Current.Load(File.fileName()));
	lcModel* Model = Scope.Current.GetMainModel();
	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcView* View = Window.GetActiveView();
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(0, -500, 300), lcVector3(0, 0, 0), lcVector3(0, 0, 1));
	View->SetCamera(&Camera, true);
	lcPiece* Piece = Model->GetPieces()[0].get();
	if (Selected)
		Model->SetSelectionAndFocusAction({ Piece }, Piece, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	const lcMatrix44 PieceBefore = Piece->mModelWorld;
	const lcCameraHistoryState CameraBefore = View->GetCamera()->GetHistoryState();
	Window.SetTool(lcTool::Rotate);
	View->SetMouseModifiers(Qt::AltModifier);
	// Empty viewport space outside the centered rotation gizmo and view sphere.
	View->SetMousePosition(100, 100);
	View->OnMouseMove();

	if (Button == Qt::LeftButton)
		View->OnLeftButtonDown();
	else if (Button == Qt::MiddleButton)
		View->OnMiddleButtonDown();
	else
		View->OnRightButtonDown();

	const bool Tracking = View->IsTracking();
	View->SetMousePosition(150, 140);
	View->OnMouseMove();

	if (Button == Qt::LeftButton)
		View->OnLeftButtonUp();
	else if (Button == Qt::MiddleButton)
		View->OnMiddleButtonUp();
	else if (Tracking)
		View->OnRightButtonUp();

	QVERIFY(Tracking);
	QVERIFY(!View->IsTracking());
	QVERIFY(!(View->GetCamera()->GetHistoryState() == CameraBefore));
	QVERIFY(Piece->mModelWorld == PieceBefore);
	QCOMPARE(Piece->IsSelected(), Selected);
	QCOMPARE(Window.GetTool(), lcTool::Rotate);
}

void lcModelInstanceTests::RepeatedInstances()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	QFile File(Directory.filePath("instances.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));

	const QByteArray Fixture =
		"0 FILE main.ldr\n"
		"0 !LEOCAD CAMERA POSITION -500 0 0\n"
		"0 !LEOCAD CAMERA TARGET_POSITION -500 0 -100\n"
		"0 !LEOCAD CAMERA UP_VECTOR 0 1 0\n"
		"0 !LEOCAD CAMERA NAME Parent camera\n"
		"0 !LEOCAD LIGHT POSITION -500 -200 0\n"
		"0 !LEOCAD LIGHT TYPE POINT NAME Parent light\n"
		"1 16 0 0 0 1 0 0 0 1 0 0 0 1 a.ldr\n"
		"1 16 1000 0 0 1 0 0 0 1 0 0 0 1 a.ldr\n"
		"0 FILE a.ldr\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 100 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 200 0 0\n"
		"1 16 100 0 0 1 0 0 0 1 0 0 0 1 b.ldr\n"
		"1 16 500 0 0 1 0 0 0 1 0 0 0 1 b.ldr\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 -100 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 -200 0 0\n"
		"1 4 -100 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
		"0 STEP\n"
		"1 7 0 -100 0 1 0 0 0 1 0 0 0 1 3002.dat\n"
		"0 FILE b.ldr\n"
		"0 !LEOCAD CAMERA POSITION -300 200 0\n"
		"0 !LEOCAD CAMERA TARGET_POSITION -300 200 -100\n"
		"0 !LEOCAD CAMERA UP_VECTOR 0 1 0\n"
		"0 !LEOCAD CAMERA NAME Test camera\n"
		"0 !LEOCAD LIGHT POSITION -300 -200 0\n"
		"0 !LEOCAD LIGHT TYPE POINT NAME Test light\n"
		"0 !LEOCAD PIECE POSITION_KEY 1 10 0 0\n"
		"0 !LEOCAD PIECE POSITION_KEY 2 30 0 0\n"
		"1 1 10 0 0 1 0 0 0 1 0 0 0 1 3003.dat\n"
		"0 !LEOCAD PIECE STEP_HIDE 2\n"
		"1 2 60 0 0 1 0 0 0 1 0 0 0 1 3004.dat\n"
		"0 STEP\n"
		"1 14 90 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n";

	QCOMPARE(File.write(Fixture), qint64(Fixture.size()));
	File.close();

	// Tear down the window and file watcher before the temporary directory disappears.
	const lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project& Document = *lcGetActiveProject();
	const QScopedValueRollback<lcMainWindow*> RestoreWindow(gMainWindow);
	QVERIFY(Document.Load(File.fileName()));

	lcLoadDefaultColors(lcStudStyle::Plain);

	for (const std::unique_ptr<lcModel>& Model : Document.GetModels())
	{
		Model->GetPieceData()->SetAssetState(lcAssetState::Loaded);

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		{
			if (Piece->mPieceData->IsModel() || Piece->mPieceData->GetMesh())
				continue;

			lcMesh* Mesh = new lcMesh;
			Mesh->CreateBox();
			Piece->mPieceData->SetMesh(Mesh);
			Piece->mPieceData->SetAssetState(lcAssetState::Loaded);
		}
	}

	lcModel* Main = Document.GetModels()[0].get();
	lcModel* A = Document.GetModels()[1].get();
	lcModel* B = Document.GetModels()[2].get();
	lcPiece* FirstA = Main->GetPieces()[0].get();
	lcPiece* SecondA = Main->GetPieces()[1].get();
	lcPiece* FirstB = A->GetPieces()[0].get();
	lcPiece* Leaf = B->GetPieces()[0].get();
	B->GetLights()[0]->SetSelected(true);

	lcMainWindow MainWindow;
	lcMainWindow* Window = &MainWindow;
	Window->CreateWidgets();
	Window->SetCurrentModelTab(Main, false);

	lcView* View = Window->GetActiveView();
	lcModelInstanceTestScene Scene;

	{
		QLabel* PositionLabel = nullptr;

		for (QLabel* Label : Window->statusBar()->findChildren<QLabel*>())
			if (Label->text().startsWith("X: "))
				PositionLabel = Label;

		QVERIFY(PositionLabel);

		const auto PositionText = [](const lcVector3& Position)
		{
			return QString("X: %1 Y: %2 Z: %3").arg(QLocale::system().toString(Position.x, 'f', 2),
				QLocale::system().toString(Position.y, 'f', 2), QLocale::system().toString(Position.z, 'f', 2));
		};

		Main->SetSelectionAndFocusAction({ SecondA }, SecondA, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
		const QString FocusText = PositionLabel->text();
		const size_t PieceCount = Main->GetPieces().size();
		const lcVector3 PreviewPosition(123.0f, -45.0f, 67.0f);
		const lcMatrix44 PreviewTransform(lcMatrix33Identity(), PreviewPosition);

		View->BeginDrag(lcDragState::Piece);
		Main->SetPreviewInsertPieceInfo({ { Leaf->mPieceData.Get(), PreviewTransform, Leaf->GetColorIndex() } });
		QCOMPARE(PositionLabel->text(), PositionText(PreviewPosition));
		QCOMPARE(Main->GetPieces().size(), PieceCount);
		QCOMPARE(Main->GetFocusObject(), static_cast<lcObject*>(SecondA));
		Window->UpdateSelectedObjects(false);
		QCOMPARE(PositionLabel->text(), PositionText(PreviewPosition));

		const lcVector3 MovedPosition(-20.0f, 30.0f, 40.0f);
		Main->SetPreviewInsertPieceInfo({ { Leaf->mPieceData.Get(), lcMatrix44(lcMatrix33Identity(), MovedPosition), Leaf->GetColorIndex() } });
		QCOMPARE(PositionLabel->text(), PositionText(MovedPosition));
		View->EndDrag(false);
		QCOMPARE(PositionLabel->text(), FocusText);
		QCOMPARE(Main->GetPieces().size(), PieceCount);

		View->BeginDrag(lcDragState::Piece);
		Main->SetPreviewInsertPieceInfo({ { Leaf->mPieceData.Get(), PreviewTransform, Leaf->GetColorIndex() } });
		View->EndDrag(true);
		QCOMPARE(Main->GetPieces().size(), PieceCount + 1);
		QCOMPARE(PositionLabel->text(), PositionText(PreviewPosition));
		Main->UndoAction();
		QCOMPARE(PositionLabel->text(), FocusText);

		Main->ClearSelectionAction();
		View->BeginDrag(lcDragState::Piece);
		Main->SetPreviewInsertPieceInfo({ { Leaf->mPieceData.Get(), PreviewTransform, Leaf->GetColorIndex() } });
		QCOMPARE(PositionLabel->text(), PositionText(PreviewPosition));
		View->EndDrag(false);
		QCOMPARE(PositionLabel->text(), PositionText(lcVector3(0.0f, 0.0f, 0.0f)));
	}

	{
		lcCamera* Camera = Main->GetCameras()[0].get();
		const lcCameraHistoryState Before = Camera->GetHistoryState();

		// Opposite camera moves should remove the merged edit when it returns to
		// the saved state, while an ordinary move must remain undoable.
		Main->SetSaved();
		Main->MoveCamera(Camera, lcVector3(1.0f, 0.0f, 0.0f));
		QVERIFY(Main->IsModified());
		QVERIFY(!(Camera->GetHistoryState() == Before));
		Main->UndoAction();
		QVERIFY(!Main->IsModified());
		QVERIFY(Camera->GetHistoryState() == Before);
		Main->RedoAction();
		QVERIFY(Main->IsModified());
		Main->MoveCamera(Camera, lcVector3(-1.0f, 0.0f, 0.0f));
		QVERIFY(Camera->GetHistoryState() == Before);
		QVERIFY(!Main->IsModified());

		for (lcModelHistoryEditMerge Source : { lcModelHistoryEditMerge::KeyboardZoom, lcModelHistoryEditMerge::WheelZoom, lcModelHistoryEditMerge::PinchZoom })
		{
			Main->Zoom(Camera, 1.0f, Source);
			QVERIFY(Main->IsModified());
			Main->Zoom(Camera, -1.0f, Source);
			QVERIFY(Camera->GetHistoryState() == Before);
			QVERIFY(!Main->IsModified());
		}
	}

	{
		lcView ZoomView(lcViewType::View, Main);
		ZoomView.SetCameraIndex(0);
		lcCamera* Camera = ZoomView.GetCamera();
		const lcCameraHistoryState Before = Camera->GetHistoryState();
		const bool AddKeys = gApplication->GetAddKeys();
		gApplication->SetAddKeys(false);
		Main->SetSaved();
		const QString UndoText = Window->mActions[LC_EDIT_UNDO]->text();
		const bool UndoEnabled = Window->mActions[LC_EDIT_UNDO]->isEnabled();

		QVERIFY(Main->BeginMouseTool(lcTool::Zoom, &ZoomView));
		Main->UpdateZoomTool(Camera, 10.0f);
		Main->EndMouseTool(lcTool::Zoom, &ZoomView, true);
		QVERIFY(Main->IsModified());
		QVERIFY(!(Camera->GetHistoryState() == Before));
		Main->UndoAction();
		QVERIFY(Camera->GetHistoryState() == Before);
		QVERIFY(!Main->IsModified());
		Main->RedoAction();
		QVERIFY(Main->IsModified());

		QVERIFY(Main->BeginMouseTool(lcTool::Zoom, &ZoomView));
		Main->UpdateZoomTool(Camera, -10.0f);
		Main->EndMouseTool(lcTool::Zoom, &ZoomView, true);
		QVERIFY(Camera->GetHistoryState() == Before);
		QVERIFY(!Main->IsModified());
		QCOMPARE(Window->mActions[LC_EDIT_UNDO]->text(), UndoText);
		QCOMPARE(Window->mActions[LC_EDIT_UNDO]->isEnabled(), UndoEnabled);

		QVERIFY(Main->BeginMouseTool(lcTool::Zoom, &ZoomView));
		Main->UpdateZoomTool(Camera, 5.0f);
		Main->EndMouseTool(lcTool::Zoom, &ZoomView, false);
		QVERIFY(Camera->GetHistoryState() == Before);
		QVERIFY(!Main->IsModified());
		gApplication->SetAddKeys(AddKeys);
	}

	const auto Render = [&](const std::vector<lcPiece*>& EditingPath)
	{
		struct ModelState
		{
			lcModel* Model;
			lcStep Step;
			std::vector<lcMatrix44> PieceMatrices;
			std::vector<lcMatrix44> CameraMatrices;
			std::vector<lcMatrix44> LightMatrices;
		};

		std::vector<ModelState> Before;

		for (const std::unique_ptr<lcModel>& Model : Document.GetModels())
		{
			ModelState State{ Model.get(), Model->GetCurrentStep(), {}, {}, {} };

			for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
				State.PieceMatrices.push_back(Piece->GetWorldMatrix());
			for (const std::unique_ptr<lcCamera>& Camera : Model->GetCameras())
				State.CameraMatrices.push_back(Camera->GetWorldView());
			for (const std::unique_ptr<lcLight>& Light : Model->GetLights())
				State.LightMatrices.push_back(Light->GetWorldMatrix());

			Before.push_back(std::move(State));
		}

		Scene.Begin(lcCameraParameters());
		Scene.SetDrawInterface(true);
		Scene.SetModelEditingPath(EditingPath, View->GetActiveSubmodelTransform());
		Main->GetScene(&Scene, View->GetCamera(), Main->GetCurrentStep(), false, false, true);
		Scene.End();

		for (const ModelState& State : Before)
		{
			QCOMPARE(State.Model->GetCurrentStep(), State.Step);

			for (size_t Index = 0; Index < State.PieceMatrices.size(); Index++)
				QCOMPARE(State.Model->GetPieces()[Index]->GetWorldMatrix(), State.PieceMatrices[Index]);
			for (size_t Index = 0; Index < State.CameraMatrices.size(); Index++)
				QCOMPARE(State.Model->GetCameras()[Index]->GetWorldView(), State.CameraMatrices[Index]);
			for (size_t Index = 0; Index < State.LightMatrices.size(); Index++)
				QCOMPARE(State.Model->GetLights()[Index]->GetWorldMatrix(), State.LightMatrices[Index]);
		}
	};

	const auto HasMesh = [&](float X, float Z, lcRenderMeshState State)
	{
		return std::any_of(Scene.GetMeshes().begin(), Scene.GetMeshes().end(), [=](const lcRenderMesh& Mesh)
		{
			return fabsf(Mesh.WorldMatrix[3].x - X) < 0.001f && fabsf(Mesh.WorldMatrix[3].z - Z) < 0.001f && Mesh.State == State;
		});
	};

	FirstA->SetFocused(LC_PIECE_SECTION_POSITION, true);
	Window->HandleCommand(LC_PIECE_EDIT_SELECTED_SUBMODEL);
	Window->HandleCommand(LC_VIEW_TIME_FIRST);
	Render({ FirstA });

	QCOMPARE(A->GetCurrentStep(), lcStep(1));
	QVERIFY(HasMesh(-100, 0, lcRenderMeshState::Default));
	QVERIFY(HasMesh(130, 0, lcRenderMeshState::Default));
	QVERIFY(!HasMesh(0, 100, lcRenderMeshState::Default));
	QVERIFY(HasMesh(800, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(1230, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(1000, 100, lcRenderMeshState::Faded));

	FirstB->SetFocused(LC_PIECE_SECTION_POSITION, true);
	Window->HandleCommand(LC_PIECE_EDIT_SELECTED_SUBMODEL);
	Window->HandleCommand(LC_VIEW_TIME_FIRST);
	Leaf->SetFocused(LC_PIECE_SECTION_POSITION, true);
	Render({ FirstA, FirstB });

	QVERIFY(HasMesh(110, 0, lcRenderMeshState::Focused));
	QVERIFY(HasMesh(160, 0, lcRenderMeshState::Default));
	QVERIFY(!HasMesh(190, 0, lcRenderMeshState::Default));
	QVERIFY(HasMesh(530, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(1230, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(1530, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(-100, 0, lcRenderMeshState::Faded));
	QVERIFY(!HasMesh(-200, 0, lcRenderMeshState::Faded));
	QCOMPARE(Scene.GetInterfaceObjects().size(), size_t(3));
	QCOMPARE(Scene.GetInterfaceObjects()[0], static_cast<const lcObject*>(Leaf));
	QCOMPARE(FirstB->mModelWorld[3].x, 100.0f);
	QCOMPARE(Leaf->mModelWorld[3].x, 10.0f);

	// Rendering evaluates keys even if shared caches represent a different step.
	FirstB->UpdatePosition(LC_STEP_MAX);
	Leaf->UpdatePosition(LC_STEP_MAX);
	Render({ FirstA, FirstB });
	QVERIFY(HasMesh(110, 0, lcRenderMeshState::Focused));
	QVERIFY(HasMesh(1230, 0, lcRenderMeshState::Faded));
	QCOMPARE(FirstB->mModelWorld[3].x, 200.0f);
	QCOMPARE(Leaf->mModelWorld[3].x, 30.0f);
	FirstB->UpdatePosition(A->GetCurrentStep());
	Leaf->UpdatePosition(B->GetCurrentStep());

	// Mouse queries still operate in the chosen instance's local coordinates.
	View->SetSize(1200, 600);
	lcCamera Camera(true);
	Camera.SetViewpoint(lcVector3(600, 0, 2000), lcVector3(600, 0, 0), lcVector3(0, 1, 0));
	View->SetCamera(&Camera, true);

	const lcVector3 ActivePoint = View->ProjectPoint(lcVector3(110, 0, 0));
	View->SetMousePosition(qRound(ActivePoint.x), qRound(ActivePoint.y));
	QCOMPARE(View->RayTest(true, false).ObjectSection.Object, static_cast<lcObject*>(Leaf));

	const lcVector3 OtherPoint = View->ProjectPoint(lcVector3(1230, 0, 0));
	View->SetMousePosition(qRound(OtherPoint.x), qRound(OtherPoint.y));
	QVERIFY(!View->RayTest(true, false).ObjectSection.Object);
	QVERIFY(View->FindObjectsInBox(OtherPoint.x - 8, OtherPoint.y - 8, OtherPoint.x + 8, OtherPoint.y + 8).empty());
	QVERIFY(!View->FindObjectsInBox(ActivePoint.x - 8, ActivePoint.y - 8, ActivePoint.x + 8, ActivePoint.y + 8).empty());

	lcObjectRayTest OtherInstanceRay{};
	OtherInstanceRay.PiecesOnly = true;
	OtherInstanceRay.Start = lcVector3(1230, 0, 100);
	OtherInstanceRay.End = lcVector3(1230, 0, -100);
	SecondA->RayTest(OtherInstanceRay);
	QCOMPARE(OtherInstanceRay.ObjectSection.Object, static_cast<lcObject*>(SecondA));
	QCOMPARE(OtherInstanceRay.PieceRayTest.Transform.GetTranslation(), lcVector3(1230, 0, 0));

	QCOMPARE(B->GetCameras().size(), size_t(1));
	QCOMPARE(B->GetLights().size(), size_t(1));

	lcCamera* ModelCamera = B->GetCameras()[0].get();
	lcLight* ModelLight = B->GetLights()[0].get();
	const std::vector<lcObject*> InterfaceObjects = { ModelCamera, ModelLight };

	for (lcObject* Object : InterfaceObjects)
	{
		const lcVector3 WorldPosition = lcMul31(Object->GetSectionPosition(0), View->GetActiveSubmodelTransform());
		const lcVector3 Point = View->ProjectPoint(WorldPosition);

		View->SetMousePosition(qRound(Point.x), qRound(Point.y));
		QCOMPARE(View->RayTest(false, false).ObjectSection.Object, Object);
		QVERIFY(!View->RayTest(true, false).ObjectSection.Object);

		const std::vector<lcObject*> Objects = View->FindObjectsInBox(Point.x - 12, Point.y - 12, Point.x + 12, Point.y + 12);
		QVERIFY(std::find(Objects.begin(), Objects.end(), Object) != Objects.end());
		QCOMPARE(std::count(Scene.GetInterfaceObjects().begin(), Scene.GetInterfaceObjects().end(), Object), std::ptrdiff_t(1));
	}

	FirstA->SetRotation(lcMatrix33RotationZ(LC_PI / 2.0f), 1, true);
	FirstA->UpdatePosition(1);
	View->UpdateActiveSubmodelTransform();
	Render({ FirstA, FirstB });

	for (lcObject* Object : InterfaceObjects)
	{
		const lcVector3 WorldPosition = lcMul31(Object->GetSectionPosition(0), View->GetActiveSubmodelTransform());
		const lcVector3 Point = View->ProjectPoint(WorldPosition);

		View->SetMousePosition(qRound(Point.x), qRound(Point.y));
		QCOMPARE(View->RayTest(false, false).ObjectSection.Object, Object);

		const std::vector<lcObject*> Objects = View->FindObjectsInBox(Point.x - 12, Point.y - 12, Point.x + 12, Point.y + 12);
		QVERIFY(std::find(Objects.begin(), Objects.end(), Object) != Objects.end());
	}

	FirstA->SetRotation(lcMatrix33Identity(), 1, true);
	FirstA->UpdatePosition(1);
	View->UpdateActiveSubmodelTransform();

	Window->SetCurrentModelTab(B, false);

	lcView* ModelView = Window->GetActiveView();
	ModelView->SetSize(1200, 600);
	ModelView->SetCamera(&Camera, true);

	for (lcObject* Object : InterfaceObjects)
	{
		const lcVector3 Point = ModelView->ProjectPoint(Object->GetSectionPosition(0));

		ModelView->SetMousePosition(qRound(Point.x), qRound(Point.y));
		QCOMPARE(ModelView->RayTest(false, false).ObjectSection.Object, Object);

		const std::vector<lcObject*> Objects = ModelView->FindObjectsInBox(Point.x - 12, Point.y - 12, Point.x + 12, Point.y + 12);
		QVERIFY(std::find(Objects.begin(), Objects.end(), Object) != Objects.end());
	}

	ModelCamera->SetFocused(LC_CAMERA_SECTION_POSITION, true);
	ModelLight->SetSelected(true);
	Window->SetCurrentModelTab(Main, false);
	QCOMPARE(Window->GetActiveView(), View);
	QVERIFY(ModelCamera->IsSelected());
	QVERIFY(ModelCamera->IsFocused());
	QVERIFY(ModelLight->IsSelected());

	const auto DialogContains = [&](lcObject* Object)
	{
		lcSelectDialog Dialog(Window, B);
		QTreeWidget* Tree = Dialog.findChild<QTreeWidget*>();

		for (QTreeWidgetItemIterator Item(Tree); *Item; ++Item)
			if ((*Item)->data(0, lcSelectDialog::IndexRole).value<uintptr_t>() == reinterpret_cast<uintptr_t>(Object))
				return true;

		return false;
	};

	QVERIFY(DialogContains(ModelCamera));
	QVERIFY(DialogContains(ModelLight));
	QVERIFY(DialogContains(Leaf));

	ModelCamera->SetHidden(true);
	lcLightHistoryState HiddenLight = ModelLight->GetHistoryState();
	HiddenLight.Hidden = true;
	ModelLight->SetHistoryState(HiddenLight);
	Render({ FirstA, FirstB });
	QCOMPARE(Scene.GetInterfaceObjects().size(), size_t(1));
	QVERIFY(!DialogContains(ModelCamera));
	QVERIFY(!DialogContains(ModelLight));
	ModelCamera->SetHidden(false);
	HiddenLight.Hidden = false;
	ModelLight->SetHistoryState(HiddenLight);
	B->SetSelectionAndFocusAction({ Leaf }, Leaf, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);

	// Edits at the same step also appear immediately in every rendered instance.
	if (!gApplication->GetAddKeys())
		Window->HandleCommand(LC_VIEW_TIME_ADD_KEYS);

	Leaf->SetSelected(true);
	B->MoveSelectedObjects(lcVector3(10, 0, 0), lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
	Render({ FirstA, FirstB });
	QVERIFY(HasMesh(120, 0, lcRenderMeshState::Focused));
	QVERIFY(HasMesh(1230, 0, lcRenderMeshState::Faded));
	QCOMPARE(Leaf->mModelWorld[3].x, 20.0f);

	B->UndoAction();
	Render({ FirstA, FirstB });
	QVERIFY(HasMesh(110, 0, lcRenderMeshState::Focused));
	B->RedoAction();
	Render({ FirstA, FirstB });
	QVERIFY(HasMesh(120, 0, lcRenderMeshState::Focused));

	{
		lcView RootView(lcViewType::View, Main);
		RootView.SetSize(1200, 600);
		lcCamera RootCamera(true);
		RootCamera.SetViewpoint(lcVector3(1000, 0, 2400), lcVector3(1000, 0, 0), lcVector3(0, 1, 0));
		RootView.SetCamera(&RootCamera, true);

		const auto CheckInstanceAt = [&RootView, SecondA](float X, bool Hit, float MeshOffset = 0.0f)
		{
			const lcVector3 Point = RootView.ProjectPoint(lcVector3(X, 0, 0));
			const lcObjectRayTest Ray = RootView.RayTestAt(lcVector2(Point.x, Point.y), true, false);
			const std::vector<lcObject*> Box = RootView.FindObjectsInBox(Point.x - 5, Point.y - 5, Point.x + 5, Point.y + 5);
			QCOMPARE(Ray.ObjectSection.Object, Hit ? static_cast<lcObject*>(SecondA) : nullptr);
			QCOMPARE(std::find(Box.begin(), Box.end(), SecondA) != Box.end(), Hit);

			if (Hit)
				QCOMPARE(Ray.PieceRayTest.Transform.GetTranslation(), lcVector3(X - MeshOffset, 0, 0));
		};

		CheckInstanceAt(1230, true);
		Window->HandleCommand(LC_VIEW_TIME_LAST);
		const float PreviousBoundsMax = A->GetPieceData()->GetBoundingBox().Max.x;
		B->MoveSelectedObjects(lcVector3(400, 0, 0), lcModelTransformFlag::Checkpoint, lcModelHistoryEditMerge::None);
		const float MovedBoundsMax = A->GetPieceData()->GetBoundingBox().Max.x;
		QVERIFY(MovedBoundsMax > PreviousBoundsMax);
		CheckInstanceAt(1630, true);
		CheckInstanceAt(1230, false);

		B->UndoAction();
		QCOMPARE(A->GetPieceData()->GetBoundingBox().Max.x, PreviousBoundsMax);
		CheckInstanceAt(1230, true);
		CheckInstanceAt(1630, false);
		B->RedoAction();
		QCOMPARE(A->GetPieceData()->GetBoundingBox().Max.x, MovedBoundsMax);
		CheckInstanceAt(1630, true);
		B->UndoAction();
		Window->HandleCommand(LC_VIEW_TIME_FIRST);

		// Publish a replacement mesh whose geometry extends beyond the old model bounds.
		lcPiecesLibrary* Library = lcGetPiecesLibrary();
		lcMesh* Mesh = new lcMesh;
		Mesh->CreateBox();
		lcVertex* Vertices = static_cast<lcVertex*>(Mesh->mVertexData);
		for (int Index = 0; Index < Mesh->mNumVertices; Index++)
			Vertices[Index].Position.x += 400.0f;
		Mesh->mBoundingBox.Min.x += 400.0f;
		Mesh->mBoundingBox.Max.x += 400.0f;
		Leaf->mPieceData->SetMesh(Mesh);
		emit Library->AssetStatusChanged(Leaf->mPieceData.Get());
		QTRY_COMPARE(A->GetPieceData()->GetBoundingBox().Max.x, 940.0f);
		CheckInstanceAt(1630, true, 400.0f);

		Mesh = new lcMesh;
		Mesh->CreateBox();
		Leaf->mPieceData->SetMesh(Mesh);
		emit Library->AssetStatusChanged(Leaf->mPieceData.Get());
		QTRY_COMPARE(A->GetPieceData()->GetBoundingBox().Max.x, 600.0f);
		CheckInstanceAt(1230, true);
	}

	const int SharedColor = lcGetColorIndex(6);
	QVERIFY(B->SetObjectsProperty({ Leaf }, lcObjectPropertyId::PieceColor, SharedColor, lcModelHistoryEditMerge::PropertiesEdit));
	Render({ FirstA, FirstB });
	QCOMPARE(std::count_if(Scene.GetMeshes().begin(), Scene.GetMeshes().end(), [SharedColor](const lcRenderMesh& Mesh)
	{
		return Mesh.ColorIndex == SharedColor;
	}), std::ptrdiff_t(4));

	Leaf->SetRotation(lcMatrix33Identity(), 1, true);
	Leaf->SetRotation(lcMatrix33RotationZ(LC_PI / 2.0f), 2, true);
	B->SetCurrentStep(1, false);
	Render({ FirstA, FirstB });
	QCOMPARE(std::count_if(Scene.GetMeshes().begin(), Scene.GetMeshes().end(), [SharedColor](const lcRenderMesh& Mesh)
	{
		return Mesh.ColorIndex == SharedColor && fabsf(Mesh.WorldMatrix[0].x) < 0.001f;
	}), std::ptrdiff_t(3));
	QCOMPARE(Leaf->mModelWorld[0].x, 1.0f);

	Window->HandleCommand(LC_VIEW_TIME_LAST);
	Render({ FirstA, FirstB });
	QVERIFY(HasMesh(130, 0, lcRenderMeshState::Focused));
	QVERIFY(HasMesh(190, 0, lcRenderMeshState::Default));
	QVERIFY(!HasMesh(160, 0, lcRenderMeshState::Default));
	QCOMPARE(A->GetCurrentStep(), lcStep(1));

	// Switching tabs should leave published bounds alone.
	lcPieceData* NestedData = B->GetPieceData();
	const lcBoundingBox PublishedBounds = NestedData->GetBoundingBox();
	const lcVector3 MarkerMax = PublishedBounds.Max + lcVector3(1, 2, 3);
	NestedData->SetBoundingBox(PublishedBounds.Min, MarkerMax);

	Window->SetCurrentModelTab(B, false);
	Window->HandleCommand(LC_VIEW_TIME_FIRST);
	Window->SetCurrentModelTab(Main, false);
	QCOMPARE(NestedData->GetBoundingBox().Max, MarkerMax);
	NestedData->SetBoundingBox(PublishedBounds.Min, PublishedBounds.Max);
	QCOMPARE(View->GetModelEditingPath(), (std::vector<lcModel*>{ Main, A, B }));
	QCOMPARE(B->GetCurrentStep(), lcStep(1));
	QCOMPARE(Leaf->GetWorldMatrix(), Leaf->GetWorldMatrixAtStep(1));
	Render({ FirstA, FirstB });
	QVERIFY(HasMesh(120, 0, lcRenderMeshState::Focused));
	QCOMPARE(View->GetActiveSubmodelTransform()[3].x, 100.0f);

	View->SetSubmodelActive(1);
	QCOMPARE(NestedData->GetBoundingBox().Min, PublishedBounds.Min);
	QCOMPARE(NestedData->GetBoundingBox().Max, PublishedBounds.Max);
	QCOMPARE(View->GetModelEditingPath(), (std::vector<lcModel*>{ Main, A }));
	QCOMPARE(B->GetCurrentStep(), lcStep(1));
	QCOMPARE(Leaf->GetWorldMatrix(), Leaf->GetWorldMatrixAtStep(1));
	QVERIFY(Leaf->IsFocused());
	Render({ FirstA });
	QVERIFY(HasMesh(130, 0, lcRenderMeshState::Focused));
	QCOMPARE(A->GetCurrentStep(), lcStep(1));

	View->SetTopSubmodelActive();
	FirstB->SetFocused(LC_PIECE_SECTION_POSITION, false);
	FirstB->SetSelected(false);
	FirstA->SetFocused(LC_PIECE_SECTION_POSITION, false);
	SecondA->SetFocused(LC_PIECE_SECTION_POSITION, true);
	Window->HandleCommand(LC_PIECE_EDIT_SELECTED_SUBMODEL);
	Window->HandleCommand(LC_VIEW_TIME_FIRST);
	Render({ SecondA });
	QVERIFY(HasMesh(-200, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(230, 0, lcRenderMeshState::Faded));
	QVERIFY(HasMesh(900, 0, lcRenderMeshState::Default));
	QVERIFY(HasMesh(1130, 0, lcRenderMeshState::Default));

	A->InsertCameraToolClicked(lcVector3(200, 200, 100));
	Render({ SecondA });
	QCOMPARE(A->GetCameras().size(), size_t(1));
	QCOMPARE(A->GetFocusObject(), static_cast<lcObject*>(A->GetCameras()[0].get()));
	QVERIFY(std::find(Scene.GetInterfaceObjects().begin(), Scene.GetInterfaceObjects().end(), A->GetCameras()[0].get()) != Scene.GetInterfaceObjects().end());
	A->UndoAction();
	QVERIFY(A->GetCameras().empty());
	A->RedoAction();
	Render({ SecondA });
	QVERIFY(A->GetCameras()[0]->IsFocused());
	QVERIFY(std::find(Scene.GetInterfaceObjects().begin(), Scene.GetInterfaceObjects().end(), A->GetCameras()[0].get()) != Scene.GetInterfaceObjects().end());

	A->InsertLightToolClicked(lcVector3(200, -200, 100), lcLightType::Point);
	Render({ SecondA });
	QCOMPARE(A->GetLights().size(), size_t(1));
	QVERIFY(A->GetLights()[0]->IsFocused());
	QVERIFY(std::find(Scene.GetInterfaceObjects().begin(), Scene.GetInterfaceObjects().end(), A->GetLights()[0].get()) != Scene.GetInterfaceObjects().end());
	A->UndoAction();
	QVERIFY(A->GetLights().empty());
	QVERIFY(A->GetCameras()[0]->IsFocused());
	A->RedoAction();
	QVERIFY(!A->GetCameras()[0]->IsSelected());
	Render({ SecondA });
	QVERIFY(A->GetLights()[0]->IsFocused());
	QVERIFY(std::find(Scene.GetInterfaceObjects().begin(), Scene.GetInterfaceObjects().end(), A->GetLights()[0].get()) != Scene.GetInterfaceObjects().end());
	CameraContexts(Window, View, Main, A, B);

	// Force the insertion fallback beyond the clipping segment in a translated instance.
	View = Window->GetActiveView();
	View->SetTopSubmodelActive();
	Main->SetSelectionAndFocusAction({ SecondA }, SecondA, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	for (const std::unique_ptr<lcPiece>& Piece : A->GetPieces())
	{
		Piece->SetSelected(false);
		Piece->SetHidden(true);
	}

	lcCamera FallbackCamera(true);
	FallbackCamera.SetViewpoint(lcVector3(1000, 0, 10000), lcVector3(1000, 0, 9000), lcVector3(0, 1, 0));
	FallbackCamera.m_zNear = 1;
	FallbackCamera.m_zFar = 10;
	View->SetCamera(&FallbackCamera, true);
	View->SetSize(1200, 600);
	View->SetMousePosition(600, 300);
	const lcVector3 WorldFallback = View->UnprojectPoint(lcVector3(600, 300, 0.9f));
	const lcVector3 LocalFallback = lcMul31(WorldFallback, lcMatrix44AffineInverse(View->GetActiveSubmodelTransform()));
	lcModel* ActiveModel = View->GetActiveModel();
	const std::optional<lcPreviewInsertPieceInfo> Insert = UpdateInsertPreview(Window, View, ActiveModel, Leaf->mPieceData);
	QVERIFY(Insert);
	QCOMPARE(ActiveModel->GetPreviewInsertPieceInfo().size(), size_t(1));
	QVERIFY(lcLength(Insert->Transform.GetTranslation() - LocalFallback) < 0.01f);

	for (const std::unique_ptr<lcPiece>& Piece : A->GetPieces())
		Piece->SetHidden(false);

	// A hidden view must leave a deleted edit instance before any project redraw.
	A->SetSelectionAndFocusAction({ FirstB }, FirstB, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	View->SetCameraIndex(0);
	lcCamera BeforeDelete(true);
	View->CopyCameraPosition(&BeforeDelete);
	Window->SetCurrentModelTab(A, false);
	A->EraserToolClicked(FirstB);
	QCOMPARE(View->GetActiveModel(), A);
	QCOMPARE(View->GetModelEditingPath().size(), size_t(2));
	QVERIFY(View->GetCamera()->IsSimple());
	for (int Row = 0; Row < 4; Row++)
		for (int Column = 0; Column < 4; Column++)
			QVERIFY(fabsf(View->GetWorldViewMatrix()[Row][Column] - BeforeDelete.mWorldView[Row][Column]) < 0.001f);

	A->UndoAction();
	Window->SetCurrentModelTab(Main, false);
	FirstB = A->GetPieces()[0].get();
	FirstB->SetFocused(LC_PIECE_SECTION_POSITION, true);
	View->SetSelectedSubmodelActive();
	Window->SetCurrentModelTab(A, false);
	A->RedoAction();
	QCOMPARE(View->GetActiveModel(), A);
	Window->SetCurrentModelTab(Main, false);
	QCOMPARE(Window->GetActiveView()->GetActiveModel(), A);

	A->UndoAction();
	FirstB = A->GetPieces()[0].get();
	A->SetSelectionAndFocusAction({ FirstB }, FirstB, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	Window->SetCurrentModelTab(A, false);
	A->DeleteSelectedObjects();
	QCOMPARE(View->GetActiveModel(), A);

	A->UndoAction();
	Window->SetCurrentModelTab(Main, false);
	FirstB = A->GetPieces()[0].get();
	A->SetSelectionAndFocusAction({ FirstB }, FirstB, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	Window->SetCurrentModelTab(A, false);
	FirstB->SetPieceData(Leaf->mPieceData, QString(), false, true);
	QCOMPARE(View->GetActiveModel(), A);
	Window->SetCurrentModelTab(Main, false);
	QCOMPARE(Window->GetActiveView()->GetActiveModel(), A);

	SeparateRotations(Window, Main);

}

void lcModelInstanceTests::SeparateRotations(lcMainWindow* Window, lcModel* Model)
{
	Window->GetActiveView()->SetTopSubmodelActive();
	const bool Separate = Window->GetSeparateTransform();
	const bool Relative = Window->GetRelativeTransform();
	lcCamera* Camera = Model->GetCameras()[0].get();
	lcLight* Light = Model->GetLights()[0].get();
	Camera->SetPosition(lcVector3(-500, 200, 100), 1, false);
	Camera->SetTargetPosition(lcVector3(-400, 0, 0), 1, false);
	Camera->UpdatePosition(Model->GetCurrentStep());

	const auto CompareTransform = [](const lcMatrix44& First, const lcMatrix44& Second, int Rows)
	{
		for (int Row = 0; Row < Rows; Row++)
			for (int Column = 0; Column < 4; Column++)
				QVERIFY(fabsf(First[Row][Column] - Second[Row][Column]) < 0.001f);
	};

	const auto CheckRotation = [&](lcObject* Object)
	{
		Model->SetSelectionAndFocusAction({ Object }, Object, 0, lcSelectionMode::Single);
		const auto GetTransform = [&]()
		{
			return Object->IsCamera() ? Camera->mWorldView : Light->GetWorldMatrix();
		};

		for (bool RelativeRotation : { false, true })
		{
			const lcMatrix44 Before = GetTransform();
			lcModelTransformFlags Flags = lcModelTransformFlag::Checkpoint;
			if (RelativeRotation)
				Flags |= lcModelTransformFlag::Relative;

			Window->SetRelativeTransform(RelativeRotation);
			if (Object->IsCamera())
			{
				const lcMatrix33 ExpectedFrame = RelativeRotation ? lcMatrix33AffineInverse(lcMatrix33(Before)) : lcMatrix33Identity();
				QVERIFY(lcMatrix33Similar(Model->GetRelativeRotation(), ExpectedFrame));
			}

			Window->SetSeparateTransform(false);
			Model->RotateSelectedObjects(lcVector3(15, 25, 35), Flags, lcModelHistoryEditMerge::None);
			const lcMatrix44 Expected = GetTransform();
			Model->UndoAction();
			CompareTransform(GetTransform(), Before, 4);

			Window->SetSeparateTransform(true);
			Model->RotateSelectedObjects(lcVector3(15, 25, 35), Flags, lcModelHistoryEditMerge::None);
			CompareTransform(GetTransform(), Expected, 3);

			// Local rotations must compose without discarding the original orientation.
			const lcMatrix44 Rotated = GetTransform();
			const lcMatrix33 Rotation = lcMul(lcMatrix33RotationZ(35 * LC_DTOR), lcMul(lcMatrix33RotationY(25 * LC_DTOR), lcMatrix33RotationX(15 * LC_DTOR)));
			if (RelativeRotation)
			{
				const lcMatrix33 BeforeOrientation = Object->IsCamera() ? lcMatrix33AffineInverse(lcMatrix33(Before)) : lcMatrix33(Before);
				const lcMatrix33 AfterOrientation = Object->IsCamera() ? lcMatrix33AffineInverse(lcMatrix33(Rotated)) : lcMatrix33(Rotated);
				QVERIFY(lcMatrix33Similar(AfterOrientation, lcMul(Rotation, BeforeOrientation)));
			}

			Model->RotateSelectedObjects(lcMatrix33AffineInverse(Rotation), Flags, lcModelHistoryEditMerge::None);
			CompareTransform(GetTransform(), Before, 4);
			Model->UndoAction();
			CompareTransform(GetTransform(), Rotated, 4);
			Model->UndoAction();
			CompareTransform(GetTransform(), Before, 4);
		}
	};

	CheckRotation(Camera);
	for (lcLightType Type : { lcLightType::Spot, lcLightType::Directional, lcLightType::Area })
	{
		Light->SetLightType(Type);
		Light->SetRotation(lcMul(lcMatrix33RotationX(0.4f), lcMatrix33RotationZ(0.7f)), 1, false);
		Light->UpdatePosition(Model->GetCurrentStep());
		CheckRotation(Light);
	}

	Window->SetSeparateTransform(Separate);
	Window->SetRelativeTransform(Relative);
}

void lcModelInstanceTests::CameraContexts(lcMainWindow* Window, lcView* View, lcModel* Main, lcModel* A, lcModel* B)
{
	const auto SameMatrix = [](const lcMatrix44& First, const lcMatrix44& Second)
	{
		for (int Row = 0; Row < 4; Row++)
			for (int Column = 0; Column < 4; Column++)
				if (fabsf(First[Row][Column] - Second[Row][Column]) > 0.001f)
					return false;

		return true;
	};

	const auto CheckMenu = [&](lcCamera* Camera)
	{
		QVERIFY(QMetaObject::invokeMethod(Window, "CameraMenuAboutToShow", Qt::DirectConnection));
		QVERIFY(Window->mActions[LC_VIEW_CAMERA_FIRST]->isVisible());
		QCOMPARE(Window->mActions[LC_VIEW_CAMERA_FIRST]->text(), Camera->GetName());
	};

	View->SetTopSubmodelActive();

	lcCamera* ParentCamera = Main->GetCameras()[0].get();
	QVERIFY(ParentCamera->SetName(QStringLiteral("Parent cam\u00e9ra")));

	const lcCameraHistoryState ParentBefore = ParentCamera->GetHistoryState();
	lcPiece* AInstance = Main->GetPieces()[1].get();
	lcPiece* BInstance = A->GetPieces()[0].get();

	View->SetCameraIndex(0);
	QCOMPARE(View->GetCamera(), ParentCamera);
	CheckMenu(ParentCamera);

	const lcMatrix44 ParentView = View->GetWorldViewMatrix();
	Main->SetSelectionAndFocusAction({ AInstance }, AInstance, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	QCOMPARE(View->GetActiveModel(), A);
	QVERIFY(View->GetCamera()->IsSimple());
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), ParentView));

	lcCamera* ACamera = A->GetCameras()[0].get();
	CheckMenu(ACamera);
	View->SetCamera(ACamera->GetName());
	QCOMPARE(View->GetCamera(), ACamera);
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), lcMul(lcMatrix44AffineInverse(View->GetActiveSubmodelTransform()), ACamera->mWorldView)));

	View->SetCameraProjection(lcCameraProjection::Orthographic);
	QCOMPARE(ACamera->GetProjection(), lcCameraProjection::Orthographic);
	QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);
	A->UndoAction();
	QCOMPARE(ACamera->GetProjection(), lcCameraProjection::Perspective);
	QCOMPARE(View->GetCamera(), ACamera);

	const lcCameraHistoryState ABeforeZoom = ACamera->GetHistoryState();
	View->SetMouseModifiers(Qt::NoModifier);
	View->OnMouseWheel(1.0f);
	QVERIFY(!(ACamera->GetHistoryState() == ABeforeZoom));
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == ABeforeZoom);
	QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);

	const auto SendGesture = [&](Qt::NativeGestureType Type, qreal Value)
	{
#if (QT_VERSION >= QT_VERSION_CHECK(6, 2, 0))
		QNativeGestureEvent Event(Type, QPointingDevice::primaryPointingDevice(), 2, QPointF(), QPointF(), QPointF(), Value, QPointF());
#elif (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
		QNativeGestureEvent Event(Type, QPointingDevice::primaryPointingDevice(), QPointF(), QPointF(), QPointF(), Value, 0, 0);
#else
		QNativeGestureEvent Event(Type, QPointF(), QPointF(), QPointF(), Value, 0, 0);
#endif
		Event.setAccepted(false);
		QVERIFY(QApplication::sendEvent(View->GetWidget(), &Event));
		QVERIFY(Event.isAccepted());
	};

	const auto ApplyZoom = [&](lcModelHistoryEditMerge Source)
	{
		switch (Source)
		{
		case lcModelHistoryEditMerge::KeyboardZoom:
			Window->mActions[LC_VIEW_ZOOM_IN]->trigger();
			break;

		case lcModelHistoryEditMerge::WheelZoom:
		{
#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
			QWheelEvent Event(QPointF(100, 100), QPointF(100, 100), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
#else
			QWheelEvent Event(QPointF(100, 100), QPointF(100, 100), QPoint(), QPoint(0, 120), 120, Qt::Vertical, Qt::NoButton, Qt::NoModifier);
#endif
			QApplication::sendEvent(View->GetWidget(), &Event);
			break;
		}

		case lcModelHistoryEditMerge::PinchZoom:
			SendGesture(Qt::BeginNativeGesture, 0);
			SendGesture(Qt::ZoomNativeGesture, 0.1);
			SendGesture(Qt::EndNativeGesture, 0);
			break;

		case lcModelHistoryEditMerge::DragZoom:
			QVERIFY(A->BeginMouseTool(lcTool::Zoom, View));
			A->UpdateZoomTool(ACamera, 5.0f);
			A->UpdateZoomTool(ACamera, 10.0f);
			A->EndMouseTool(lcTool::Zoom, View, true);
			break;

		default:
			QFAIL("Unexpected zoom source");
		}
	};

	const lcModelHistoryEditMerge ZoomSources[] = { lcModelHistoryEditMerge::KeyboardZoom, lcModelHistoryEditMerge::WheelZoom,
		lcModelHistoryEditMerge::PinchZoom, lcModelHistoryEditMerge::DragZoom };

	// Repeat each action, then switch sources in both directions. Undo must keep
	// each run of one source together without absorbing a different source.
	for (lcModelHistoryEditMerge First : ZoomSources)
		for (lcModelHistoryEditMerge Second : ZoomSources)
		{
			const lcCameraHistoryState Before = ACamera->GetHistoryState();
			ApplyZoom(First);
			ApplyZoom(First);
			const lcCameraHistoryState AfterFirst = ACamera->GetHistoryState();
			QVERIFY(!(AfterFirst == Before));
			ApplyZoom(Second);
			ApplyZoom(Second);
			const lcCameraHistoryState AfterSecond = ACamera->GetHistoryState();
			QVERIFY(!(AfterSecond == AfterFirst));
			A->UndoAction();
			if (First != Second)
			{
				QVERIFY(ACamera->GetHistoryState() == AfterFirst);
				A->UndoAction();
			}
			QVERIFY(ACamera->GetHistoryState() == Before);
			A->RedoAction();
			if (First != Second)
			{
				QVERIFY(ACamera->GetHistoryState() == AfterFirst);
				A->RedoAction();
			}
			QVERIFY(ACamera->GetHistoryState() == AfterSecond);
			A->UndoAction();
			if (First != Second)
				A->UndoAction();
			QVERIFY(ACamera->GetHistoryState() == Before);
			QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);
		}

	// Keyboard and wheel input must finish a roll before starting another edit.
	for (lcModelHistoryEditMerge Source : { lcModelHistoryEditMerge::KeyboardZoom, lcModelHistoryEditMerge::WheelZoom })
	{
		const lcCameraHistoryState Before = ACamera->GetHistoryState();
		SendGesture(Qt::BeginNativeGesture, 0);
		SendGesture(Qt::RotateNativeGesture, 8);
		const lcCameraHistoryState Rolled = ACamera->GetHistoryState();
		QVERIFY(!(Rolled == Before));
		if (Source == lcModelHistoryEditMerge::KeyboardZoom)
		{
			QKeyEvent Shortcut(QEvent::ShortcutOverride, Qt::Key_Plus, Qt::ControlModifier);
			QApplication::sendEvent(View->GetWidget(), &Shortcut);
		}
		ApplyZoom(Source);
		ApplyZoom(Source);
		const lcCameraHistoryState Zoomed = ACamera->GetHistoryState();
		QVERIFY(!(Zoomed == Rolled));
		SendGesture(Qt::EndNativeGesture, 0);
		A->UndoAction();
		QVERIFY(ACamera->GetHistoryState() == Rolled);
		A->UndoAction();
		QVERIFY(ACamera->GetHistoryState() == Before);
		A->RedoAction();
		QVERIFY(ACamera->GetHistoryState() == Rolled);
		A->RedoAction();
		QVERIFY(ACamera->GetHistoryState() == Zoomed);
		A->UndoAction();
		A->UndoAction();
		QVERIFY(ACamera->GetHistoryState() == Before);
		QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);
	}

	const lcCameraHistoryState BeforeRoll = ACamera->GetHistoryState();
	lcCamera ExpectedRoll(false);
	ExpectedRoll.SetHistoryState(BeforeRoll);
	ExpectedRoll.Roll(15.0f * LC_DTOR, A->GetCurrentStep(), gApplication->GetAddKeys());

	SendGesture(Qt::BeginNativeGesture, 0);
	SendGesture(Qt::RotateNativeGesture, 10);
	SendGesture(Qt::RotateNativeGesture, 5);
	SendGesture(Qt::EndNativeGesture, 0);
	QVERIFY(SameMatrix(ACamera->mWorldView, ExpectedRoll.mWorldView));
	const lcCameraHistoryState AfterRoll = ACamera->GetHistoryState();
	QVERIFY(!(AfterRoll == BeforeRoll));
	QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == BeforeRoll);
	A->RedoAction();
	QVERIFY(ACamera->GetHistoryState() == AfterRoll);

	// A new gesture must start from zero and create a separate undo entry.
	SendGesture(Qt::BeginNativeGesture, 0);
	SendGesture(Qt::RotateNativeGesture, -5);
	SendGesture(Qt::EndNativeGesture, 0);
	ExpectedRoll.Roll(-5.0f * LC_DTOR, A->GetCurrentStep(), gApplication->GetAddKeys());
	QVERIFY(SameMatrix(ACamera->mWorldView, ExpectedRoll.mWorldView));
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == AfterRoll);
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == BeforeRoll);

	// Losing focus must close the edit even if the native end event is lost.
	SendGesture(Qt::BeginNativeGesture, 0);
	SendGesture(Qt::RotateNativeGesture, 8);
	QFocusEvent FocusOut(QEvent::FocusOut);
	QApplication::sendEvent(View->GetWidget(), &FocusOut);
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == BeforeRoll);
	SendGesture(Qt::EndNativeGesture, 0);

	View->SetCamera(ACamera, true);
	QVERIFY(View->GetCamera()->IsSimple());
	const lcCameraHistoryState SimpleBefore = View->GetCamera()->GetHistoryState();
	SendGesture(Qt::BeginNativeGesture, 0);
	SendGesture(Qt::RotateNativeGesture, 12);
	SendGesture(Qt::EndNativeGesture, 0);
	QVERIFY(!(View->GetCamera()->GetHistoryState() == SimpleBefore));
	QVERIFY(ACamera->GetHistoryState() == BeforeRoll);
	View->SetCamera(ACamera, false);

	const auto SendPanWheel = [&](Qt::ScrollPhase Phase, const QPoint& Delta)
	{
#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
		QWheelEvent Event(QPointF(100, 100), QPointF(100, 100), Delta, QPoint(), Qt::NoButton, Qt::NoModifier, Phase, false, Qt::MouseEventSynthesizedBySystem);
#else
		QWheelEvent Event(QPointF(100, 100), QPointF(100, 100), Delta, QPoint(), 0, Qt::Vertical, Qt::NoButton, Qt::NoModifier, Phase, Qt::MouseEventSynthesizedBySystem);
#endif
		Event.setAccepted(false);
		QApplication::sendEvent(View->GetWidget(), &Event);
		QVERIFY(Event.isAccepted());
	};

	const lcCameraHistoryState BeforePan = ACamera->GetHistoryState();
	const QPoint PanDelta(15, 10);
	const QPoint ScaledPanDelta = PanDelta * View->GetWidget()->GetDeviceScale();

	// A rejected gesture must not change the camera or finish the property editor's edit.
	const quint64 BeforeGestures = A->GetCurrentHistoryHeadRevision();
	A->BeginPropertyEdit(lcObjectPropertyId::CameraPositionX, static_cast<uint32_t>(ACamera->GetId()));
	View->StartRollGesture();
	View->UpdateRollGesture(30.0f);
	View->EndRollGesture(false);
	SendPanWheel(Qt::ScrollBegin, QPoint());
	SendPanWheel(Qt::ScrollUpdate, PanDelta);
	SendPanWheel(Qt::ScrollEnd, QPoint());
	View->StartOrbitTracking();
	QVERIFY(!View->IsTracking());
	QVERIFY(!A->BeginEdit(lcEditMode::Batch, std::nullopt));
	A->EndPropertyEdit(lcObjectPropertyId::CameraPositionX, true);
	QVERIFY(ACamera->GetHistoryState() == BeforePan);
	QCOMPARE(A->GetCurrentHistoryHeadRevision(), BeforeGestures);

	View->StartPanGesture();
	View->UpdatePanGesture(ScaledPanDelta.x(), -ScaledPanDelta.y());
	View->EndPanGesture(true);
	const lcCameraHistoryState ExpectedPan = ACamera->GetHistoryState();
	QVERIFY(!(ExpectedPan == BeforePan));
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == BeforePan);

	SendPanWheel(Qt::ScrollBegin, QPoint());
	SendPanWheel(Qt::ScrollUpdate, PanDelta);
	SendPanWheel(Qt::ScrollEnd, QPoint());
	QVERIFY(ACamera->GetHistoryState() == ExpectedPan);
	A->UndoAction();
	QVERIFY(ACamera->GetHistoryState() == BeforePan);

	for (bool LoseFocus : { false, true })
		for (Qt::NativeGestureType Type : { Qt::ZoomNativeGesture, Qt::SmartZoomNativeGesture, Qt::RotateNativeGesture })
		{
			SendPanWheel(Qt::ScrollBegin, QPoint());
			SendPanWheel(Qt::ScrollUpdate, PanDelta);
			QVERIFY(ACamera->GetHistoryState() == ExpectedPan);

			if (LoseFocus)
			{
				QFocusEvent PanFocusOut(QEvent::FocusOut);
				QApplication::sendEvent(View->GetWidget(), &PanFocusOut);
			}

			SendGesture(Type, 0.1);
			SendGesture(Qt::EndNativeGesture, 0);
			const lcCameraHistoryState AfterInterrupt = ACamera->GetHistoryState();
			QVERIFY(!(AfterInterrupt == ExpectedPan));

			// Late momentum and end events must not move the camera or close another edit.
#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
			SendPanWheel(Qt::ScrollMomentum, PanDelta);
#else
			SendPanWheel(Qt::ScrollUpdate, PanDelta);
#endif
			SendPanWheel(Qt::ScrollEnd, QPoint());
			QVERIFY(ACamera->GetHistoryState() == AfterInterrupt);
			A->UndoAction();
			QVERIFY(ACamera->GetHistoryState() == ExpectedPan);
			A->UndoAction();
			QVERIFY(ACamera->GetHistoryState() == BeforePan);
			QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);
		}

	const lcMatrix44 AView = View->GetWorldViewMatrix();
	A->SetSelectionAndFocusAction({ BInstance }, BInstance, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	QCOMPARE(View->GetActiveModel(), B);
	QVERIFY(View->GetCamera()->IsSimple());
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), AView));

	AInstance->SetRotation(lcMatrix33RotationZ(LC_PI / 2.0f), 1, true);
	AInstance->UpdatePosition(1);
	View->UpdateActiveSubmodelTransform();

	lcCamera* BCamera = B->GetCameras()[0].get();
	// Orbit an off-center nested model through its translated/rotated instance.
	// With no selection the pivot is the visible geometry center; selecting a
	// piece must still use that piece's pivot in either camera coordinate frame.
	{
		std::vector<std::pair<lcObject*, bool>> Selection;
		for (const std::unique_ptr<lcPiece>& Piece : B->GetPieces())
			Selection.emplace_back(Piece.get(), Piece->IsSelected());
		for (const std::unique_ptr<lcCamera>& Camera : B->GetCameras())
			Selection.emplace_back(Camera.get(), Camera->IsSelected());
		for (const std::unique_ptr<lcLight>& Light : B->GetLights())
			Selection.emplace_back(Light.get(), Light->IsSelected());

		const lcCameraHistoryState Before = BCamera->GetHistoryState();
		for (bool Simple : { true, false })
			for (bool Selected : { false, true })
			{
				for (const std::pair<lcObject*, bool>& Entry : Selection)
					Entry.first->SetSelected(false);
				B->GetPieces()[0]->SetSelected(Selected);

				lcVector3 Min, Max;
				QVERIFY(B->GetVisiblePiecesBoundingBox(Min, Max));
				lcVector3 Center = (Min + Max) / 2.0f;
				if (Selected)
					Center = B->GetPieces()[0]->GetSectionPosition(LC_PIECE_SECTION_POSITION);
				QVERIFY(lcLength(Center) > 1.0f);

				View->SetCamera(BCamera, Simple);
				lcCamera* Camera = View->GetCamera();
				const lcMatrix44 ModelToCamera = Simple ? View->GetActiveSubmodelTransform() : lcMatrix44Identity();
				const lcVector3 Pivot = lcMul31(Center, ModelToCamera);
				const lcVector3 Position = Pivot + lcVector3(200, -300, 400);
				Camera->SetViewpoint(Position, Pivot, lcVector3(0, 0, 1));
				QVERIFY(B->BeginMouseTool(lcTool::RotateView, View));
				B->UpdateOrbitTool(Camera, ModelToCamera, 0.3f, -0.2f);
				QVERIFY(lcLength(Camera->mTargetPosition - Pivot) < 0.001f);
				QVERIFY(lcLength(Camera->mPosition - Position) > 1.0f);
				QVERIFY(fabsf(lcLength(Camera->mPosition - Pivot) - lcLength(Position - Pivot)) < 0.001f);
				B->EndMouseTool(lcTool::RotateView, View, false);
			}

		BCamera->SetHistoryState(Before);
		for (const std::pair<lcObject*, bool>& Entry : Selection)
			Entry.first->SetSelected(Entry.second);
	}

	BCamera->SetPosition(lcVector3(-300, 200, 200), 1, true);
	BCamera->SetTargetPosition(lcVector3(-300, 200, 0), 1, true);
	BCamera->SetPosition(lcVector3(300, 200, 300), 2, true);
	BCamera->SetTargetPosition(lcVector3(300, 200, 0), 2, true);
	B->SetCurrentStep(1, false);
	CheckMenu(BCamera);
	View->SetCameraIndex(0);
	QCOMPARE(View->GetCamera(), BCamera);

	const lcMatrix44 ExpectedView = lcMul(lcMatrix44AffineInverse(View->GetActiveSubmodelTransform()), BCamera->mWorldView);
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), ExpectedView));
	View->SetSize(1200, 600);

	const lcVector3 Target = lcMul31(BCamera->mTargetPosition, View->GetActiveSubmodelTransform());
	const lcVector3 Projected = View->ProjectPoint(Target);
	QVERIFY(fabsf(Projected.x - 600.0f) < 0.01f);
	QVERIFY(fabsf(Projected.y - 300.0f) < 0.01f);
	QVERIFY(lcLength(View->UnprojectPoint(Projected) - Target) < 0.1f);

	// A new root view must copy the world pose, rather than attach a foreign camera.
	{
		lcView OtherView(lcViewType::View, Main);
		QVERIFY(OtherView.GetCamera()->IsSimple());
		QVERIFY(SameMatrix(OtherView.GetWorldViewMatrix(), View->GetWorldViewMatrix()));
	}

	B->ShowNextStep();
	QVERIFY(!SameMatrix(View->GetWorldViewMatrix(), ExpectedView));
	B->ShowFirstStep();
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), ExpectedView));

	// Copying a camera must use its editing keys even during final-state export.
	BCamera->UpdatePosition(LC_STEP_MAX);
	const lcCameraParameters CachedNestedCamera = View->GetCameraParameters();
	const lcCameraParameters SampledNestedCamera = View->GetCameraParametersAtStep(2);
	QVERIFY(!SameMatrix(CachedNestedCamera.ViewMatrix, ExpectedView));
	QVERIFY(SameMatrix(SampledNestedCamera.ViewMatrix, ExpectedView));
	QCOMPARE(SampledNestedCamera.OrthoHeight, BCamera->GetParametersAtStep(1).OrthoHeight);
	QCOMPARE(B->GetCurrentStep(), lcStep(1));
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), CachedNestedCamera.ViewMatrix));

	lcCamera Copy(true);
	QCOMPARE(Window->GetActiveModel(), B);
	QCOMPARE(Window->GetRenderModel(lcRenderScope::CurrentStep), Main);
	View->CopyCameraPosition(&Copy);
	QVERIFY(SameMatrix(Copy.mWorldView, ExpectedView));
	BCamera->UpdatePosition(1);

	View->SetSubmodelActive(1);
	QCOMPARE(View->GetActiveModel(), A);
	QVERIFY(View->GetCamera()->IsSimple());
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), ExpectedView));
	CheckMenu(ACamera);
	View->SetTopSubmodelActive();
	QVERIFY(View->GetCamera()->IsSimple());
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), ExpectedView));
	CheckMenu(ParentCamera);

	Main->SetSelectionAndFocusAction({ AInstance }, AInstance, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	A->SetSelectionAndFocusAction({ BInstance }, BInstance, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	View->SetSelectedSubmodelActive();
	B->ShowFirstStep();
	View->SetCameraIndex(0);
	const lcMatrix44 BeforeDelete = View->GetWorldViewMatrix();

	Window->SetCurrentModelTab(B, false);
	lcView* BView = Window->GetActiveView();
	QCOMPARE(Window->GetRenderModel(lcRenderScope::CurrentStep), B);
	QCOMPARE(Window->GetRenderModel(lcRenderScope::Model), Main);
	BView->SetCameraIndex(0);
	const lcMatrix44 BTabView = BView->GetWorldViewMatrix();
	Window->SetCurrentModelTab(Main, false);
	QCOMPARE(Window->GetActiveView(), View);
	QCOMPARE(View->GetCamera(), BCamera);

	B->EraserToolClicked(BCamera);
	QVERIFY(B->GetCameras().empty());
	QVERIFY(View->GetCamera()->IsSimple());
	QVERIFY(BView->GetCamera()->IsSimple());
	QVERIFY(SameMatrix(View->GetWorldViewMatrix(), BeforeDelete));
	QVERIFY(SameMatrix(BView->GetWorldViewMatrix(), BTabView));
	B->UndoAction();
	QCOMPARE(B->GetCameras().size(), size_t(1));
	View->SetCameraIndex(0);
	CheckMenu(B->GetCameras()[0].get());

	QTemporaryDir ExportDirectory;
	QVERIFY(ExportDirectory.isValid());

	const auto CheckLightExport = [&](lcLight* Light, const lcMatrix44& Transform)
	{
		const QString FileName = ExportDirectory.filePath("lights.pov");
		QVERIFY(lcGetActiveProject()->ExportPOVRay(FileName, lcGetActiveProject()->GetMainModel(), lcRenderScope::Model, nullptr));
		QFile File(FileName);
		QVERIFY(File.open(QIODevice::ReadOnly));
		const QByteArray Contents = File.readAll();
		const int Start = Contents.indexOf("  WriteLight(");
		QVERIFY(Start >= 0);
		const QString LightLine = QString::fromLatin1(Contents.mid(Start, Contents.indexOf('\n', Start) - Start));
		QRegularExpressionMatchIterator Vectors = QRegularExpression("<([^>]+)>").globalMatch(LightLine);
		std::vector<lcVector3> Exported;

		while (Vectors.hasNext())
		{
			const QStringList Components = Vectors.next().captured(1).split(',');
			QCOMPARE(Components.size(), 3);
			Exported.emplace_back(Components[1].toFloat(), Components[0].toFloat(), Components[2].toFloat());
		}

		QCOMPARE(Exported.size(), size_t(5));
		const lcVector3 Position = lcMul31(Light->GetPosition(), Transform);
		const lcVector3 Direction = lcMul30(Light->GetDirection(), Transform);
		const lcVector3 AreaX = lcMul30(lcVector3(Light->GetWorldMatrix()[0]) * Light->GetAreaSizeX(), Transform);
		const lcVector3 AreaY = lcMul30(lcVector3(Light->GetWorldMatrix()[1]) * Light->GetAreaSizeY(), Transform);
		QVERIFY(lcLength(Exported[0] - Position) < 0.01f);
		QVERIFY(lcLength(Exported[1] - Position - Direction) < 0.01f);
		QVERIFY(lcLength(Exported[3] - AreaX) < 0.01f);
		QVERIFY(lcLength(Exported[4] - AreaY) < 0.01f);
	};

	lcLight* EditedLight = B->GetLights()[0].get();
	EditedLight->SetRotation(lcMatrix33RotationX(0.5f), 1, false);
	EditedLight->UpdatePosition(1);

	for (lcLightType Type : { lcLightType::Point, lcLightType::Spot, lcLightType::Directional, lcLightType::Area })
	{
		EditedLight->SetLightType(Type);
		CheckLightExport(EditedLight, View->GetActiveSubmodelTransform());
	}

	View->SetCameraProjection(lcCameraProjection::Orthographic);
	const lcMatrix44 SavedView = View->GetWorldViewMatrix();
	const QByteArray Layout = Window->GetTabLayout();
	Window->RestoreTabLayout(Layout);
	lcView* RestoredView = Window->GetActiveView();
	QCOMPARE(RestoredView->GetActiveModel(), Main);
	QVERIFY(RestoredView->GetCamera()->IsSimple());
	QVERIFY(SameMatrix(RestoredView->GetWorldViewMatrix(), SavedView));
	QCOMPARE(RestoredView->GetCamera()->GetProjection(), lcCameraProjection::Orthographic);

	// Version 1 layouts remain readable when they contain perspective free views.
	RestoredView->SetCameraProjection(lcCameraProjection::Perspective);
	QByteArray LegacyLayout = Window->GetTabLayout();
	LegacyLayout.replace(0, 4, QByteArray::fromHex("00000001"));
	Window->RestoreTabLayout(LegacyLayout);
	QVERIFY(SameMatrix(Window->GetActiveView()->GetWorldViewMatrix(), SavedView));
	QCOMPARE(Window->GetActiveView()->GetCamera()->GetProjection(), lcCameraProjection::Perspective);

	lcView* TabView = Window->GetActiveView();
	TabView->SetCameraIndex(0);
	QCOMPARE(TabView->GetCamera(), ParentCamera);
	const QByteArray NamedLayout = Window->GetTabLayout();
	Window->RestoreTabLayout(NamedLayout);
	QCOMPARE(Window->GetActiveView()->GetActiveModel(), Main);
	QCOMPARE(Window->GetActiveView()->GetCamera(), ParentCamera);
	QVERIFY(!Window->GetActiveView()->GetCamera()->IsSimple());
	QVERIFY(ParentCamera->GetHistoryState() == ParentBefore);
	CheckLightExport(Main->GetLights()[0].get(), lcMatrix44Identity());
}


void lcModelInstanceTests::EditGroupThumbnailRollback()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test thumbnail rendering.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcLoadDefaultColors(lcStudStyle::Plain);
	QTemporaryDir Directory;
	QFile File(Directory.filePath("thumbnail.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE main.ldr\n0 Root\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 parent.ldr\n"
		"0 FILE parent.ldr\n0 Parent\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 child.ldr\n"
		"0 FILE child.ldr\n0 Child\n0 !LEOCAD CAMERA NAME Before\n"
		"4 16 -20 0 -20 20 0 -20 20 0 20 -20 0 20\n"
		"4 16 -20 0 -20 20 0 -20 20 -40 -20 -20 -40 -20\n");
	File.close();

	lcScopedTestProject RestoreProject(nullptr);
	lcMainWindow Window;
	Window.CreateWidgets();
	const std::shared_ptr<Project> Owner = gApplication->CreateProject();
	QVERIFY(Owner->Load(File.fileName()));
	gApplication->SetProject(Owner);
	lcModel* Root = Owner->GetMainModel();
	lcModel* Parent = Owner->GetModel("parent.ldr");
	lcModel* Child = Owner->GetModel("child.ldr");
	QVERIFY(Parent && Child);
	QCOMPARE(Child->GetCameras().size(), size_t(1));
	QCOMPARE(Parent->GetPieces().size(), size_t(1));
	Root->WaitForAssets();

	lcThumbnailManager* Thumbnails = lcGetPiecesLibrary()->GetThumbnailManager();
	const auto [Id, Original] = Thumbnails->RequestThumbnail(Root->GetPieceData(), gDefaultColor, 64, 1.0f);
	QVERIFY(!Original.isNull());
	const auto CachedImage = [&]()
	{
		const auto [CachedId, Pixmap] = Thumbnails->RequestThumbnail(Root->GetPieceData(), gDefaultColor, 64, 1.0f);
		Thumbnails->ReleaseThumbnail(CachedId);
		return Pixmap.toImage();
	};

	// Committing the child redraws the root with the parent's provisional color.
	QVERIFY(Parent->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Parent->SetObjectsProperty({ Parent->GetPieces().front().get() }, lcObjectPropertyId::PieceColor,
	                                  lcGetColorIndex(1), lcModelHistoryEditMerge::None));
	QVERIFY(Child->BeginEdit(lcEditMode::Batch, std::nullopt));
	lcCamera* Camera = Child->GetCameras().front().get();
	QVERIFY(Child->SetObjectsProperty({ Camera }, lcObjectPropertyId::CameraName, QStringLiteral("After"), lcModelHistoryEditMerge::None));
	Child->EndEdit("Rename");
	const QImage Provisional = CachedImage();
	Parent->CancelEdit();
	const QImage Restored = CachedImage();
	Thumbnails->ReleaseThumbnail(Id);
	Thumbnails->Clear(); // Release the renderer's preview model before the next library load.
	QVERIFY(Provisional != Original.toImage());
	QCOMPARE(Restored, Original.toImage());
	QCOMPARE(Camera->GetName(), QStringLiteral("After"));
	QVERIFY(!Parent->IsModified());
}

void lcModelInstanceTests::PartsInUseRefresh()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test thumbnail rendering.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcScopedTestProject RestoreProject(gApplication->CreateProject());
	Project* Document = lcGetActiveProject();
	lcModel* Model = Document->GetMainModel();
	QBuffer Buffer;
	Buffer.setData("1 16 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
	               "1 16 80 0 0 1 0 0 0 1 0 0 0 1 3002.dat\n");
	QVERIFY(Buffer.open(QIODevice::ReadOnly));
	QVERIFY(Model->LoadLDraw(Buffer, Document));
	Model->WaitForAssets();

	lcMainWindow Window;
	Window.CreateWidgets();
	Window.SetCurrentModelTab(Model, false);
	lcPartSelectionListView* View = Window.GetPartSelectionWidget()->findChild<lcPartSelectionListView*>();
	QVERIFY(View);
	View->SetCategory(lcPartCategoryType::PartsInUse, 0);
	lcPartSelectionListModel* List = View->GetListModel();
	QCOMPARE(List->rowCount(), 2);
	List->SetIconSize(53, 1.0f);

	// Keep the asset alive to query its thumbnail after removing the last instance.
	const lcPieceDataRef Removed(List->GetPieceData(0));
	lcPieceData* Kept = List->GetPieceData(1);
	View->setCurrentIndex(List->index(1, 0));
	List->RequestThumbnail(0);
	List->RequestThumbnail(1);

	lcThumbnailManager* Thumbnails = lcGetPiecesLibrary()->GetThumbnailManager();
	const auto ThumbnailId = [&](lcPieceData* Data)
	{
		const auto [Id, Pixmap] = Thumbnails->RequestThumbnail(Data, List->GetColorIndex(), 53, 1.0f);
		Thumbnails->ReleaseThumbnail(Id);
		return Id;
	};

	const lcPartThumbnailId First = ThumbnailId(Removed.Get());
	const lcPartThumbnailId Second = ThumbnailId(Kept);
	QSignalSpy Resets(List, &QAbstractItemModel::modelReset);
	View->UpdateInUseCategory();
	QCOMPARE(Resets.size(), 0);
	QCOMPARE(View->GetCurrentPart(), Kept);

	const std::vector<std::unique_ptr<lcPiece>>& Pieces = Model->GetPieces();
	Model->EraserToolClicked(Pieces[0]->mPieceData.Get() == Removed.Get() ? Pieces[0].get() : Pieces[1].get());
	QCOMPARE(Resets.size(), 1);
	QCOMPARE(List->rowCount(), 1);
	QCOMPARE(List->GetPieceData(0), Kept);
	QCOMPARE(ThumbnailId(Kept), Second);
	QVERIFY(ThumbnailId(Removed.Get()) != First);

	Model->UndoAction();
	QCOMPARE(Resets.size(), 2);
	QCOMPARE(List->rowCount(), 2);
	QCOMPARE(List->GetPieceData(0), Removed.Get());
	QCOMPARE(ThumbnailId(Kept), Second);

	// A batch publishes visibility changes only on commit.
	QVERIFY(Model->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Model->SetPieceStep(*Pieces.front(), lcObjectPropertyId::PieceStepHide, 2));
	QCOMPARE(List->rowCount(), 2);
	Model->EndEdit("Set hide step");
	QCOMPARE(List->rowCount(), 1);
	Model->UndoAction();
	QCOMPARE(List->rowCount(), 2);
	Model->RedoAction();
	QCOMPARE(List->rowCount(), 1);
}

void lcModelInstanceTests::ThumbnailShading()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test thumbnail rendering.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcLoadDefaultColors(lcStudStyle::Plain);

	struct ScopedSettings
	{
		lcPreferences Preferences = lcGetPreferences();
		lcMainWindow* Window = gMainWindow;
		std::shared_ptr<Project> ActiveProject = gApplication->GetProject();
		~ScopedSettings()
		{
			lcGetPreferences() = Preferences;
			gMainWindow = Window;
			gApplication->SetProject(ActiveProject);
		}
	} Settings;
	gMainWindow = nullptr;
	lcGetPreferences().mShadingMode = lcShadingMode::Flat;
	lcGetPreferences().mThumbnailShadingMode = lcThumbnailShadingMode::UseViewShading;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("shading.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Shading\n4 4 -20 0 -20 20 0 -20 20 0 20 -20 0 20\n"
		"4 4 -20 0 -20 20 0 -20 20 -40 -20 -20 -40 -20\n"
		"4 4 20 0 -20 20 0 20 20 -40 20 20 -40 -20\n"
		"4 4 -20 -40 -20 -20 -40 20 20 -40 20 20 -40 -20\n"
		"2 24 -20 0 -20 20 0 -20\n");
	File.close();
	std::shared_ptr<Project> Owner = gApplication->CreateProject();
	QVERIFY(Owner->Load(File.fileName()));
	lcModel* Model = Owner->GetMainModel();
	Model->WaitForAssets();

	lcThumbnailManager Thumbnails(lcGetPiecesLibrary());
	const auto [Id, Flat] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QVERIFY(!Flat.isNull());
	const auto [SharedId, SharedFlat] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QCOMPARE(Id, SharedId);
	QCOMPARE(Flat.toImage(), SharedFlat.toImage());

	Thumbnails.ReleaseThumbnail(Id);
	Thumbnails.ReleaseThumbnail(SharedId);
	const auto [RedrawnId, Redrawn] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QVERIFY(RedrawnId != Id);
	QCOMPARE(Redrawn.toImage(), Flat.toImage());
	const auto [SmallId, Small] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 32, 1.0f);
	QVERIFY(SmallId != RedrawnId);
	QCOMPARE(Small.size(), QSize(32, 32));

	int ReadyCount = 0;
	int InvalidatedCount = 0;
	lcPartThumbnailId ReadyId = lcPartThumbnailId::Invalid;
	QPixmap ReadyPixmap;
	connect(&Thumbnails, &lcThumbnailManager::ThumbnailReady, this, [&](lcPartThumbnailId ThumbnailId, QPixmap Pixmap)
	{
		ReadyCount++;
		ReadyId = ThumbnailId;
		ReadyPixmap = Pixmap;
	});
	connect(&Thumbnails, &lcThumbnailManager::ThumbnailsInvalidated, this, [&InvalidatedCount]()
	{
		InvalidatedCount++;
	});

	lcGetPreferences().mThumbnailShadingMode = lcThumbnailShadingMode::DefaultLights;
	Thumbnails.RefreshThumbnails();
	QCOMPARE(InvalidatedCount, 1);
	QCOMPARE(ReadyCount, 0);
	const auto [LitId, LitPixmap] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QCOMPARE(ReadyCount, 1);
	QCOMPARE(ReadyId, LitId);
	QVERIFY(LitId != Id);
	const QImage Lit = LitPixmap.toImage();
	QCOMPARE(ReadyPixmap.toImage(), Lit);
	if (lcContext::SupportsDefaultLights())
		QVERIFY(Lit != Flat.toImage());
	QCOMPARE(lcGetPreferences().mShadingMode, lcShadingMode::Flat);

	// An explicit selector setting stays independent of subsequent main view changes.
	lcGetPreferences().mThumbnailShadingMode = lcThumbnailShadingMode::Flat;
	lcGetPreferences().mShadingMode = lcShadingMode::Wireframe;
	Thumbnails.RefreshThumbnails();
	QCOMPARE(InvalidatedCount, 2);
	QCOMPARE(ReadyCount, 1);
	const auto [FlatId, ExplicitFlat] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QCOMPARE(ExplicitFlat.toImage(), Flat.toImage());
	QCOMPARE(ReadyCount, 2);

	// Inherited wireframe falls back to flat shading for thumbnails.
	lcGetPreferences().mThumbnailShadingMode = lcThumbnailShadingMode::UseViewShading;
	Thumbnails.RefreshThumbnails();
	QCOMPARE(InvalidatedCount, 3);
	QCOMPARE(ReadyCount, 2);
	const auto [InheritedId, Inherited] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QCOMPARE(Inherited.toImage(), Flat.toImage());
	QCOMPARE(ReadyCount, 3);
	const auto [CachedId, Cached] = Thumbnails.RequestThumbnail(Model->GetPieceData(), gDefaultColor, 64, 1.0f);
	QCOMPARE(CachedId, InheritedId);
	QCOMPARE(Cached.toImage(), Flat.toImage());
	QCOMPARE(ReadyCount, 3);
	Thumbnails.ReleaseThumbnail(InheritedId);
	Thumbnails.ReleaseThumbnail(CachedId);

	// Both selectors drop stale pixmaps without losing selection or drawing offscreen items.
	gApplication->SetProject(Owner);
	lcMainWindow Window;
	lcPartSelectionWidget Docked(false, nullptr);
	lcPartSelectionWidget Popup(true, nullptr);
	const std::vector<std::pair<lcPieceData*, std::string>> Parts = { { Model->GetPieceData(), "Shading" } };
	Docked.SetCustomParts(Parts, gDefaultColor);
	Popup.SetCustomParts(Parts, gDefaultColor);
	lcPartSelectionListView* DockedView = Docked.findChild<lcPartSelectionListView*>();
	lcPartSelectionListView* PopupView = Popup.findChild<lcPartSelectionListView*>();
	QVERIFY(DockedView);
	QVERIFY(PopupView);
	lcPartSelectionListModel* DockedList = DockedView->GetListModel();
	lcPartSelectionListModel* PopupList = PopupView->GetListModel();
	for (lcPartSelectionListView* View : { DockedView, PopupView })
	{
		lcPartSelectionListModel* List = View->GetListModel();
		List->SetIconSize(64, 1.0f);
		View->setCurrentIndex(List->index(0, 0));
		List->RequestThumbnail(0);
		QVERIFY(!qvariant_cast<QPixmap>(List->data(List->index(0, 0), Qt::DecorationRole)).isNull());
	}

	lcThumbnailManager* SharedThumbnails = lcGetPiecesLibrary()->GetThumbnailManager();
	int SharedReadyCount = 0;
	QObject ReadyContext;
	connect(SharedThumbnails, &lcThumbnailManager::ThumbnailReady, &ReadyContext, [&SharedReadyCount](lcPartThumbnailId, QPixmap)
	{
		SharedReadyCount++;
	});
	lcGetPreferences().mThumbnailShadingMode = lcThumbnailShadingMode::Flat;
	SharedThumbnails->RefreshThumbnails();
	QCOMPARE(SharedReadyCount, 0);
	for (lcPartSelectionListView* View : { DockedView, PopupView })
	{
		lcPartSelectionListModel* List = View->GetListModel();
		QCOMPARE(View->currentIndex(), List->index(0, 0));
		QVERIFY(qvariant_cast<QPixmap>(List->data(List->index(0, 0), Qt::DecorationRole)).isNull());
	}
	DockedList->RequestThumbnail(0);
	QCOMPARE(SharedReadyCount, 1);
	PopupList->RequestThumbnail(0);
	QCOMPARE(SharedReadyCount, 1);
	QCOMPARE(qvariant_cast<QPixmap>(DockedList->data(DockedList->index(0, 0), Qt::DecorationRole)).toImage(), Flat.toImage());
	QCOMPARE(qvariant_cast<QPixmap>(PopupList->data(PopupList->index(0, 0), Qt::DecorationRole)).toImage(), Flat.toImage());

	// Color changes use the same lazy invalidation and retain the current selection.
	DockedList->ToggleColorLocked();
	DockedList->SetColorIndex(lcGetColorIndex(1));
	QCOMPARE(DockedList->GetColorIndex(), lcGetColorIndex(1));
	QCOMPARE(DockedView->currentIndex(), DockedList->index(0, 0));
	QCOMPARE(SharedReadyCount, 1);
	QVERIFY(qvariant_cast<QPixmap>(DockedList->data(DockedList->index(0, 0), Qt::DecorationRole)).isNull());
	QCOMPARE(qvariant_cast<QPixmap>(PopupList->data(PopupList->index(0, 0), Qt::DecorationRole)).toImage(), Flat.toImage());
	DockedList->RequestThumbnail(0);
	QCOMPARE(SharedReadyCount, 2);
}


void lcModelInstanceTests::TranslucentThumbnails_data()
{
	QTest::addColumn<int>("Samples");
	QTest::newRow("single-sample") << 0;
	QTest::newRow("multisample") << 4;
}

void lcModelInstanceTests::TranslucentThumbnails()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test thumbnail rendering.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcLoadDefaultColors(lcStudStyle::Plain);

	struct ScopedSettings
	{
		lcPreferences Preferences = lcGetPreferences();
		QPalette Palette = QApplication::palette();
		QSurfaceFormat Format = QSurfaceFormat::defaultFormat();
		lcMainWindow* Window = gMainWindow;
		~ScopedSettings()
		{
			lcGetPreferences() = Preferences;
			QApplication::setPalette(Palette);
			QSurfaceFormat::setDefaultFormat(Format);
			gMainWindow = Window;
		}
	} Settings;
	gMainWindow = nullptr;
	QFETCH(int, Samples);
	QSurfaceFormat Format = Settings.Format;
	Format.setSamples(Samples);
	QSurfaceFormat::setDefaultFormat(Format);

	lcGetPreferences().mShadingMode = lcShadingMode::Flat;
	lcGetPreferences().mDrawEdgeLines = false;
	lcGetPreferences().mDrawConditionalLines = false;

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QFile File(Directory.filePath("transparent.mpd"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 FILE transparent.ldr\n"
		"4 47 -20 0 -20 20 0 -20 20 0 20 -20 0 20\n"
		"4 47 -20 4 -20 20 4 -20 20 4 20 -20 4 20\n"
		"0 FILE inherited.ldr\n"
		"4 16 -20 0 -20 20 0 -20 20 0 20 -20 0 20\n"
		"4 16 -20 4 -20 20 4 -20 20 4 20 -20 4 20\n");
	File.close();
	Project Project;
	QVERIFY(Project.Load(File.fileName()));
	QCOMPARE(Project.GetModels().size(), size_t(2));

	for (const std::unique_ptr<lcModel>& Model : Project.GetModels())
	{
		Model->WaitForAssets();
		QVERIFY(Model->GetPieceData()->GetMesh());
		QImage Previous;

		for (int Background : { 48, 255 })
		{
			QPalette Palette = Settings.Palette;
			Palette.setColor(QPalette::Base, QColor(Background, Background, Background));
			QApplication::setPalette(Palette);
			lcThumbnailManager Thumbnails(lcGetPiecesLibrary());
			const int ColorIndex = Model.get() == Project.GetMainModel() ? lcGetColorIndex(4) : lcGetColorIndex(47);
			const auto [Id, Pixmap] = Thumbnails.RequestThumbnail(Model->GetPieceData(), ColorIndex, 64, 1.0f);
			QVERIFY(!Pixmap.isNull());
			const QImage Image = Pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
			int TranslucentPixels = 0;

			for (int y = 0; y < Image.height(); y++)
				for (int x = 0; x < Image.width(); x++)
				{
					const QRgb Pixel = Image.pixel(x, y);
					if (qAlpha(Pixel) > 100 && qAlpha(Pixel) < 240)
					{
						QVERIFY(qRed(Pixel) > 245 && qGreen(Pixel) > 245 && qBlue(Pixel) > 245);
						TranslucentPixels++;
					}
				}

			QVERIFY(TranslucentPixels > 100);
			if (!Previous.isNull())
				QCOMPARE(Image, Previous);
			Previous = Image;
			Thumbnails.ReleaseThumbnail(Id);
		}
	}

	// Compare tile assembly with framebuffer readback, then force a partial final tile.
	lcView View(lcViewType::PartsList, Project.GetMainModel());
	View.SetOffscreenContext();
	View.MakeCurrent();
	for (const QSize Size : { QSize(64, 64), QSize(2051, 64) })
	{
		View.SetSize(Size.width(), Size.height());
		View.ZoomExtents(lcGeometryBoundsMode::AvailableOnly, false);
		lcRenderTarget Target;
		QVERIFY(Target.Initialize(Size.width(), Size.height()));
		const QImage Image = View.RenderToImage(Target, nullptr);
		QCOMPARE(Image.size(), Size);
		QCOMPARE(Image.format(), QImage::Format_ARGB32_Premultiplied);
		QCOMPARE(Image.pixel(0, 0), QRgb(0));
		QCOMPARE(Image.pixel(Size.width() - 1, Size.height() - 1), QRgb(0));
		const QImage Straight = Image.convertToFormat(QImage::Format_ARGB32);
		int TranslucentPixels = 0;
		for (int y = 0; y < Straight.height(); y++)
			for (int x = 0; x < Straight.width(); x++)
			{
				const QRgb Pixel = Straight.pixel(x, y);
				if (qAlpha(Pixel) > 100 && qAlpha(Pixel) < 240)
				{
					QVERIFY(qRed(Pixel) > 245 && qGreen(Pixel) > 245 && qBlue(Pixel) > 245);
					TranslucentPixels++;
				}
			}
		QVERIFY(TranslucentPixels > 100);
		if (Size.width() == 64)
			QCOMPARE(Image, Target.ReadFramebuffer().convertToFormat(QImage::Format_ARGB32_Premultiplied));
	}

	// Instruction backgrounds retain their color and alpha; mode changes replace them.
	for (int Alpha : { 0, 128, 255 })
	{
		View.SetBackgroundOptions({ lcBackgroundMode::CustomColor, LC_RGBA(200, 100, 50, Alpha) });
		lcRenderTarget Target;
		QVERIFY(Target.Initialize(64, 64));
		const QImage Image = View.RenderToImage(Target, nullptr);
		QVERIFY(!Image.isNull());
		const QRgb Pixel = Image.pixel(0, 0);
		QCOMPARE(qAlpha(Pixel), Alpha);
		QVERIFY(qAbs(qRed(Pixel) - qRound(200.0 * Alpha / 255.0)) <= 1);
		QVERIFY(qAbs(qGreen(Pixel) - qRound(100.0 * Alpha / 255.0)) <= 1);
		QVERIFY(qAbs(qBlue(Pixel) - qRound(50.0 * Alpha / 255.0)) <= 1);

		View.SetBackgroundOptions({ lcBackgroundMode::Transparent });
		const QImage Transparent = View.RenderToImage(Target, nullptr);
		QVERIFY(!Transparent.isNull());
		QCOMPARE(Transparent.pixel(0, 0), QRgb(0));
	}

	View.SetBackgroundOptions({ lcBackgroundMode::CustomColor, LC_RGBA(200, 100, 50, 128) });
	View.SetBackgroundOptions({ lcBackgroundMode::Opaque });
	for (bool Gradient : { false, true })
	{
		lcGetPreferences().mBackgroundGradient = Gradient;
		lcRenderTarget Target;
		QVERIFY(Target.Initialize(64, 64));
		const QImage Image = View.RenderToImage(Target, nullptr);
		QVERIFY(!Image.isNull());
		QCOMPARE(qAlpha(Image.pixel(0, 0)), 255);
	}

	lcModel PartsModel(QString(), nullptr, true);
	PartsModel.SetPreviewPieceData(Project.GetMainModel()->GetPieceData(), lcGetColorIndex(4));
	const lcResult<QImage> PartsImage = PartsModel.GetPartsListImage(128, 1, LC_RGBA(48, 48, 48, 255), QFont(), Qt::transparent, false);
	QVERIFY(PartsImage);
	QVERIFY(!PartsImage.value().isNull());
	int BrightPixels = 0;
	for (int y = 0; y < PartsImage.value().height(); y++)
		for (int x = 0; x < PartsImage.value().width(); x++)
		{
			const QRgb Pixel = PartsImage.value().pixel(x, y);
			QVERIFY(qRed(Pixel) >= 48 && qGreen(Pixel) >= 48 && qBlue(Pixel) >= 48);
			if (qRed(Pixel) > 100)
				BrightPixels++;
		}
	QVERIFY2(BrightPixels > 10, qPrintable(QString("Only %1 bright pixels in %2x%3 parts list").arg(BrightPixels).arg(PartsImage.value().width()).arg(PartsImage.value().height())));
}

void lcModelInstanceTests::TextureDecalAlpha()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test decal alpha.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcContext Context;
	Context.SetOffscreenContext();
	Context.MakeCurrent();
	Context.SetDefaultState();
	Context.SetWorldMatrix(lcMatrix44Identity());
	Context.SetViewMatrix(lcMatrix44Identity());
	Context.SetProjectionMatrix(lcMatrix44Identity());
	Context.EnableDepthTest(false);

	QOpenGLFramebufferObject Framebuffer(8, 8);
	QVERIFY(Framebuffer.isValid());
	QVERIFY(Framebuffer.bind());
	Context.SetViewport(0, 0, 8, 8);
	const quint32 Normal = lcPackNormal(lcVector3(0, 0, 1));
	const lcVertexTextured Vertices[] =
	{
		{ lcVector3(-1, -1, 0), Normal, lcVector2(0, 0) },
		{ lcVector3(3, -1, 0), Normal, lcVector2(2, 0) },
		{ lcVector3(-1, 3, 0), Normal, lcVector2(0, 2) }
	};
	Context.SetVertexBufferPointer(Vertices);
	Context.SetVertexFormat(0, 3, 1, 2, 0, true);

	for (int TexelAlpha : { 0, 128, 255 })
	{
		QImage Image(2, 2, QImage::Format_RGBA8888);
		Image.fill(QColor(0, 0, 255, TexelAlpha));
		lcTexture Texture;
		Texture.SetImage(Image, LC_TEXTURE_POINT);
		Texture.Upload(&Context);
		QVERIFY(Texture.IsReady());
		Context.BindTexture2D(&Texture);

		for (int MaterialAlpha : { 0, 128, 255 })
			for (lcMaterialType Material : { lcMaterialType::UnlitTextureDecal, lcMaterialType::FakeLitTextureDecal })
				for (bool Blend : { false, true })
				{
					const float TextureAlpha = TexelAlpha / 255.0f;
					const float BaseAlpha = MaterialAlpha / 255.0f;
					const float Alpha = TextureAlpha + BaseAlpha * (1.0f - TextureAlpha);
					Context.ClearColorAndDepth(lcVector4(0, 0, 0, 0));
					Context.SetMaterial(Material);
					Context.SetColor(1, 0, 0, BaseAlpha);
					Context.EnableColorBlend(Blend);
					Context.DrawPrimitives(GL_TRIANGLES, 0, 3);
					quint8 Pixel[4] = {};
					Context.glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, Pixel);
					QVERIFY(qAbs(int(Pixel[3]) - qRound(Alpha * 255)) <= 1);
					if (Material == lcMaterialType::UnlitTextureDecal && Alpha > 0.0f)
					{
						const float Scale = Blend ? 255.0f : 255.0f / Alpha;
						QVERIFY(qAbs(int(Pixel[0]) - qRound(BaseAlpha * (1.0f - TextureAlpha) * Scale)) <= 1);
						QCOMPARE(Pixel[1], quint8(0));
						QVERIFY(qAbs(int(Pixel[2]) - qRound(TextureAlpha * Scale)) <= 1);
					}
				}

		Context.ClearTexture2D();
	}
	Context.ClearResources();
}

void lcModelInstanceTests::TextureMipmaps()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test uploaded mipmaps.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcContext Context;
	Context.SetOffscreenContext();
	Context.MakeCurrent();
	Context.SetDefaultState();
	QOpenGLFramebufferObject Framebuffer(4, 4);
	QVERIFY(Framebuffer.isValid());
	QVERIFY(Framebuffer.bind());

	for (QImage::Format Format : { QImage::Format_RGBA8888, QImage::Format_RGB888, QImage::Format_Alpha8 })
		for (const QSize Size : { QSize(4, 4), QSize(4, 1), QSize(1, 4) })
		{
			QImage Image(Size, Format);
			for (int y = 0; y < Size.height(); y++)
				for (int x = 0; x < Size.width(); x++)
				{
					const bool Opaque = (x + y) % 2 == 0;
					if (Format == QImage::Format_Alpha8)
						Image.scanLine(y)[x] = Opaque ? 255 : 0;
					else if (Format == QImage::Format_RGBA8888)
						Image.setPixel(x, y, Opaque ? qRgba(255, 0, 0, 255) : qRgba(0, 0, 255, 0));
					else
						Image.setPixel(x, y, qRgb(255, 0, 0));
				}

			lcTexture Texture;
			Texture.SetImage(Image, LC_TEXTURE_MIPMAPS);
			Texture.Upload(&Context);
			QVERIFY(Texture.IsReady());

			// Sample the uploaded 1x1 mip through the production decal shader.
			QVERIFY(Framebuffer.bind());
			Context.SetViewport(0, 0, 1, 1);
			Context.SetWorldMatrix(lcMatrix44Identity());
			Context.SetViewMatrix(lcMatrix44Identity());
			Context.SetProjectionMatrix(lcMatrix44Identity());
			Context.EnableDepthTest(false);
			Context.EnableColorBlend(false);
			Context.SetMaterial(lcMaterialType::UnlitTextureDecal);
			Context.SetColor(0, 0, 0, 0);
			Context.BindTexture2D(&Texture);
			const float Vertices[] = { -1, -1, 0, 0, 3, -1, 2, 0, -1, 3, 0, 2 };
			Context.SetVertexBufferPointer(Vertices);
			Context.SetVertexFormat(0, 2, 0, 2, 0, false);
			Context.DrawPrimitives(GL_TRIANGLES, 0, 3);
			quint8 Pixel[4] = {};
			Context.glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, Pixel);
			QVERIFY(qAbs(int(Pixel[3]) - (Format == QImage::Format_RGB888 ? 255 : 128)) <= 1);
			if (Format != QImage::Format_Alpha8)
			{
				QCOMPARE(Pixel[0], quint8(255));
				QCOMPARE(Pixel[1], quint8(0));
				QCOMPARE(Pixel[2], quint8(0));
			}
			Context.ClearTexture2D();
		}
	Context.ClearResources();
}

void lcModelInstanceTests::CommandLineBackground_data()
{
	QTest::addColumn<QStringList>("Arguments");
	QTest::addColumn<bool>("Valid");
	QTest::addColumn<int>("Mode");
	QTest::addColumn<quint32>("Top");
	QTest::addColumn<quint32>("Bottom");
	const auto Row = [](const char* Name, const QStringList& Arguments, bool Valid, lcBackgroundMode Mode, quint32 Top, quint32 Bottom)
	{
		QTest::newRow(Name) << Arguments << Valid << int(Mode) << Top << Bottom;
	};
	Row("default-png", { "-i", "out.png" }, true, lcBackgroundMode::Transparent, 0, 0);
	Row("default-jpeg", { "-i", "out.jpg" }, true, lcBackgroundMode::CustomColor, LC_RGBA(255, 255, 255, 255), 0);
	Row("default-extensionless", { "-i", "out" }, true, lcBackgroundMode::Transparent, 0, 0);
	Row("transparent", { "--background", "transparent", "-i", "out.png" }, true, lcBackgroundMode::Transparent, 0, 0);
	Row("rgb", { "-i", "out.png", "--background", "#123456" }, true, lcBackgroundMode::CustomColor, LC_RGBA(0x12, 0x34, 0x56, 255), 0);
	Row("rgba", { "-i", "out.png", "--background", "#12345678" }, true, lcBackgroundMode::CustomColor, LC_RGBA(0x12, 0x34, 0x56, 0x78), 0);
	Row("gradient", { "-i", "out.png", "--background-gradient", "#FF000080", "#0000FF00" }, true, lcBackgroundMode::CustomGradient, LC_RGBA(255, 0, 0, 128), LC_RGBA(0, 0, 255, 0));
	Row("gradient-transparent", { "-i", "out.png", "--background-gradient", "#12345678", "transparent" }, true, lcBackgroundMode::CustomGradient, LC_RGBA(0x12, 0x34, 0x56, 0x78), 0);
	Row("bare-rgb", { "-i", "out.png", "--background", "123456" }, true, lcBackgroundMode::CustomColor, LC_RGBA(0x12, 0x34, 0x56, 255), 0);
	Row("bare-rgba", { "-i", "out.png", "--background", "12345678" }, true, lcBackgroundMode::CustomColor, LC_RGBA(0x12, 0x34, 0x56, 0x78), 0);
	Row("bare-gradient", { "-i", "out.png", "--background-gradient", "FF000080", "0000FF00" }, true, lcBackgroundMode::CustomGradient, LC_RGBA(255, 0, 0, 128), LC_RGBA(0, 0, 255, 0));
	Row("jpeg-opaque", { "-i", "out.jpg", "--background", "#102030FF" }, true, lcBackgroundMode::CustomColor, LC_RGBA(16, 32, 48, 255), 0);
	Row("jpeg-gradient", { "-i", "out.jpg", "--background-gradient", "#102030", "#405060" }, true, lcBackgroundMode::CustomGradient, LC_RGBA(16, 32, 48, 255), LC_RGBA(64, 80, 96, 255));
	const std::vector<std::pair<const char*, QStringList>> Invalid =
	{
		{ "missing-color", { "-i", "out.png", "--background" } },
		{ "missing-bottom", { "-i", "out.png", "--background-gradient", "#123456" } },
		{ "missing-both", { "-i", "out.png", "--background-gradient" } },
		{ "empty-color", { "-i", "out.png", "--background", "" } },
		{ "short-color", { "-i", "out.png", "--background", "#123" } },
		{ "named-color", { "-i", "out.png", "--background", "red" } },
		{ "invalid-hex", { "-i", "out.png", "--background", "#12345G" } },
		{ "invalid-bottom", { "-i", "out.png", "--background-gradient", "#123456", "bad" } },
		{ "duplicate", { "-i", "out.png", "--background", "transparent", "--background", "#123456" } },
		{ "conflicting", { "-i", "out.png", "--background", "transparent", "--background-gradient", "#123456", "#654321" } },
		{ "repeated-gradient", { "-i", "out.png", "--background-gradient", "#123456", "#654321", "--background-gradient", "#000000", "#FFFFFF" } },
		{ "jpeg-transparent", { "-i", "out.jpg", "--background", "transparent" } },
		{ "jpeg-translucent", { "-i", "out.jpg", "--background", "#FFFFFF80" } },
		{ "jpeg-alpha-gradient", { "-i", "out.jpg", "--background-gradient", "#FFFFFF", "#00000080" } },
		{ "without-image", { "--background", "transparent" } },
		{ "unsupported-format", { "-i", "out.not-an-image" } }
	};
	for (const auto& [Name, Arguments] : Invalid)
		Row(Name, Arguments, false, lcBackgroundMode::Default, 0, 0);
}

void lcModelInstanceTests::CommandLineBackground()
{
	QFETCH(QStringList, Arguments);
	QFETCH(bool, Valid);
	QFETCH(int, Mode);
	QFETCH(quint32, Top);
	QFETCH(quint32, Bottom);
	QTemporaryFile Model;
	QVERIFY(Model.open());
	Arguments.prepend(Model.fileName());
	Arguments.prepend("leocad");
	const lcCommandLineOptions Options(Arguments);
	QCOMPARE(Options.mParseOK, Valid);
	if (Valid)
	{
		QCOMPARE(int(Options.mImageBackground.Mode), Mode);
		QCOMPARE(Options.mImageBackground.Color, Top);
		QCOMPARE(Options.mImageBackground.GradientBottomColor, Bottom);
	}
	else
		QVERIFY(!Options.mStdErr.isEmpty());
}

void lcModelInstanceTests::CommandLineOptions()
{
	const lcCommandLineOptions Empty(QStringList{});
	QVERIFY(Empty.mParseOK);
	QVERIFY(!Empty.mExit);
	QVERIFY(!Empty.mSaveImage);
	QVERIFY(!Empty.HasExportRequest());
	for (const QString& Option : { QStringLiteral("--image"), QStringLiteral("--export-wavefront"), QStringLiteral("--export-3ds"),
		QStringLiteral("--export-collada"), QStringLiteral("--export-csv"), QStringLiteral("--export-html") })
		QVERIFY(lcCommandLineOptions({ QStringLiteral("leocad"), Option }).HasExportRequest());
	QCOMPARE(Empty.GetExportFileName(QStringLiteral("/tmp/model"), QStringLiteral("obj")), QStringLiteral("/tmp/model.obj"));
	QCOMPARE(Empty.GetExportFileName(QStringLiteral("/tmp/model.ldr"), QStringLiteral("obj")), QStringLiteral("/tmp/model.obj"));
	QCOMPARE(Empty.GetExportFileName(QStringLiteral("/tmp/model.OBJ"), QStringLiteral("obj")), QStringLiteral("/tmp/model.OBJ"));
	QCOMPARE(lcCommandLineOptions::GetImageFrameName(QStringLiteral("/tmp/model"), false), QStringLiteral("/tmp/model"));
	QCOMPARE(lcCommandLineOptions::GetImageFrameName(QStringLiteral("/tmp/model"), true).arg(1, 2, 10, QLatin1Char('0')), QStringLiteral("/tmp/model01"));
	QCOMPARE(lcCommandLineOptions::GetImageFrameName(QStringLiteral("/tmp/model."), true).arg(1, 2, 10, QLatin1Char('0')), QStringLiteral("/tmp/model01."));
	QCOMPARE(lcCommandLineOptions::GetImageFrameName(QStringLiteral("/tmp/model.png"), true).arg(2, 2, 10, QLatin1Char('0')), QStringLiteral("/tmp/model02.png"));
	QVERIFY(!Empty.mSetFoV && !Empty.mSetZPlanes && !Empty.mSetFadeStepsColor && !Empty.mSetHighlightColor);

	const lcCommandLineOptions Camera({ "leocad", "--fov", "45", "--zplanes", "2", "300", "--fade-steps-color", "transparent", "--highlight-color", "transparent" });
	QVERIFY(Camera.mParseOK);
	QVERIFY(Camera.mSetFoV && Camera.mSetZPlanes && Camera.mSetFadeStepsColor && Camera.mSetHighlightColor);
	QCOMPARE(Camera.mFoV, 45.0f);
	QCOMPARE(Camera.mZPlanes[0], 2.0f);
	QCOMPARE(Camera.mZPlanes[1], 300.0f);
	QCOMPARE(Camera.mFadeStepsColor, quint32(0));
	QCOMPARE(Camera.mHighlightColor, quint32(0));

	const lcCommandLineOptions Invalid({ "leocad", "--fov", "45", "--fov", "bad", "--zplanes", "2", "300", "--zplanes", "bad", "4" });
	QVERIFY(!Invalid.mParseOK);
	QVERIFY(!Invalid.mSetFoV && !Invalid.mSetZPlanes);

	const lcCommandLineOptions Help({ "leocad", "--help" });
	QVERIFY(Help.mParseOK);
	QVERIFY(Help.mExit);
	QVERIFY(Help.mStdOut.contains("--background-gradient"));

	QTemporaryFile Model;
	QVERIFY(Model.open());
	QTemporaryDir MissingDirectory;
	QVERIFY(MissingDirectory.isValid());
	const QString MissingPath = MissingDirectory.filePath("missing.ldr");
	for (const QStringList& Arguments : {
		QStringList{ "leocad", MissingPath },
		QStringList{ "leocad", "--export-csv", "out.csv", MissingPath },
		QStringList{ "leocad", MissingPath, "--export-csv", "out.csv" },
		QStringList{ "leocad", Model.fileName(), MissingPath } })
	{
		const lcCommandLineOptions MissingInput(Arguments);
		QVERIFY(MissingInput.mParseOK);
		QCOMPARE(MissingInput.mProjectName, MissingPath);
		QVERIFY(MissingInput.mStdErr.isEmpty());
	}
	const lcCommandLineOptions Image({ "leocad", Model.fileName(), "-i", "out.png",
		"--width", "123", "--height", "456", "--aa-samples", "4", "--stud-style", "3", "--viewpoint", "front" });
	QVERIFY(Image.mParseOK);
	QVERIFY(Image.mSaveImage);
	QVERIFY(Image.HasExportRequest());
	const QString ModelSuffix = QFileInfo(Model.fileName()).suffix();
	const QString ModelBase = ModelSuffix.isEmpty() ? Model.fileName() : Model.fileName().left(Model.fileName().length() - ModelSuffix.length() - 1);
	QCOMPARE(Image.GetExportFileName(QString(), QStringLiteral("csv")), ModelBase + QStringLiteral(".csv"));
	QCOMPARE(Image.mImageWidth, 123);
	QCOMPARE(Image.mImageHeight, 456);
	QCOMPARE(Image.mAASamples, 4);
	QCOMPARE(int(Image.mStudStyle), 3);
	QCOMPARE(Image.mViewpoint, lcViewpoint::Front);
}

void lcModelInstanceTests::CommandLineParsing_data()
{
	QTest::addColumn<QStringList>("Arguments");
	QTest::addColumn<bool>("Valid");
	QTest::addColumn<QString>("Message");
	QTest::newRow("image-range") << QStringList{ "-w", "64", "-h", "32", "--from", "1", "--to", "2" } << true << QString();
	QTest::newRow("negative-camera-angles") << QStringList{ "--camera-angles", "-30", "45", "--orthographic" } << true << QString();
	QTest::newRow("fade-color") << QStringList{ "--fade-steps-color", "#11223380" } << true << QString();
	QTest::newRow("optional-export-name") << QStringList{ "--export-wavefront", "--width", "160" } << true << QString();
	QTest::newRow("camera-precedence") << QStringList{ "--camera", "Camera", "--viewpoint", "front" } << true << QString("--viewpoint is ignored when --camera is set.");
	QTest::newRow("missing-integer") << QStringList{ "--width" } << false << QString("Not enough parameters for the '--width' option.");
	QTest::newRow("invalid-integer") << QStringList{ "--width", "0" } << false << QString("Invalid parameter value");
	QTest::newRow("invalid-step") << QStringList{ "--from", "0" } << false << QString("Invalid parameter value");
	QTest::newRow("invalid-float") << QStringList{ "--line-width", "bad" } << false << QString("Invalid parameter value");
	QTest::newRow("missing-array") << QStringList{ "--camera-angles", "30" } << false << QString("Not enough parameters");
	QTest::newRow("invalid-camera") << QStringList{ "--camera-position", "0", "0", "0", "0", "0", "0", "0", "1", "0" } << false << QString("camera position is too close");
	QTest::newRow("invalid-clipping") << QStringList{ "--zplanes", "2", "1" } << false << QString("1 <= <near> < <far>");
	QTest::newRow("invalid-color") << QStringList{ "--highlight-color", "not-a-color" } << false << QString("Invalid color");
	QTest::newRow("invalid-shading") << QStringList{ "--shading", "unknown" } << false << QString("Invalid parameter value");
	QTest::newRow("invalid-samples") << QStringList{ "--aa-samples", "3" } << false << QString("Invalid parameter value");
	QTest::newRow("unknown-option") << QStringList{ "--unknown" } << false << QString("Unknown option");
}

void lcModelInstanceTests::CommandLineParsing()
{
	QFETCH(QStringList, Arguments);
	QFETCH(bool, Valid);
	QFETCH(QString, Message);
	QTemporaryFile Model;
	QVERIFY(Model.open());
	Arguments.prepend(Model.fileName());
	Arguments.prepend("leocad");
	const lcCommandLineOptions Options(Arguments);
	QCOMPARE(Options.mParseOK, Valid);
	if (!Message.isEmpty())
		QVERIFY(Options.mStdErr.contains(Message));
	if (Options.mSaveWavefront)
	{
		QVERIFY(Options.mSaveWavefrontName.isEmpty());
		QCOMPARE(Options.mImageWidth, 160);
	}
	if (Options.mSetFadeStepsColor)
		QCOMPARE(Options.mFadeStepsColor, LC_RGBA(0x11, 0x22, 0x33, 0x80));
}

void lcModelInstanceTests::CommandLineColors_data()
{
	QTest::addColumn<QString>("Input");
	QTest::addColumn<bool>("Valid");
	QTest::addColumn<quint32>("Expected");
	QTest::newRow("rgb") << QString("#123456") << true << LC_RGBA(0x12, 0x34, 0x56, 255);
	QTest::newRow("rgba") << QString("#12345678") << true << LC_RGBA(0x12, 0x34, 0x56, 0x78);
	QTest::newRow("lowercase") << QString("#abcdef80") << true << LC_RGBA(0xab, 0xcd, 0xef, 0x80);
	QTest::newRow("zero-alpha") << QString("#12345600") << true << LC_RGBA(0x12, 0x34, 0x56, 0);
	QTest::newRow("bare-rgb") << QString("123456") << true << LC_RGBA(0x12, 0x34, 0x56, 255);
	QTest::newRow("bare-rgba") << QString("12345678") << true << LC_RGBA(0x12, 0x34, 0x56, 0x78);
	QTest::newRow("bare-lowercase") << QString("abcdef80") << true << LC_RGBA(0xab, 0xcd, 0xef, 0x80);
	QTest::newRow("bare-zero-alpha") << QString("12345600") << true << LC_RGBA(0x12, 0x34, 0x56, 0);
	QTest::newRow("transparent") << QString("transparent") << true << quint32(0);
	QTest::newRow("transparent-case") << QString("TRANSPARENT") << true << quint32(0);
	for (const QString& Input : { QString(), QString("red"), QString("#123"), QString("#12345G"),
		QString("#123456789"), QString("#123456789ABC"), QString("#12345678 "),
		QString("123"), QString("1234567"), QString("12345G"), QString("0x123456"), QString("##123456"), QString("123456\n") })
		QTest::newRow(qPrintable("invalid-" + Input)) << Input << false << quint32(0);
}

void lcModelInstanceTests::CommandLineColors()
{
	QFETCH(QString, Input);
	QFETCH(bool, Valid);
	QFETCH(quint32, Expected);
	const std::pair<const char*, quint32 lcCommandLineOptions::*> Options[] =
	{
		{ "--fade-steps-color", &lcCommandLineOptions::mFadeStepsColor },
		{ "--highlight-color", &lcCommandLineOptions::mHighlightColor },
		{ "--stud-cylinder-color", &lcCommandLineOptions::mStudCylinderColor },
		{ "-scc", &lcCommandLineOptions::mStudCylinderColor },
		{ "--edge-color", &lcCommandLineOptions::mPartEdgeColor },
		{ "-ec", &lcCommandLineOptions::mPartEdgeColor },
		{ "--black-edge-color", &lcCommandLineOptions::mBlackEdgeColor },
		{ "-bec", &lcCommandLineOptions::mBlackEdgeColor },
		{ "--dark-edge-color", &lcCommandLineOptions::mDarkEdgeColor },
		{ "-dec", &lcCommandLineOptions::mDarkEdgeColor }
	};
	for (const auto& [Option, Member] : Options)
	{
		const lcCommandLineOptions Parsed({ "leocad", "--stud-style", "6", Option, Input });
		QCOMPARE(Parsed.mParseOK, Valid);
		if (Valid)
			QCOMPARE(Parsed.*Member, Expected);
		else
			QVERIFY(Parsed.mStdErr.contains("Invalid color"));
	}
}

void lcModelInstanceTests::CommandLineColorValidation_data()
{
	QTest::addColumn<bool>("Automatic");
	QTest::addColumn<int>("SavedStyle");
	QTest::addColumn<bool>("OverridesEnabled");
	QTest::addColumn<QStringList>("Arguments");
	QTest::addColumn<int>("Warnings");
	QTest::addColumn<QString>("Message");
	const QString RequiresAuto = "requires automatic edge colors";
	const QString RequiresStyle = "requires a high contrast stud style";
	const QString Precedence = "Automatic edge colors take precedence";
	const auto Row = [](const char* Name, bool Automatic, int SavedStyle, bool Enabled, const QStringList& Arguments, int Warnings, const QString& Message)
	{
		QTest::newRow(Name) << Automatic << SavedStyle << Enabled << Arguments << Warnings << Message;
	};
	Row("inherited-combination-no-warning", true, 6, true, {}, 0, {});
	Row("contrast-default-inactive", false, 0, true, { "--color-contrast", "0.5" }, 1, RequiresAuto);
	Row("contrast-changed-inactive", false, 0, true, { "--color-contrast", "0.8" }, 1, RequiresAuto);
	Row("contrast-inherited-auto", true, 0, true, { "--color-contrast", "0.5" }, 0, {});
	Row("contrast-cli-auto", false, 0, true, { "--color-contrast", "0.5", "--automate-edge-color" }, 0, {});
	Row("contrast-high-contrast-only", false, 6, true, { "--color-contrast", "0.5" }, 1, RequiresAuto);
	Row("threshold-cli-high-contrast", false, 0, true, { "--stud-style", "6", "--light-dark-value", "0.8" }, 0, {});
	Row("threshold-inherited-high-contrast", false, 6, true, { "--light-dark-value", "0.5" }, 0, {});
	Row("threshold-overridden-style", false, 6, true, { "--stud-style", "0", "--light-dark-value", "0.5" }, 1, "requires automatic edge colors or a high contrast stud style");
	Row("threshold-auto", true, 0, true, { "--light-dark-value", "0.5" }, 0, {});
	Row("threshold-neither-mode", false, 0, true, { "--light-dark-value", "0.5" }, 1, "requires automatic edge colors or a high contrast stud style");
	Row("saved-style-does-not-suppress-warning", false, 6, true, { "--stud-style", "0", "--edge-color", "#123456" }, 1, RequiresStyle);
	Row("edge-cli-high-contrast", false, 0, true, { "--stud-style", "6", "--edge-color", "#123456" }, 0, {});
	Row("edge-enables-saved-disabled", false, 6, false, { "--edge-color", "#123456" }, 0, {});
	Row("edge-alias-enables-after-disable", false, 6, true, { "--disable-edge-color", "-ec", "#123456" }, 0, {});
	Row("edge-disable-after-color", false, 6, false, { "--edge-color", "#123456", "--disable-edge-color" }, 0, {});
	Row("cylinder-enables", false, 6, false, { "--stud-cylinder-color", "#123456" }, 0, {});
	Row("cylinder-disable-last", false, 6, false, { "-scc", "#123456", "-nscc" }, 0, {});
	Row("black-enables", false, 6, false, { "--black-edge-color", "#123456" }, 0, {});
	Row("black-disable-last", false, 6, false, { "-bec", "#123456", "-nbec" }, 0, {});
	Row("dark-enables", false, 6, false, { "--dark-edge-color", "#123456" }, 0, {});
	Row("dark-disable-last", false, 6, false, { "-dec", "#123456", "-ndec" }, 0, {});
	Row("manual-edge-under-auto", true, 6, true, { "--edge-color", "#123456" }, 1, Precedence);
	Row("manual-edge-cli-auto", false, 6, true, { "--edge-color", "#123456", "--automate-edge-color" }, 1, Precedence);
	Row("cylinder-under-auto", true, 6, true, { "--stud-cylinder-color", "#010203" }, 0, {});
	Row("disable-cylinder-under-auto", true, 6, true, { "--disable-stud-cylinder-color" }, 0, {});
	Row("same-cylinder-color-inactive", false, 0, true, { "--stud-cylinder-color", "#1B2A34" }, 1, RequiresStyle);
	Row("already-disabled-cylinder-inactive", false, 0, false, { "--disable-stud-cylinder-color" }, 1, RequiresStyle);
	Row("same-edge-color-inactive", false, 0, true, { "--edge-color", "#000000" }, 1, RequiresStyle);
	Row("already-disabled-edge-inactive", false, 0, false, { "--disable-edge-color" }, 1, RequiresStyle);
	Row("already-disabled-black-inactive", false, 0, false, { "--disable-black-edge-color" }, 1, RequiresStyle);
	Row("already-disabled-dark-inactive", false, 0, false, { "--disable-dark-edge-color" }, 1, RequiresStyle);
	Row("black-under-auto", true, 6, true, { "--black-edge-color", "#FFFFFF" }, 1, Precedence);
	Row("dark-under-auto", true, 6, true, { "--dark-edge-color", "#1B2A34" }, 1, Precedence);
	Row("only-edge-warning-with-cylinder", true, 6, true, { "--stud-cylinder-color", "#010203", "--edge-color", "#000000" }, 1, "'--edge-color'");
	Row("repeated-edge-warning-once", false, 0, true, { "--edge-color", "#000000", "--edge-color", "#123456" }, 1, RequiresStyle);
	Row("alias-preserved", false, 0, true, { "-ec", "#000000" }, 1, "'-ec'");
}

void lcModelInstanceTests::CommandLineColorValidation()
{
	QFETCH(bool, Automatic);
	QFETCH(int, SavedStyle);
	QFETCH(bool, OverridesEnabled);
	QFETCH(QStringList, Arguments);
	QFETCH(int, Warnings);
	QFETCH(QString, Message);
	struct ScopedProfile
	{
		std::map<QString, QVariant> Values;
		ScopedProfile()
		{
			QSettings Settings;
			const QStringList Keys = { "StudStyle", "AutomateEdgeColor", "PartEdgeContrast", "PartColorValueLDIndex",
				"StudCylinderColorEnabled", "StudCylinderColor", "PartEdgeColorEnabled", "PartEdgeColor",
				"BlackEdgeColorEnabled", "BlackEdgeColor", "DarkEdgeColorEnabled", "DarkEdgeColor" };
			for (const QString& Key : Keys)
				Values.emplace("Settings/" + Key, Settings.value("Settings/" + Key));
		}
		~ScopedProfile()
		{
			QSettings Settings;
			for (const auto& [Key, Value] : Values)
			{
				if (Value.isValid())
					Settings.setValue(Key, Value);
				else
					Settings.remove(Key);
			}
		}
	} Profile;
	lcSetProfileStudStyle(static_cast<lcStudStyle>(SavedStyle));
	lcSetProfileInt(LC_PROFILE_AUTOMATE_EDGE_COLOR, Automatic);
	lcSetProfileFloat(LC_PROFILE_PART_EDGE_CONTRAST, 0.5f);
	lcSetProfileFloat(LC_PROFILE_PART_COLOR_VALUE_LD_INDEX, 0.5f);
	lcSetProfileInt(LC_PROFILE_STUD_CYLINDER_COLOR_ENABLED, OverridesEnabled);
	lcSetProfileInt(LC_PROFILE_PART_EDGE_COLOR_ENABLED, OverridesEnabled);
	lcSetProfileInt(LC_PROFILE_BLACK_EDGE_COLOR_ENABLED, OverridesEnabled);
	lcSetProfileInt(LC_PROFILE_DARK_EDGE_COLOR_ENABLED, OverridesEnabled);
	lcSetProfileUInt(LC_PROFILE_STUD_CYLINDER_COLOR, LC_RGBA(27, 42, 52, 255));
	lcSetProfileUInt(LC_PROFILE_PART_EDGE_COLOR, LC_RGBA(0, 0, 0, 255));
	lcSetProfileUInt(LC_PROFILE_BLACK_EDGE_COLOR, LC_RGBA(255, 255, 255, 255));
	lcSetProfileUInt(LC_PROFILE_DARK_EDGE_COLOR, LC_RGBA(27, 42, 52, 255));
	Arguments.prepend("leocad");
	const lcCommandLineOptions Options(Arguments);
	QVERIFY(Options.mParseOK);
	const QByteArray TestName = QTest::currentDataTag();
	if (TestName == "edge-enables-saved-disabled" || TestName == "edge-alias-enables-after-disable")
		QVERIFY(Options.mPartEdgeColorEnabled);
	else if (TestName == "edge-disable-after-color")
		QVERIFY(!Options.mPartEdgeColorEnabled);
	else if (TestName == "cylinder-enables" || TestName == "cylinder-disable-last")
		QCOMPARE(Options.mStudCylinderColorEnabled, TestName == "cylinder-enables");
	else if (TestName == "black-enables" || TestName == "black-disable-last")
		QCOMPARE(Options.mBlackEdgeColorEnabled, TestName == "black-enables");
	else if (TestName == "dark-enables" || TestName == "dark-disable-last")
		QCOMPARE(Options.mDarkEdgeColorEnabled, TestName == "dark-enables");
	QCOMPARE(Options.mStdErr.count(QLatin1Char('\n')), Warnings);
	if (!Message.isEmpty())
		QVERIFY2(Options.mStdErr.contains(Message), qPrintable(Options.mStdErr));
	if (Options.mAutomateEdgeColor && lcIsHighContrast(Options.mStudStyle))
		QVERIFY(!Options.mStdErr.contains("stud-cylinder-color"));
}

void lcModelInstanceTests::GradientBackground()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test gradient backgrounds.");
	QVERIFY(lcContext::InitializeRenderer(true));
	lcModel Model(QString(), nullptr, true);
	lcView View(lcViewType::PartsList, &Model);
	View.SetOffscreenContext();
	View.MakeCurrent();
	lcBackgroundOptions Background;
	Background.Mode = lcBackgroundMode::CustomGradient;
	Background.Color = LC_RGBA(255, 0, 0, 128);
	Background.GradientBottomColor = LC_RGBA(0, 0, 255, 0);
	View.SetBackgroundOptions(Background);
	for (const QSize Size : { QSize(32, 32), QSize(32, 3072), QSize(2051, 2053) })
	{
		lcRenderTarget Target;
		QVERIFY(Target.Initialize(Size.width(), Size.height()));
		const QImage Image = View.RenderToImage(Target, nullptr);
		QCOMPARE(Image.size(), Size);
		for (int y = 0; y < Size.height(); y++)
		{
			const QRgb Pixel = Image.pixel(0, y);
			const int ExpectedAlpha = qRound(128.0 * (1.0 - (y + 0.5) / Size.height()));
			QVERIFY(qAbs(qAlpha(Pixel) - ExpectedAlpha) <= 2);
			QVERIFY(qAbs(qRed(Pixel) - ExpectedAlpha) <= 2);
			QCOMPARE(qGreen(Pixel), 0);
			QCOMPARE(qBlue(Pixel), 0); // A transparent blue endpoint must not tint the gradient.
			QCOMPARE(Image.pixel(Size.width() - 1, y), Pixel);
		}
		QByteArray Data;
		QBuffer Buffer(&Data);
		QVERIFY(Buffer.open(QIODevice::WriteOnly));
		QVERIFY(Image.save(&Buffer, "PNG"));
		const QImage Reloaded = QImage::fromData(Data, "PNG");
		QVERIFY(qAbs(qAlpha(Reloaded.pixel(0, Size.height() / 2)) - 64) <= 3);
		QVERIFY(qRed(Reloaded.pixel(0, Size.height() / 2)) > 245);
		QCOMPARE(qBlue(Reloaded.pixel(0, Size.height() / 2)), 0);
	}

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	View.SetBackgroundOptions({ lcBackgroundMode::CustomColor, LC_RGBA(255, 255, 255, 255) });
	View.SetSize(32, 32);
	const QString JPEGPath = Directory.filePath("opaque.jpg");
	QVERIFY(View.SaveStepImages(JPEGPath, false, 1, 1, {}));
	QCOMPARE(QImageReader::imageFormat(JPEGPath), QByteArray("jpeg"));
	const QImage JPEG(JPEGPath);
	QVERIFY(!JPEG.isNull());
	QVERIFY(!JPEG.hasAlphaChannel());
	QCOMPARE(JPEG.pixelColor(0, 0), QColor(Qt::white));
	const QString Frame = lcCommandLineOptions::GetImageFrameName(Directory.filePath("model"), true);
	const QString FirstFrame = Directory.filePath("model01");
	const QString SecondFrame = Directory.filePath("model02");
	QStringList SavedFrames;
	QVERIFY(View.SaveStepImages(Frame, true, 1, 2, [&](const QString& Path)
	{
		SavedFrames.append(Path);
		QVERIFY(QFile::exists(Path));
		View.SetBackgroundOptions({ lcBackgroundMode::CustomColor, LC_RGBA(0, 0, 255, 255) });
	}));
	QCOMPARE(SavedFrames, (QStringList{ FirstFrame, SecondFrame }));
	QCOMPARE(QImageReader::imageFormat(FirstFrame), QByteArray("png"));
	QCOMPARE(QImageReader::imageFormat(SecondFrame), QByteArray("png"));
	QCOMPARE(QImage(FirstFrame).pixelColor(0, 0), QColor(Qt::white));
	QCOMPARE(QImage(SecondFrame).pixelColor(0, 0), QColor(Qt::blue));

	QVERIFY(QDir().mkpath(Directory.filePath("blocked-02.png")));
	SavedFrames.clear();
	QVERIFY(!View.SaveStepImages(Directory.filePath("blocked-%1.png"), true, 1, 2, [&](const QString& Path) { SavedFrames.append(Path); }));
	const QString WrittenFrame = Directory.filePath("blocked-01.png");
	QCOMPARE(SavedFrames, QStringList{ WrittenFrame });
	QVERIFY(QFile::exists(WrittenFrame));

	// Model exports accept the same options, including color and gradient alpha.
	for (const lcBackgroundOptions& OutputBackground : { Background,
		lcBackgroundOptions{ lcBackgroundMode::CustomColor, LC_RGBA(200, 100, 50, 128) },
		lcBackgroundOptions{ lcBackgroundMode::Transparent }, lcBackgroundOptions{ lcBackgroundMode::Opaque } })
	{
		const QString Path = Directory.filePath(QString("model-%1.png").arg(int(OutputBackground.Mode)));
		QVERIFY(Model.SaveStepImages(Path, false, 32, 32, 1, 1, OutputBackground, nullptr));
		const QImage Image(Path);
		QVERIFY(!Image.isNull());
		const QColor Color = Image.pixelColor(0, 16);
		if (OutputBackground.Mode == lcBackgroundMode::CustomGradient)
		{
			QVERIFY(qAbs(Color.alpha() - 62) <= 2);
			QVERIFY(Color.red() > 245);
			QCOMPARE(Color.blue(), 0);
		}
		else if (OutputBackground.Mode == lcBackgroundMode::CustomColor)
			QCOMPARE(Color.alpha(), 128);
		else if (OutputBackground.Mode == lcBackgroundMode::Transparent)
			QCOMPARE(Color.alpha(), 0);
		else
			QCOMPARE(Color.alpha(), 255);
	}
}

void lcModelInstanceTests::RenderTargetPreservesViewAndGLState()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test render targets.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcModel Model(QString(), nullptr, true);
	lcView View(lcViewType::PartsList, &Model);
	View.SetOffscreenContext();
	View.SetBackgroundOptions({ lcBackgroundMode::CustomColor, LC_RGBA(200, 100, 50, 128) });

	const QSize Size(2051, 73);
	View.SetSize(Size.width(), Size.height());
	const lcMatrix44 ViewportProjection = View.GetProjectionMatrix();
	QOpenGLContext* RenderContext = QOpenGLContext::currentContext();
	QVERIFY(RenderContext);
	QOpenGLFramebufferObject DrawFramebuffer(32, 32);
	QOpenGLFramebufferObject ReadFramebuffer(32, 32);
	QVERIFY(DrawFramebuffer.bind());
	QVERIFY(ReadFramebuffer.isValid());

	QOpenGLFunctions* Functions = RenderContext->functions();
	const bool SeparateFramebuffers = QOpenGLFramebufferObject::hasOpenGLFramebufferBlit();
	const GLenum DrawBinding = SeparateFramebuffers ? GL_DRAW_FRAMEBUFFER_BINDING : GL_FRAMEBUFFER_BINDING;

	if (SeparateFramebuffers)
		Functions->glBindFramebuffer(GL_READ_FRAMEBUFFER, ReadFramebuffer.handle());

	const std::array<GLint, 4> OriginalViewport{ 2, 3, 11, 17 };
	Functions->glViewport(OriginalViewport[0], OriginalViewport[1], OriginalViewport[2], OriginalViewport[3]);

	const auto CheckRenderState = [&]()
	{
		QCOMPARE(QOpenGLContext::currentContext(), RenderContext);
		GLint Framebuffer = 0;
		Functions->glGetIntegerv(DrawBinding, &Framebuffer);
		QCOMPARE(static_cast<GLuint>(Framebuffer), DrawFramebuffer.handle());

		if (SeparateFramebuffers)
		{
			Functions->glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &Framebuffer);
			QCOMPARE(static_cast<GLuint>(Framebuffer), ReadFramebuffer.handle());
		}

		std::array<GLint, 4> Viewport;
		Functions->glGetIntegerv(GL_VIEWPORT, Viewport.data());
		QVERIFY(Viewport == OriginalViewport);
	};

	lcRenderTarget Target;
	QVERIFY(Target.Initialize(Size.width(), Size.height()));
	QVERIFY(Target.GetTileColumnCount() > 1);
	CheckRenderState();
	const QImage Image = View.RenderToImage(Target, nullptr);
	QCOMPARE(Image.size(), Size);
	QCOMPARE(qAlpha(Image.pixel(Size.width() - 1, Size.height() - 1)), 128);
	CheckRenderState();

	for (int Iteration = 0; Iteration < 2; Iteration++)
	{
		QCOMPARE(View.GetStepImage(1), Image);
		QCOMPARE(View.GetStepImage(2), Image);
		QCOMPARE(QSize(View.GetWidth(), View.GetHeight()), Size);
		QVERIFY(View.GetProjectionMatrix() == ViewportProjection);
		CheckRenderState();
	}

	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());
	QVERIFY(View.SaveStepImages(Directory.filePath("frame-%1.png"), true, 1, 2, [&](const QString&) { CheckRenderState(); }));
	CheckRenderState();

	const QScopedValueRollback<lcMainWindow*> WithoutWindow(gMainWindow, nullptr);
	View.SetSize(0, Size.height());
	QVERIFY(View.GetStepImage(1).isNull());
	QCOMPARE(QSize(View.GetWidth(), View.GetHeight()), QSize(0, Size.height()));
	CheckRenderState();

	const lcScopedGLContextState GLState;
	QOpenGLContext CallerContext;
	CallerContext.setFormat(RenderContext->format());
	QVERIFY(CallerContext.create());
	QOffscreenSurface CallerSurface;
	CallerSurface.setFormat(CallerContext.format());
	CallerSurface.create();
	QVERIFY(CallerContext.makeCurrent(&CallerSurface));
	QOpenGLFramebufferObject CallerFramebuffer(16, 16);
	QVERIFY(CallerFramebuffer.bind());

	QCOMPARE(View.RenderToImage(Target, nullptr), Image);
	QCOMPARE(QOpenGLContext::currentContext(), &CallerContext);
	QCOMPARE(CallerContext.surface(), static_cast<QSurface*>(&CallerSurface));
	GLint Framebuffer = 0;
	CallerContext.functions()->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &Framebuffer);
	QCOMPARE(static_cast<GLuint>(Framebuffer), CallerFramebuffer.handle());

	lcRenderTarget CallerTarget;
	QVERIFY(CallerTarget.Initialize(32, 32));
	QVERIFY(View.RenderToImage(CallerTarget, nullptr).isNull());
	QCOMPARE(QOpenGLContext::currentContext(), &CallerContext);
	CallerContext.functions()->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &Framebuffer);
	QCOMPARE(static_cast<GLuint>(Framebuffer), CallerFramebuffer.handle());

	CallerContext.doneCurrent();
	QCOMPARE(View.RenderToImage(Target, nullptr), Image);
	QVERIFY(!QOpenGLContext::currentContext());
}

void lcModelInstanceTests::RenderTargetValidatesTiles()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test tile readback.");

	QVERIFY(lcContext::InitializeRenderer(true));
	lcModel Model(QString(), nullptr, true);
	lcView View(lcViewType::PartsList, &Model);
	View.SetOffscreenContext();
	View.SetBackgroundOptions({ lcBackgroundMode::Transparent });

	const QSize Size(2051, 2053);
	lcRenderTarget Target;
	QVERIFY(Target.Initialize(Size.width(), Size.height()));
	const QImage OriginalImage = View.RenderToImage(Target, nullptr);
	QCOMPARE(OriginalImage.size(), Size);

	const QSize FramebufferSize = Target.GetTile(0, 0).size();
	QVERIFY(FramebufferSize.width() < Size.width());
	QVERIFY(FramebufferSize.height() < Size.height());
	QRect OverflowingExtent;
	OverflowingExtent.setCoords(0, 0, std::numeric_limits<int>::max(), std::numeric_limits<int>::max());

	const QRect InvalidTiles[] =
	{
		QRect(), QRect(1, 1, -1, 2), QRect(1, 1, 2, 0),
		QRect(-1, 0, 2, 2), QRect(0, -1, 2, 2),
		QRect(Size.width() - 1, 0, 2, 1), QRect(0, Size.height() - 1, 1, 2),
		QRect(0, 0, FramebufferSize.width() + 1, 1), QRect(0, 0, 1, FramebufferSize.height() + 1),
		OverflowingExtent
	};

	const lcScopedGLContextState GLState;
	QVERIFY(Target.Bind());
	lcContext* Context = View.mContext;
	Context->SetDefaultState();
	Context->ClearColorAndDepth(lcVector4(0, 0, 1, 1));

	for (const QRect& Tile : InvalidTiles)
	{
		QVERIFY(!Target.ReadTile(Tile));
		QCOMPARE(Target.GetImage(), OriginalImage);
	}

	const QRect PartialEdge(Size.width() - 3, Size.height() - 5, 3, 5);
	QVERIFY(Target.ReadTile(PartialEdge));
	QImage Expected = OriginalImage;

	for (int Y = 0; Y < PartialEdge.height(); Y++)
		for (int X = PartialEdge.x(); X < Size.width(); X++)
			Expected.setPixel(X, Y, qRgb(0, 0, 255));

	QCOMPARE(Target.GetImage(), Expected);
}

void lcModelInstanceTests::InterfaceTransforms()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test interface drawing.");

	const lcResult<void> Renderer = lcContext::InitializeRenderer(true);
	QVERIFY(Renderer.has_value());

	lcModelInstanceTestContext Context;
	Context.SetOffscreenContext();
	Context.MakeCurrent();
	Context.SetDefaultState();

	QOpenGLFramebufferObject Framebuffer(64, 64, QOpenGLFramebufferObject::CombinedDepthStencil);
	QVERIFY(Framebuffer.isValid());
	QVERIFY(Framebuffer.bind());
	Context.SetViewport(0, 0, 64, 64);

	lcPiece Instance(nullptr);
	lcScene Scene;
	Scene.Begin(lcCameraParameters());
	Scene.SetDrawInterface(true);

	const lcMatrix44 ParentTransform = lcMul(lcMatrix44RotationZ(LC_PI / 2.0f), lcMatrix44Translation(lcVector3(400, -200, 50)));
	Scene.SetModelEditingPath({ &Instance }, ParentTransform);

	lcCamera Camera(false, lcVector3(20, 30, 40), lcVector3(50, 60, 0));
	Camera.SetSelected(true);
	Camera.DrawInterface(&Context, Scene);

	lcMatrix44 CameraMatrix = lcMatrix44AffineInverse(Camera.mWorldView);
	CameraMatrix.SetTranslation(Camera.GetSectionPosition(LC_CAMERA_SECTION_POSITION));
	QVERIFY(Context.GetWorldMatrix() == lcMul(CameraMatrix, ParentTransform));

	for (lcLightType Type : { lcLightType::Point, lcLightType::Spot, lcLightType::Directional, lcLightType::Area })
	{
		lcLight Light(lcVector3(20, 30, 40), Type);
		Light.SetSelected(true);
		Light.DrawInterface(&Context, Scene);
		QVERIFY(Context.GetWorldMatrix() == lcMul(Light.GetWorldMatrix(), ParentTransform));
	}

	Scene.SetModelEditingPath({}, lcMatrix44Identity());
	Camera.DrawInterface(&Context, Scene);
	QVERIFY(Context.GetWorldMatrix() == CameraMatrix);

	lcLight Light(lcVector3(20, 30, 40), lcLightType::Point);
	Light.DrawInterface(&Context, Scene);
	QVERIFY(Context.GetWorldMatrix() == Light.GetWorldMatrix());

	Scene.End();
	QVERIFY(Framebuffer.release());
}

void lcModelInstanceTests::ProjectOperations_data()
{
	QTest::addColumn<bool>("Gui");
	QTest::newRow("without-window") << false;
	QTest::newRow("with-window") << true;
}

void lcModelInstanceTests::ProjectOperations()
{
	QFETCH(bool, Gui);
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	struct RestoreDirectory
	{
		QString Path = QDir::currentPath();
		~RestoreDirectory() { QDir::setCurrent(Path); }
	} Restore;

	const QDir Root(QDir(Directory.path()).canonicalPath());
	QVERIFY(Root.mkdir("first"));
	QVERIFY(Root.mkdir("second"));
	QVERIFY(Root.mkdir("decoy"));
	const QString Name = QStringLiteral("\u6a21\u578b.mpd");
	const QString Copy = QStringLiteral("copy.mpd");
	const QByteArray Contents = "0 FILE Main.ldr\n0 Main\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 local.ldr\n0 FILE Sub.ldr\n0 Child\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 local.ldr\n";
	const auto Write = [](const QString& Path, const QByteArray& Data)
	{
		QFile File(Path);
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};
	const auto Read = [](const QString& Path)
	{
		QFile File(Path);
		return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
	};
	const auto Success = [](const lcResult<bool>& Result)
	{
		if (!Result)
			qWarning() << Result.error();

		return Result && Result.value();
	};

	const QDir First(Root.filePath("first"));
	const QDir Second(Root.filePath("second"));
	const QDir Decoy(Root.filePath("decoy"));
	QVERIFY(Write(First.filePath(Name), Contents));
	QVERIFY(Write(Second.filePath(Name), Contents));
	QVERIFY(Write(First.filePath("local.ldr"), "0 First asset\n"));
	QVERIFY(Write(Second.filePath("local.ldr"), "0 Second asset\n"));
	QVERIFY(Write(Decoy.filePath(Name), "original decoy"));
	QVERIFY(Write(Decoy.filePath(Copy), "copy decoy"));
	QVERIFY(Write(Second.filePath("invalid.ldr"), "0 !DATA data.bin\n0 !: YQ==\n"));

	lcLoadDefaultColors(lcStudStyle::Plain);
	lcScopedTestProject RestoreProject(nullptr);
	class TestWindow : public lcMainWindow
	{
	public:
		using lcMainWindow::mAssetUpdateScheduled;
	};
	std::unique_ptr<TestWindow> Window;

	if (Gui)
	{
		Window = std::make_unique<TestWindow>();
		Window->CreateWidgets();
	}

	const lcResult<std::shared_ptr<Project>> FirstLoad = gApplication->LoadProject(First.filePath(Name));
	QVERIFY(FirstLoad);
	const std::shared_ptr<Project> A = FirstLoad.value();
	QVERIFY(Success(gApplication->ActivateProject(A)));
	lcModel* Main = A->GetMainModel();
	lcPiece* Piece = Main->GetPieces().front().get();

	if (Gui)
		QTRY_VERIFY(!Window->mAssetUpdateScheduled);

	// A cancelled write leaves the model and the active window untouched.
	QVERIFY(Main->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(Main->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(1), lcModelHistoryEditMerge::None));
	Main->CancelEdit();
	QCOMPARE(Piece->GetColorCode(), 4u);
	QVERIFY(!A->IsModified());

	if (Gui)
		QVERIFY(!Window->mAssetUpdateScheduled);

	QVERIFY(Main->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(!Main->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(A->HasActiveBatchEdit());
	QVERIFY(!gApplication->SaveProject(A));
	QVERIFY(!gApplication->ReloadProject(A));
	QVERIFY(!gApplication->ReplaceProject(A, First.filePath(Name)));
	QVERIFY(Main->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(14), lcModelHistoryEditMerge::None));

	if (Gui)
		QVERIFY(!Window->mAssetUpdateScheduled);

	Main->EndEdit("Recolor");
	QVERIFY(!A->HasActiveBatchEdit());
	QCOMPARE(Piece->GetColorCode(), 14u);

	if (Gui)
	{
		QVERIFY(Window->mAssetUpdateScheduled);
		QTRY_VERIFY(!Window->mAssetUpdateScheduled);
	}

	Main->UndoAction();
	QCOMPARE(Piece->GetColorCode(), 4u);

	// UI writes still merge. An open property editor owns its history until it
	// commits or cancels, and a script must not discard that pending edit.
	Main->BeginPropertyEdit(lcObjectPropertyId::PieceColor, static_cast<uint32_t>(Piece->GetId()));
	QVERIFY(Main->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(1), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(!Main->BeginEdit(lcEditMode::Batch, std::nullopt));
	QVERIFY(!Main->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(2), lcModelHistoryEditMerge::None));
	QCOMPARE(Piece->GetColorCode(), 1u);
	Main->EndPropertyEdit(lcObjectPropertyId::PieceColor, false);
	QCOMPARE(Piece->GetColorCode(), 4u);
	QVERIFY(!A->IsModified());

	QVERIFY(Main->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(1), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(Main->SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceColor, lcGetColorIndex(2), lcModelHistoryEditMerge::PropertiesEdit));
	Main->UndoAction();
	QCOMPARE(Piece->GetColorCode(), 4u);
	QVERIFY(!A->IsModified());
	Main->RedoAction();
	QCOMPARE(Piece->GetColorCode(), 2u);
	QVERIFY(A->IsModified());
	const quint64 History = Main->GetCurrentHistoryRevision();
	const QByteArray Layout = Gui ? Window->GetTabLayout() : QByteArray();
	const QString Title = Gui ? Window->windowFilePath() : QString();
	const std::array<QString, 4> Recent = Gui ? Window->GetRecentFiles() : std::array<QString, 4>();
	QVERIFY(A->IsWatchingFile());
	QVERIFY(!A->Close());
	QVERIFY(Success(gApplication->ActivateProject(A)));

	int Dialogs = 0;
	QTimer Guard;
	connect(&Guard, &QTimer::timeout, [&]()
	{
		if (QDialog* Dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
		{
			Dialogs++;
			Dialog->reject();
		}
	});
	Guard.start(10);

	if (Gui)
		QTRY_VERIFY(!Window->mAssetUpdateScheduled);

	QVERIFY(!gApplication->LoadProject(QString()));
	QVERIFY(!gApplication->LoadProject(QStringLiteral("bad\0name")));
	QVERIFY(!gApplication->LoadProject(Second.filePath("invalid.ldr")));
	const std::shared_ptr<Project> Empty = gApplication->CreateProject();
	QVERIFY(!gApplication->SaveProject(Empty));
	QVERIFY(Empty->Close());
	QVERIFY(QDir::setCurrent(Second.path()));
	const lcResult<std::shared_ptr<Project>> Loaded = gApplication->LoadProject(Name);
	QVERIFY(Loaded);
	const std::shared_ptr<Project> B = Loaded.value();
	const std::shared_ptr<Project> Alias = B;
	QVERIFY(!B->IsWatchingFile());
	QCOMPARE(B->GetFileName(), Second.filePath(Name));
	QVERIFY(QDir::setCurrent(Decoy.path()));
	lcModel* Original = B->GetMainModel();
	lcPieceData* Local = Original->GetPieces().front()->mPieceData.Get();
	QVERIFY(Local != Piece->mPieceData.Get());
	QVERIFY(Local->IsProject() && Piece->mPieceData->IsProject());
	QCOMPARE(Local->GetProject()->GetFileName(), Second.filePath("local.ldr"));
	QCOMPARE(Piece->mPieceData->GetProject()->GetFileName(), First.filePath("local.ldr"));
	B->SetActiveModel(1, true);
	QCOMPARE(B->GetActiveModel(), B->GetModels()[1].get());
	QVERIFY(Original->SetObjectsProperty({ Original->GetPieces().front().get() }, lcObjectPropertyId::PieceColor, lcGetColorIndex(1), lcModelHistoryEditMerge::PropertiesEdit));
	QVERIFY(B->IsModified());
	Original->UndoAction();
	QVERIFY(!B->IsModified());
	Original->RedoAction();
	QVERIFY(B->IsModified());
	Original->SetDescription("edited after relative open");
	QVERIFY(!gApplication->ReplaceProject(B, Second.filePath(Name)));
	QVERIFY(!gApplication->SaveProjectAs(B, Second.filePath("absent/failed.ldr")));
	QVERIFY(!gApplication->SaveProjectAs(B, "bad.LCD"));
	QVERIFY(B->IsModified());
	QCOMPARE(B->GetFileName(), Second.filePath(Name));
	QVERIFY(Success(gApplication->SaveProject(B)));
	QVERIFY(Read(Second.filePath(Name)).contains("edited after relative open"));
	QCOMPARE(Read(Decoy.filePath(Name)), QByteArray("original decoy"));
	QVERIFY(!gApplication->ReplaceProject(B, Second.filePath("invalid.ldr")));
	QCOMPARE(Alias->GetMainModel(), Original);
	QCOMPARE(Alias->GetActiveModel(), B->GetModels()[1].get());
	QVERIFY(QDir::setCurrent(Second.path()));
	QVERIFY(Success(gApplication->ReplaceProject(Alias, Name)));
	QVERIFY(QDir::setCurrent(Decoy.path()));
	QVERIFY(B->GetMainModel() != Original);
	QCOMPARE(B->GetActiveModel(), B->GetMainModel());
	lcModel* Replaced = B->GetMainModel();
	Replaced->SetDescription("edited after relative replacement");
	QVERIFY(Success(gApplication->SaveProject(B)));
	QVERIFY(Read(Second.filePath(Name)).contains("edited after relative replacement"));
	QCOMPARE(Read(Decoy.filePath(Name)), QByteArray("original decoy"));
	QVERIFY(QDir::setCurrent(First.path()));
	QVERIFY(Success(gApplication->SaveProjectAs(Alias, Copy)));
	QVERIFY(QDir::setCurrent(Decoy.path()));
	QCOMPARE(B->GetFileName(), First.filePath(Copy));
	QCOMPARE(B->GetMainModel(), Replaced);
	Local = Replaced->GetPieces().front()->mPieceData.Get();
	QVERIFY(Local->IsProject());
	QCOMPARE(Local->GetProject()->GetFileName(), First.filePath("local.ldr"));
	QVERIFY(Local != Piece->mPieceData.Get());
	Replaced->SetDescription("edited after relative save as");
	QVERIFY(Success(gApplication->SaveProject(B)));
	QVERIFY(Read(First.filePath(Copy)).contains("edited after relative save as"));
	QCOMPARE(Read(Decoy.filePath(Copy)), QByteArray("copy decoy"));
	QVERIFY(!B->IsWatchingFile());
	B->MarkAsModified();
	QVERIFY(B->Close());
	QVERIFY(Alias->IsClosed() && !Alias->GetMainModel() && !Alias->GetActiveModel());
	QVERIFY(Alias->GetModels().empty() && !Alias->IsWatchingFile());
	QVERIFY(Alias->Close());
	QVERIFY(!gApplication->SaveProject(Alias));
	QVERIFY(!gApplication->SaveProjectAs(B, Copy));
	QVERIFY(!gApplication->ReplaceProject(Alias, Name));
	QVERIFY(!gApplication->ActivateProject(B));
	if (Gui)
		QVERIFY(!Window->mAssetUpdateScheduled);

	QCOMPARE(Dialogs, 0);
	QCOMPARE(lcGetActiveProject(), A.get());
	QCOMPARE(A->GetActiveModel(), Main);
	QCOMPARE(Main->GetCurrentHistoryRevision(), History);
	QVERIFY(A->IsModified() && A->IsWatchingFile());
	QCOMPARE(Read(First.filePath(Name)), Contents);

	if (Gui)
	{
		QCOMPARE(Window->GetTabLayout(), Layout);
		QCOMPARE(Window->windowFilePath(), Title);
		QVERIFY(Window->isWindowModified());
		QVERIFY(Window->GetRecentFiles() == Recent);
		QCOMPARE(Recent.front(), First.filePath(Name));
	}
	else
	{
		QVERIFY(!gApplication->ActivateProject(gApplication->CreateProject()));
		QVERIFY(!gApplication->ReplaceProject(A, Second.filePath(Name)));
	}

	Guard.stop();

	if (Gui)
	{
		// Editing a different model affects the project, but the editor still undoes Main.
		const QString UndoText = Window->mActions[LC_EDIT_UNDO]->text();
		lcModel* Child = A->GetModels()[1].get();
		Child->InsertStepAction(1);
		QVERIFY(Child->IsModified());
		QCOMPARE(Window->mActions[LC_EDIT_UNDO]->text(), UndoText);
		Child->UndoAction();
		QCOMPARE(Window->mActions[LC_EDIT_UNDO]->text(), UndoText);
		QVERIFY(!Window->mActions[LC_EDIT_REDO]->isEnabled());

		// Leave the outgoing project owned only by the application.
		{
			const lcResult<std::shared_ptr<Project>> Temporary = gApplication->LoadProject(Second.filePath(Name));
			QVERIFY(Temporary);
			gApplication->SetProject(Temporary.value());
			Window->SetInsertPieceData(Temporary.value()->GetModels()[1]->GetPieceData());
			QVERIFY(Window->GetInsertPieceData());
		}
		gApplication->SetProject(A);
		QVERIFY(!Window->GetInsertPieceData());
	}
}

void lcModelInstanceTests::ProjectWatcherSwitch()
{
	struct RestoreDialogs
	{
		bool NonNative = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
		~RestoreDialogs() { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, NonNative); }
	} Restore;

	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QTemporaryDir Directory;
	const QString First = Directory.filePath("first.ldr");
	const QString Second = Directory.filePath("second.ldr");
	const auto Write = [](const QString& Path, const QByteArray& Data)
	{
		QFile File(Path);
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};
	QVERIFY(Write(First, "0 First\n"));
	QVERIFY(Write(Second, "0 Second\n"));

	lcLoadDefaultColors(lcStudStyle::Plain);
	lcScopedTestProject RestoreProject(nullptr);
	lcMainWindow Window;
	Window.CreateWidgets();
	const lcResult<std::shared_ptr<Project>> A = gApplication->LoadProject(First);
	const lcResult<std::shared_ptr<Project>> B = gApplication->LoadProject(Second);
	QVERIFY(A && B);
	gApplication->SetProject(A.value());
	QVERIFY(Write(First, "0 Changed A\n"));
	QVERIFY(Write(Second, "0 Changed B\n"));

	QPointer<QMessageBox> FirstPrompt;
	QTimer Responder;
	int Questions = 0;
	connect(&Responder, &QTimer::timeout, [&]()
	{
		QMessageBox* Box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());

		if (!Box)
			return;

		if (Box == FirstPrompt)
		{
			if (Questions == 2)
				Box->button(QMessageBox::No)->click();

			return;
		}

		Questions++;

		if (Questions == 1)
		{
			FirstPrompt = Box;
			gApplication->SetProject(B.value());
			QTimer::singleShot(2000, Box, &QDialog::reject);
			return;
		}

		Box->button(QMessageBox::No)->click();
	});
	Responder.start(10);

	QTRY_VERIFY(B.value()->IsModified());
	QCOMPARE(Questions, 2);
	QVERIFY(!B.value()->HasFileChangedOnDisk());
	QVERIFY(A.value()->HasFileChangedOnDisk());
	gApplication->SetProject(A.value());
	QTRY_VERIFY(A.value()->IsModified());
	QCOMPARE(Questions, 3);
	QVERIFY(!A.value()->HasFileChangedOnDisk());
}

void lcModelInstanceTests::ProjectSynthNotifications()
{
	class TestWindow : public lcMainWindow
	{
	public:
		using lcMainWindow::mAssetUpdateScheduled;
	};

	QTemporaryDir Directory;
	QVERIFY(QDir(Directory.path()).mkpath("parts"));
	QVERIFY(QDir(Directory.path()).mkpath("p"));
	QFile Part(Directory.filePath("parts/73590a.dat"));
	QVERIFY(Part.open(QIODevice::WriteOnly));
	Part.write("0 Flexible hose\n3 16 0 0 0 1 0 0 0 1 0\n");
	Part.close();
	QFile File(Directory.filePath("model.ldr"));
	QVERIFY(File.open(QIODevice::WriteOnly));
	File.write("0 Model\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 73590a.dat\n");
	File.close();

	lcScopedTestProject RestoreProject(nullptr);
	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	QVERIFY(Library->Load(Directory.path(), false, false));
	TestWindow Window;
	Window.CreateWidgets();
	const lcResult<std::shared_ptr<Project>> A = gApplication->LoadProject(File.fileName());
	const lcResult<std::shared_ptr<Project>> B = gApplication->LoadProject(File.fileName());
	QVERIFY(A && B);
	gApplication->SetProject(A.value());
	const std::vector<lcPiece*> Active = A.value()->GetRequiredSynthPieces();
	const std::vector<lcPiece*> Background = B.value()->GetRequiredSynthPieces();
	QCOMPARE(Active.size(), size_t(1));
	QCOMPARE(Background.size(), size_t(1));
	QCOMPARE(Active.front()->mPieceData.Get(), Background.front()->mPieceData.Get());
	A.value()->GetMainModel()->WaitForAssets();
	B.value()->GetMainModel()->WaitForAssets();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);
	QTRY_VERIFY(!Window.mAssetUpdateScheduled);

	std::vector<const lcPiece*> Settled;
	connect(Library, &lcPiecesLibrary::GeneratedMeshSettled, &Window, [&](const lcPiece* Piece) { Settled.push_back(Piece); });
	for (lcPiece* Piece : { Background.front(), Active.front() })
	{
		Piece->SetControlPoints(Piece->GetControlPoints());
		QVERIFY(Piece->IsGeneratedMeshPending());
		Library->WaitForSynthMeshes({ Piece });
		QVERIFY(!Piece->IsGeneratedMeshPending());
		QVERIFY(!Window.mAssetUpdateScheduled);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::User + 1);
		QCOMPARE(Settled.size(), size_t(1));
		QCOMPARE(Settled.front(), Piece);
		QCOMPARE(Window.mAssetUpdateScheduled, Piece == Active.front());
		Settled.clear();
	}
}

void lcModelInstanceTests::ProjectPrompts()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	struct RestoreSettings
	{
		QString Path = QDir::currentPath();
		bool NonNative = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
		~RestoreSettings()
		{
			QDir::setCurrent(Path);
			QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, NonNative);
		}
	} Restore;

	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	const QDir Root(QDir(Directory.path()).canonicalPath());
	QVERIFY(Root.mkdir("other"));
	QVERIFY(QDir::setCurrent(Root.path()));
	const QString First = Root.filePath("first.ldr");
	const QString Second = Root.filePath("second.ldr");
	const QString Unexpected = Root.filePath("unexpected.ldr");
	const auto Write = [](const QString& Path, const QByteArray& Data)
	{
		QFile File(Path);
		return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
	};
	const auto Read = [](const QString& Path)
	{
		QFile File(Path);
		return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
	};
	const auto Success = [](const lcResult<bool>& Result) { return Result && Result.value(); };
	const auto Cancelled = [](const lcResult<bool>& Result) { return Result && !Result.value(); };
	QVERIFY(Write(First, "0 First\n"));
	QVERIFY(Write(Second, "0 Second\n"));
	QVERIFY(Write(Root.filePath("other/second.ldr"), "0 Decoy\n"));

	lcLoadDefaultColors(lcStudStyle::Plain);
	lcScopedTestProject RestoreProject(nullptr);
	lcMainWindow Window;
	Window.CreateWidgets();
	const lcResult<std::shared_ptr<Project>> FirstLoad = gApplication->LoadProject(First);
	const lcResult<std::shared_ptr<Project>> SecondLoad = gApplication->LoadProject(Second);
	QVERIFY(FirstLoad && SecondLoad);
	const std::shared_ptr<Project> A = FirstLoad.value();
	const std::shared_ptr<Project> B = SecondLoad.value();
	QVERIFY(Success(gApplication->ActivateProject(A)));
	A->GetMainModel()->SetDescription("Unsaved");
	A->MarkAsModified();
	const QByteArray Layout = Window.GetTabLayout();
	const std::array<QString, 4> Recent = Window.GetRecentFiles();
	lcModel* Original = A->GetMainModel();

	int Questions = 0;
	int FileDialogs = 0;
	QMessageBox::StandardButton Answer = QMessageBox::Cancel;
	std::function<void()> DuringQuestion;
	std::function<void(QFileDialog*)> DuringSave;
	QTimer Responder;
	connect(&Responder, &QTimer::timeout, [&]()
	{
		QWidget* Modal = QApplication::activeModalWidget();

		if (QMessageBox* Box = qobject_cast<QMessageBox*>(Modal))
		{
			Questions++;

			if (DuringQuestion)
				DuringQuestion();

			if (QAbstractButton* Button = Box->button(Answer))
				Button->click();
			else
				Box->reject();
		}
		else if (QFileDialog* Dialog = qobject_cast<QFileDialog*>(Modal))
		{
			FileDialogs++;

			if (DuringSave)
				DuringSave(Dialog);
			else
				Dialog->reject();
		}
	});
	Responder.start(10);

	QVERIFY(Success(gApplication->ActivateProject(A)));
	QCOMPARE(Questions, 0);
	QVERIFY(Cancelled(gApplication->ActivateProject(B)));
	QCOMPARE(Questions, 1);
	QVERIFY(Cancelled(gApplication->ReplaceProject(A, Second)));
	QCOMPARE(Questions, 2);
	QCOMPARE(lcGetActiveProject(), A.get());
	QCOMPARE(A->GetMainModel(), Original);
	QVERIFY(Window.GetRecentFiles() == Recent);
	QCOMPARE(Window.GetTabLayout(), Layout);
	QVERIFY(A->IsModified() && A->IsWatchingFile() && !B->IsWatchingFile());

	// A nested switch must not redirect the user's approval to the new project.
	Answer = QMessageBox::Yes;
	DuringQuestion = [&]() { gApplication->SetProject(B); };
	QVERIFY(!gApplication->ReplaceProject(gApplication->GetProject(), Second));
	QCOMPARE(lcGetActiveProject(), B.get());
	QCOMPARE(Read(First), QByteArray("0 First\n"));
	QCOMPARE(Read(Second), QByteArray("0 Second\n"));
	QVERIFY(A->IsModified() && !A->IsWatchingFile() && B->IsWatchingFile());
	gApplication->SetProject(A);
	const std::shared_ptr<Project> Closing = gApplication->CreateProject();
	Answer = QMessageBox::No;
	DuringQuestion = [&]() { QVERIFY(Closing->Close()); };
	QVERIFY(!gApplication->ActivateProject(Closing));
	QCOMPARE(lcGetActiveProject(), A.get());

	// A nested save changes the file revision while preserving the project pointer.
	DuringQuestion = [&]() { QVERIFY(Success(gApplication->SaveProject(A))); };
	QVERIFY(!gApplication->ActivateProject(B));
	QCOMPARE(lcGetActiveProject(), A.get());
	QVERIFY(!A->IsModified());
	A->GetMainModel()->SetDescription("Saved before switch");
	A->MarkAsModified();
	DuringQuestion = nullptr;
	QVERIFY(Success(gApplication->ActivateProject(B)));
	QVERIFY(A->IsModified() && !A->IsWatchingFile() && B->IsWatchingFile());
	QVERIFY(Success(gApplication->ActivateProject(A)));
	QCOMPARE(A->GetMainModel(), Original);
	QCOMPARE(Window.GetCurrentTabModel(), Original);
	Answer = QMessageBox::Yes;
	Questions = 0;
	QVERIFY(Success(gApplication->ActivateProject(B)));
	QCOMPARE(Questions, 1);
	QVERIFY(!A->IsModified() && !A->IsWatchingFile() && B->IsWatchingFile());
	QVERIFY(Read(First).contains("Saved before switch"));

	// Changing the working directory in a prompt cannot redirect a relative open.
	QVERIFY(Success(gApplication->ActivateProject(A)));
	A->MarkAsModified();
	Answer = QMessageBox::No;
	DuringQuestion = [&]() { QVERIFY(QDir::setCurrent(Root.filePath("other"))); };
	QVERIFY(Success(gApplication->ReplaceProject(A, "second.ldr")));
	DuringQuestion = nullptr;
	QCOMPARE(A->GetFileName(), Second);
	QCOMPARE(Window.GetRecentFiles().front(), Second);
	QCOMPARE(A->GetMainModel()->GetProperties().mDescription, QString("Second"));
	A->GetMainModel()->SetDescription("After prompt");
	QVERIFY(Success(gApplication->SaveProject(A)));
	QVERIFY(Read(Second).contains("After prompt"));
	QCOMPARE(Read(Root.filePath("other/second.ldr")), QByteArray("0 Decoy\n"));

	// B's watcher was detached during the write. Reactivation must recheck disk state.
	Questions = 0;
	Answer = QMessageBox::Yes;
	QVERIFY(Success(gApplication->ActivateProject(B)));
	QTRY_COMPARE(Questions, 1);
	QCOMPARE(B->GetMainModel()->GetProperties().mDescription, QString("After prompt"));
	QVERIFY(!A->IsWatchingFile() && B->IsWatchingFile());

	// Failed save during activation is an error, not a cancelled switch.
	QVERIFY(QFile::remove(Second));
	QVERIFY(Root.mkdir("second.ldr"));
	B->MarkAsModified();
	const lcResult<bool> FailedSave = gApplication->ActivateProject(A);
	QVERIFY(!FailedSave && !FailedSave.error().isEmpty());
	QCOMPARE(lcGetActiveProject(), B.get());
	QVERIFY(B->IsModified());

	const std::shared_ptr<Project> Untitled = gApplication->CreateProject();
	gApplication->SetProject(Untitled);
	Untitled->MarkAsModified();
	Questions = 0;
	QVERIFY(Cancelled(gApplication->ActivateProject(A)));
	QCOMPARE(Questions, 1);
	QCOMPARE(FileDialogs, 1);
	QCOMPARE(lcGetActiveProject(), Untitled.get());
	QVERIFY(Untitled->IsModified() && Untitled->GetFileName().isEmpty());

	DuringSave = [&](QFileDialog* Dialog)
	{
		gApplication->SetProject(A);
		Dialog->selectFile(Unexpected);
		QMetaObject::invokeMethod(Dialog, "done", Q_ARG(int, int(QDialog::Accepted)));
	};
	QVERIFY(!gApplication->SaveProject(gApplication->GetProject()));
	QCOMPARE(FileDialogs, 2);
	QCOMPARE(lcGetActiveProject(), A.get());
	QVERIFY(!QFileInfo::exists(Unexpected));
	QVERIFY(Untitled->IsModified() && Untitled->GetFileName().isEmpty());

	// Reloading a conflict must never save over the external edit first.
	const lcResult<std::shared_ptr<Project>> Conflict = gApplication->LoadProject(First);
	QVERIFY(Conflict);
	gApplication->SetProject(Conflict.value());
	Conflict.value()->GetMainModel()->SetDescription("Local edit");
	Conflict.value()->MarkAsModified();
	const QByteArray External("0 External edit\n");
	Questions = 0;
	Answer = QMessageBox::Discard;
	QVERIFY(Write(First, External));
	QTRY_COMPARE(Questions, 1);
	QCOMPARE(Read(First), External);
	QCOMPARE(Conflict.value()->GetMainModel()->GetProperties().mDescription, QString("External edit"));
	QVERIFY(!Conflict.value()->IsModified());

	lcModel* Local = Conflict.value()->GetMainModel();
	Local->SetDescription("Keep me");
	Conflict.value()->MarkAsModified();
	Answer = QMessageBox::No;
	QVERIFY(Window.ProjectFileChanged(Conflict.value()));
	QCOMPARE(Conflict.value()->GetMainModel(), Local);
	QVERIFY(Conflict.value()->IsModified());
	QCOMPARE(Read(First), External);

	Answer = QMessageBox::Save;
	DuringSave = nullptr;
	QVERIFY(!Window.ProjectFileChanged(Conflict.value()));
	QCOMPARE(Conflict.value()->GetFileName(), First);
	QVERIFY(Conflict.value()->IsModified());

	QString Destination = First;
	DuringSave = [&](QFileDialog* Dialog)
	{
		Dialog->setOption(QFileDialog::DontConfirmOverwrite);
		// selectFile clears the old selection but leaves a focused filename field alone.
		Dialog->setFocus();
		Dialog->selectFile(Destination);
		const QString Selected = Dialog->selectedFiles().value(0);
		QMetaObject::invokeMethod(Dialog, "accept");
		QCOMPARE(Selected, Destination);
	};
	QVERIFY(!Window.ProjectFileChanged(Conflict.value()));
	QVERIFY(Conflict.value()->IsModified());
	QCOMPARE(Read(First), External);

	Destination = Root.filePath("copy.ldr");
	QVERIFY(Window.ProjectFileChanged(Conflict.value()));
	QCOMPARE(Conflict.value()->GetFileName(), Destination);
	QVERIFY(!Conflict.value()->IsModified());
	QVERIFY(Read(Destination).contains("Keep me"));
	QCOMPARE(Read(First), External);
}

void lcModelInstanceTests::TransformSampling()
{
	const lcVector3 First(10, 20, 30);
	const lcVector3 Last(40, 50, 60);
	const lcMatrix33 Rotation = lcMatrix33RotationZ(LC_PI / 2.0f);

	lcPiece Piece;
	Piece.SetPosition(First, 1, true);
	Piece.SetPosition(Last, 4, true);
	Piece.SetRotation(lcMatrix33Identity(), 1, true);
	Piece.SetRotation(Rotation, 4, true);
	Piece.UpdatePosition(1);
	const lcMatrix44 PieceCached = Piece.GetWorldMatrix();
	const lcMatrix44 PieceSample = Piece.GetWorldMatrixAtStep(5);
	QVERIFY(Piece.GetWorldMatrixAtStep(3) == PieceCached);
	QVERIFY(PieceSample == lcMatrix44(Rotation, Last));
	QVERIFY(Piece.GetWorldMatrix() == PieceCached);
	Piece.UpdatePosition(5);
	QVERIFY(Piece.GetWorldMatrix() == PieceSample);
	QVERIFY(Piece.GetWorldMatrixAtStep(1) == PieceCached);
	QVERIFY(Piece.GetWorldMatrix() == PieceSample);

	lcCamera Camera(false, First, lcVector3(0, 0, 0));
	Camera.SetPosition(First, 1, true);
	Camera.SetPosition(Last, 4, true);
	const lcVector3 Target(3, 5, 7);
	const lcVector3 Up(0, 1, 0);
	Camera.SetTargetPosition(lcVector3(0, 0, 0), 1, true);
	Camera.SetTargetPosition(Target, 4, true);
	Camera.SetUpVector(lcVector3(0, 0, 1), 1, true);
	Camera.SetUpVector(Up, 4, true);
	Camera.UpdatePosition(1);
	const lcMatrix44 CameraCached = Camera.GetWorldView();
	const lcMatrix44 CameraSample = Camera.GetParametersAtStep(5).ViewMatrix;
	QVERIFY(Camera.GetTargetPositionAtStep(3) == lcVector3(0, 0, 0));
	QVERIFY(Camera.GetTargetPositionAtStep(5) == Target);
	QVERIFY(Camera.GetUpVectorAtStep(3) == lcVector3(0, 0, 1));
	QVERIFY(Camera.GetUpVectorAtStep(5) == Up);
	QVERIFY(Camera.GetWorldView() == CameraCached);
	Camera.UpdatePosition(5);
	QVERIFY(Camera.GetWorldView() == CameraSample);
	QVERIFY(Camera.GetParametersAtStep(1).ViewMatrix == CameraCached);

	lcCamera SimpleCamera(true, First, lcVector3(0, 0, 0));
	SimpleCamera.CopyPosition(&Camera);
	QVERIFY(Camera.mPosition.GetLastKeyFrame() == 4);
	QVERIFY(Camera.mTargetPosition.GetLastKeyFrame() == 4);
	QVERIFY(Camera.mUpVector.GetLastKeyFrame() == 4);
	QVERIFY(!SimpleCamera.SetKeyFrame(lcObjectPropertyId::CameraPositionX, 8, true));
	QVERIFY(!SimpleCamera.SetKeyFrame(lcObjectPropertyId::CameraTargetX, 8, true));
	QVERIFY(!SimpleCamera.SetKeyFrame(lcObjectPropertyId::CameraUpX, 8, true));
	const lcMatrix44 SimpleCached = SimpleCamera.GetWorldView();
	const lcVector3 SimplePosition = SimpleCamera.GetPositionAtStep(1);
	QVERIFY(SimpleCamera.mPosition.GetLastKeyFrame() == 0);
	QVERIFY(SimpleCamera.mTargetPosition.GetLastKeyFrame() == 0);
	QVERIFY(SimpleCamera.mUpVector.GetLastKeyFrame() == 0);
	QVERIFY(SimplePosition == Last);
	QVERIFY(SimpleCamera.GetTargetPositionAtStep(1) == Target);
	QVERIFY(SimpleCamera.GetUpVectorAtStep(1) == Up);
	QVERIFY(SimpleCamera.GetParametersAtStep(1).ViewMatrix == SimpleCached);
	QVERIFY(SimpleCamera.GetWorldView() == SimpleCached);

	const lcVector3 NewPosition(12, 24, 36);
	const lcVector3 NewTarget(1, 2, 3);
	const lcVector3 NewUp(0, 0, 1);
	SimpleCamera.SetPosition(NewPosition, 8, true);
	SimpleCamera.SetTargetPosition(NewTarget, 8, true);
	SimpleCamera.SetUpVector(NewUp, 8, true);
	QVERIFY(SimpleCamera.mPosition.GetLastKeyFrame() == 0);
	QVERIFY(SimpleCamera.mTargetPosition.GetLastKeyFrame() == 0);
	QVERIFY(SimpleCamera.mUpVector.GetLastKeyFrame() == 0);
	QVERIFY(SimpleCamera.GetPositionAtStep(1) == NewPosition);
	QVERIFY(SimpleCamera.GetTargetPositionAtStep(1) == NewTarget);
	QVERIFY(SimpleCamera.GetUpVectorAtStep(1) == NewUp);
	SimpleCamera.UpdatePosition(8);
	QVERIFY(SimpleCamera.GetParametersAtStep(1).ViewMatrix == SimpleCamera.GetWorldView());

	const lcMatrix33 LightRotation = lcMatrix33RotationX(LC_PI / 2.0f);
	for (lcLightType Type : { lcLightType::Point, lcLightType::Directional })
	{
		lcLight Light(First, Type);
		Light.SetPosition(First, 1, true);
		Light.SetRotation(lcMatrix33Identity(), 1, true);
		Light.SetPosition(Last, 4, true);
		Light.SetRotation(LightRotation, 4, true);
		Light.UpdatePosition(1);
		const lcMatrix44 LightCached = Light.GetWorldMatrix();
		QVERIFY(Light.GetPosition() == First);
		const lcVector3 EarlyDirection = Light.GetDirection();
		Light.UpdatePosition(5);
		QVERIFY(Light.GetPosition() == Last);

		if (Type == lcLightType::Point)
			QVERIFY(Light.GetWorldMatrix() == lcMatrix44Translation(Last));
		else
		{
			QVERIFY(Light.GetWorldMatrix() == lcMatrix44(LightRotation, Last));
			QVERIFY(Light.GetDirection() != EarlyDirection);
		}

		Light.UpdatePosition(1);
		QVERIFY(Light.GetWorldMatrix() == LightCached);
	}
}

void lcModelInstanceTests::CameraParameterSampling()
{
	const lcVector3 FirstEye(0, 200, 0);
	const lcVector3 LastEye(0, 500, 0);
	const lcVector3 FirstTarget(0, 0, 0);
	const lcVector3 LastTarget(0, 100, 0);
	lcCamera Camera(false, FirstEye, FirstTarget);
	lcView View(lcViewType::PartsList, nullptr);
	View.SetSize(300, 180);

	View.GetCamera()->SetProjection(lcCameraProjection::Orthographic);
	const lcCameraParameters Simple = View.GetCameraParameters();
	const lcCameraParameters SampledSimple = View.GetCameraParametersAtStep(5);
	QVERIFY(SampledSimple.ViewMatrix == Simple.ViewMatrix);
	QVERIFY(SampledSimple.GetProjectionMatrix(300, 180) == Simple.GetProjectionMatrix(300, 180));

	Camera.SetPosition(FirstEye, 1, true);
	Camera.SetPosition(LastEye, 4, true);
	Camera.SetTargetPosition(FirstTarget, 1, true);
	Camera.SetTargetPosition(LastTarget, 4, true);
	Camera.SetNearPlane(10.0f);
	Camera.SetFarPlane(2000.0f);
	Camera.UpdatePosition(1);
	View.SetCamera(&Camera, false);

	lcScene Scene;
	const float HalfHeight = 200.0f * (LC_PI / 6.0f);

	for (lcCameraProjection Projection : { lcCameraProjection::Perspective, lcCameraProjection::Orthographic })
	{
		Camera.SetProjection(Projection);
		const lcCameraParameters Cached = View.GetCameraParameters();
		const lcCameraParameters Sampled = View.GetCameraParametersAtStep(5);
		QVERIFY(View.GetCameraParametersAtStep(3).ViewMatrix == Cached.ViewMatrix);
		QVERIFY(lcLength(lcMul31(LastEye, Sampled.ViewMatrix)) < 0.001f);
		QVERIFY(lcLength(lcMul31(LastTarget, Sampled.ViewMatrix) - lcVector3(0, 0, -400)) < 0.001f);
		QVERIFY(fabsf(Sampled.OrthoHeight - 2.0f * HalfHeight) < 0.001f);

		const bool Orthographic = Projection == lcCameraProjection::Orthographic;
		QCOMPARE(Sampled.Projection, Projection);
		QCOMPARE(Sampled.Fovy, Camera.m_fovy);
		QCOMPARE(Sampled.NearPlane, Camera.m_zNear);
		QCOMPARE(Sampled.FarPlane, Orthographic ? Camera.m_zFar * 4 : Camera.m_zFar);
		QVERIFY(View.GetProjectionMatrix() == Cached.GetProjectionMatrix(300, 180));
		QVERIFY(Camera.GetSectionPosition(LC_CAMERA_SECTION_POSITION) == FirstEye);
		QVERIFY(Camera.GetSectionPosition(LC_CAMERA_SECTION_TARGET) == FirstTarget);

		Scene.Begin(Sampled);
		Scene.End();
		QVERIFY(Scene.GetViewMatrix() == Sampled.ViewMatrix);
		QVERIFY(View.GetWorldViewMatrix() == Cached.ViewMatrix);

		// The partial upper-right tile and the full frame project to the same image coordinates and depth.
		const lcCameraParameters& FrameCamera = Scene.GetCameraParameters();
		const lcMatrix44 ImageProjection = FrameCamera.GetProjectionMatrix(300, 180);
		const lcMatrix44 TileProjection = FrameCamera.GetTileProjectionMatrix(300, 180, 256, 100, 44, 80);
		const float AspectRatio = 300.0f / 180.0f;
		const float HalfWidth = HalfHeight * AspectRatio;
		const lcMatrix44 ExpectedProjection = Orthographic
			? lcMatrix44Ortho(-HalfWidth, HalfWidth, -HalfHeight, HalfHeight, 10.0f, 8000.0f)
			: lcMatrix44Perspective(30.0f, AspectRatio, 10.0f, 2000.0f);
		QVERIFY(fabsf(ImageProjection[0][0] - ExpectedProjection[0][0]) < 0.000001f);
		QCOMPARE(ImageProjection[2], ExpectedProjection[2]);
		QCOMPARE(ImageProjection[3], ExpectedProjection[3]);
		const bool ProjectionUnchanged = ImageProjection == Cached.GetProjectionMatrix(300, 180);
		QCOMPARE(ProjectionUnchanged, !Orthographic);

		const int ImageViewport[] = { 0, 0, 300, 180 };
		const int TileViewport[] = { 256, 100, 44, 80 };
		const lcVector3 Point = lcMul31(lcVector3(140, 50, -400), lcMatrix44AffineInverse(FrameCamera.ViewMatrix));
		const lcVector3 ImagePoint = lcProjectPoint(Point, FrameCamera.ViewMatrix, ImageProjection, ImageViewport);
		const lcVector3 TilePoint = lcProjectPoint(Point, FrameCamera.ViewMatrix, TileProjection, TileViewport);
		QVERIFY(lcLength(TilePoint - ImagePoint) < 0.001f);
		QVERIFY(View.ProjectPoint(Point) == lcProjectPoint(Point, Cached.ViewMatrix, Cached.GetProjectionMatrix(300, 180), ImageViewport));

		Camera.UpdatePosition(5);
		QVERIFY(View.GetWorldViewMatrix() == FrameCamera.ViewMatrix);
		QVERIFY(View.GetProjectionMatrix() == ImageProjection);
		Camera.UpdatePosition(1);
	}

	Camera.SetFOV(60.0f);
	QCOMPARE(Scene.GetCameraParameters().Fovy, 30.0f);
	QCOMPARE(View.GetCameraParameters().Fovy, 60.0f);
}

int main(int argc, char** argv)
{
	// Native UI tests share the renderer's resources with QOpenGLWidget views.
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	QTemporaryDir SettingsDirectory;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, SettingsDirectory.path());
	QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, SettingsDirectory.path());

	lcApplication Application(argc, argv);
	QCoreApplication::setOrganizationName("LeoCAD Tests");
	QCoreApplication::setApplicationName("Model Instances");
	Application.mLibrary = new lcPiecesLibrary(lcStudStyle::Plain, false);

	lcModelInstanceTests Tests;
	const int Result = QTest::qExec(&Tests, argc, argv);

	Application.Shutdown();

	return Result;
}

#include "lc_modelinstance_test.moc"
