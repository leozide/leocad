#include "lc_global.h"
#include "lc_render_test.h"
#include "lc_mcptestproject.h"
#include "lc_context.h"
#include "lc_view.h"
#include "lc_viewwidget.h"
#include "camera.h"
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

// Other tests need to run without a renderer and with the original preferences.
struct lcRenderTestScope
{
	lcRenderTestScope()
	{
		Valid = lcContext::InitializeRenderer(true).has_value();

		lcPreferences& Settings = lcGetPreferences();
		Settings.mShadingMode = lcShadingMode::DefaultLights;
		Settings.mHighlightRenderMode = lcHighlightRenderMode::Tint;
		Settings.mDrawEdgeLines = true;
		Settings.mDrawConditionalLines = true;
		Settings.mLineWidth = 1.0f;
		Settings.mFadeSteps = false;
		Settings.mHighlightNewParts = false;
		Settings.mAllowLOD = true;
	}

	~lcRenderTestScope()
	{
		lcGetPreferences() = Preferences;
		lcContext::ShutdownRenderer();
	}

	lcPreferences Preferences = lcGetPreferences();
	bool Valid = false;
};

struct lcRenderTestWindow : public lcMcpTestWindow
{
	bool Open(const QByteArray& LDraw)
	{
		QImage Texture(16, 16, QImage::Format_RGB888);

		for (int y = 0; y < Texture.height(); y++)
			for (int x = 0; x < Texture.width(); x++)
				Texture.setPixelColor(x, y, (x / 4 + y / 4) % 2 ? QColor(255, 128, 0) : QColor(0, 64, 255));

		if (!Test.Directory.isValid() || !Texture.save(Test.Directory.filePath("sign.png")) || !Load(LDraw))
			return false;

		View = Window->GetActiveView();
		View->GetWidget()->setFixedSize(320, 240);
		Window->show();

		if (!QTest::qWaitForWindowExposed(Window.get()))
			return false;

		GetModel()->WaitForAssets();
		SetCamera(lcVector3(180.0f, -260.0f, 190.0f), lcVector3(0.0f, 0.0f, 20.0f));

		return true;
	}

	void SetCamera(const lcVector3& Position, const lcVector3& Target)
	{
		View->SetViewpoint(Position, Target, lcVector3(0.0f, 0.0f, 1.0f));
	}

	// The same as the window, including the selection.
	QImage GetViewImage() const
	{
		return View->GetWidget()->grabFramebuffer().convertToFormat(QImage::Format_RGB32);
	}

	// What get_snapshot and the image export draw.
	QImage GetExportImage(std::optional<bool> DrawEdgeLines = std::nullopt) const
	{
		lcCamera Camera(true);
		lcBackgroundOptions Background;

		Background.Mode = lcBackgroundMode::Opaque;
		View->CopyCameraPosition(&Camera);

		const lcResult<QImage> Image = GetModel()->RenderStepImage(false, 320, 240, GetModel()->GetCurrentStep(), &Camera, Background, DrawEdgeLines);

		return Image ? Image.value() : QImage();
	}

	std::vector<lcObject*> GetObjects() const
	{
		std::vector<lcObject*> Objects;

		for (const std::unique_ptr<lcPiece>& Piece : View->GetActiveModel()->GetPieces())
			Objects.push_back(Piece.get());

		return Objects;
	}

	void Select(const std::vector<size_t>& Indices, size_t Focus)
	{
		const std::vector<lcObject*> Objects = GetObjects();
		std::vector<lcObject*> Selection;

		for (size_t Index : Indices)
			Selection.push_back(Objects[Index]);

		View->GetActiveModel()->SetSelectionAndFocusAction(Selection, Objects[Focus], LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	}

	lcView* View = nullptr;
};

// Meshes are drawn in the order of their addresses, so pixels where two pieces touch can have the color of either one in another project.
static constexpr int gMeshOrderPixels = 320 * 240 / 400;

static int lcCountDifferentPixels(const QImage& First, const QImage& Second)
{
	int Count = 0;

	if (First.size() != Second.size())
		return INT_MAX;

	for (int y = 0; y < First.height(); y++)
		for (int x = 0; x < First.width(); x++)
			if (First.pixel(x, y) != Second.pixel(x, y))
				Count++;

	return Count;
}

// Different versions of Mesa don't draw the same pixels, so there are no images in the repository. To find out if a change of LeoCAD has an effect on the
// pictures, run this test with a folder in LEOCAD_TEST_RENDER_REFERENCE before and after it. Images that aren't in the folder are added to it.
static bool lcCompareWithReference(const QString& Name, const QImage& Image)
{
	const QByteArray Folder = qgetenv("LEOCAD_TEST_RENDER_REFERENCE");

	if (Folder.isEmpty())
		return true;

	const QString FileName = QDir(QFile::decodeName(Folder)).filePath(Name + QLatin1String(".png"));

	if (!QFileInfo::exists(FileName))
		return Image.save(FileName);

	if (lcCountDifferentPixels(QImage(FileName).convertToFormat(Image.format()), Image) <= gMeshOrderPixels)
		return true;

	Image.save(FileName + QLatin1String(".actual.png"));

	return false;
}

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
	AddRow("step 1", [](lcRenderTestWindow& Test, lcPreferences&) { Test.GetModel()->SetCurrentStep(1); });
	AddRow("step 2", [](lcRenderTestWindow& Test, lcPreferences&) { Test.GetModel()->SetCurrentStep(2); });
	AddRow("highlight", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mHighlightNewParts = true; Test.GetModel()->SetCurrentStep(2); });
	AddRow("highlight outline", [](lcRenderTestWindow& Test, lcPreferences& Preferences)
	{
		Preferences.mHighlightNewParts = true;
		Preferences.mHighlightRenderMode = lcHighlightRenderMode::Outline;
		Test.GetModel()->SetCurrentStep(2);
	});
	AddRow("fade", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mFadeSteps = true; Preferences.mFadeStepsColor = LC_RGBA(128, 128, 128, 255); Test.GetModel()->SetCurrentStep(3); });
	AddRow("fade translucent", [](lcRenderTestWindow& Test, lcPreferences& Preferences) { Preferences.mFadeSteps = true; Preferences.mFadeStepsColor = LC_RGBA(128, 128, 128, 128); Test.GetModel()->SetCurrentStep(3); });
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
void lcRenderTests::RenderSceneChanges()
{
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE"))
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures.");

	lcRenderTestScope Scope;
	QVERIFY(Scope.Valid);

	const auto GetNewImage = [](const QByteArray& Contents)
	{
		lcRenderTestWindow Test;

		return Test.Open(Contents) ? Test.GetViewImage() : QImage();
	};

	const std::vector<std::pair<const char*, std::function<void(lcRenderTestWindow&, lcModel*)>>> Changes =
	{
		{ "color", [](lcRenderTestWindow&, lcModel* Model) { Model->SetObjectsProperty({ Model->GetPieces()[1].get() }, lcObjectPropertyId::PieceColor, lcGetColorIndex(10)); } },
		{ "position", [](lcRenderTestWindow&, lcModel* Model)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::Move;
			Edit.Pieces = { Model->GetPieces()[1].get() };
			Edit.Position = lcVector3(0.0f, 0.0f, 24.0f);
			Model->EditPieces({ Edit }, "Move");
		} },
		{ "part", [](lcRenderTestWindow&, lcModel* Model)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::SetPieceData;
			Edit.Pieces = { Model->GetPieces()[1].get() };
			Edit.PieceData = lcPieceDataRef(lcGetPiecesLibrary()->FindPieceData("3024.dat", nullptr));
			Edit.PieceId = "3024.dat";
			Model->EditPieces({ Edit }, "Part");
			Model->WaitForAssets();
		} },
		{ "remove", [](lcRenderTestWindow&, lcModel* Model)
		{
			lcPieceEdit Edit;
			Edit.Type = lcPieceEditType::Remove;
			Edit.Pieces = { Model->GetPieces()[0].get() };
			Model->EditPieces({ Edit }, "Remove");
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
			QVERIFY(Test.Open(gRenderModel));

			const QImage Before = Test.GetViewImage();
			lcModel* Model = gApplication->mProject->GetModel(ModelName);
			QVERIFY(Model);

			Change(Test, Model);

			const QImage After = Test.GetViewImage();
			QVERIFY2(lcCountDifferentPixels(Before, After) > gMeshOrderPixels / 10, Name);

			QFile File(Test.Test.Directory.filePath("changed.mpd"));
			QVERIFY(gApplication->mProject->Save(File.fileName()));
			QVERIFY(File.open(QIODevice::ReadOnly));
			const QByteArray Contents = File.readAll();

			if (Model->CanUndo())
			{
				Model->UndoAction();
				QVERIFY2(lcCountDifferentPixels(Before, Test.GetViewImage()) <= gMeshOrderPixels, Name);
				Model->RedoAction();
				QVERIFY2(lcCountDifferentPixels(After, Test.GetViewImage()) <= gMeshOrderPixels, Name);
			}

			Window.reset();
			QVERIFY2(lcCountDifferentPixels(After, GetNewImage(Contents)) <= gMeshOrderPixels, Name);
		}
	}
}
