#include "lc_global.h"
#include <stdio.h>
#include "lc_application.h"
#include "lc_commandline.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_profile.h"
#include "project.h"
#include "lc_mainwindow.h"
#include "lc_qpreferencesdialog.h"
#include "lc_partselectionwidget.h"
#include "lc_shortcuts.h"
#include "lc_view.h"
#include "camera.h"
#include "lc_previewwidget.h"
#include "lc_colors.h"
#include "lc_qutils.h"
#ifdef LC_ENABLE_PYTHON
#include "python/lc_pythonruntime.h"
#endif

#ifdef Q_OS_WIN
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
#include <QtPlatformHeaders\QWindowsWindowFunctions>
#endif
#endif

lcApplication* gApplication;

void lcPreferences::LoadDefaults()
{
	mFixedAxes = lcGetProfileInt(LC_PROFILE_FIXED_AXES);
	mMouseSensitivity = lcGetProfileInt(LC_PROFILE_MOUSE_SENSITIVITY);
	mShadingMode = lcGetProfileShadingMode();
	mThumbnailShadingMode = lcGetProfileThumbnailShadingMode();
	mHighlightRenderMode = lcGetProfileHighlightRenderMode();
	mBackgroundGradient = lcGetProfileInt(LC_PROFILE_BACKGROUND_GRADIENT);
	mBackgroundSolidColor = lcGetProfileUInt(LC_PROFILE_BACKGROUND_COLOR);
	mBackgroundGradientColorTop = lcGetProfileUInt(LC_PROFILE_GRADIENT_COLOR_TOP);
	mBackgroundGradientColorBottom = lcGetProfileUInt(LC_PROFILE_GRADIENT_COLOR_BOTTOM);
	mDrawAxes = lcGetProfileInt(LC_PROFILE_DRAW_AXES);
	mAxisIconLocation = lcGetProfileAxisIconLocation();
	mTextColor = lcGetProfileUInt(LC_PROFILE_TEXT_COLOR);
	mTextHaloColor = lcGetProfileUInt(LC_PROFILE_TEXT_HALO_COLOR);
	mMarqueeBorderColor = lcGetProfileUInt(LC_PROFILE_MARQUEE_BORDER_COLOR);
	mMarqueeFillColor = lcGetProfileUInt(LC_PROFILE_MARQUEE_FILL_COLOR);
	mActiveViewColor = lcGetProfileUInt(LC_PROFILE_ACTIVE_VIEW_COLOR);
	mInactiveViewColor = lcGetProfileUInt(LC_PROFILE_INACTIVE_VIEW_COLOR);
	mDrawEdgeLines = lcGetProfileInt(LC_PROFILE_DRAW_EDGE_LINES);
	mDrawConditionalLines = lcGetProfileInt(LC_PROFILE_DRAW_CONDITIONAL_LINES);
	mLineWidth = lcGetProfileFloat(LC_PROFILE_LINE_WIDTH);
	mAllowLOD = lcGetProfileInt(LC_PROFILE_ALLOW_LOD);
	mMeshLODDistance = lcGetProfileFloat(LC_PROFILE_LOD_DISTANCE);
	mFadeSteps = lcGetProfileInt(LC_PROFILE_FADE_STEPS);
	mFadeStepsColor = lcGetProfileUInt(LC_PROFILE_FADE_STEPS_COLOR);
	mHighlightNewParts = lcGetProfileInt(LC_PROFILE_HIGHLIGHT_NEW_PARTS);
	mHighlightNewPartsColor = lcGetProfileUInt(LC_PROFILE_HIGHLIGHT_NEW_PARTS_COLOR);
	mDrawGridStuds = lcGetProfileInt(LC_PROFILE_GRID_STUDS);
	mGridStudColor = lcGetProfileUInt(LC_PROFILE_GRID_STUD_COLOR);
	mDrawGridLines = lcGetProfileInt(LC_PROFILE_GRID_LINES);
	mDrawGridVertical = lcGetProfileInt(LC_PROFILE_GRID_VERTICAL);
	mGridLineSpacing = lcGetProfileInt(LC_PROFILE_GRID_LINE_SPACING);
	mGridVerticalSpacing = lcGetProfileInt(LC_PROFILE_GRID_VERTICAL_SPACING);
	mGridLineColor = lcGetProfileUInt(LC_PROFILE_GRID_LINE_COLOR);
	mDrawGridOrigin = lcGetProfileInt(LC_PROFILE_GRID_ORIGIN);
	mViewSphereEnabled = lcGetProfileInt(LC_PROFILE_VIEW_SPHERE_ENABLED);
	mViewSphereLocation = lcGetProfileViewSphereLocation();
	mViewSphereSize = lcGetProfileInt(LC_PROFILE_VIEW_SPHERE_SIZE);
	mViewSphereColor = lcGetProfileUInt(LC_PROFILE_VIEW_SPHERE_COLOR);
	mViewSphereTextColor = lcGetProfileUInt(LC_PROFILE_VIEW_SPHERE_TEXT_COLOR);
	mViewSphereHighlightColor = lcGetProfileUInt(LC_PROFILE_VIEW_SPHERE_HIGHLIGHT_COLOR);
	mAutoLoadMostRecent = lcGetProfileInt(LC_PROFILE_AUTOLOAD_MOSTRECENT);
	mRestoreTabLayout = lcGetProfileInt(LC_PROFILE_RESTORE_TAB_LAYOUT);
	mColorTheme = lcGetProfileColorTheme();
	mPreviewViewSphereEnabled = lcGetProfileInt(LC_PROFILE_PREVIEW_VIEW_SPHERE_ENABLED);
	mPreviewViewSphereSize = lcGetProfileInt(LC_PROFILE_PREVIEW_VIEW_SPHERE_SIZE);
	mPreviewViewSphereLocation = lcGetProfilePreviewViewSphereLocation();
	mDrawPreviewAxis = lcGetProfileInt(LC_PROFILE_PREVIEW_DRAW_AXES);
	mStudCylinderColorEnabled = lcGetProfileInt(LC_PROFILE_STUD_CYLINDER_COLOR_ENABLED);
	mStudCylinderColor = lcGetProfileUInt(LC_PROFILE_STUD_CYLINDER_COLOR);
	mPartEdgeColorEnabled = lcGetProfileInt(LC_PROFILE_PART_EDGE_COLOR_ENABLED);
	mPartEdgeColor = lcGetProfileUInt(LC_PROFILE_PART_EDGE_COLOR);
	mBlackEdgeColorEnabled = lcGetProfileInt(LC_PROFILE_BLACK_EDGE_COLOR_ENABLED);
	mBlackEdgeColor = lcGetProfileUInt(LC_PROFILE_BLACK_EDGE_COLOR);
	mDarkEdgeColorEnabled = lcGetProfileInt(LC_PROFILE_DARK_EDGE_COLOR_ENABLED);
	mDarkEdgeColor = lcGetProfileUInt(LC_PROFILE_DARK_EDGE_COLOR);
	mPartEdgeContrast = lcGetProfileFloat(LC_PROFILE_PART_EDGE_CONTRAST);
	mPartColorValueLDIndex = lcGetProfileFloat(LC_PROFILE_PART_COLOR_VALUE_LD_INDEX);
	mAutomateEdgeColor = lcGetProfileInt(LC_PROFILE_AUTOMATE_EDGE_COLOR);
	mObjectSelectedColor = lcGetProfileUInt(LC_PROFILE_OBJECT_SELECTED_COLOR);
	mObjectFocusedColor = lcGetProfileUInt(LC_PROFILE_OBJECT_FOCUSED_COLOR);
	mCameraColor = lcGetProfileUInt(LC_PROFILE_CAMERA_COLOR);
	mLightColor = lcGetProfileUInt(LC_PROFILE_LIGHT_COLOR);
	mControlPointColor = lcGetProfileUInt(LC_PROFILE_CONTROL_POINT_COLOR);
	mAxisColors[0] = lcGetProfileUInt(LC_PROFILE_X_AXIS_COLOR);
	mAxisColors[1] = lcGetProfileUInt(LC_PROFILE_Y_AXIS_COLOR);
	mAxisColors[2] = lcGetProfileUInt(LC_PROFILE_Z_AXIS_COLOR);
}

void lcPreferences::SaveDefaults()
{
	lcSetProfileInt(LC_PROFILE_FIXED_AXES, mFixedAxes);
	lcSetProfileInt(LC_PROFILE_MOUSE_SENSITIVITY, mMouseSensitivity);
	lcSetProfileShadingMode(mShadingMode);
	lcSetProfileThumbnailShadingMode(mThumbnailShadingMode);
	lcSetProfileHighlightRenderMode(mHighlightRenderMode);
	lcSetProfileInt(LC_PROFILE_DRAW_AXES, mDrawAxes);
	lcSetProfileAxisIconLocation(mAxisIconLocation);
	lcSetProfileUInt(LC_PROFILE_TEXT_COLOR, mTextColor);
	lcSetProfileUInt(LC_PROFILE_TEXT_HALO_COLOR, mTextHaloColor);
	lcSetProfileInt(LC_PROFILE_BACKGROUND_GRADIENT, mBackgroundGradient);
	lcSetProfileUInt(LC_PROFILE_BACKGROUND_COLOR, mBackgroundSolidColor);
	lcSetProfileUInt(LC_PROFILE_GRADIENT_COLOR_TOP, mBackgroundGradientColorTop);
	lcSetProfileUInt(LC_PROFILE_GRADIENT_COLOR_BOTTOM, mBackgroundGradientColorBottom);
	lcSetProfileUInt(LC_PROFILE_MARQUEE_BORDER_COLOR, mMarqueeBorderColor);
	lcSetProfileUInt(LC_PROFILE_MARQUEE_FILL_COLOR, mMarqueeFillColor);
	lcSetProfileUInt(LC_PROFILE_ACTIVE_VIEW_COLOR, mActiveViewColor);
	lcSetProfileUInt(LC_PROFILE_INACTIVE_VIEW_COLOR, mInactiveViewColor);
	lcSetProfileInt(LC_PROFILE_DRAW_EDGE_LINES, mDrawEdgeLines);
	lcSetProfileInt(LC_PROFILE_DRAW_CONDITIONAL_LINES, mDrawConditionalLines);
	lcSetProfileFloat(LC_PROFILE_LINE_WIDTH, mLineWidth);
	lcSetProfileInt(LC_PROFILE_ALLOW_LOD, mAllowLOD);
	lcSetProfileFloat(LC_PROFILE_LOD_DISTANCE, mMeshLODDistance);
	lcSetProfileInt(LC_PROFILE_FADE_STEPS, mFadeSteps);
	lcSetProfileUInt(LC_PROFILE_FADE_STEPS_COLOR, mFadeStepsColor);
	lcSetProfileInt(LC_PROFILE_HIGHLIGHT_NEW_PARTS, mHighlightNewParts);
	lcSetProfileUInt(LC_PROFILE_HIGHLIGHT_NEW_PARTS_COLOR, mHighlightNewPartsColor);
	lcSetProfileInt(LC_PROFILE_GRID_STUDS, mDrawGridStuds);
	lcSetProfileUInt(LC_PROFILE_GRID_STUD_COLOR, mGridStudColor);
	lcSetProfileInt(LC_PROFILE_GRID_LINES, mDrawGridLines);
	lcSetProfileInt(LC_PROFILE_GRID_VERTICAL, mDrawGridVertical);
	lcSetProfileInt(LC_PROFILE_GRID_LINE_SPACING, mGridLineSpacing);
	lcSetProfileInt(LC_PROFILE_GRID_VERTICAL_SPACING, mGridVerticalSpacing);
	lcSetProfileUInt(LC_PROFILE_GRID_LINE_COLOR, mGridLineColor);
	lcSetProfileInt(LC_PROFILE_GRID_ORIGIN, mDrawGridOrigin);
	lcSetProfileInt(LC_PROFILE_VIEW_SPHERE_ENABLED, mViewSphereEnabled);
	lcSetProfileViewSphereLocation(mViewSphereLocation);
	lcSetProfileInt(LC_PROFILE_VIEW_SPHERE_SIZE, mViewSphereSize);
	lcSetProfileUInt(LC_PROFILE_VIEW_SPHERE_COLOR, mViewSphereColor);
	lcSetProfileUInt(LC_PROFILE_VIEW_SPHERE_TEXT_COLOR, mViewSphereTextColor);
	lcSetProfileUInt(LC_PROFILE_VIEW_SPHERE_HIGHLIGHT_COLOR, mViewSphereHighlightColor);
	lcSetProfileInt(LC_PROFILE_AUTOLOAD_MOSTRECENT, mAutoLoadMostRecent);
	lcSetProfileInt(LC_PROFILE_RESTORE_TAB_LAYOUT, mRestoreTabLayout);
	lcSetProfileColorTheme(mColorTheme);
	lcSetProfileInt(LC_PROFILE_PREVIEW_VIEW_SPHERE_ENABLED, mPreviewViewSphereEnabled);
	lcSetProfileInt(LC_PROFILE_PREVIEW_VIEW_SPHERE_SIZE, mPreviewViewSphereSize);
	lcSetProfilePreviewViewSphereLocation(mPreviewViewSphereLocation);
	lcSetProfileInt(LC_PROFILE_PREVIEW_DRAW_AXES, mDrawPreviewAxis);
	lcSetProfileInt(LC_PROFILE_STUD_CYLINDER_COLOR_ENABLED, mStudCylinderColorEnabled);
	lcSetProfileUInt(LC_PROFILE_STUD_CYLINDER_COLOR, mStudCylinderColor);
	lcSetProfileInt(LC_PROFILE_PART_EDGE_COLOR_ENABLED, mPartEdgeColorEnabled);
	lcSetProfileUInt(LC_PROFILE_PART_EDGE_COLOR, mPartEdgeColor);
	lcSetProfileInt(LC_PROFILE_BLACK_EDGE_COLOR_ENABLED, mBlackEdgeColorEnabled);
	lcSetProfileUInt(LC_PROFILE_BLACK_EDGE_COLOR, mBlackEdgeColor);
	lcSetProfileInt(LC_PROFILE_DARK_EDGE_COLOR_ENABLED, mDarkEdgeColorEnabled);
	lcSetProfileUInt(LC_PROFILE_DARK_EDGE_COLOR, mDarkEdgeColor);
	lcSetProfileFloat(LC_PROFILE_PART_EDGE_CONTRAST, mPartEdgeContrast);
	lcSetProfileFloat(LC_PROFILE_PART_COLOR_VALUE_LD_INDEX, mPartColorValueLDIndex);
	lcSetProfileInt(LC_PROFILE_AUTOMATE_EDGE_COLOR, mAutomateEdgeColor);
	lcSetProfileUInt(LC_PROFILE_OBJECT_SELECTED_COLOR, mObjectSelectedColor);
	lcSetProfileUInt(LC_PROFILE_OBJECT_FOCUSED_COLOR, mObjectFocusedColor);
	lcSetProfileUInt(LC_PROFILE_CAMERA_COLOR, mCameraColor);
	lcSetProfileUInt(LC_PROFILE_LIGHT_COLOR, mLightColor);
	lcSetProfileUInt(LC_PROFILE_CONTROL_POINT_COLOR, mControlPointColor);
	lcSetProfileUInt(LC_PROFILE_X_AXIS_COLOR, mAxisColors[0]);
	lcSetProfileUInt(LC_PROFILE_Y_AXIS_COLOR, mAxisColors[1]);
	lcSetProfileUInt(LC_PROFILE_Z_AXIS_COLOR, mAxisColors[2]);
}

void lcPreferences::SetInterfaceColors(lcColorTheme ColorTheme)
{
	const bool SystemDark = (ColorTheme == lcColorTheme::System) && (QApplication::palette().color(QPalette::Window).lightness() < 128);

	if (ColorTheme == lcColorTheme::Dark || SystemDark)
	{
		mTextColor = LC_RGBA(214, 220, 227, 255);
		mTextHaloColor = LC_RGBA(17, 19, 24, 160);
		mBackgroundSolidColor = LC_RGB(49, 52, 55);
		mBackgroundGradientColorTop = LC_RGB(0, 0, 191);
		mBackgroundGradientColorBottom = LC_RGB(255, 255, 255);
		mActiveViewColor = LC_RGBA(41, 128, 185, 255);
		mGridStudColor = LC_RGBA(24, 24, 24, 192);
		mGridLineColor = LC_RGBA(24, 24, 24, 255);
		mViewSphereColor = LC_RGBA(27, 31, 36, 255);
		mViewSphereTextColor = LC_RGBA(232, 237, 242, 255);
		mViewSphereHighlightColor = LC_RGBA(41, 128, 185, 255);
	}
	else
	{
		mTextColor = LC_RGBA(24, 33, 43, 255);
		mTextHaloColor = LC_RGBA(248, 250, 252, 204);
		mBackgroundSolidColor = LC_RGB(255, 255, 255);
		mBackgroundGradientColorTop = LC_RGB(54, 72, 95);
		mBackgroundGradientColorBottom = LC_RGB(49, 52, 55);
		mActiveViewColor = LC_RGBA(255, 0, 0, 255);
		mGridStudColor = LC_RGBA(64, 64, 64, 192);
		mGridLineColor = LC_RGBA(0, 0, 0, 255);
		mViewSphereColor = LC_RGBA(248, 250, 252, 255);
		mViewSphereTextColor = LC_RGBA(24, 33, 43, 255);
		mViewSphereHighlightColor = LC_RGBA(41, 128, 185, 255);
	}
}

lcApplication::lcApplication(int& Argc, char** Argv)
	: QApplication(Argc, Argv)
{
	setApplicationDisplayName(QLatin1String("LeoCAD"));

	gApplication = this;
	mDefaultStyle = style()->objectName();

	qRegisterMetaType<Project*>("Project*");
	connect(this, &lcApplication::ProjectReleased, &mProjectCleanup, [](Project* Released) { delete Released; }, Qt::QueuedConnection);

	lcProfileInit();

	mPreferences.LoadDefaults();
}

lcApplication::~lcApplication()
{
	gApplication = nullptr;
}

void lcApplication::SetAddKeys(bool AddKeys)
{
	mAddKeys = AddKeys;

	if (gMainWindow)
		gMainWindow->UpdateAddKeys(AddKeys);
}

void lcApplication::ResetInterfaceColors(lcPreferences& Preferences, lcColorTheme ColorTheme)
{
	const bool RestoreDarkTheme = ColorTheme == lcColorTheme::System && mCustomStyleApplied;

	if (RestoreDarkTheme)
		RestoreSystemStyle();

	Preferences.SetInterfaceColors(ColorTheme);

	if (RestoreDarkTheme)
		UpdateStyle();
}

void lcApplication::RestoreSystemStyle()
{
	qApp->setStyleSheet(QString());
	QApplication::setStyle(mDefaultStyle);

	// Clear our explicit color overrides so Qt resolves the current desktop palette.
	QPalette SystemPalette;

#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
	SystemPalette.setResolveMask(0);
#else
	SystemPalette.resolve(0);
#endif

	QApplication::setPalette(SystemPalette);

	mCustomStyleApplied = false;
}

void lcApplication::UpdateStyle()
{
	if (mPreferences.mColorTheme == lcColorTheme::Dark)
	{
		if (!QApplication::setStyle("fusion"))
			return;

		QPalette Palette = QApplication::palette();

		Palette.setColor(QPalette::Window, QColor(49, 52, 55));
		Palette.setColor(QPalette::WindowText, QColor(240, 240, 240));
		Palette.setColor(QPalette::Base, QColor(35, 38, 41));
		Palette.setColor(QPalette::AlternateBase, QColor(44, 47, 50));
		Palette.setColor(QPalette::ToolTipBase, QColor(224, 224, 244));
		Palette.setColor(QPalette::ToolTipText, QColor(58, 58, 58));
#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
		Palette.setColor(QPalette::PlaceholderText, QColor(100, 100, 100));
#endif
		Palette.setColor(QPalette::Text, QColor(224, 224, 224));
		Palette.setColor(QPalette::Button, QColor(45, 48, 51));
		Palette.setColor(QPalette::ButtonText, QColor(224, 224, 244));
		Palette.setColor(QPalette::Light, QColor(65, 65, 65));
		Palette.setColor(QPalette::Midlight, QColor(62, 62, 62));
		Palette.setColor(QPalette::Dark, QColor(35, 35, 35));
		Palette.setColor(QPalette::Mid, QColor(50, 50, 50));
		Palette.setColor(QPalette::Shadow, QColor(20, 20, 20));
//		Palette.setColor(QPalette::Highlight, QColor(46, 108, 219));
		Palette.setColor(QPalette::Highlight, QColor(41, 128, 185));
		Palette.setColor(QPalette::HighlightedText, QColor(232, 232, 232));
		Palette.setColor(QPalette::Link, QColor(41, 128, 185));

		Palette.setColor(QPalette::Disabled, QPalette::Text, QColor(128, 128, 128));
		Palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(128, 128, 128));
		Palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(128, 128, 128));

		QApplication::setPalette(Palette);
		mCustomStyleApplied = true;

		QFile StylesheetFile(QLatin1String(":/stylesheet/stylesheet.qss"));

		if (StylesheetFile.open(QIODevice::ReadOnly))
		{
			QString Stylesheet = QString::fromLatin1(StylesheetFile.readAll());
			qApp->setStyleSheet(Stylesheet);
		}
	}
	else if (mCustomStyleApplied)
	{
		RestoreSystemStyle();
	}
}

void lcApplication::SaveTabLayout() const
{
	if (!gMainWindow || !mProject)
		return;

	mProject->SetTabLayout(gMainWindow->GetTabLayout());

	if (!mProject->GetFileName().isEmpty())
		QSettings().setValue(GetTabLayoutKey(), mProject->GetTabLayout());
}

QString lcApplication::GetTabLayoutKey() const
{
	if (mProject)
	{
		QString FileName = mProject->GetFileName();
		if (!FileName.isEmpty())
		{
			FileName.replace('\\', '?');
			FileName.replace('/', '?');
			return QString("TabLayouts/%1").arg(FileName);
		}
	}

	return QString();
}

void lcApplication::DetachProject()
{
	if (!gMainWindow || !mProject)
		return;

	SaveTabLayout();
	gMainWindow->RemoveAllModelTabs();

	if (gMainWindow->GetPreviewWidget())
		gMainWindow->GetPreviewWidget()->ClearPreview();
}

void lcApplication::AttachProject()
{
	if (!mProject)
		return;

	mProject->UpdateFileWatcher();

	if (gMainWindow && !mProject->GetTabLayout().isEmpty())
		gMainWindow->RestoreTabLayout(mProject->GetTabLayout());
	else
	{
		lcModel* ActiveModel = mProject->GetActiveModel();
		mProject->SetActiveModel(ActiveModel ? ActiveModel : mProject->GetMainModel(), true);

		if (gMainWindow && !mProject->GetFileName().isEmpty() && mPreferences.mRestoreTabLayout)
			gMainWindow->RestoreTabLayout(QSettings().value(GetTabLayoutKey()).toByteArray());
	}

	if (gMainWindow)
	{
		gMainWindow->UpdateTitle();
		gMainWindow->UpdateModels();
		lcView::UpdateAllViews();
	}
}

std::shared_ptr<Project> lcApplication::CreateProject()
{
	Q_ASSERT(QThread::currentThread() == thread());

	// Python can drop its last File reference on another thread. Only
	// destruction is deferred. Weak project handles expire immediately.
	return std::shared_ptr<Project>(new Project(), [this](Project* Released)
	{
		if (QThread::currentThread() == thread())
			delete Released;
		else
			emit ProjectReleased(Released);
	});
}

void lcApplication::SetProject(std::shared_ptr<Project> NewProject)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (NewProject == mProject || (NewProject && NewProject->IsClosed()))
		return;

	DetachProject();
	std::shared_ptr<Project> Previous = std::move(mProject);
	mProject = std::move(NewProject);

	if (Previous)
		Previous->UpdateFileWatcher();

	Previous.reset();
	lcGetPiecesLibrary()->RemoveTemporaryPieceData();
	AttachProject();
}

lcResult<QString> lcApplication::ResolveProjectPath(const QString& FileName)
{
	if (FileName.isEmpty() || FileName.contains(QChar::Null))
		return lcUnexpected(tr("Invalid project file name."));

	return QFileInfo(FileName).absoluteFilePath();
}

lcResult<std::shared_ptr<Project>> lcApplication::LoadProject(const QString& FileName)
{
	Q_ASSERT(QThread::currentThread() == thread());
	const lcResult<QString> Path = ResolveProjectPath(FileName);

	if (!Path)
		return lcUnexpected(Path.error());

	return LoadProjectFromAbsolutePath(Path.value());
}

lcResult<std::shared_ptr<Project>> lcApplication::LoadProjectFromAbsolutePath(const QString& Path)
{
	std::shared_ptr<Project> Candidate = CreateProject();
	const lcResult<void> Result = Candidate->Load(Path);

	if (!Result)
		return lcUnexpected(Result.error());

	return Candidate;
}

lcResult<void> lcApplication::LoadAndSetProject(const QString& FileName)
{
	const lcResult<std::shared_ptr<Project>> Loaded = LoadProject(FileName);

	if (!Loaded)
		return lcUnexpected(Loaded.error());

	SetProject(Loaded.value());

	if (gMainWindow)
		gMainWindow->AddRecentFile(Loaded.value()->GetFileName());

	return lcResult<void>();
}

lcResult<bool> lcApplication::ConfirmSave(std::shared_ptr<Project> Target)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target != mProject || Target->IsClosed())
		return lcUnexpected(tr("The project is no longer active."));

	if (Target->HasActiveBatchEdit())
		return lcUnexpected(tr("The project has an active edit group."));

	if (!Target->IsModified())
		return true;

	if (!gMainWindow)
		return lcUnexpected(tr("Save the modified project before continuing."));

	const quint64 Revision = Target->GetFileRevision();
	const QMessageBox::StandardButton Answer = gMainWindow->AskSaveChanges(*Target);

	if (!Target->IsActiveRevision(Revision))
		return lcUnexpected(tr("The project changed while the dialog was open."));

	if (Answer == QMessageBox::Yes)
		return SaveProject(Target);

	return Answer == QMessageBox::No;
}

lcResult<bool> lcApplication::ActivateProject(std::shared_ptr<Project> Target)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target->IsClosed() || Target->IsPreview())
		return lcUnexpected(tr("The project is unavailable."));

	if (Target == mProject)
		return true;

	if (mProject)
	{
		const quint64 Revision = Target->GetFileRevision();
		const lcResult<bool> Result = ConfirmSave(mProject);

		if (!Result || !Result.value())
			return Result;

		if (Target->IsClosed() || Target->GetFileRevision() != Revision)
			return lcUnexpected(tr("The project changed while the dialog was open."));
	}

	SetProject(Target);

	if (gMainWindow && !Target->GetFileName().isEmpty())
		gMainWindow->AddRecentFile(Target->GetFileName());

	return true;
}

lcResult<bool> lcApplication::ReplaceProject(std::shared_ptr<Project> Target, const QString& FileName)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target->IsClosed() || Target->IsPreview())
		return lcUnexpected(tr("The project is unavailable."));

	const lcResult<QString> Path = ResolveProjectPath(FileName);

	if (!Path)
		return lcUnexpected(Path.error());

	if (Target == mProject)
	{
		const lcResult<bool> Result = ConfirmSave(Target);

		if (!Result || !Result.value())
			return Result;
	}
	else if (Target->IsModified())
		return lcUnexpected(tr("Save or close the modified background project before replacing it."));

	// Read after any save, since the user may have saved to this same path.
	return ReplaceProjectFromAbsolutePath(Target, Path.value());
}

// The watcher has already confirmed discarding local edits. Saving here
// would overwrite the external changes we are about to read.
lcResult<bool> lcApplication::ReloadProject(std::shared_ptr<Project> Target)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target != mProject || Target->GetFileName().isEmpty())
		return lcUnexpected(tr("The project is unavailable."));

	return ReplaceProjectFromAbsolutePath(Target, Target->GetFileName());
}

lcResult<bool> lcApplication::ReplaceProjectFromAbsolutePath(const std::shared_ptr<Project>& Target, const QString& Path)
{
	if (Target->HasActiveBatchEdit())
		return lcUnexpected(tr("The project has an active edit group."));

	const lcResult<std::shared_ptr<Project>> Candidate = LoadProjectFromAbsolutePath(Path);

	if (!Candidate)
		return lcUnexpected(Candidate.error());

	const bool Displayed = Target == mProject;

	if (Displayed)
		DetachProject();

	Target->ReplaceContents(*Candidate.value());

	if (Displayed)
	{
		lcGetPiecesLibrary()->RemoveTemporaryPieceData();
		AttachProject();

		if (gMainWindow)
			gMainWindow->AddRecentFile(Target->GetFileName());
	}

	return true;
}

lcResult<bool> lcApplication::SaveProject(std::shared_ptr<Project> Target)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target->IsClosed() || Target->IsPreview())
		return lcUnexpected(tr("The project is unavailable."));

	if (!Target->GetFileName().isEmpty())
		return SaveProjectAs(Target, Target->GetFileName());

	return PromptSaveProjectAs(Target);
}

lcResult<bool> lcApplication::PromptSaveProjectAs(std::shared_ptr<Project> Target)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target->IsClosed() || Target != mProject || !gMainWindow)
		return lcUnexpected(tr("A file name is required. Use save_as(path) to save this project."));

	if (Target->HasActiveBatchEdit())
		return lcUnexpected(tr("The project has an active edit group."));

	const quint64 Revision = Target->GetFileRevision();
	const QString FileName = gMainWindow->GetProjectSaveFileName(*Target);

	if (!Target->IsActiveRevision(Revision))
		return lcUnexpected(tr("The project changed while the dialog was open."));

	if (FileName.isEmpty())
		return false;

	lcSetProfileString(LC_PROFILE_PROJECTS_PATH, QFileInfo(FileName).absolutePath());
	return SaveProjectAs(Target, FileName);
}

lcResult<bool> lcApplication::SaveProjectAs(const std::shared_ptr<Project>& Target, const QString& FileName)
{
	Q_ASSERT(QThread::currentThread() == thread());

	if (!Target || Target->IsClosed() || Target->IsPreview())
		return lcUnexpected(tr("The project is unavailable."));

	const lcResult<QString> Path = ResolveProjectPath(FileName);

	if (!Path)
		return lcUnexpected(Path.error());

	if (QFileInfo(Path.value()).suffix().compare(QLatin1String("lcd"), Qt::CaseInsensitive) == 0)
		return lcUnexpected(lcMainWindow::tr("Saving files in LCD format is no longer supported. Please use the LDR or MPD formats instead."));

	const lcResult<void> Result = Target->Save(Path.value());

	if (!Result)
		return lcUnexpected(Result.error());

	if (Target == mProject && gMainWindow)
		gMainWindow->ProjectSaved();

	return true;
}

QMimeData* lcClipboardData::ToMimeData() const
{
	QMimeData* MimeData = new QMimeData();
	MimeData->setData(ClipboardFormat, Data);

	if (!ProjectId.isNull())
		MimeData->setData(ClipboardProjectFormat, ProjectId.toRfc4122());

	return MimeData;
}

lcClipboardData lcClipboardData::FromMimeData(const QMimeData* MimeData)
{
	if (!MimeData || !MimeData->hasFormat(ClipboardFormat))
		return lcClipboardData();

	return lcClipboardData{ MimeData->data(ClipboardFormat), QUuid::fromRfc4122(MimeData->data(ClipboardProjectFormat)) };
}

void lcApplication::SetClipboard(const lcClipboardData& Clipboard)
{
	mClipboard = Clipboard;
	gMainWindow->UpdatePaste(!mClipboard.Data.isEmpty());
}

void lcApplication::ExportClipboard(const lcClipboardData& Clipboard)
{
	QApplication::clipboard()->setMimeData(Clipboard.ToMimeData());
	SetClipboard(Clipboard);
}

bool lcApplication::LoadPartsLibrary(const QList<QPair<QString, bool>>& LibraryPaths, bool OnlyUsePaths, lcStudStyle StudStyle, bool StudCylinderColorEnabled)
{
	if (mLibrary == nullptr)
		mLibrary = new lcPiecesLibrary(StudStyle, StudCylinderColorEnabled);

	const bool ShowProgress = gMainWindow != nullptr;

	if (!OnlyUsePaths)
	{
		char* EnvPath = getenv("LEOCAD_LIB");

		if (EnvPath && EnvPath[0])
			return mLibrary->Load(EnvPath, ShowProgress, false);

		QString CustomPath = lcGetProfileString(LC_PROFILE_PARTS_LIBRARY);

		if (!CustomPath.isEmpty())
			return mLibrary->Load(CustomPath, ShowProgress, false);
	}

	for (const QPair<QString, bool>& LibraryPathEntry : LibraryPaths)
		if (mLibrary->Load(LibraryPathEntry.first, ShowProgress, LibraryPathEntry.second))
			return true;

	return false;
}

lcStartupMode lcApplication::Initialize(const QList<QPair<QString, bool>>& LibraryPaths)
{
	lcCommandLineOptions Options(QCoreApplication::arguments());
	QTextStream StdErr(stderr, QIODevice::WriteOnly);
	QTextStream StdOut(stdout, QIODevice::WriteOnly);

	if (!Options.mStdErr.isEmpty())
	{
		StdErr << Options.mStdErr;
		StdErr.flush();
	}

	if (!Options.mStdOut.isEmpty())
	{
		StdOut << Options.mStdOut;
		StdOut.flush();
	}

	if (!Options.mParseOK)
		return lcStartupMode::Error;

	if (Options.mExit)
		return lcStartupMode::Success;

	const bool SaveAndExit = Options.HasExportRequest();
	const bool ShowWindow = !SaveAndExit && !Options.mMcp;

#ifdef Q_OS_IOS
	if (Options.mSaveImage)
	{
		StdErr << tr("Command line image export is not supported on iOS.\n");
		return lcStartupMode::Error;
	}
#endif

#ifndef Q_OS_IOS
	const bool CreateRenderResources = !SaveAndExit || Options.mSaveImage || Options.mSaveHTML;
	const lcResult<void> RendererResult = lcContext::InitializeRenderer(CreateRenderResources);

	if (!RendererResult)
	{
		StdErr << RendererResult.error() << '\n';

		if (ShowWindow)
			QMessageBox::critical(nullptr, tr("Initialize Renderer"), RendererResult.error());

		return lcStartupMode::Error;
	}

	emit RendererInitialized();
#endif

	bool OutputFailed = false;

	if (ShowWindow)
	{
		UpdateStyle();

		gMainWindow = new lcMainWindow();

		lcLoadDefaultKeyboardShortcuts();
		lcLoadDefaultMouseShortcuts();
	}

	mPreferences.mShadingMode = Options.mShadingMode;
	mPreferences.mLineWidth = Options.mLineWidth;
	mPreferences.mStudCylinderColorEnabled = Options.mStudCylinderColorEnabled;
	mPreferences.mStudCylinderColor = Options.mStudCylinderColor;
	mPreferences.mPartEdgeColorEnabled = Options.mPartEdgeColorEnabled;
	mPreferences.mPartEdgeColor = Options.mPartEdgeColor;
	mPreferences.mBlackEdgeColorEnabled = Options.mBlackEdgeColorEnabled;
	mPreferences.mBlackEdgeColor = Options.mBlackEdgeColor;
	mPreferences.mDarkEdgeColorEnabled = Options.mDarkEdgeColorEnabled;
	mPreferences.mDarkEdgeColor = Options.mDarkEdgeColor;
	mPreferences.mPartEdgeContrast = Options.mPartEdgeContrast;
	mPreferences.mPartColorValueLDIndex = Options.mPartColorValueLDIndex;
	mPreferences.mAutomateEdgeColor = Options.mAutomateEdgeColor;

	if (!LoadPartsLibrary(Options.mLibraryPaths.isEmpty() ? LibraryPaths : Options.mLibraryPaths, !Options.mLibraryPaths.isEmpty(), Options.mStudStyle, Options.mStudCylinderColorEnabled))
	{
		QString Message;

		if (mLibrary->LoadBuiltinPieceLibrary())
			Message = tr("LeoCAD could not find a compatible Pieces Library so only a small number of pieces will be available.\n\nPlease visit https://www.leocad.org for information on how to download and install a library.");
		else
			Message = tr("LeoCAD could not load Pieces Library.\n\nPlease visit https://www.leocad.org for information on how to download and install a library.");

		if (gMainWindow)
			QMessageBox::warning(gMainWindow, tr("Load Pieces Library"), Message);
		else
		{
			StdErr << Message << "\n";
			StdErr.flush();
		}
	}

	if (Options.mMcp)
		return lcStartupMode::Mcp;

	if (ShowWindow)
		gMainWindow->CreateWidgets();

	SetProject(CreateProject());

	if (!SaveAndExit && Options.mProjectName.isEmpty() && Options.mScriptName.isEmpty() && lcGetProfileInt(LC_PROFILE_AUTOLOAD_MOSTRECENT))
		Options.mProjectName = lcGetProfileString(LC_PROFILE_RECENT_FILE1);

	bool ProjectLoaded = false;

	if (!Options.mProjectName.isEmpty())
	{
		if (gMainWindow)
		{
			if (!gMainWindow->OpenProject(Options.mProjectName) && !Options.mScriptName.isEmpty())
				return lcStartupMode::Error;
		}
		else
		{
			const lcResult<std::shared_ptr<Project>> LoadResult = LoadProject(Options.mProjectName);

			if (LoadResult)
			{
				SetProject(LoadResult.value());
				ProjectLoaded = true;
			}
			else
			{
				StdErr << LoadResult.error() << '\n';

				return lcStartupMode::Error;
			}
		}
	}

	if (ProjectLoaded)
	{
		if (!Options.mModelName.isEmpty())
			mProject->SetActiveModel(Options.mModelName, true);

		std::unique_ptr<lcView> ActiveView;

		if (Options.mSaveImage)
		{
			lcModel* Model;

			if (!Options.mModelName.isEmpty())
			{
				Model = mProject->GetModel(Options.mModelName);

				if (!Model)
				{
					StdErr << tr("Error: model '%1' does not exist.\n").arg(Options.mModelName);
					return lcStartupMode::Error;
				}
			}
			else
				Model = mProject->GetMainModel();

			ActiveView = std::unique_ptr<lcView>(new lcView(lcViewType::View, Model));
			ActiveView->SetBackgroundOptions(Options.mImageBackground);

			ActiveView->SetOffscreenContext();
			ActiveView->MakeCurrent();
		}

		if (Options.mSaveImage)
			ActiveView->SetSize(Options.mImageWidth, Options.mImageHeight);

		if (ActiveView)
		{
			if (!Options.mCameraName.isEmpty())
				ActiveView->SetCamera(Options.mCameraName);
			else
			{
				ActiveView->SetCameraProjection(Options.mOrthographic ? lcCameraProjection::Orthographic : lcCameraProjection::Perspective);

				if (Options.mSetFoV)
					ActiveView->GetCamera()->m_fovy = Options.mFoV;

				if (Options.mSetZPlanes)
				{
					lcCamera* Camera = ActiveView->GetCamera();

					Camera->m_zNear = Options.mZPlanes[0];
					Camera->m_zFar = Options.mZPlanes[1];
				}

				if (Options.mViewpoint != lcViewpoint::Count)
					ActiveView->SetViewpoint(Options.mViewpoint);
				else if (Options.mSetCameraAngles)
					ActiveView->SetCameraAngles(Options.mCameraLatLon[0], Options.mCameraLatLon[1]);
				else if (Options.mSetCameraPosition)
					ActiveView->SetViewpoint(Options.mCameraPosition[0], Options.mCameraPosition[1], Options.mCameraPosition[2]);
			}
		}

		if (Options.mSaveImage)
		{
			lcModel* ActiveModel = ActiveView->GetModel();

			if (Options.mImageName.isEmpty())
				Options.mImageName = mProject->GetImageFileName(true);

			if (!Options.mImageStart)
				Options.mImageStart = Options.mImageEnd ? Options.mImageEnd : ActiveModel->GetCurrentStep();

			if (Options.mImageEnd < Options.mImageStart)
				Options.mImageEnd = Options.mImageStart;

			const QString Frame = lcCommandLineOptions::GetImageFrameName(Options.mImageName, Options.mImageStart != Options.mImageEnd);

			mPreferences.mFadeSteps = Options.mFadeSteps;
			if (Options.mSetFadeStepsColor)
				mPreferences.mFadeStepsColor = Options.mFadeStepsColor;
			mPreferences.mHighlightNewParts = Options.mImageHighlight;
			if (Options.mSetHighlightColor)
				mPreferences.mHighlightNewPartsColor = Options.mHighlightColor;

			ActiveModel->WaitForAssets();

			const bool UsesCameraPosition = Options.mSetCameraPosition && Options.mViewpoint == lcViewpoint::Count && !Options.mSetCameraAngles;

			if (Options.mCameraName.isEmpty() && !UsesCameraPosition)
			{
				const lcStep FitStep = Options.mImageStart == Options.mImageEnd ? Options.mImageStart : ActiveModel->GetLastStep();

				ActiveView->ZoomExtentsAtStep(FitStep, lcGeometryBoundsMode::AvailableOnly, !Options.mSetZPlanes);
			}

			auto ProgressCallback = [&StdOut](const QString& FileName)
			{
				StdOut << tr("Saved '%1'.\n").arg(FileName);
			};

			const lcResult<void> ImagesSaved = ActiveView->SaveStepImages(Frame, Options.mImageStart != Options.mImageEnd, Options.mImageStart, Options.mImageEnd, ProgressCallback);

			if (!ImagesSaved)
			{
				StdErr << ImagesSaved.error() << '\n';

				return lcStartupMode::Error;
			}
		}

		const auto ReportExport = [&StdOut, &StdErr, &OutputFailed](const QString& FileName, const lcResult<void>& Result)
		{
			if (Result)
				StdOut << tr("Saved '%1'.\n").arg(FileName);
			else
			{
				OutputFailed = true;

				if (!Result.error().isEmpty())
					StdErr << Result.error() << '\n';
			}
		};

		if (Options.mSaveWavefront)
		{
			const QString FileName = Options.GetExportFileName(Options.mSaveWavefrontName, QLatin1String("obj"));

			ReportExport(FileName, mProject->ExportWavefront(FileName));
		}

		if (Options.mSave3DS)
		{
			const QString FileName = Options.GetExportFileName(Options.mSave3DSName, QLatin1String("3ds"));

			ReportExport(FileName, mProject->Export3DStudio(FileName));
		}

		if (Options.mSaveCOLLADA)
		{
			const QString FileName = Options.GetExportFileName(Options.mSaveCOLLADAName, QLatin1String("dae"));

			ReportExport(FileName, mProject->ExportCOLLADA(FileName));
		}

		if (Options.mSaveCSV)
		{
			const QString FileName = Options.GetExportFileName(Options.mSaveCSVName, QLatin1String("csv"));

			ReportExport(FileName, mProject->ExportCSV(FileName));
		}

		if (Options.mSaveHTML)
		{
			lcHTMLExportOptions HTMLOptions(mProject.get());

			if (!Options.mSaveHTMLName.isEmpty())
				HTMLOptions.PathName = Options.mSaveHTMLName;

			ReportExport(HTMLOptions.PathName, mProject->ExportHTML(HTMLOptions));
		}
	}

	if (!SaveAndExit)
	{
		gMainWindow->SetColorIndex(lcGetColorIndex(7));
		gMainWindow->GetPartSelectionWidget()->SetDefaultPart();

#ifdef Q_OS_IOS
		const lcResult<void> RendererResult = lcContext::InitializeRenderer(true);

		if (!RendererResult)
		{
			StdErr << RendererResult.error() << '\n';
			QMessageBox::critical(gMainWindow, tr("Initialize Renderer"), RendererResult.error());
			return lcStartupMode::Error;
		}

		emit RendererInitialized();
#endif

		gMainWindow->show();

#ifdef LC_ENABLE_PYTHON
		if (!Options.mScriptName.isEmpty())
		{
			gMainWindow->RunPythonScript(Options.mScriptName, Options.mScriptArguments);

			if (!GetPythonRuntime()->IsInitialized())
				return lcStartupMode::Error;
		}
#endif

#ifdef Q_OS_WIN
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
		QWindowsWindowFunctions::setHasBorderInFullScreen(gMainWindow->windowHandle(), true);
#endif
#endif
	}

	if (OutputFailed)
		return lcStartupMode::Error;

	return SaveAndExit ? lcStartupMode::Success : lcStartupMode::ShowWindow;
}

void lcApplication::Shutdown()
{
	if (mShuttingDown)
		return;

#ifdef LC_ENABLE_PYTHON
	if (mPythonRuntime && mPythonRuntime->IsExecuting())
		return;
#endif

	mShuttingDown = true;

#ifdef LC_ENABLE_PYTHON
	if (mPythonRuntime)
	{
		mPythonRuntime->Shutdown();
		mPythonRuntime.reset();
	}
#endif

	delete gMainWindow;
	gMainWindow = nullptr;

	mProject.reset();
	QCoreApplication::sendPostedEvents(&mProjectCleanup, QEvent::MetaCall);

	delete mLibrary;
	mLibrary = nullptr;

	lcContext::ShutdownRenderer();
}

lcPythonRuntime* lcApplication::GetPythonRuntime()
{
	if (QThread::currentThread() != thread() || mShuttingDown)
		return nullptr;

#ifdef LC_ENABLE_PYTHON
	if (!mPythonRuntime)
	{
		QStringList RuntimeRoots;
		const QString ApplicationDirectory = QCoreApplication::applicationDirPath();

#ifdef Q_OS_WIN
		RuntimeRoots.append(ApplicationDirectory);
#elif defined(Q_OS_MACOS)
		RuntimeRoots.append(QDir(ApplicationDirectory).absoluteFilePath(QStringLiteral("../Resources/python")));
#else
		const QString LinuxLibraryDirectory = QDir(ApplicationDirectory).absoluteFilePath(QStringLiteral("../lib"));
		RuntimeRoots.append(QDir(LinuxLibraryDirectory).filePath(QStringLiteral("leocad/python")));
		RuntimeRoots.append(LinuxLibraryDirectory);
#endif

#ifdef LC_PYTHON_BUILD_RUNTIME_PATH
		RuntimeRoots.append(QString::fromUtf8(LC_PYTHON_BUILD_RUNTIME_PATH));
#endif

		mPythonRuntime = std::make_unique<lcPythonRuntime>(RuntimeRoots);
		connect(mPythonRuntime.get(), &lcPythonRuntime::PythonCloseRequested, this, &lcApplication::RequestMainWindowClose);
	}

	return mPythonRuntime.get();
#else
	return nullptr;
#endif
}

#ifdef LC_ENABLE_PYTHON
void lcApplication::RequestMainWindowClose()
{
	if (mShuttingDown || mMainWindowClosePending || !gMainWindow)
		return;

	mMainWindowClosePending = true;

	QTimer::singleShot(0, this, [this]()
	{
		if (!mShuttingDown && gMainWindow)
			gMainWindow->close();

		mMainWindowClosePending = false;
	});
}
#endif

void lcApplication::ShowPreferencesDialog()
{
	lcPreferencesDialogOptions Options;
	int CurrentAASamples = lcGetProfileInt(LC_PROFILE_ANTIALIASING_SAMPLES);
	lcStudStyle CurrentStudStyle = lcGetPiecesLibrary()->GetStudStyle();

	Options.Preferences = mPreferences;

	Options.LibraryPath = lcGetProfileString(LC_PROFILE_PARTS_LIBRARY);
	Options.MinifigSettingsPath = lcGetProfileString(LC_PROFILE_MINIFIG_SETTINGS);
	Options.ColorConfigPath = lcGetProfileString(LC_PROFILE_COLOR_CONFIG);
	Options.POVRayPath = lcGetProfileString(LC_PROFILE_POVRAY_PATH);
	Options.LGEOPath = lcGetProfileString(LC_PROFILE_POVRAY_LGEO_PATH);
	Options.DefaultAuthor = lcGetProfileString(LC_PROFILE_DEFAULT_AUTHOR_NAME);
	Options.Language = lcGetProfileString(LC_PROFILE_LANGUAGE);
	Options.CheckForUpdates = lcGetProfileInt(LC_PROFILE_CHECK_UPDATES);

	Options.AASamples = CurrentAASamples;
	Options.StudStyle = CurrentStudStyle;

	Options.Categories = gCategories;
	Options.CategoriesModified = false;
	Options.CategoriesDefault = false;

	Options.KeyboardShortcuts = gKeyboardShortcuts;
	Options.KeyboardShortcutsModified = false;
	Options.KeyboardShortcutsDefault = false;
	Options.MouseShortcuts = gMouseShortcuts;
	Options.MouseShortcutsModified = false;
	Options.MouseShortcutsDefault = false;

	lcPreferencesDialog Dialog(gMainWindow, &Options);
	if (Dialog.exec() != QDialog::Accepted)
		return;

	bool LanguageChanged = Options.Language != lcGetProfileString(LC_PROFILE_LANGUAGE);
	bool LibraryChanged = Options.LibraryPath != lcGetProfileString(LC_PROFILE_PARTS_LIBRARY);
	bool ColorConfigChanged = Options.ColorConfigPath != lcGetProfileString(LC_PROFILE_COLOR_CONFIG);
	bool AAChanged = CurrentAASamples != Options.AASamples;
	bool StudStyleChanged = CurrentStudStyle != Options.StudStyle;
	bool StudCylinderColorEnabledChanged = Options.Preferences.mStudCylinderColorEnabled != mPreferences.mStudCylinderColorEnabled;
	bool EdgeColorSettingsChanged = Options.Preferences.mAutomateEdgeColor != mPreferences.mAutomateEdgeColor;
	EdgeColorSettingsChanged |= Options.Preferences.mPartEdgeContrast != mPreferences.mPartEdgeContrast;
	EdgeColorSettingsChanged |= Options.Preferences.mPartColorValueLDIndex != mPreferences.mPartColorValueLDIndex;
	EdgeColorSettingsChanged |= Options.Preferences.mStudCylinderColorEnabled != mPreferences.mStudCylinderColorEnabled;
	EdgeColorSettingsChanged |= Options.Preferences.mStudCylinderColor != mPreferences.mStudCylinderColor;
	EdgeColorSettingsChanged |= Options.Preferences.mPartEdgeColorEnabled != mPreferences.mPartEdgeColorEnabled;
	EdgeColorSettingsChanged |= Options.Preferences.mPartEdgeColor != mPreferences.mPartEdgeColor;
	EdgeColorSettingsChanged |= Options.Preferences.mBlackEdgeColorEnabled != mPreferences.mBlackEdgeColorEnabled;
	EdgeColorSettingsChanged |= Options.Preferences.mBlackEdgeColor != mPreferences.mBlackEdgeColor;
	EdgeColorSettingsChanged |= Options.Preferences.mDarkEdgeColorEnabled != mPreferences.mDarkEdgeColorEnabled;
	EdgeColorSettingsChanged |= Options.Preferences.mDarkEdgeColor != mPreferences.mDarkEdgeColor;


	mPreferences = Options.Preferences;

	mPreferences.SaveDefaults();
	UpdateStyle();

	lcSetProfileString(LC_PROFILE_DEFAULT_AUTHOR_NAME, Options.DefaultAuthor);
	lcSetProfileString(LC_PROFILE_PARTS_LIBRARY, Options.LibraryPath);
	lcSetProfileString(LC_PROFILE_MINIFIG_SETTINGS, Options.MinifigSettingsPath);
	lcSetProfileString(LC_PROFILE_POVRAY_PATH, Options.POVRayPath);
	lcSetProfileString(LC_PROFILE_POVRAY_LGEO_PATH, Options.LGEOPath);
	lcSetProfileString(LC_PROFILE_LANGUAGE, Options.Language);
	lcSetProfileInt(LC_PROFILE_CHECK_UPDATES, Options.CheckForUpdates);
	lcSetProfileInt(LC_PROFILE_ANTIALIASING_SAMPLES, Options.AASamples);
	lcSetProfileStudStyle(Options.StudStyle);

	if (LanguageChanged || LibraryChanged || AAChanged)
		QMessageBox::information(gMainWindow, tr("Preferences"), tr("Some changes will only take effect the next time you start LeoCAD."));

	if (Options.CategoriesModified)
	{
		if (Options.CategoriesDefault)
			lcResetDefaultCategories();
		else
		{
			gCategories = Options.Categories;
			lcSaveDefaultCategories();
		}

		gMainWindow->UpdateCategories();
	}

	if (Options.KeyboardShortcutsModified)
	{
		if (Options.KeyboardShortcutsDefault)
			lcResetDefaultKeyboardShortcuts();
		else
		{
			gKeyboardShortcuts = Options.KeyboardShortcuts;
			lcSaveDefaultKeyboardShortcuts();
		}

		gMainWindow->UpdateShortcuts();
	}

	if (Options.MouseShortcutsModified)
	{
		if (Options.MouseShortcutsDefault)
			lcResetDefaultMouseShortcuts();
		else
		{
			gMouseShortcuts = Options.MouseShortcuts;
			lcSaveDefaultMouseShortcuts();
		}
	}

	// UpdateStudStyleAndColors() reloads colors too; both paths must see the newly selected config.
	if (ColorConfigChanged)
		lcSetProfileString(LC_PROFILE_COLOR_CONFIG, Options.ColorConfigPath);

	if (StudStyleChanged || StudCylinderColorEnabledChanged)
		lcGetPiecesLibrary()->UpdateStudStyleAndColors(Options.StudStyle, Options.Preferences.mStudCylinderColorEnabled);
	else if (ColorConfigChanged || EdgeColorSettingsChanged)
		lcGetPiecesLibrary()->LoadColors();

	gMainWindow->SetShadingMode(Options.Preferences.mShadingMode);
	lcView::UpdateAllViews();
}
