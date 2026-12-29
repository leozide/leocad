#pragma once

#include "lc_mcptestproject.h"
#include "lc_context.h"
#include "lc_modelproxy.h"
#include "lc_scenelimiter.h"
#include "lc_view.h"
#include "lc_viewwidget.h"
#include "camera.h"
#include "piece.h"

// Shared by the integration tests for pictures, which need a native display.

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
		lcModelProxy::SetLargeModelSize(LargeModelSize);
		lcModelProxy::SetMaxBuffersSize(MaxBuffersSize);
		lcSceneLimiter::SetMaxCosts(0.0, 0.0);
		lcContext::ShutdownRenderer();
	}

	lcPreferences Preferences = lcGetPreferences();
	int LargeModelSize = lcModelProxy::GetLargeModelSize();
	size_t MaxBuffersSize = lcModelProxy::GetMaxBuffersSize();
	bool Valid = false;
};

// For the start of a test that draws something.
#define LC_TEST_NEEDS_PICTURES() \
	if (!qEnvironmentVariableIsSet("LEOCAD_TEST_NATIVE_INTERFACE")) \
		QSKIP("Set LEOCAD_TEST_NATIVE_INTERFACE=1 with a native display to test pictures."); \
	lcRenderTestScope Scope; \
	QVERIFY(Scope.Valid)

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
		lcRenderOptions Options;

		Options.DrawEdgeLines = DrawEdgeLines;

		return GetExportImage(Options);
	}

	QImage GetExportImage(const lcRenderOptions& Options) const
	{
		lcCamera Camera(true);
		lcBackgroundOptions Background;

		Background.Mode = lcBackgroundMode::Opaque;
		View->CopyCameraPosition(&Camera);

		const lcResult<QImage> Image = GetModel()->RenderStepImage(false, 320, 240, GetModel()->GetCurrentStep(), &Camera, Background, Options, nullptr);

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
// Lines of a wireframe are the most different ones, with up to 240 pixels.
constexpr int gMeshOrderPixels = 320 * 240 / 240;

inline int lcCountDifferentPixels(const QImage& First, const QImage& Second)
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
inline bool lcCompareWithReference(const QString& Name, const QImage& Image)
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
