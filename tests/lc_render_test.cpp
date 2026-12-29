#include "lc_global.h"
#include "lc_render_test.h"
#include "lc_rendertestproject.h"
#include "lc_context.h"
#include "lc_glextensions.h"
#include "lc_modelproxy.h"
#include "lc_piecedata.h"
#include "lc_scene.h"
#include "lc_view.h"
#include "lc_viewwidget.h"
#include "lc_modelhistory.h"
#include "camera.h"
#include "lc_problemchecker.h"
#include "piece.h"

// Two submodels in each other with steps, translucent pieces, parts with patterns and curves, a mirrored submodel, and an inline part.
static const QByteArray gRenderModel =
	"0 FILE main.ldr\n"
	"1 7 0 0 0 1 0 0 0 1 0 0 0 1 3031.dat\n"
	"1 4 -20 -24 -20 1 0 0 0 1 0 0 0 1 3003.dat\n"
	"1 46 20 -24 -20 1 0 0 0 1 0 0 0 1 3003.dat\n"
	"1 14 20 -48 -20 0.707107 0 0.707107 0 1 0 -0.707107 0 0.707107 3024.dat\n"
	"0 STEP\n"
	"1 1 0 0 60 1 0 0 0 1 0 0 0 1 house.ldr\n"
	"1 2 -90 0 0 -1 0 0 0 1 0 0 0 1 house.ldr\n"
	"0 STEP\n"
	"1 15 -20 -48 -20 1 0 0 0 1 0 0 0 1 3039.dat\n"
	"1 41 0 -24 20 1 0 0 0 1 0 0 0 1 3010.dat\n"
	"1 5 60 -8 -40 1 0 0 0 1 0 0 0 1 sign.dat\n"
	"0 FILE house.ldr\n"
	"1 16 0 0 0 1 0 0 0 1 0 0 0 1 3020.dat\n"
	"1 72 -10 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
	"1 16 20 0 0 0 0 1 0 1 0 -1 0 0 roof.ldr\n"
	"0 STEP\n"
	"1 47 10 -24 0 1 0 0 0 1 0 0 0 1 3005.dat\n"
	"0 FILE roof.ldr\n"
	"1 16 0 -32 0 1 0 0 0 1 0 0 0 1 3040b.dat\n"
	"1 25 0 -40 -20 1 0 0 0 1 0 0 0 1 3070b.dat\n"
	"0 FILE sign.dat\n"
	"0 Sign\n"
	"0 !LDRAW_ORG Unofficial_Part\n"
	"4 16 -20 0 0 20 0 0 20 -40 0 -20 -40 0\n"
	"0 !TEXMAP START PLANAR -20 0 0 20 0 0 -20 -40 0 sign.png\n"
	"4 16 -20 0 -10 20 0 -10 20 -40 -10 -20 -40 -10\n"
	"0 !TEXMAP END\n"
	"2 24 -20 0 0 20 0 0\n"
	"2 24 20 0 0 20 -40 0\n";

using lcRenderSetup = std::function<void(lcRenderTestWindow&, lcPreferences&)>;
Q_DECLARE_METATYPE(lcRenderSetup)

void lcRenderTests::RenderScenes_data()
{
	QTest::addColumn<lcRenderSetup>("Setup");
	QTest::addColumn<bool>("Different"); // False if the view can look as if nothing was changed.

	const auto AddRow = [](const char* Name, const lcRenderSetup& Setup, bool Different = true)
	{
		QTest::newRow(Name) << Setup << Different;
	};

	AddRow("default", [](lcRenderTestWindow&, lcPreferences&) {}, false);
	AddRow("flat", [](lcRenderTestWindow&, lcPreferences& Preferences) { Preferences.mShadingMode = lcShadingMode::Flat; });
	AddRow("wireframe", [](lcRenderTestWindow&, lcPreferences& Preferences) { Preferences.mShadingMode = lcShadingMode::Wireframe; });
	AddRow("no edges", [](lcRenderTestWindow&, lcPreferences& Preferences) { Preferences.mDrawEdgeLines = false; });
	AddRow("no lines", [](lcRenderTestWindow&, lcPreferences& Preferences) { Preferences.mDrawEdgeLines = false; Preferences.mDrawConditionalLines = false; });
	AddRow("no LOD", [](lcRenderTestWindow&, lcPreferences& Preferences) { Preferences.mAllowLOD = false; }, false);
	AddRow("low LOD", [](lcRenderTestWindow&, lcPreferences& Preferences) { Preferences.mMeshLODDistance = 0.0f; }, false);
	AddRow("selected", [](lcRenderTestWindow& Test, lcPreferences&) { Test.Select({ 1, 2, 4 }, 1); });
	AddRow("selected outline", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mHighlightRenderMode = lcHighlightRenderMode::Outline; Test.Select({ 1, 2, 4 }, 1); });
	AddRow("selected submodel", [](lcRenderTestWindow& Test, lcPreferences&) { Test.Select({ 4, 5 }, 5); });
	AddRow("step 1", [](lcRenderTestWindow& Test, lcPreferences&) { Test.GetModel()->SetCurrentStep(1, true); });
	AddRow("step 2", [](lcRenderTestWindow& Test, lcPreferences&) { Test.GetModel()->SetCurrentStep(2, true); });
	AddRow("highlight", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mHighlightNewParts = true; Test.GetModel()->SetCurrentStep(2, true); });
	AddRow("highlight outline", [](lcRenderTestWindow& Test, lcPreferences& Preferences)
	{
		Preferences.mHighlightNewParts = true;
		Preferences.mHighlightRenderMode = lcHighlightRenderMode::Outline;
		Test.GetModel()->SetCurrentStep(2, true);
	});
	AddRow("fade", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mFadeSteps = true; Preferences.mFadeStepsColor = LC_RGBA(128, 128, 128, 255); Test.GetModel()->SetCurrentStep(3, true); });
	AddRow("fade translucent", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mFadeSteps = true; Preferences.mFadeStepsColor = LC_RGBA(128, 128, 128, 128); Test.GetModel()->SetCurrentStep(3, true); });
	AddRow("hidden", [](lcRenderTestWindow& Test, lcPreferences&) { Test.Select({ 4, 0 }, 0); Test.GetModel()->HideSelectedPieces(); });
	AddRow("edit submodel", [](lcRenderTestWindow& Test, lcPreferences&)
	{
		Test.Select({ 4 }, 4);
		Test.View->SetSelectedSubmodelActive();
		Test.Select({ 1, 2 }, 2);
	});
	AddRow("edit inner submodel", [](lcRenderTestWindow& Test, lcPreferences&)
	{
		Test.Select({ 4 }, 4);
		Test.View->SetSelectedSubmodelActive();
		Test.Select({ 2 }, 2);
		Test.View->SetSelectedSubmodelActive();
	});
	AddRow("near", [](lcRenderTestWindow& Test, lcPreferences&) { Test.SetCamera(lcVector3(40.0f, -60.0f, 60.0f), lcVector3(0.0f, 0.0f, 20.0f)); });
	AddRow("far", [](lcRenderTestWindow& Test, lcPreferences&) { Test.SetCamera(lcVector3(1800.0f, -2600.0f, 1900.0f), lcVector3(0.0f, 0.0f, 0.0f)); });
	AddRow("orthographic", [](lcRenderTestWindow& Test, lcPreferences&) { Test.View->SetCameraProjection(lcCameraProjection::Orthographic); });
}

void lcRenderTests::RenderScenes()
{
	QFETCH(lcRenderSetup, Setup);
	QFETCH(bool, Different);

	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(gRenderModel));

	const QImage Default = Test.GetViewImage();
	QCOMPARE(Default.size(), QSize(320, 240));

	Setup(Test, lcGetPreferences());

	const QImage ViewImage = Test.GetViewImage();
	QVERIFY(!Different || lcCountDifferentPixels(Default, ViewImage) > 0);

	// Drawing doesn't depend on what was drawn before.
	const QImage ExportImage = Test.GetExportImage();
	QVERIFY(!ExportImage.isNull());
	QCOMPARE(lcCountDifferentPixels(Test.GetExportImage(), ExportImage), 0);
	QCOMPARE(lcCountDifferentPixels(Test.GetViewImage(), ViewImage), 0);

	const QString Name = QString::fromLatin1(QTest::currentDataTag()).replace(' ', '-');
	QVERIFY(lcCompareWithReference(Name + QLatin1String("-view"), ViewImage));
	QVERIFY(lcCompareWithReference(Name + QLatin1String("-export"), ExportImage));
	QVERIFY(lcCompareWithReference(Name + QLatin1String("-export-plain"), Test.GetExportImage(false)));
}

// Pictures must not show anything of the model before a change: after each one the picture is the same as the one of a new project with the same contents.
void lcRenderTests::CheckSceneChanges(bool LargeModel)
{
	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	QByteArray LDraw = gRenderModel;

	// Pieces of simplified submodels only have a few pixels, so use many of them to see a change.
	if (LargeModel)
	{
		QByteArray Houses;

		for (int x = -6; x < 6; x++)
			for (int z = -6; z < 6; z++)
				Houses += "1 " + QByteArray::number(1 + (x + z + 12) % 14) + ' ' + QByteArray::number(x * 100 + 50) + " 0 " + QByteArray::number(z * 100 + 150) + " 1 0 0 0 1 0 0 0 1 house.ldr\n";

		LDraw.replace("0 FILE house.ldr\n", Houses + "0 FILE house.ldr\n");
	}

	// Far away so that all pieces of the submodels are replaced with simplified geometry.
	const auto OpenModel = [LargeModel](lcRenderTestWindow& Test, const QByteArray& Contents)
	{
		if (!Test.Open(Contents))
			return false;

		if (LargeModel)
			Test.SetCamera(lcVector3(1300.0f, -1700.0f, 1500.0f), lcVector3(0.0f, 0.0f, 0.0f));

		return true;
	};

	const auto GetNewImage = [&OpenModel](const QByteArray& Contents)
	{
		lcRenderTestWindow Test;

		return OpenModel(Test, Contents) ? Test.GetViewImage() : QImage();
	};

	if (LargeModel)
		lcModelProxy::SetLargeModelSize(1);

	// Old pictures differ by all of the pixels of the change, so they must have a lot more than what is allowed.
	const auto IsSame = [](const QImage& First, const QImage& Second, int ChangedPixels)
	{
		return lcCountDifferentPixels(First, Second) <= qMin(gMeshOrderPixels, ChangedPixels / 4);
	};

	const std::vector<std::pair<const char*, std::function<void(lcRenderTestWindow&, lcModel*)>>> Changes =
	{
		{ "color", [](lcRenderTestWindow&, lcModel* Model) { QVERIFY(Model->SetObjectsProperty({ Model->GetPieces()[1].get() }, lcObjectPropertyId::PieceColor, lcGetColorIndex(10), lcModelHistoryEditMerge::PropertiesEdit)); } },
		{ "hidden", [](lcRenderTestWindow&, lcModel* Model) { Model->GetPieces()[0]->SetHidden(true); } },
		{ "position", [](lcRenderTestWindow&, lcModel* Model)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::Move;
			Edit.Pieces = { Model->GetPieces()[1].get() };
			Edit.Position = lcVector3(0.0f, 0.0f, 24.0f);
			Model->EditPieces({ Edit }, "Move", nullptr);
		} },
		{ "part", [](lcRenderTestWindow&, lcModel* Model)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::SetPieceData;
			Edit.Pieces = { Model->GetPieces()[1].get() };
			Edit.PieceId = Model->GetPieces()[1]->GetID() == "3005.dat" ? "3024.dat" : "3068b.dat";
			Edit.PieceData = lcPieceDataRef(lcGetPiecesLibrary()->FindPieceData(Edit.PieceId.toLatin1(), nullptr));
			Model->EditPieces({ Edit }, "Part", nullptr);
			Model->WaitForAssets();
		} },
		{ "remove", [](lcRenderTestWindow&, lcModel* Model)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::Remove;
			Edit.Pieces = { Model->GetPieces()[0].get() };
			Model->EditPieces({ Edit }, "Remove", nullptr);
		} },
		{ "put_model", [](lcRenderTestWindow& Test, lcModel* Model)
		{
			Test.Call("put_model", { { "name", Model->GetFileName() }, { "ldraw", "1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n" }, { "replace", true } });
			Model->WaitForAssets();
		} }
	};

	for (const char* ModelName : { "house.ldr", "roof.ldr" })
	{
		for (const auto& [Name, Change] : Changes)
		{
			std::unique_ptr<lcRenderTestWindow> Window = std::make_unique<lcRenderTestWindow>();
			lcRenderTestWindow& Test = *Window;
			QVERIFY(OpenModel(Test, LDraw));

			const QImage Before = Test.GetViewImage();
			lcModel* Model = lcGetActiveProject()->GetModel(ModelName);
			QVERIFY(Model);

			Change(Test, Model);

			const QImage After = Test.GetViewImage();
			const int ChangedPixels = lcCountDifferentPixels(Before, After);
			QVERIFY2(ChangedPixels > gMeshOrderPixels / 4, Name);

			if (LargeModel)
				QVERIFY(lcModelProxy::GetBuffersSize() > 0);

			QFile File(Test.Test.Directory.filePath("changed.mpd"));
			QVERIFY(lcGetActiveProject()->Save(File.fileName()));
			QVERIFY(File.open(QIODevice::ReadOnly));
			const QByteArray Contents = File.readAll();

			if (Model->CanUndo())
			{
				Model->UndoAction();
				QVERIFY2(IsSame(Before, Test.GetViewImage(), ChangedPixels), Name);
				Model->RedoAction();
				QVERIFY2(IsSame(After, Test.GetViewImage(), ChangedPixels), Name);
			}

			Window.reset();
			QVERIFY2(IsSame(After, GetNewImage(Contents), ChangedPixels), Name);
		}
	}
}

void lcRenderTests::RenderSceneChanges()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	CheckSceneChanges(false);
}

void lcRenderTests::RenderLargeModelChanges()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	CheckSceneChanges(true);
}

void lcRenderTests::RenderLargeModel_data()
{
	RenderScenes_data();
}

// Near pieces look the same in projects of any size.
void lcRenderTests::RenderLargeModel()
{
	QFETCH(lcRenderSetup, Setup);

	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(gRenderModel));
	Setup(Test, lcGetPreferences());

	const QImage ViewImage = Test.GetViewImage();
	const QImage ExportImage = Test.GetExportImage();

	lcModelProxy::SetLargeModelSize(1);

	// Pieces outside of the view aren't sorted, which can change the order of the other ones.
	QVERIFY(lcCountDifferentPixels(Test.GetExportImage(), ExportImage) <= gMeshOrderPixels);
	QVERIFY(lcCountDifferentPixels(Test.GetViewImage(), ViewImage) <= gMeshOrderPixels);
}

// A submodel with bricks in all directions, so that the ones in the middle can't be seen.
static QByteArray lcGetBlockModel(int Size, const char* Hole)
{
	QByteArray LDraw = "0 FILE main.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 block.ldr\n0 FILE block.ldr\n";

	for (int x = 0; x < Size; x++)
	{
		for (int y = 0; y < Size; y++)
		{
			for (int z = 0; z < Size; z++)
			{
				const QByteArray Position = QByteArray::number(x * 20) + ' ' + QByteArray::number(y * -24) + ' ' + QByteArray::number(z * 20);
				const int Color = Position == Hole ? 47 : 1 + (x + y * 3 + z * 5) % 14;

				LDraw += "1 " + QByteArray::number(Color) + ' ' + Position + " 1 0 0 0 1 0 0 0 1 3005.dat\n";
			}
		}
	}

	return LDraw;
}

void lcRenderTests::RenderLargeModelHiddenPieces()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	// Edge lines of hidden pieces are in the same place as the ones of their neighbors.
	lcGetPreferences().mDrawEdgeLines = false;

	// A translucent brick on the side doesn't hide the one behind it.
	for (const auto& [Hole, HiddenCount] : { std::pair<const char*, size_t>("", 8), std::pair<const char*, size_t>("20 -24 0", 7) })
	{
		lcRenderTestWindow Test;
		QVERIFY(Test.Open(lcGetBlockModel(4, Hole)));

		for (const lcVector3& Direction : { lcVector3(1.0f, 1.0f, 1.0f), lcVector3(-1.0f, 0.5f, -0.7f), lcVector3(0.1f, -1.0f, 0.2f), lcVector3(0.2f, 0.1f, -1.0f) })
		{
			const lcVector3 Center(30.0f, 30.0f, 36.0f);
			Test.SetCamera(Center + Direction * 180.0f, Center);

			lcModelProxy::SetLargeModelSize(Scope.LargeModelSize);
			const QImage Image = Test.GetViewImage();

			lcModelProxy::SetLargeModelSize(1);

			// Hidden pieces can be seen through a few gaps between the pixels of two pieces.
			QVERIFY(lcCountDifferentPixels(Test.GetViewImage(), Image) <= 20);
		}

		QCOMPARE(lcGetActiveProject()->GetModel("block.ldr")->GetProxy().GetVisiblePieces().size(), 64 - HiddenCount);
	}
}

// The simplified geometry has the same colors as the pieces.
void lcRenderTests::RenderLargeModelStates()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcPreferences& Preferences = lcGetPreferences();
	Preferences.mDrawEdgeLines = false;
	Preferences.mDrawConditionalLines = false;

	const auto GetAverageColor = [](const QImage& Image)
	{
		std::array<double, 3> Color = {};

		for (int y = 115; y < 125; y++)
			for (int x = 155; x < 165; x++)
				for (int Channel = 0; Channel < 3; Channel++)
					Color[Channel] += ((Image.pixel(x, y) >> (Channel * 8)) & 0xff) / 100.0;

		return Color;
	};

	for (const lcShadingMode ShadingMode : { lcShadingMode::DefaultLights, lcShadingMode::Flat })
	{
		for (int State = 0; State < 4; State++)
		{
			for (const quint32 FadeAlpha : { 255, 128 })
			{
				Preferences.mShadingMode = ShadingMode;
				Preferences.mFadeSteps = State == 3;
				Preferences.mFadeStepsColor = LC_RGBA(128, 128, 128, FadeAlpha);

				lcRenderTestWindow Test;
				QByteArray LDraw = lcGetBlockModel(12, "");
				LDraw.replace("block.ldr\n0 FILE", "block.ldr\n0 STEP\n1 4 -600 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n1 4 -640 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n0 FILE");
				QVERIFY(Test.Open(LDraw));
				Test.SetCamera(lcVector3(1500.0f, -1600.0f, 3000.0f), lcVector3(110.0f, 110.0f, 264.0f));

				if (State == 3)
					Test.GetModel()->SetCurrentStep(2, true);

				// The first piece is the block.
				if (State == 1)
					Test.Select({ 0, 1 }, 1);
				else if (State == 2)
					Test.Select({ 0 }, 0);

				lcModelProxy::SetLargeModelSize(Scope.LargeModelSize);
				const std::array<double, 3> Expected = GetAverageColor(Test.GetExportImage());
				const std::array<double, 3> ExpectedView = GetAverageColor(Test.GetViewImage());

				lcModelProxy::SetLargeModelSize(1);
				const std::array<double, 3> Actual = GetAverageColor(Test.GetExportImage());
				const std::array<double, 3> ActualView = GetAverageColor(Test.GetViewImage());

				QCOMPARE(Actual, Expected);

				for (int Channel = 0; Channel < 3; Channel++)
					QVERIFY2(fabs(ActualView[Channel] - ExpectedView[Channel]) < 12.0, qPrintable(QString("%1 %2 %3: %4 %5").arg(State).arg(FadeAlpha).arg(Channel).arg(ActualView[Channel]).arg(ExpectedView[Channel])));

				QVERIFY(lcModelProxy::GetBuffersSize() > 0);
			}
		}
	}
}

// How much can be seen through translucent pieces depends on the number of them behind each other.
void lcRenderTests::RenderLargeModelTranslucent()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);
	lcGetPreferences().mDrawEdgeLines = false;
	lcGetPreferences().mDrawConditionalLines = false;

	const auto GetAverageColor = [](const QImage& Image)
	{
		std::array<double, 3> Color = {};

		for (int y = 115; y < 125; y++)
			for (int x = 155; x < 165; x++)
				for (int Channel = 0; Channel < 3; Channel++)
					Color[Channel] += ((Image.pixel(x, y) >> (Channel * 8)) & 0xff) / 100.0;

		return Color;
	};

	// Pieces with a translucent color, and pieces with the translucent color of the submodel that they are in.
	for (const bool OwnColor : { true, false })
	{
		QByteArray LDraw = QByteArray("0 FILE main.ldr\n1 ") + (OwnColor ? "16" : "43") + " 0 0 0 1 0 0 0 1 0 0 0 1 block.ldr\n0 FILE block.ldr\n";

		for (int x = 0; x < 6; x++)
			for (int y = 0; y < 10; y++)
				for (int z = 0; z < 6; z++)
					LDraw += QByteArray("1 ") + (y == 0 ? "4 " : OwnColor ? "43 " : "16 ") + QByteArray::number(x * 40) + ' ' + QByteArray::number(y * -24) + ' ' + QByteArray::number(z * 40) + " 1 0 0 0 1 0 0 0 1 3003.dat\n";

		lcRenderTestWindow Test;
		QVERIFY(Test.Open(LDraw));
		Test.SetCamera(lcVector3(100.0f, 111.0f, 4000.0f), lcVector3(100.0f, 110.0f, 0.0f));

		lcModelProxy::SetLargeModelSize(Scope.LargeModelSize);
		const std::array<double, 3> Expected = GetAverageColor(Test.GetViewImage());

		lcModelProxy::SetLargeModelSize(1);
		const std::array<double, 3> Actual = GetAverageColor(Test.GetViewImage());

		for (int Channel = 0; Channel < 3; Channel++)
			QVERIFY2(fabs(Actual[Channel] - Expected[Channel]) < 12.0, qPrintable(QString("%1 %2: %3 %4").arg(OwnColor).arg(Channel).arg(Actual[Channel]).arg(Expected[Channel])));

		// The other pieces are still simplified, but pieces that all have the color of the submodel can't be.
		QCOMPARE(lcModelProxy::GetBuffersSize() > 0, OwnColor);
	}
}

// OpenGL ES 2 doesn't always have the indices that the simplified geometry needs.
void lcRenderTests::RenderLargeModelShortIndices()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(lcGetBlockModel(12, "")));
	Test.SetCamera(lcVector3(1500.0f, -1600.0f, 3000.0f), lcVector3(110.0f, 110.0f, 264.0f));
	lcModelProxy::SetLargeModelSize(1);

	QVERIFY(gSupportsElementIndexUint);
	gSupportsElementIndexUint = false;
	const QImage Image = Test.GetViewImage();
	const size_t Size = lcModelProxy::GetBuffersSize();
	gSupportsElementIndexUint = true;

	QVERIFY(!Image.isNull());
	QCOMPARE(Size, size_t(0));
	QVERIFY(!Test.GetViewImage().isNull());
	QVERIFY(lcModelProxy::GetBuffersSize() > 0);
}

// The buffers belong to the renderer, and are created again with the next one.
void lcRenderTests::RenderLargeModelImages()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	{
		lcRenderTestScope Scope;
		QVERIFY(Scope.Valid);

		lcRenderTestWindow Test;
		QVERIFY(Test.Open(lcGetBlockModel(12, "")));
		Test.SetCamera(lcVector3(1500.0f, -1600.0f, 3000.0f), lcVector3(110.0f, 110.0f, 264.0f));

		// Images of files never use simplified geometry, the ones of get_snapshot do.
		lcModelProxy::SetLargeModelSize(1);
		QVERIFY(!Test.GetExportImage().isNull());
		QCOMPARE(lcModelProxy::GetBuffersSize(), size_t(0));

		lcCamera Camera(true);
		Test.View->CopyCameraPosition(&Camera);
		lcRenderOptions Options;
		Options.DrawEdgeLines = false;
		Options.Simplify = true;
		QVERIFY(Test.GetModel()->RenderStepImage(false, 320, 240, 1, &Camera, lcBackgroundOptions(), Options, nullptr).has_value());
		QVERIFY(lcModelProxy::GetBuffersSize() > 0);
	}

	QCOMPARE(lcModelProxy::GetBuffersSize(), size_t(0));
}

// Each model uses the next one so many times, all of them in two places that are the same for each number of them.
static QByteArray lcGetRepeatedModel(int Count, int Levels, const QByteArray& Contents)
{
	QByteArray LDraw;

	for (int Level = 0; Level < Levels; Level++)
	{
		LDraw += "0 FILE m" + QByteArray::number(Level) + ".ldr\n";

		for (int Index = 0; Index < Count; Index++)
			LDraw += "1 16 " + QByteArray::number(Index % 2 * 40) + ' ' + QByteArray::number(Index % 2 * -24) + " 0 1 0 0 0 1 0 0 0 1 m" + QByteArray::number(Level + 1) + ".ldr\n";
	}

	return LDraw + "0 FILE m" + QByteArray::number(Levels) + ".ldr\n" + Contents;
}

void lcRenderTests::RenderRepeatedModels_data()
{
	QTest::addColumn<int>("Count");
	QTest::addColumn<int>("SmallCount"); // The picture is the same with less copies.
	QTest::addColumn<int>("Levels");
	QTest::addColumn<QByteArray>("Contents");

	const QByteArray Brick("1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	QByteArray Plates;

	for (int Index = 0; Index < 2000; Index++)
		Plates += "1 " + QByteArray::number(Index % 14 + 1) + ' ' + QByteArray::number(Index % 10 * 20) + ' ' + QByteArray::number(Index / 100 * -8) + ' ' + QByteArray::number(Index / 10 % 10 * 20) + " 1 0 0 0 1 0 0 0 1 3024.dat\n";

	QTest::newRow("3 levels") << 79 << 2 << 3 << Brick;
	QTest::newRow("4 levels") << 22 << 2 << 4 << Brick;
	QTest::newRow("translucent") << 700 << 40 << 2 << QByteArray("1 47 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n");
	QTest::newRow("many parts") << 60 << 2 << 3 << Plates;
}

// Small files can have hundreds of thousands of submodels in the same place, and only a few of them can be seen.
void lcRenderTests::RenderRepeatedModels()
{
	QFETCH(int, Count);
	QFETCH(int, SmallCount);
	QFETCH(int, Levels);
	QFETCH(QByteArray, Contents);

	LC_TEST_NEEDS_PICTURES();

	const QJsonObject Snapshot{ { "width", 200 }, { "height", 150 }, { "viewpoint", "home" }, { "edges", true } };
	QJsonObject ExactSnapshot = Snapshot;
	QImage ExpectedView, ExpectedExport;
	std::vector<lcMcpImage> ExpectedImages;

	ExactSnapshot.insert("detail", "exact");

	// Near pieces have all of their details in projects of any size.
	{
		lcRenderTestWindow Test;
		QVERIFY(Test.Open(lcGetRepeatedModel(SmallCount, Levels, Contents)));
		ExpectedView = Test.GetViewImage();
		ExpectedExport = Test.GetExportImage();
		ExpectedImages = Test.Call("get_snapshot", Snapshot).Images;
		QCOMPARE(ExpectedImages.size(), size_t(1));
	}

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(lcGetRepeatedModel(Count, Levels, Contents)));
	Test.View->MakeCurrent();
	Test.View->mContext->ResetDrawCallCount();

	const QImage View = Test.GetViewImage();
	QVERIFY2(Test.View->mContext->GetDrawCallCount() < 100000, qPrintable(QString::number(Test.View->mContext->GetDrawCallCount())));
	QVERIFY(lcCountDifferentPixels(View, ExpectedView) <= gMeshOrderPixels);
	QVERIFY(lcCountDifferentPixels(Test.GetExportImage(), ExpectedExport) <= gMeshOrderPixels);

	for (const QJsonObject& Arguments : { Snapshot, ExactSnapshot })
	{
		const lcMcpToolResult Result = Test.Call("get_snapshot", Arguments);
		QVERIFY2(Result.Ok && Result.Images.size() == 1, qPrintable(Result.Text));

		// Large projects always have less details in small pictures.
		if (Arguments == Snapshot && Result.Text.contains("simplified"))
			continue;

		QVERIFY(!Result.Text.contains("simplified"));
		QVERIFY(lcCountDifferentPixels(QImage::fromData(Result.Images[0].Bytes), QImage::fromData(ExpectedImages[0].Bytes)) <= gMeshOrderPixels);
	}
}

// If nothing is exactly in the same place, pieces that are close to each other are left out, but not in pictures with all details.
void lcRenderTests::RenderRepeatedModelsLimit()
{
	LC_TEST_NEEDS_PICTURES();

	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Index = 0; Index < 700; Index++)
		LDraw += "1 16 " + QByteArray::number(Index % 28) + " 0 " + QByteArray::number(Index / 28) + " 1 0 0 0 1 0 0 0 1 row.ldr\n";

	LDraw += "0 FILE row.ldr\n";

	for (int Index = 0; Index < 700; Index++)
		LDraw += "1 16 " + QByteArray::number(Index % 28 / 28.0) + ' ' + QByteArray::number(Index / 28) + ' ' + QByteArray::number(Index / 28 / 28.0) + " 1 0 0 0 1 0 0 0 1 pile.ldr\n";

	LDraw += "0 FILE pile.ldr\n";

	for (int Index = 0; Index < 5; Index++)
		LDraw += "1 4 0 " + QByteArray::number(Index * -24) + " 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(LDraw));
	Test.View->MakeCurrent();
	Test.View->mContext->ResetDrawCallCount();
	QVERIFY(!Test.GetViewImage().isNull());
	QVERIFY2(Test.View->mContext->GetDrawCallCount() < 700000, qPrintable(QString::number(Test.View->mContext->GetDrawCallCount())));

	const lcMcpToolResult Result = Test.Call("get_snapshot", { { "width", 200 }, { "height", 150 } });
	QVERIFY2(Result.Ok && Result.Images.size() == 1, qPrintable(Result.Text));
	QVERIFY2(Result.Text.contains("simplified"), qPrintable(Result.Text));
	MCP_ERROR(Test.Call("get_snapshot", { { "width", 200 }, { "height", 150 }, { "detail", "exact" } }), "too many parts for a picture with all details");
}

// Spokes that have the same origin and nearly the same angle, but whose ends are far away from each other.
static QByteArray lcGetWheel(int SpokeCount, int Height)
{
	QByteArray LDraw;

	for (int Index = 0; Index < SpokeCount; Index++)
	{
		const double Angle = 2.0 * LC_PI * Index / SpokeCount;
		const QByteArray Cosine = QByteArray::number(cos(Angle), 'f', 6);
		const QByteArray Sine = QByteArray::number(sin(Angle), 'f', 6);

		LDraw += "1 4 0 " + QByteArray::number(Height) + " 0 " + Cosine + " 0 " + Sine + " 0 1 0 -" + Sine + " 0 " + Cosine + " spoke.ldr\n";
	}

	return LDraw.replace("--", "");
}

static QByteArray lcGetSpoke()
{
	QByteArray LDraw("0 FILE spoke.ldr\n");

	for (int Index = 0; Index < 24; Index++)
		LDraw += "1 16 " + QByteArray::number(400 + Index * 80) + " 0 0 1 0 0 0 1 0 0 0 1 3010.dat\n";

	return LDraw;
}

void lcRenderTests::RenderLimitedWheel_data()
{
	QTest::addColumn<QByteArray>("Contents");
	QTest::addColumn<QByteArray>("Models");
	QTest::addColumn<int>("SpokeCount");
	QTest::addColumn<int>("Size");
	QTest::addColumn<double>("MaxCost");

	QByteArray Nest, Lattice, Section("0 FILE section.ldr\n");

	for (int Level = 0; Level < 3; Level++)
	{
		Nest += "0 FILE nest" + QByteArray::number(Level) + ".ldr\n";

		for (int Index = 0; Index < 79; Index++)
		{
			QByteArray Position[3] = { "0", "0", "0" };

			Position[Level] = QByteArray::number(Index * 0.01);
			Nest += "1 " + QByteArray::number(Level == 2 ? 1 + Index % 14 : 16) + ' ' + Position[0] + ' ' + Position[1] + ' ' + Position[2] + " 1 0 0 0 1 0 0 0 1 " + (Level == 2 ? QByteArray("3001.dat") : "nest" + QByteArray::number(Level + 1) + ".ldr") + '\n';
		}
	}

	for (int Index = 0; Index < 100; Index++)
		Lattice += "1 16 " + QByteArray::number(Index % 10 * 480 - 2160) + " 600 " + QByteArray::number(Index / 10 * 480 - 2160) + " 1 0 0 0 1 0 0 0 1 section.ldr\n";

	for (int Index = 0; Index < 1000; Index++)
		Section += "1 14 " + QByteArray::number(Index % 10 * 48) + ' ' + QByteArray::number(Index / 100 * 48) + ' ' + QByteArray::number(Index / 10 % 10 * 48) + " 1 0 0 0 1 0 0 0 1 3024.dat\n";

	QTest::newRow("nest") << QByteArray("1 16 0 0 0 1 0 0 0 1 0 0 0 1 nest0.ldr\n") << Nest << 360 << 1000 << 0.0;
	QTest::newRow("lattice") << Lattice << Section << 180 << 1600 << 40000.0;
}

// Submodels are only left out if they can't be told apart in the picture.
void lcRenderTests::RenderLimitedWheel()
{
	QFETCH(QByteArray, Contents);
	QFETCH(QByteArray, Models);
	QFETCH(int, SpokeCount);
	QFETCH(int, Size);
	QFETCH(double, MaxCost);

	LC_TEST_NEEDS_PICTURES();

	lcRenderTestWindow Test;
	QVERIFY(Test.Open("0 FILE main.ldr\n" + lcGetWheel(SpokeCount, 0) + Contents + lcGetSpoke() + Models));
	lcSceneLimiter::SetMaxCosts(MaxCost, 0.0);

	const auto CountSpokes = [&Test, Size, SpokeCount](const QJsonObject& Arguments)
	{
		QJsonObject Snapshot{ { "width", Size }, { "height", Size }, { "viewpoint", "top" }, { "edges", false } };

		for (auto Argument = Arguments.begin(); Argument != Arguments.end(); ++Argument)
			Snapshot.insert(Argument.key(), Argument.value());

		const lcMcpToolResult Result = Test.Call("get_snapshot", Snapshot);

		if (!Result.Ok || Result.Images.size() != 1)
			return -1;

		const QImage Image = QImage::fromData(Result.Images[0].Bytes);
		const auto IsRed = [&Image](int x, int y)
		{
			const QColor Color = Image.pixelColor(x, y);

			return Color.red() > 80 && Color.green() < Color.red() / 2 && Color.blue() < Color.red() / 2;
		};

		int Left = Size, Right = 0, Top = Size, Bottom = 0;

		for (int y = 0; y < Size; y++)
			for (int x = 0; x < Size; x++)
				if (IsRed(x, y))
				{
					Left = qMin(Left, x);
					Right = qMax(Right, x);
					Top = qMin(Top, y);
					Bottom = qMax(Bottom, y);
				}

		int Count = 0;

		// Near the ends the spokes don't touch each other.
		for (int Index = 0; Index < SpokeCount; Index++)
		{
			const double Angle = 2.0 * LC_PI * Index / SpokeCount;
			const double Radius = (Right - Left) * 0.47;

			if (IsRed(qRound((Left + Right) / 2.0 + cos(Angle) * Radius), qRound((Top + Bottom) / 2.0 + sin(Angle) * Radius)))
				Count++;
		}

		return Count;
	};

	QCOMPARE(CountSpokes({ { "detail", "exact" } }), SpokeCount);
	QCOMPARE(CountSpokes(QJsonObject()), SpokeCount);
}

// The window and get_snapshot say if pieces are missing, and only then.
void lcRenderTests::LeftOutNotice()
{
	LC_TEST_NEEDS_PICTURES();

	// Nothing is a copy of something else, and submodels with translucent pieces can't be simplified.
	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Index = 0; Index < 400; Index++)
		LDraw += "1 " + QByteArray::number(Index % 2 ? 47 : 41) + ' ' + QByteArray::number(Index % 20 * 40) + " 0 " + QByteArray::number(Index / 20 * 40) + " 1 0 0 0 1 0 0 0 1 brick.ldr\n";

	LDraw += "0 FILE brick.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n";

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(LDraw));
	Test.SetCamera(lcVector3(1500.0f, -1600.0f, 1500.0f), lcVector3(400.0f, 400.0f, 0.0f));

	const QLabel* Label = Test.Window->findChild<QLabel*>("leftOutPieces");
	const QJsonObject Snapshot{ { "width", 200 }, { "height", 150 } };
	QVERIFY(Label);

	const auto Redraw = [&Test]()
	{
		const bool Drawn = !Test.GetViewImage().isNull();
		QCoreApplication::processEvents();
		return Drawn;
	};

	QVERIFY(Redraw());
	QVERIFY(Label->isHidden());

	lcMcpToolResult Result = Test.Call("get_snapshot", Snapshot);
	QVERIFY2(Result.Ok, qPrintable(Result.Text));
	QVERIFY2(!Result.Text.contains("simplified") && !Result.Text.contains("missing") && !Result.Text.contains("once"), qPrintable(Result.Text));
	QVERIFY(!Result.Data.isObject());

	// Not enough for all of them.
	lcSceneLimiter::SetMaxCosts(150.0, 0.0);
	QVERIFY(Redraw());
	QVERIFY(!Label->isHidden());
	QVERIFY2(Label->text().contains("pieces are not shown"), qPrintable(Label->text()));

	Result = Test.Call("get_snapshot", Snapshot);
	QVERIFY2(Result.Ok && Result.Images.size() == 1, qPrintable(Result.Text));

	const int Count = Result.Data.toObject()["left_out_pieces"].toInt();
	QVERIFY2(Count > 100 && Count < 400, qPrintable(Result.Text));
	QVERIFY(Result.Data.toObject()["simplified"].toBool());
	QVERIFY(Result.Data.toObject()["limit_level"].toInt() > 1);
	QVERIFY(Result.Data.toObject().contains("exact_seconds"));
	QVERIFY2(Result.Text.contains(QString::number(Count) + " pieces are missing") && Result.Text.contains("detail \"exact\" for all of them, which may take about 1 seconds"), qPrintable(Result.Text));

	QJsonObject ExactSnapshot = Snapshot;
	ExactSnapshot.insert("detail", "exact");
	Result = Test.Call("get_snapshot", ExactSnapshot);
	QVERIFY2(Result.Ok && !Result.Text.contains("missing"), qPrintable(Result.Text));

	// Too much for a picture with all details as well.
	lcSceneLimiter::SetMaxCosts(150.0, 200.0);
	Result = Test.Call("get_snapshot", Snapshot);
	QVERIFY2(Result.Ok && Result.Text.contains("too many of them for detail \"exact\""), qPrintable(Result.Text));
	MCP_ERROR(Test.Call("get_snapshot", ExactSnapshot), "too many parts for a picture with all details");

	lcSceneLimiter::SetMaxCosts(0.0, 0.0);
	QVERIFY(Redraw());
	QVERIFY(Label->isHidden());

	// Exact copies can be left out without anything missing.
	QByteArray Copies("0 FILE main.ldr\n");

	for (int Index = 0; Index < 400; Index++)
		Copies += "1 4 " + QByteArray::number(Index % 2 * 40) + " 0 0 1 0 0 0 1 0 0 0 1 brick.ldr\n";

	lcRenderTestWindow CopiesTest;
	QVERIFY(CopiesTest.Open(Copies + "0 FILE brick.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n"));
	lcSceneLimiter::SetMaxCosts(150.0, 0.0);
	QVERIFY(!CopiesTest.GetViewImage().isNull());
	QCoreApplication::processEvents();
	QVERIFY(CopiesTest.Window->findChild<QLabel*>("leftOutPieces")->isHidden());
	Result = CopiesTest.Call("get_snapshot", Snapshot);
	QVERIFY2(Result.Ok && Result.Text.contains("Copies in the same place were drawn once") && !Result.Text.contains("missing") && !Result.Text.contains("simplified"), qPrintable(Result.Text));
	QVERIFY(Result.Data.toObject()["copies_drawn_once"].toBool());
	QCOMPARE(Result.Data.toObject()["left_out_pieces"].toInt(), 0);
	QVERIFY(!Result.Data.toObject()["simplified"].toBool());
}

// Images are never made without some of the pieces, and the error says why.
void lcRenderTests::TooManyPiecesError()
{
	LC_TEST_NEEDS_PICTURES();

	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Index = 0; Index < 100; Index++)
		LDraw += "1 4 " + QByteArray::number(Index % 10 * 20) + " 0 " + QByteArray::number(Index / 10 * 20) + " 1 0 0 0 1 0 0 0 1 part.ldr\n";

	LDraw += "0 FILE part.ldr\n1 16 0 0 0 1 0 0 0 1 0 0 0 1 3005.dat\n";

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(LDraw));

	const QTemporaryDir Directory;
	const QString FileName = Directory.filePath("image.png");
	const QString Expected("The model has too many pieces for an image with all details.");
	lcResult<void> Saved = Test.GetModel()->SaveStepImages(FileName, false, 64, 64, 1, 1, lcBackgroundOptions(), nullptr);
	QVERIFY2(Saved, qPrintable(Saved ? QString() : Saved.error()));
	QVERIFY(QFile::remove(FileName));

	lcSceneLimiter::SetMaxCosts(30.0, 30.0);

	Saved = Test.GetModel()->SaveStepImages(FileName, false, 64, 64, 1, 1, lcBackgroundOptions(), nullptr);
	QVERIFY(!Saved);
	QCOMPARE(Saved.error(), Expected);
	QVERIFY(!QFile::exists(FileName));

	// The first page is for the submodel.
	const lcMcpToolResult Page = Test.Call("get_instructions_page", { { "page", 1 }, { "width", 200 } });
	QVERIFY2(Page.Ok, qPrintable(Page.Text));
	MCP_ERROR(Test.Call("get_instructions_page", { { "page", 2 }, { "width", 200 } }), Expected.toLatin1().constData());

	// All pieces are in the page if they aren't too many for that.
	lcSceneLimiter::SetMaxCosts(0.0, 0.0);
	const lcMcpToolResult Complete = Test.Call("get_instructions_page", { { "page", 2 }, { "width", 200 } });
	lcSceneLimiter::SetMaxCosts(30.0, 1000.0);
	const lcMcpToolResult Limited = Test.Call("get_instructions_page", { { "page", 2 }, { "width", 200 } });
	QVERIFY2(Complete.Ok && Limited.Ok, qPrintable(Limited.Text));
	QVERIFY(lcCountDifferentPixels(QImage::fromData(Limited.Images[0].Bytes), QImage::fromData(Complete.Images[0].Bytes)) <= gMeshOrderPixels);
	lcSceneLimiter::SetMaxCosts(30.0, 30.0);

	// These show a message.
	QStringList Messages;
	const auto CloseMessage = [&Messages]()
	{
		QMessageBox* const Message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());

		if (Message)
		{
			Messages.append(Message->text());
			Message->accept();
		}
	};

	QTimer::singleShot(0, Test.Window.get(), CloseMessage);
	QVERIFY(Test.GetModel()->GetStepImage(64, 64, 1).isNull());
	QTimer::singleShot(0, Test.Window.get(), CloseMessage);
	QVERIFY(Test.View->GetStepImage(1).isNull());
	QTimer::singleShot(0, Test.Window.get(), CloseMessage);
	Saved = Test.View->SaveStepImages(FileName, false, 1, 1, {});
	QVERIFY(!Saved);
	QCOMPARE(Saved.error(), Expected);
	QCOMPARE(Messages, QStringList({ Expected, Expected, Expected }));
}

// Copies of a piece in the model that is edited are drawn once too, but selected pieces are always drawn.
void lcRenderTests::EditedCopies()
{
	LC_TEST_NEEDS_PICTURES();

	const auto GetModel = [](int Count)
	{
		QByteArray LDraw("0 FILE main.ldr\n");

		for (int Index = 0; Index < Count; Index++)
			LDraw += "1 4 " + QByteArray::number(Index % 3 * 90) + " 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n";

		return LDraw;
	};

	QImage Expected, ExpectedExport;

	{
		lcRenderTestWindow Test;
		QVERIFY(Test.Open(GetModel(3)));
		Expected = Test.GetViewImage();
		ExpectedExport = Test.GetExportImage();
	}

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(GetModel(3000)));
	lcSceneLimiter::SetMaxCosts(200.0, 0.0);

	const auto GetDrawCallCount = [&Test]()
	{
		Test.View->MakeCurrent();
		Test.View->mContext->ResetDrawCallCount();

		return Test.GetViewImage().isNull() ? -1 : Test.View->mContext->GetDrawCallCount();
	};

	const int Count = GetDrawCallCount();
	QVERIFY2(Count > 0 && Count < 100, qPrintable(QString::number(Count)));
	QVERIFY(lcCountDifferentPixels(Test.GetViewImage(), Expected) <= gMeshOrderPixels);
	QVERIFY(lcCountDifferentPixels(Test.GetExportImage(), ExpectedExport) <= gMeshOrderPixels);
	QVERIFY(Test.Window->findChild<QLabel*>("leftOutPieces")->isHidden());

	std::vector<size_t> Indices(1000);
	std::iota(Indices.begin(), Indices.end(), 0);
	Test.Select(Indices, 0);
	QVERIFY(GetDrawCallCount() > 1000);
}

// A click finds the same piece if there are many copies in the same place, without testing each of them.
void lcRenderTests::RayTestCopies()
{
	const auto GetHit = [](int Count, lcObjectRayTest& RayTest)
	{
		lcMcpTestWindow Test;

		if (!Test.Load(lcGetRepeatedModel(Count, 3, "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n")))
			return -1;

		const lcModel* Model = lcGetActiveProject()->GetMainModel();

		Model->WaitForAssets();
		RayTest.ViewCamera = nullptr;
		RayTest.PiecesOnly = true;
		RayTest.IgnoreSelected = false;
		RayTest.Start = lcVector3(3.0f, 2.0f, 500.0f);
		RayTest.End = lcVector3(3.0f, 2.0f, -500.0f);
		Model->RayTest(RayTest);

		for (size_t Index = 0; Index < Model->GetPieces().size(); Index++)
			if (Model->GetPieces()[Index].get() == RayTest.ObjectSection.Object)
				return static_cast<int>(Index);

		return -1;
	};

	lcObjectRayTest Expected, Actual;

	// The last one that was added is selected.
	QCOMPARE(GetHit(2, Expected), 1);
	QCOMPARE(GetHit(79, Actual), 78);
	QCOMPARE(Actual.Distance, Expected.Distance);
	QVERIFY(Expected.PieceRayTest.GetResultCount() > 0);
	QCOMPARE(Actual.PieceRayTest.GetResultCount(), Expected.PieceRayTest.GetResultCount());
}

// If there are too many different pieces in the model that is edited, some are left out until they are selected. This doesn't depend on their number, but on how much there is to draw.
void lcRenderTests::EditedPiecesLimit()
{
	LC_TEST_NEEDS_PICTURES();

	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Index = 0; Index < 400; Index++)
		LDraw += "1 " + QByteArray::number(Index % 2 + 1) + ' ' + QByteArray::number(Index % 20 * 40) + " 0 " + QByteArray::number(Index / 20 * 40) + " 1 0 0 0 1 0 0 0 1 3005.dat\n";

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(LDraw));
	Test.SetCamera(lcVector3(1500.0f, -1600.0f, 1500.0f), lcVector3(400.0f, 400.0f, 0.0f));

	const QLabel* Label = Test.Window->findChild<QLabel*>("leftOutPieces");
	const QImage Expected = Test.GetViewImage();

	// Small pieces don't need much.
	lcSceneLimiter::SetMaxCosts(100.0, 0.0);
	QCOMPARE(Test.GetViewImage(), Expected);

	lcSceneLimiter::SetMaxCosts(1.0, 0.0);
	QVERIFY(Test.GetViewImage() != Expected);
	QCoreApplication::processEvents();
	QVERIFY(!Label->isHidden());

	const qint64 LeftOutCount = Test.View->GetLeftOutPieceCount();
	QVERIFY2(LeftOutCount > 50 && LeftOutCount < 400, qPrintable(QString::number(LeftOutCount)));

	// A click finds each of them, and then it's drawn.
	const auto CountSelectedPixels = [](const QImage& Image)
	{
		int Count = 0;

		for (int y = 0; y < Image.height(); y++)
			for (int x = 0; x < Image.width(); x++)
			{
				const QColor Color = Image.pixelColor(x, y);

				if (Color.red() > Color.green() + 50 && Color.blue() > Color.green() + 50)
					Count++;
			}

		return Count;
	};

	lcGetPreferences().mObjectFocusedColor = LC_RGBA(255, 0, 255, 255);
	QCOMPARE(CountSelectedPixels(Test.GetViewImage()), 0);
	int FoundCount = 0;

	for (int Index = 0; Index < 400; Index += 21)
	{
		const lcPiece* Piece = Test.GetModel()->GetPieces()[Index].get();
		const lcVector3 Center = lcMul31(lcVector3(0.0f, 0.0f, -10.0f), Piece->mModelWorld);
		const lcVector3 Point = Test.View->ProjectPoint(Center);

		Test.View->SetMousePosition(qRound(Point.x), qRound(Point.y));

		const lcObjectSection Section = Test.View->FindObjectUnderPointer(false, false);

		if (Section.Object != Piece)
			continue;

		FoundCount++;
		Test.Select({ static_cast<size_t>(Index) }, Index);
		QVERIFY(CountSelectedPixels(Test.GetViewImage()) > 0);
	}

	QVERIFY2(FoundCount == 20, qPrintable(QString::number(FoundCount)));
}

// A picture of a model that has too many pieces without submodels is simplified like a submodel, and nothing is missing.
void lcRenderTests::LargeFlatSnapshot()
{
	LC_TEST_NEEDS_PICTURES();

	QByteArray LDraw("0 FILE main.ldr\n");

	for (int Index = 0; Index < 3600; Index++)
		LDraw += "1 " + QByteArray::number(Index / 600 + 1) + ' ' + QByteArray::number(Index % 60 * 20) + " 0 " + QByteArray::number(Index / 60 * 20) + " 1 0 0 0 1 0 0 0 1 3070b.dat\n";

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(LDraw));

	const QJsonObject Snapshot{ { "width", 400 }, { "height", 400 }, { "viewpoint", "top" }, { "edges", false } };
	const lcMcpToolResult Expected = Test.Call("get_snapshot", Snapshot);
	QVERIFY2(Expected.Ok && !Expected.Data.isObject(), qPrintable(Expected.Text));

	lcSceneLimiter::SetMaxCosts(1000.0, 0.0);

	const lcMcpToolResult Result = Test.Call("get_snapshot", Snapshot);
	QVERIFY2(Result.Ok && Result.Text.contains("simplified because there is too much to draw") && !Result.Text.contains("missing"), qPrintable(Result.Text));
	QCOMPARE(Result.Data.toObject()["left_out_pieces"].toInt(), 0);

	// The faces are the same.
	const int Count = lcCountDifferentPixels(QImage::fromData(Result.Images[0].Bytes), QImage::fromData(Expected.Images[0].Bytes));
	QVERIFY2(Count < 400 * 400 / 20, qPrintable(QString::number(Count)));
}

// Everything that isn't added has a copy that was added, and none of the corners of their boxes are further apart in the picture than half a pixel.
void lcRenderTests::LimitedCopies()
{
	const auto Check = [](bool Orthographic)
	{
		const lcBoundingBox BoundingBox{ lcVector3(-400.0f, -10.0f, 0.0f), lcVector3(20.0f, 10.0f, 24.0f) };
		const lcMatrix44 ViewMatrix = lcMatrix44LookAt(lcVector3(900.0f, -1200.0f, 800.0f), lcVector3(0.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 1.0f));
		const lcMatrix44 ProjectionMatrix = Orthographic ? lcMatrix44Ortho(-500.0f, 500.0f, -400.0f, 400.0f, 1.0f, 5000.0f) : lcMatrix44Perspective(45.0f, 1.25f, 1.0f, 5000.0f);
		const auto GetCorners = [&](const lcMatrix44& WorldMatrix)
		{
			lcVector3 Points[8];
			std::array<lcVector3, 8> Corners;

			lcGetBoxCorners(BoundingBox, Points);

			for (size_t Index = 0; Index < Corners.size(); Index++)
			{
				const lcVector4 Position = lcMul4(lcVector4(lcMul31(lcMul31(Points[Index], WorldMatrix), ViewMatrix), 1.0f), ProjectionMatrix);
				Corners[Index] = lcVector3(Position.x / Position.w * 500.0f, Position.y / Position.w * 400.0f, 0.0f);
			}

			return Corners;
		};

		lcSceneLimiter Limiter;
		std::vector<std::array<lcVector3, 8>> Added;
		std::mt19937 Random(16);
		std::uniform_real_distribution<float> Distribution(-1.0f, 1.0f);
		int CopyCount = 0;

		lcSceneLimiter::SetMaxCosts(100000.0, 0.0);
		Limiter.Begin(lcSceneLimit::Simplify, lcRenderOptions(), 1000 * 800);

		// The first level that can leave out copies in almost the same place.
		while (Limiter.GetLevel() < 2)
		{
			while (!Limiter.IsExceeded())
				Limiter.AddMesh(lcSceneInstance{ nullptr, nullptr, BoundingBox, ViewMatrix, 4, lcRenderMeshState::Default, false, false, 1.0f }, 1000000);

			if (!Limiter.BeginNextLevel())
				return -1;
		}

		for (int Index = 0; Index < 5000; Index++)
		{
			const float Angle = (Index % 3) * 0.005f + Distribution(Random) * 0.0002f;
			lcMatrix44 WorldMatrix = lcMul(lcMatrix44RotationZ(Angle), lcMatrix44Translation(lcVector3(Distribution(Random), Distribution(Random), Distribution(Random)) * 0.2f));
			const float Distance = Orthographic ? 1.0f : 1000.0f;
			const lcSceneInstance Instance{ &BoundingBox, nullptr, BoundingBox, WorldMatrix, 4, lcRenderMeshState::Default, false, false, ProjectionMatrix[1][1] * 400.0f / Distance };
			const std::array<lcVector3, 8> Corners = GetCorners(WorldMatrix);

			if (Limiter.AddMesh(Instance, 0))
			{
				Added.push_back(Corners);
				continue;
			}

			CopyCount++;

			if (Limiter.IsExceeded() || std::none_of(Added.begin(), Added.end(), [&Corners](const std::array<lcVector3, 8>& Other)
			{
				for (size_t Corner = 0; Corner < Corners.size(); Corner++)
					if (lcLength(Corners[Corner] - Other[Corner]) > 0.5f)
						return false;

				return true;
			}))
				return -2;
		}

		return CopyCount;
	};

	const int OrthographicCount = Check(true);
	const int PerspectiveCount = Check(false);
	lcSceneLimiter::SetMaxCosts(0.0, 0.0);
	QVERIFY2(OrthographicCount > 1000, qPrintable(QString::number(OrthographicCount)));
	QVERIFY2(PerspectiveCount > 1000, qPrintable(QString::number(PerspectiveCount)));
}

// If something has to be left out, it's the smallest pieces, and the same ones after the camera moved a little.
void lcRenderTests::LimitedOrder()
{
	const lcBoundingBox BoundingBox{ lcVector3(-1.0f, -1.0f, -1.0f), lcVector3(1.0f, 1.0f, 1.0f) };

	const auto GetAdded = [&BoundingBox](float Zoom)
	{
		lcSceneLimiter Limiter;
		std::vector<bool> Added;

		Limiter.Begin(lcSceneLimit::Simplify, lcRenderOptions(), 1000 * 1000);

		do
		{
			std::mt19937 Random(16);
			std::uniform_real_distribution<float> Distribution(0.0f, 1.0f);

			Added.clear();

			for (int Index = 0; Index < 3000; Index++)
			{
				const float Size = Index % 2 ? 2.0f + Distribution(Random) : 60.0f + Distribution(Random) * 5.0f;
				lcMatrix44 WorldMatrix = lcMul(lcMatrix44Scale(lcVector3(Size, Size, Size)), lcMatrix44Translation(lcVector3(Distribution(Random), Distribution(Random), Distribution(Random)) * 900.0f));

				Added.push_back(Limiter.AddMesh(lcSceneInstance{ &BoundingBox, nullptr, BoundingBox, WorldMatrix, 4, lcRenderMeshState::Default, false, false, Zoom }, 0));
			}
		}
		while (Limiter.BeginNextLevel());

		if (Limiter.GetLeftOutCount() != std::count(Added.begin(), Added.end(), false))
			Added.clear();

		return Added;
	};

	// The large ones need about 8,500, and the small ones 1,500.
	lcSceneLimiter::SetMaxCosts(9300.0, 0.0);
	const std::vector<bool> WithoutSmallOnes = GetAdded(1.0f);
	const std::vector<bool> AfterMove = GetAdded(1.002f);
	lcSceneLimiter::SetMaxCosts(4000.0, 0.0);
	const std::vector<bool> WithoutLargeOnes = GetAdded(1.0f);
	lcSceneLimiter::SetMaxCosts(0.0, 0.0);

	QCOMPARE(WithoutSmallOnes.size(), size_t(3000));
	QCOMPARE(AfterMove.size(), size_t(3000));
	QCOMPARE(WithoutLargeOnes.size(), size_t(3000));

	int SmallCount = 0, LargeCount = 0, MoveCount = 0;

	for (size_t Index = 0; Index < WithoutSmallOnes.size(); Index++)
	{
		QVERIFY(Index % 2 || WithoutSmallOnes[Index]);
		QVERIFY(Index % 2 == 0 || !WithoutLargeOnes[Index]);
		SmallCount += Index % 2 && WithoutSmallOnes[Index] ? 1 : 0;
		LargeCount += Index % 2 == 0 && WithoutLargeOnes[Index] ? 1 : 0;
		MoveCount += WithoutSmallOnes[Index] != AfterMove[Index] ? 1 : 0;
	}

	qDebug("%d small and %d large ones, %d different after a move", SmallCount, LargeCount, MoveCount);
	QVERIFY(SmallCount > 0 && SmallCount < 1500);
	QVERIFY(LargeCount > 300 && LargeCount < 1500);
	QVERIFY(MoveCount < 100);
}

void lcRenderTests::McpSnapshotDetail()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(lcGetBlockModel(12, "")));

	const auto GetSnapshot = [&Test](const QJsonValue& Detail, int Size, bool Simplified)
	{
		QJsonObject Arguments{ { "width", Size }, { "height", Size }, { "viewpoint", "home" } };

		if (!Detail.isUndefined())
			Arguments.insert("detail", Detail);

		const lcMcpToolResult Result = Test.Call("get_snapshot", Arguments);

		if (!Result.Ok || Result.Images.size() != 1 || Result.Text.contains("simplified because the model is large") != Simplified)
			return QImage();

		return QImage::fromData(Result.Images[0].Bytes, "PNG");
	};

	const QJsonValue Undefined(QJsonValue::Undefined);
	const QImage Expected = GetSnapshot(Undefined, 40, false);
	QVERIFY(!Expected.isNull());

	lcModelProxy::SetLargeModelSize(1);

	const QImage Simplified = GetSnapshot(Undefined, 40, true);
	QVERIFY(!Simplified.isNull());
	QVERIFY(Simplified != Expected);
	QCOMPARE(GetSnapshot("auto", 40, true), Simplified);
	QVERIFY(lcCountDifferentPixels(GetSnapshot("exact", 40, false), Expected) <= 40);

	// Near pieces have all details without asking for it.
	QVERIFY(!GetSnapshot(Undefined, 600, false).isNull());

	MCP_ERROR(Test.Call("get_snapshot", { { "detail", "low" } }), "detail");
}

// Several views and thumbnails are drawn in turns, so geometry that wasn't needed in the last frame can still be in use.
void lcRenderTests::RenderLargeModelBuffers()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	lcRenderTestWindow Test;
	QVERIFY(Test.Open(lcGetBlockModel(12, "")));
	Test.SetCamera(lcVector3(1500.0f, -1600.0f, 3000.0f), lcVector3(110.0f, 110.0f, 264.0f));
	lcModelProxy::SetLargeModelSize(1);
	lcModelProxy::SetMaxBuffersSize(1);

	QVERIFY(!Test.GetViewImage().isNull());
	const size_t Size = lcModelProxy::GetBuffersSize();
	QVERIFY(Size > 0);

	// Images of files don't use simplified geometry.
	for (int Frame = 0; Frame < 5; Frame++)
		QVERIFY(!Test.GetExportImage().isNull());

	QCOMPARE(lcModelProxy::GetBuffersSize(), Size);

	for (int Frame = 0; Frame < 100; Frame++)
		QVERIFY(!Test.GetExportImage().isNull());

	QCOMPARE(lcModelProxy::GetBuffersSize(), size_t(0));
}

// A part can become ready without another mesh, for example if it's a model.
void lcRenderTests::LargeModelAssetState()
{
	lcMcpTestWindow Test;
	QVERIFY(Test.Load(lcGetBlockModel(2, "")));

	lcModel* Model = lcGetActiveProject()->GetModel("main.ldr");
	QVERIFY(Model->EnsureAssetsReady());

	lcPieceData* PieceData = Model->GetPieces()[0]->mPieceData.Get();
	lcModelProxy& Proxy = Model->GetProxy();
	const lcAssetState State = PieceData->GetAssetState();

	Proxy.Update();
	QVERIFY(!Proxy.IsIncomplete());

	PieceData->SetAssetState(lcAssetState::Failed);
	Proxy.Update();
	const bool WasIncomplete = Proxy.IsIncomplete();

	PieceData->SetAssetState(State);
	Proxy.Update();
	QVERIFY(WasIncomplete);
	QVERIFY(!Proxy.IsIncomplete());
}

// The size of a large model is calculated from the sizes of its submodels, without looking at each piece again.
void lcRenderTests::LargeModelBounds()
{
	struct SizeScope
	{
		~SizeScope()
		{
			lcModelProxy::SetLargeModelSize(Size);
		}

		int Size = lcModelProxy::GetLargeModelSize();
	};

	const SizeScope Scope;
	lcMcpTestWindow Window;
	QVERIFY(Window.Load(gRenderModel));
	Window.GetModel()->WaitForAssets();

	const auto GetBounds = [&Window](bool Large)
	{
		lcModelProxy::SetLargeModelSize(Large ? 1 : 1000000);

		std::vector<float> Values;
		lcVector3 Min, Max;
		std::vector<lcModel*> UpdatedModels;
		lcModel* Model = Window.GetModel();

		Model->GetVisiblePiecesBoundingBox(Min, Max);
		Model->UpdatePieceData(UpdatedModels);

		const lcBoundingBox& Box = Model->GetPieceData()->GetBoundingBox();
		lcVector3 PointsMin(FLT_MAX, FLT_MAX, FLT_MAX), PointsMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);

		for (const lcVector3& Point : Model->GetPiecesBoundingBoxPoints(lcGeometryBoundsMode::IncludeFallback))
		{
			PointsMin = lcMin(PointsMin, Point);
			PointsMax = lcMax(PointsMax, Point);
		}

		for (const lcVector3& Vector : { Min, Max, Box.Min, Box.Max, PointsMin, PointsMax })
			Values.insert(Values.end(), { Vector.x, Vector.y, Vector.z });

		return Values;
	};

	const auto IsSame = [](const std::vector<float>& First, const std::vector<float>& Second)
	{
		return std::equal(First.begin(), First.end(), Second.begin(), Second.end(), [](float a, float b) { return fabsf(a - b) < 0.01f; });
	};

	std::vector<float> Previous = GetBounds(false);
	QVERIFY(IsSame(GetBounds(true), Previous));

	const auto Move = [](lcModel* Model, lcPiece* Piece, const lcVector3& Position)
	{
		lcPieceEdit Edit;
		Edit.Type = lcPieceEditType::Move;
		Edit.Pieces = { Piece };
		Edit.Position = Position;
		Model->EditPieces({ Edit }, "Move", nullptr);
	};

	lcModel* Roof = lcGetActiveProject()->GetModel("roof.ldr");
	lcModel* House = lcGetActiveProject()->GetModel("house.ldr");

	const std::vector<std::pair<const char*, std::function<void()>>> Changes =
	{
		{ "move in the inner submodel", [&]() { Move(Roof, Roof->GetPieces().back().get(), lcVector3(400.0f, 30.0f, 200.0f)); } },
		{ "undo", [&]() { Roof->UndoAction(); } },
		{ "redo", [&]() { Roof->RedoAction(); } },
		{ "hide", [&]() { Roof->GetPieces().back()->SetHidden(true); } },
		{ "move in the outer submodel", [&]() { Move(House, House->GetPieces().back().get(), lcVector3(-500.0f, 0.0f, 0.0f)); } },
		{ "move a submodel", [&]() { Move(Window.GetModel(), Window.GetModel()->GetPieces()[4].get(), lcVector3(0.0f, 900.0f, 0.0f)); } }
	};

	for (const auto& [Name, Change] : Changes)
	{
		Change();

		// The new size has to be known without the slow way.
		const std::vector<float> Large = GetBounds(true);
		QVERIFY2(!IsSame(Large, Previous), Name);

		Previous = GetBounds(false);
		QVERIFY2(IsSame(Large, Previous), Name);

		// The box of the model for the ones that use it, which isn't calculated again if nothing changed.
		QVERIFY2(IsSame(std::vector<float>(Previous.begin(), Previous.begin() + 6), std::vector<float>(Previous.begin() + 6, Previous.begin() + 12)), Name);
	}
}

void lcRenderTests::DirectGeometryBounds()
{
	QTemporaryDir Directory;
	QVERIFY(Directory.isValid());

	QFile MainFile(Directory.filePath("main.ldr"));
	QVERIFY(MainFile.open(QIODevice::WriteOnly));
	MainFile.write("0 Direct\n3 16 0 0 0 1000 0 0 0 1000 0\n");
	MainFile.close();

	Project Host;
	QVERIFY(Host.Load(MainFile.fileName()));

	lcModel* Main = Host.GetMainModel();
	std::vector<lcModel*> UpdatedModels;

	// Called while the triangle is loading, and again after that.
	Main->UpdatePieceData(UpdatedModels);
	QVERIFY(Main->GetPieceData()->GetBoundingBox().Max.x < 999.0f);
	Main->WaitForAssets();
	QCOMPARE(Main->GetPieceData()->GetBoundingBox().Max.x, 1000.0f);
}

// The colors of problems are only for the window, also in models that are drawn with simplified geometry from far away.
void lcRenderTests::RenderProblems()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	const auto CountPixels = [](const QImage& Image, const std::function<bool(QRgb)>& Function)
	{
		int Count = 0;

		for (int y = 0; y < Image.height(); y++)
			for (int x = 0; x < Image.width(); x++)
				Count += Function(Image.pixel(x, y));

		return Count;
	};

	// White bricks are only red or orange because of the tint.
	const auto IsRed = [](QRgb Color) { return qRed(Color) > 100 && qGreen(Color) < qRed(Color) / 2 && qAbs(qGreen(Color) - qBlue(Color)) < 10; };
	const auto IsOrange = [](QRgb Color) { return qRed(Color) > 100 && qGreen(Color) > qRed(Color) / 2 && qGreen(Color) > qBlue(Color) + 40; };

	for (const int LargeModelSize : { INT_MAX, 1 })
	{
		lcRenderTestScope Scope;
		QVERIFY(Scope.Valid);
		lcModelProxy::SetLargeModelSize(LargeModelSize);

		lcRenderTestWindow Test;
		QVERIFY(Test.Open("0 FILE main.ldr\n"
			"1 15 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
			"1 15 0 -24 80 1 0 0 0 1 0 0 0 1 house.ldr\n"
			"0 FILE house.ldr\n"
			"1 15 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
			"1 15 20 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
			"1 15 0 -72 0 1 0 0 0 1 0 0 0 1 3001.dat\n"));

		const QImage View = Test.GetViewImage();
		const QImage Export = Test.GetExportImage();
		QCOMPARE(CountPixels(View, IsRed), 0);
		QCOMPARE(CountPixels(View, IsOrange), 0);

		Test.Window->mActions[LC_VIEW_HIGHLIGHT_PROBLEMS]->trigger();
		QTRY_VERIFY(Test.Window->GetProblems(Test.GetModel()));

		const lcProblemSet* const Problems = Test.Window->GetProblems(Test.GetModel());
		QCOMPARE(Problems->OverlapCount, size_t(1));
		QCOMPARE(Problems->LooseCount, size_t(1));

		const QImage Tinted = Test.GetViewImage();
		QVERIFY(CountPixels(Tinted, IsRed) > 500);
		QVERIFY(CountPixels(Tinted, IsOrange) > 500);
		QVERIFY(lcCountDifferentPixels(Test.GetExportImage(), Export) <= gMeshOrderPixels);

		// The selection is more important.
		Test.Select({ 1 }, 1);
		QCOMPARE(CountPixels(Test.GetViewImage(), IsRed), 0);
		Test.GetModel()->ClearSelectionAction();

		Test.Window->mActions[LC_VIEW_HIGHLIGHT_PROBLEMS]->trigger();
		QVERIFY(!Test.Window->GetProblems(Test.GetModel()));
		QCOMPARE(CountPixels(Test.GetViewImage(), IsRed), 0);
	}
}
