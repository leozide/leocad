#include "lc_global.h"
#include "lc_application.h"
#include "lc_mainwindow.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_modelhistory.h"
#include "lc_piecedata.h"
#include "lc_view.h"
#include "lc_modellistdialog.h"
#include "camera.h"
#include "light.h"
#include "piece.h"
#include "project.h"
#include "python/lc_pythonruntime.h"

static bool lcPythonWriteFixture(const QString& Path, const QByteArray& Data)
{
	QFile File(Path);
	return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size();
}

static void lcPythonEditModelList()
{
	lcModelListDialog* Dialog = qobject_cast<lcModelListDialog*>(QApplication::activeModalWidget());
	if (!Dialog)
		return;

	QListWidget* List = Dialog->findChild<QListWidget*>(QStringLiteral("ModelList"));
	if (!List || List->count() != 3)
	{
		Dialog->reject();
		return;
	}

	delete List->takeItem(2);
	QListWidgetItem* Main = List->takeItem(0);
	Main->setText(QStringLiteral("Renamed.ldr"));
	List->insertItem(1, Main);
	List->setCurrentRow(0);
	Dialog->accept();
}

static bool lcPythonTestBatchRename(Project& File)
{
	lcModel* Main = File.GetMainModel();
	lcModel* Child = File.GetModels()[1].get();
	lcModel* Third = File.GetModels()[2].get();
	lcPiece* Reference = Main->GetPieces().back().get();
	const lcPieceDataRef Occupied = lcGetPiecesLibrary()->AcquirePieceData("occupied.ldr", &File, lcAcquirePieceDataFlag::CreateMissing);

	if (!Occupied)
		return false;

	auto Apply = [&File](const QString& First, const QString& Second)
	{
		QTimer::singleShot(0, [First, Second]()
		{
			lcModelListDialog* Dialog = qobject_cast<lcModelListDialog*>(QApplication::activeModalWidget());

			if (!Dialog)
				return;

			QListWidget* List = Dialog->findChild<QListWidget*>(QStringLiteral("ModelList"));

			if (!List || List->count() != 3)
			{
				Dialog->reject();
				return;
			}

			List->item(0)->setText(First);
			List->item(1)->setText(Second);
			delete List->takeItem(2);
			Dialog->accept();
		});
		File.ShowModelListDialog();
	};

	// Require the collision message so a canceled dialog cannot pass the test.
	QString Error;
	QTimer Responder;
	QObject::connect(&Responder, &QTimer::timeout, [&Error]()
	{
		if (QInputDialog* Input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget()))
		{
			if (!Error.isEmpty())
				return Input->reject();

			Input->setTextValue("occupied.ldr");
			Input->accept();
		}
		else if (QMessageBox* Box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
		{
			Error = Box->text();
			Box->accept();
		}
	});
	Responder.start(10);

	// A copy can fill a missing reference. A rename must preserve its own identity.
	lcModelListDialog Dialog(gMainWindow, File.GetModels());
	QMetaObject::invokeMethod(&Dialog, "DuplicateModelClicked");
	const std::vector<lcModelListDialogEntry> Entries = Dialog.GetResults();

	if (!Error.isEmpty() || Entries.size() != 4 || Entries.back().Name != "occupied.ldr" || Entries.back().DuplicateSource != Main)
		return false;

	// A conflict on the second name must leave the first rename and deletion unapplied.
	Apply("C.ldr", "occupied.ldr");

	if (!Error.contains("occupied.ldr") || File.IsModified() || File.GetModels().size() != 3 || Main->GetFileName() != "Main.ldr" || Child->GetFileName() != "B.ldr" ||
	    File.FindPieceData("MAIN.LDR") != Main->GetPieceData() || File.FindPieceData("B.LDR") != Child->GetPieceData() ||
	    File.FindPieceData("C.LDR") != Third->GetPieceData() || File.FindPieceData("OCCUPIED.LDR") != Occupied.Get() ||
	    Reference->GetID() != "B.ldr")
		return false;

	Error.clear();
	Apply("B.ldr", "Main.ldr");

	return Error.isEmpty() && File.IsModified() && File.GetModels().size() == 2 && Main->GetFileName() == "B.ldr" && Child->GetFileName() == "Main.ldr" &&
	       File.FindPieceData("MAIN.LDR") == Child->GetPieceData() && File.FindPieceData("B.LDR") == Main->GetPieceData() &&
	       Reference->GetID() == "Main.ldr" && Reference->mPieceData == Child->GetPieceData();
}

static QJsonArray lcPythonTestVector(const lcVector3& Vector)
{
	return QJsonArray{ Vector.x, Vector.y, Vector.z };
}

static bool lcPythonCompareScene(lcPythonRuntime& Runtime, quint64 Namespace, const Project& File)
{
	const lcPiece& Piece = *File.GetMainModel()->GetPieces().front();
	const lcModel& Child = *File.GetActiveModel();
	const lcCamera& Camera = *Child.GetCameras().front();
	const lcLight& Light = *Child.GetLights().front();
	const lcMatrix44 Matrix = Piece.GetWorldMatrixAtStep(File.GetMainModel()->GetCurrentStep());
	QJsonArray Rows;
	for (int Row = 0; Row < 4; Row++)
		Rows.append(QJsonArray{ Matrix[Row][0], Matrix[Row][1], Matrix[Row][2], Matrix[Row][3] });

	const QJsonArray Expected{
		Piece.GetID(), static_cast<int>(Piece.GetColorCode()), Rows,
		lcPythonTestVector(Child.GetPieces().front()->GetWorldMatrixAtStep(Child.GetCurrentStep()).GetTranslation()),
		Camera.GetName(), lcPythonTestVector(Camera.GetPositionAtStep(Child.GetCurrentStep())), lcPythonTestVector(Camera.GetTargetPositionAtStep(Child.GetCurrentStep())),
		lcPythonTestVector(Camera.GetUpVectorAtStep(Child.GetCurrentStep())), Camera.m_fovy,
		Camera.GetProjection() == lcCameraProjection::Orthographic ? QStringLiteral("orthographic") : QStringLiteral("perspective"),
		Light.GetName(), QString(Light.GetLightTypeToken()).toLower(),
		lcPythonTestVector(Light.GetPositionAtStep(Child.GetCurrentStep())), lcPythonTestVector(Light.GetColorAtStep(Child.GetCurrentStep()))
	};

	QString Output;
	const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(QStringLiteral("print_scene()"),
		QStringLiteral("compare.py"), Namespace, [&Output](const QString& Text) { Output += Text; }, {});
	if (!Result.Succeeded || QJsonDocument::fromJson(Output.toUtf8()).array() != Expected)
	{
		qCritical().noquote() << Result.Error << Output << "Expected" << Expected;
		return false;
	}

	return true;
}

static bool lcPythonTestInventory(lcPythonRuntime& Runtime, const Project& File)
{
	QFile Script(QStringLiteral(":/inventory.py"));
	if (!Script.open(QIODevice::ReadOnly))
		return false;

	QString Output;
	const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(QString::fromUtf8(Script.readAll()),
		QStringLiteral("inventory.py"), QStringLiteral("__main__"), [&Output](const QString& Text) { Output += Text; }, {});
	const QStringList Lines = Output.split(QLatin1Char('\n'));
	if (!Result.Succeeded || Lines.size() != 11 || Lines[0] != File.GetFileName() + QStringLiteral(" " LC_VERSION_TEXT) ||
	    Lines[1] != QStringLiteral("Main.ldr 3 0 0") || Lines[2] != QStringLiteral("3001.dat 4 (10.0, 20.0, 30.0)") ||
	    Lines[5] != QStringLiteral("B.ldr 2 1 1") || Lines[6] != QStringLiteral("3002.dat 1 (10.0, 0.0, 0.0)") ||
	    Lines[8] != QStringLiteral("C.ldr 1 0 0"))
	{
		qCritical().noquote() << Result.Error << Output;
		return false;
	}

	return true;
}

static lcModelTabWidget* lcPythonCurrentTab()
{
	for (lcModelTabWidget* Tab : gMainWindow->findChildren<lcModelTabWidget*>())
		if (Tab->GetModel() == lcGetActiveProject()->GetActiveModel())
			return Tab;

	return nullptr;
}

static bool lcPythonCheckSplit(Qt::Orientation Orientation)
{
	lcModelTabWidget* Tab = lcPythonCurrentTab();
	QSplitter* Splitter = Tab ? qobject_cast<QSplitter*>(Tab->layout()->itemAt(0)->widget()) : nullptr;
	return Splitter && Splitter->orientation() == Orientation && Splitter->count() == 2;
}

static bool lcPythonTestPieceHistory(lcModel& Model, const std::function<bool(const QString&)>& Run)
{
	lcPiece* Piece = Model.GetPieces().front().get();
	const quint64 Initial = Model.GetCurrentHistoryRevision();

	if (!Run("main.current_step = 3; rotated.transform = rotated.transform") || Model.GetCurrentHistoryRevision() != Initial)
		return false;

	if (!Run("leocad.set_add_keys(True); rotated.position = rotated.position") ||
	    !Piece->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, 3) || Piece->HasKeyFrame(lcObjectPropertyId::ObjectRotationX, 3))
		return false;

	Model.UndoAction();

	if (Piece->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, 3) || Model.GetCurrentHistoryRevision() != Initial ||
	    !Run("with main.edit('No keys', add_keys=False):\n    rotated.rotation = rotated.rotation"))
		return false;

	Model.RedoAction();

	if (!Piece->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, 3))
		return false;

	Model.UndoAction();

	if (!Run("rotated.transform = pieces[0].transform; leocad.set_add_keys(False)") ||
	    !Piece->HasKeyFrame(lcObjectPropertyId::ObjectPositionX, 3) || !Piece->HasKeyFrame(lcObjectPropertyId::ObjectRotationX, 3) ||
	    !Run("assert rotated.transform == pieces[0].transform"))
		return false;

	Model.UndoAction();

	if (Model.GetCurrentHistoryRevision() != Initial || !Run("assert rotated.position == (10, 20, 30) and rotated.rotation == (0, 0, 90)"))
		return false;

	if (!Run("main.current_step = 1; rotated.part_id = '61903.dat'") || Piece->GetControlPoints().empty())
		return false;

	Piece->SetFocused(LC_PIECE_SECTION_CONTROL_POINT_FIRST, true);

	if (!Run("rotated.part_id = '61903.dat'") || !Piece->IsFocused(LC_PIECE_SECTION_CONTROL_POINT_FIRST))
		return false;

	if (!Run("with check.assertRaises(ValueError), main.edit('Cancel replacement'):\n    rotated.part_id = '3002.dat'\n    assert rotated.focused\n    raise ValueError()"))
		return false;

	if (!Piece->IsFocused(LC_PIECE_SECTION_CONTROL_POINT_FIRST) ||
	    !Run("rotated.part_id = '3002.dat'; assert rotated == main.pieces[0] and rotated.part_id == '3002.dat'") ||
	    !Piece->IsFocused(LC_PIECE_SECTION_POSITION) || !Piece->GetAllowedTransforms())
		return false;

	Model.UndoAction();

	// The Properties panel uses the same replacement path with a different merge policy.
	const QVariant Brick = QVariant::fromValue<void*>(Model.GetPieces()[1]->mPieceData.Get());

	if (!Piece->IsFocused(LC_PIECE_SECTION_CONTROL_POINT_FIRST) ||
	    !Model.SetObjectsProperty({ Piece }, lcObjectPropertyId::PieceId, Brick, lcModelHistoryEditMerge::PropertiesEdit) ||
	    !Piece->IsFocused(LC_PIECE_SECTION_POSITION))
		return false;

	Model.UndoAction();

	if (!Piece->IsFocused(LC_PIECE_SECTION_CONTROL_POINT_FIRST))
		return false;

	Model.RedoAction();

	if (!Piece->IsFocused(LC_PIECE_SECTION_POSITION))
		return false;

	Model.UndoAction();
	Piece->SetSelected(false);
	Model.UndoAction();

	if (!Run("assert rotated.part_id == '3001.dat'; main.set_selection([rotated], focus=rotated)"))
		return false;

	if (!Run("with main.edit('Reorder'):\n    main.pieces[1].focused = True\n    rotated.step_show = 2\n    rotated.step_hide = 4\n"
	         "assert main.pieces[-1] == rotated and main.pieces[0].focused"))
		return false;

	Model.UndoAction();

	if (!Run("assert main.pieces[0] == main.focus == rotated and rotated.step_show == 1 and rotated.step_hide is None"))
		return false;

	Model.RedoAction();

	if (!Run("assert main.pieces[-1] == rotated and main.pieces[0].focused and rotated.step_hide == 4"))
		return false;

	Model.UndoAction();
	Model.UndoAction();

	return Model.GetCurrentHistoryRevision() == Initial && Run("assert not main.selection and not document.modified");
}

static bool lcPythonTestSceneExample(lcPythonRuntime& Runtime, const std::function<bool(const QString&)>& Run)
{
	QFile Example(QStringLiteral(":/create_scene.py"));

	if (!Example.open(QIODevice::ReadOnly))
		return false;

	const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(QString::fromUtf8(Example.readAll()),
		QStringLiteral("create_scene.py"), QStringLiteral("__main__"), {}, {});

	if (!Result.Succeeded)
	{
		qCritical().noquote() << Result.Error;
		return false;
	}

	if (!Run("scene = get_current_file().main_model\n"
	         "pier = get_current_file().models['Pier.ldr']\n"
	         "assert scene != original and scene.current_step == 3\n"
	         "assert [p.part_id for p in pier.pieces] == ['3003.dat']\n"
	         "assert [p.part_id for p in scene.pieces] == [pier.name, pier.name, '3001.dat', '3020.dat']\n"
	         "assert [p.step_show for p in scene.pieces] == [1, 1, 2, 3]\n"
	         "assert scene.cameras[0].name == 'Overview' and len(scene.lights) == 2"))
		return false;

	lcModel* Model = lcGetActiveProject()->GetMainModel();
	const quint64 Before = Model->GetCurrentHistoryHeadRevision();
	const auto CheckRemoval = [&](const QString& Remove, const QString& Removed, const QString& Restored)
	{
		if (!Run(Remove) || !Run(Removed))
			return false;

		Model->UndoAction();

		if (Model->GetCurrentHistoryHeadRevision() != Before || !Run(Restored))
			return false;

		Model->RedoAction();

		if (!Run(Removed) || !Run("check_stale(*restored)"))
			return false;

		Model->UndoAction();
		return Model->GetCurrentHistoryHeadRevision() == Before;
	};

	if (!CheckRemoval("left, top = scene.pieces[0], scene.pieces[-1]; scene.pieces.remove(top)",
	                  "check_stale(top); assert len(scene.pieces) == 3 and scene.pieces[0] == left",
	                  "check_stale(top); restored = scene.pieces[-1:]; assert restored[0].part_id == '3020.dat'") ||
	    !CheckRemoval("bricks = scene.pieces[:]; scene.pieces.clear()",
	                  "check_stale(*bricks); assert not scene.pieces and len(scene.lights) == 2",
	                  "check_stale(*bricks); restored = scene.pieces[:]; assert [p.step_show for p in restored] == [1, 1, 2, 3]") ||
	    !CheckRemoval("key, fill = scene.lights; scene.lights.remove(key)",
	                  "check_stale(key); assert scene.lights[:] == (fill,)",
	                  "check_stale(key); restored = scene.lights[:1]; assert restored[0].name == 'Key' and scene.lights[1] == fill"))
		return false;

	// Undoing the main model leaves the pier definition intact.
	Model->UndoAction();
	return Run("assert not scene.pieces and not scene.cameras and not scene.lights\n"
	           "assert len(pier.pieces) == 1 and get_current_file().modified");
}

static bool lcPythonTestCollectionHistory(lcModel& Model, const std::function<bool(const QString&)>& Run, bool Gui)
{
	const quint64 Original = Model.GetCurrentHistoryHeadRevision();

	// Collection changes may join a Python batch, but must leave an interactive edit alone.
	if (!Model.BeginEdit())
		return false;

	const bool Rejected = Run("with check.assertRaises(DocumentError): document.models.remove(child)\n"
	                          "with check.assertRaises(DocumentError): main.pieces.add('3002.dat')\n"
	                          "with check.assertRaises(DocumentError): main.pieces.remove(main.pieces[0])\n"
	                          "with check.assertRaises(DocumentError): main.pieces.clear()");
	Model.CancelEdit();

	if (!Rejected || Model.GetCurrentHistoryHeadRevision() != Original)
		return false;

	if (!Run("added = main.pieces.add('3002.dat', color=14, position=(4, 5, 6), rotation=(0, 90, 0), step_hide=3)"))
		return false;

	Model.UndoAction();

	if (Model.GetCurrentHistoryHeadRevision() != Original || !Run("check_stale(added); assert len(main.pieces) == 3"))
		return false;

	Model.RedoAction();

	if (!Run("added = main.pieces[-1]; assert added.color == 14 and added.position == (4, 5, 6) and added.step_hide == 3"))
		return false;

	const quint64 BeforeGroup = Model.GetCurrentHistoryHeadRevision();

	if (!Run("with main.edit('Add camera and lights'):\n"
	         "    view = main.cameras.add(position=(100, -200, 100), target=(0, 0, 0))\n"
	         "    fill = main.lights.add(Light.Type.SPOT, position=(80, 0, 20))\n"
	         "    key = main.lights.add(Light.Type.DIRECTIONAL, position=(10, 0, 20))\n"
	         "    main.set_selection([added, fill], focus=view)"))
		return false;

	Model.UndoAction();

	if (Model.GetCurrentHistoryHeadRevision() != BeforeGroup || !Run("check_stale(view, fill, key); assert not main.selection"))
		return false;

	Model.RedoAction();

	if (!Run("view, = main.cameras; fill, key = main.lights; assert main.focus == view and added.selected and fill.selected"))
		return false;

	lcCamera* Camera = Model.GetCameras().front().get();
	std::vector<lcView*> Views;

	if (Gui)
	{
		lcModelTabWidget* Tab = lcPythonCurrentTab();

		if (!Tab || Tab->GetModel() != &Model || !Tab->GetActiveView())
			return false;

		Tab->GetAnyViewWidget()->setFocus();
		Tab->GetActiveView()->SetCamera(Camera, false);
		gMainWindow->SplitVertical();
		Views = lcView::GetCameraViews(Camera);

		if (!lcPythonCheckSplit(Qt::Horizontal) || Views.size() != 2)
			return false;
	}

	const lcMatrix33 Orientation(Camera->GetWorldView());
	const lcVector3 Eye = Camera->GetPositionAtStep(Model.GetCurrentStep());
	const lcVector3 Target = Camera->GetTargetPositionAtStep(Model.GetCurrentStep());

	if (!Run("main.cameras.remove(view); check_stale(view); assert main.focus is None and added.selected and fill.selected"))
		return false;

	if (Gui)
	{
		if (Views[0]->GetCamera() == Views[1]->GetCamera())
			return false;

		for (const lcView* View : Views)
		{
			const lcCamera* Temporary = View->GetCamera();

			if (!Temporary->IsSimple() || Temporary->GetPositionAtStep(1) != Eye || Temporary->GetTargetPositionAtStep(1) != Target ||
			    !lcMatrix33Similar(lcMatrix33(Temporary->GetWorldView()), Orientation))
				return false;
		}

		gMainWindow->RemoveActiveView();
	}

	Model.UndoAction();

	if (!Run("check_stale(view); assert main.focus == main.cameras[0] and added.selected and fill.selected"))
		return false;

	const quint64 BeforeClear = Model.GetCurrentHistoryHeadRevision();

	if (!Run("main.lights.clear(); check_stale(fill, key); assert not main.lights and main.focus == main.cameras[0]"))
		return false;

	Model.UndoAction();

	if (Model.GetCurrentHistoryHeadRevision() != BeforeClear ||
	    !Run("check_stale(fill, key); assert len(main.lights) == 2 and main.lights[0].selected and not main.lights[1].selected"))
		return false;

	Model.RedoAction();

	if (!Run("assert not main.lights; main.lights.clear()"))
		return false;

	Model.UndoAction();

	// The same selection index can refer to a different object after replacement.
	if (!Run("with main.edit('Replace lights'):\n"
	         "    main.lights.clear()\n"
	         "    main.lights.add(Light.Type.POINT, position=(0, 0, 0)).selected = True\n"
	         "    main.lights.add(Light.Type.AREA, position=(0, 0, 0))"))
		return false;

	Model.UndoAction();

	if (!Run("assert main.lights[0].type == Light.Type.SPOT and main.lights[0].selected"))
		return false;

	Model.RedoAction();

	if (!Run("assert main.lights[0].type == Light.Type.POINT and main.lights[0].selected"))
		return false;

	Model.UndoAction();
	Model.UndoAction();
	Model.UndoAction();

	return Model.GetCurrentHistoryHeadRevision() == Original && Run("assert not main.selection and not document.modified");
}

static bool lcPythonTestEdits(lcApplication& Application, Project& File, const std::function<bool(const QString&)>& Run)
{
	const lcResult<std::shared_ptr<Project>> Other = Application.LoadProject(File.GetFileName());

	if (!Other)
		return false;

	const std::shared_ptr<Project> Displayed = Application.GetProject();
	Application.SetProject(Other.value());

	if (!Run("twin = get_current_file()"))
		return false;

	Application.SetProject(Displayed);
	lcModel& Main = *File.GetMainModel();
	lcModel& Child = *File.GetModels()[1];
	lcPiece& Piece = *Child.GetPieces().front();
	Piece.SetSelected(true);
	const lcPieceHistoryState PieceState = Piece.GetHistoryState();
	const lcCameraHistoryState CameraState = Child.GetCameras().front()->GetHistoryState();
	const lcLightHistoryState LightState = Child.GetLights().front()->GetHistoryState();
	const quint64 Initial = Main.GetCurrentHistoryRevision();

	lcModel& Twin = *Other.value()->GetMainModel();

	lcCamera& Camera = *Child.GetCameras().front();

	if (!Run("with child.edit('Edit light'):\n    light.type = Light.Type.AREA\n    light.transform = rotated.transform"))
		return false;

	Child.UndoAction();

	if (!(Child.GetLights().front()->GetHistoryState() == LightState) || !Run("light.color = light.color"))
		return false;

	Child.RedoAction();

	if (!Run("assert light.type is Light.Type.AREA and light.transform == rotated.transform"))
		return false;

	Child.UndoAction();

	if (!Run("camera.projection = Camera.Projection.PERSPECTIVE") || Camera.GetProjection() != lcCameraProjection::Perspective)
		return false;

	Child.UndoAction();

	if (!Run("assert camera.projection is Camera.Projection.ORTHOGRAPHIC; camera.projection = camera.projection"))
		return false;

	Child.RedoAction();

	if (!Run("assert camera.projection is Camera.Projection.PERSPECTIVE"))
		return false;

	Child.UndoAction();

	if (!Run("child.current_step = 3\nwith child.edit('Key camera', add_keys=True):\n    camera.position = camera.position") ||
	    !Camera.HasKeyFrame(lcObjectPropertyId::CameraPositionX, 3) || Camera.HasKeyFrame(lcObjectPropertyId::CameraTargetX, 3))
		return false;

	Child.UndoAction();

	if (!(Camera.GetHistoryState() == CameraState) || !Run("camera.position = camera.position"))
		return false;

	Child.RedoAction();

	if (!Camera.HasKeyFrame(lcObjectPropertyId::CameraPositionX, 3))
		return false;

	Child.UndoAction();

	if (!Run("camera.target = (5, 0, 0); child.current_step = 2; assert camera.target == (5, 0, 0)"))
		return false;

	Child.UndoAction();

	if (!Run("child.current_step = 1") || !(Camera.GetHistoryState() == CameraState))
		return false;

	if (!Run("check_invalid_edits(); check_edit_guards(); check_independent_edits()") ||
	    Main.GetCurrentHistoryRevision() != Initial)
		return false;

	Child.UndoAction();

	if (!Run("assert not document.modified and twin.modified and camera.name == 'Detail' and light.name == 'Key light'"))
		return false;

	Twin.UndoAction();

	if (!Run("assert not twin.modified; check_parallel_groups()"))
		return false;

	Main.UndoAction();

	if (!Run("assert rotated.color == 4 and not document.modified and twin.main_model.pieces[0].color == 1"))
		return false;

	Twin.UndoAction();

	if (!Run("assert not twin.modified and twin.main_model.pieces[0].color == 4"))
		return false;

	Twin.RedoAction();
	Main.RedoAction();

	if (!Run("assert rotated.color == 14 and twin.main_model.pieces[0].color == 1"))
		return false;

	Main.UndoAction();
	Twin.UndoAction();

	if (!Run("rotated.color = 1\nwith check.assertRaises(ValueError):\n    rotated.color = -1\nassert rotated.color == 1 and document.modified"))
		return false;

	Main.UndoAction();

	if (!Run("check_failed_edits()") || !Piece.IsSelected() || !(Piece.GetHistoryState() == PieceState) ||
	    !(Child.GetCameras().front()->GetHistoryState() == CameraState) || !(Child.GetLights().front()->GetHistoryState() == LightState))
		return false;

	Piece.SetSelected(false);
	Main.RedoAction();

	if (!Run("assert rotated.color == 1 and document.modified"))
		return false;

	Main.UndoAction();

	if (!Run("rotated.color = 2; rotated.color = 14"))
		return false;

	Main.UndoAction();

	if (!Run("assert rotated.color == 2 and document.modified"))
		return false;

	Main.UndoAction();

	if (!Run("assert rotated.color == 4 and not document.modified"))
		return false;

	Main.RedoAction();

	if (!Run("assert rotated.color == 2"))
		return false;

	Main.RedoAction();

	if (!Run("assert rotated.color == 14"))
		return false;

	Main.UndoAction();
	Main.UndoAction();

	if (!Run("with main.edit('Two colors'):\n    rotated.color = 2\n    document.main_model.pieces[0].color = 14") ||
	    (gMainWindow && !gMainWindow->mActions[LC_EDIT_UNDO]->text().contains("Two colors")))
		return false;

	Main.UndoAction();

	if (Main.GetCurrentHistoryRevision() != Initial || !Run("assert rotated.color == 4 and not document.modified"))
		return false;

	Main.RedoAction();

	if (!Run("assert rotated.color == 14 and document.modified"))
		return false;

	Main.UndoAction();
	const QByteArray Layout = gMainWindow ? gMainWindow->GetTabLayout() : QByteArray();
	const QString Redo = gMainWindow ? gMainWindow->mActions[LC_EDIT_REDO]->text() : QString();

	if (!Run("check_background_edits(); twin.main_model.pieces[0].color = 2") ||
	    (gMainWindow && (gMainWindow->GetTabLayout() != Layout || gMainWindow->mActions[LC_EDIT_REDO]->text() != Redo || gMainWindow->isWindowModified())))
		return false;

	QFile Example(QStringLiteral(":/recolor.py"));

	if (!Example.open(QIODevice::ReadOnly) || !Run(QString::fromUtf8(Example.readAll())) ||
	    !Run("assert rotated.color == 14 and twin.main_model.pieces[0].color == 2"))
		return false;

	Other.value()->GetMainModel()->UndoAction();

	if (!Run("assert rotated.color == 14 and twin.main_model.pieces[0].color == 4 and not twin.modified"))
		return false;

	// Renaming rewrites existing snapshots without adding a history entry.
	Application.SetProject(Other.value());
	lcModel& Target = *Other.value()->GetModels()[1];
	const quint64 Revision = Target.GetCurrentHistoryHeadRevision();

	if (!Run("twin.main_model.pieces[-1].color = 4; twin.models[1].name = 'Wheel'") ||
	    Target.GetCurrentHistoryHeadRevision() != Revision || (gMainWindow && !gMainWindow->isWindowModified()))
		return false;

	Twin.UndoAction();

	if (!Run("assert twin.modified and twin.main_model.pieces[-1].color == 16 and twin.main_model.pieces[-1].part_id == 'Wheel.ldr'"))
		return false;

	Application.SetProject(Displayed);
	Main.UndoAction();
	return Run("assert rotated.color == 4 and not document.modified; twin.close()");
}

static bool lcPythonTestBindings(lcApplication& Application, const QString& LibraryPath, bool Gui,
                                 std::weak_ptr<lcHandleTarget::Lifetime>& DeferredModel)
{
	QTemporaryDir Directory;
	const QString Mpd = Directory.filePath(QStringLiteral("\u6a21\u578b.mpd"));
	const QString Single = Directory.filePath(QStringLiteral("single.ldr"));
	const QString Invalid = Directory.filePath(QStringLiteral("invalid.ldr"));
	const QByteArray DataBlock = "0 !DATA unused.bin\n0 !: YQ==\n";

	if (!Directory.isValid() || !lcPythonWriteFixture(Invalid, DataBlock) ||
	    !lcPythonWriteFixture(Single, "0 FILE single.ldr\n0 Single\n" + DataBlock) ||
	    !QFile::copy(QStringLiteral(":/python_scene.mpd"), Mpd))
		return false;

	lcPythonRuntime& Runtime = *Application.GetPythonRuntime();
	const quint64 Namespace = Runtime.CreateNamespace(QStringLiteral("bindings_test"));
	const auto Run = [&Runtime, Namespace](const QString& Source)
	{
		const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(Source, QStringLiteral("python_bindings.py"), Namespace, {}, {});
		if (!Result.Succeeded)
			qCritical().noquote() << Source.left(80) << Result.Error;

		return Result.Succeeded;
	};

	QFile Script(QStringLiteral(":/python_bindings.py"));
	if (!Script.open(QIODevice::ReadOnly) || !Run(QString::fromUtf8(Script.readAll())))
		return false;

	if (Gui)
	{
		if (Application.Initialize({qMakePair(LibraryPath, true)}) != lcStartupMode::ShowWindow)
			return false;
	}
	else
	{
		Application.mLibrary = new lcPiecesLibrary(lcStudStyle::Plain, false);
		if (!Application.mLibrary->Load(LibraryPath, false, true))
			return false;

		Application.mLibrary->LoadColors();
		Application.SetProject(Application.CreateProject());
	}

	if (!Run(QStringLiteral("check_untitled()")))
		return false;

	{
		// Pin the identity so an accidental load during search cannot be hidden by unloading.
		const lcPieceDataRef Brick = lcGetPiecesLibrary()->AcquirePieceData("3001.dat", nullptr, lcAcquirePieceDataFlags());

		// Missing references with no project owner share the library index.
		const lcPieceDataRef Missing = lcGetPiecesLibrary()->AcquirePieceData("missing-python-fixture.dat", nullptr, lcAcquirePieceDataFlag::CreateMissing);

		if (!Brick || !Missing || Missing->IsLibraryPiece() || !Run("check_part_search()"))
			return false;

		if (!Gui && (Brick->GetAssetState() != lcAssetState::Unloaded || Brick->GetMesh()))
			return false;

		if (!Run("check_part_info()") || !Brick->GetMesh())
			return false;

		if (!Gui)
		{
			// The bundled archive supplies cylinders. Exercise the remaining variants in memory.
			lcConnections Shapes(6);
			Shapes[0].Shape = lcClipConnection();
			Shapes[1].Shape = lcFingersConnection{ { 2.0f, 4.0f }, 3.0f };
			lcGenericConnection Box;
			Box.BoundsShape = lcGenericConnection::Bounds::Box;
			Box.Dimensions = lcVector3(1, 2, 3);
			Shapes[2].Shape = Box;
			Shapes[2].Group = "test";
			Shapes[2].Frame.SetTranslation(lcVector3(4, 5, 6));
			Shapes[2].Scale = lcVector3(2, 1, 1);
			using Profile = lcCylinderConnection::SectionProfile;
			using Caps = lcCylinderConnection::CylinderCaps;
			Shapes[3].Shape = lcCylinderConnection{ { { Profile::Round, 4, 20 } }, lcConnectionGender::Male, Caps::None, false, true };
			Shapes[4].Shape = lcCylinderConnection{ { { Profile::Axle, 6, 80 } }, lcConnectionGender::Male, Caps::None, true, true };
			Shapes[5].Shape = lcCylinderConnection{ { { Profile::Round, 6, 20 } }, lcConnectionGender::Female, Caps::None, true, true };
			Brick->SetConnections(std::move(Shapes));

			if (!Run("fixture_part = leocad.get_part('3001.dat')"))
				return false;
		}
	}

	if (!Gui && !Run("check_connection_shapes(fixture_part); del fixture_part"))
		return false;

	if (Gui)
	{
		const lcView* View = gMainWindow->GetActiveView();

		if (!View)
			return false;

		const lcCamera* Camera = View->GetCamera();
		const lcMatrix44 ViewMatrix = View->GetWorldViewMatrix();

		if (!Run("check_colors_and_images(True)") || gMainWindow->GetActiveView() != View ||
		    View->GetCamera() != Camera || !(View->GetWorldViewMatrix() == ViewMatrix))
			return false;
	}
	else if (!Run("check_colors_and_images(False)"))
		return false;

	int Questions = 0;
	int FileDialogs = 0;
	QMessageBox::StandardButton Answer = QMessageBox::Cancel;
	QTimer Responder;
	QObject::connect(&Responder, &QTimer::timeout, [&]()
	{
		QWidget* Modal = QApplication::activeModalWidget();

		if (qobject_cast<lcModelListDialog*>(Modal))
			return;

		if (QMessageBox* Box = qobject_cast<QMessageBox*>(Modal))
		{
			Questions++;

			if (QAbstractButton* Button = Box->button(Answer))
				Button->click();
			else
				Box->reject();
		}
		else if (QDialog* Dialog = qobject_cast<QDialog*>(Modal))
		{
			FileDialogs++;
			Dialog->reject();
		}
	});
	Responder.start(10);

	if (Gui && (!Run(QStringLiteral("assert untitled.save() is False and leocad.save_file() is False and untitled.path is None")) || FileDialogs != 2))
		return false;

	FileDialogs = 0;

	if (!lcPythonTestSceneExample(Runtime, Run) || Questions || FileDialogs)
		return false;

	Application.SetProject(Application.CreateProject());

	if (!Run("check_model_collection()") || Questions || FileDialogs)
		return false;

	if (Gui)
	{
		// Each replacement is safe alone. Together they would link the two parents in a cycle.
		if (!Run("models = get_current_file().models\n"
		         "first, second = models\n"
		         "a, b = models.add('A'), models.add('B')\n"
		         "left, right = first.pieces.add(a), second.pieces.add(b)"))
			return false;

		QTimer::singleShot(0, []()
		{
			lcModelListDialog* Dialog = qobject_cast<lcModelListDialog*>(QApplication::activeModalWidget());
			if (!Dialog)
				return;

			QListWidget* List = Dialog->findChild<QListWidget*>(QStringLiteral("ModelList"));

			if (!List || List->count() != 4)
			{
				Dialog->reject();
				return;
			}

			delete List->takeItem(3);
			delete List->takeItem(2);
			List->item(0)->setText("B.ldr");
			List->item(1)->setText("A.ldr");
			Dialog->accept();
		});
		lcGetActiveProject()->ShowModelListDialog();

		if (Questions != 1 || FileDialogs || !Run("assert models[:] == (first, second, a, b)\n"
		                                          "assert left.part_id == a.name == 'A.ldr' and right.part_id == b.name == 'B.ldr'"))
			return false;

		Questions = 0;
	}

	const lcResult<std::shared_ptr<Project>> Loaded = Application.LoadProject(Mpd);

	if (!Loaded)
		return false;

	Project& File = *Loaded.value();
	Application.SetProject(Loaded.value());

	if (!Run(QStringLiteral("check_mpd()")))
		return false;

	const QByteArray BeforeLayout = Gui ? gMainWindow->GetTabLayout() : QByteArray();
	const std::array<QString, 4> BeforeRecent = Gui ? gMainWindow->GetRecentFiles() : std::array<QString, 4>();

	if (!Run(QStringLiteral("check_background()")) || Questions || FileDialogs ||
	    lcGetActiveProject() != &File || !File.IsWatchingFile() || File.IsModified() ||
	    (Gui && (gMainWindow->GetTabLayout() != BeforeLayout || gMainWindow->GetRecentFiles() != BeforeRecent)))
		return false;

	if (!Run(QStringLiteral("check_window_commands()")) || Questions || FileDialogs || lcGetActiveProject() != &File)
		return false;

	if (Gui)
	{
		if (!Run(QStringLiteral("prepare_same_path()")))
			return false;

		lcGetActiveProject()->GetMainModel()->SetDescription(QStringLiteral("Saved before open"));
		lcGetActiveProject()->MarkAsModified();
		Answer = QMessageBox::Yes;

		if (!Run(QStringLiteral("reopened = leocad.open_file(outgoing.path)")) || Questions != 1 || FileDialogs ||
		    lcGetActiveProject()->GetMainModel()->GetProperties().mDescription != QStringLiteral("Saved before open") ||
		    !Run(QStringLiteral("check_reopened(reopened)")))
			return false;

		Answer = QMessageBox::Cancel;
		Questions = 0;
	}

	if (!Run(QStringLiteral("check_switches()")) || Questions || FileDialogs || lcGetActiveProject() != &File)
		return false;

	QFile Comparison(QStringLiteral(":/compare_models.py"));

	if (!Comparison.open(QIODevice::ReadOnly))
		return false;

	QString Counts;
	const lcPythonRuntime::ExecutionResult Compared = Runtime.Execute(QString::fromUtf8(Comparison.readAll()),
		QStringLiteral("compare_models.py"), QStringLiteral("__main__"), [&Counts](const QString& Text) { Counts += Text; }, {});

	if (!Compared.Succeeded || Counts != QStringLiteral("B.ldr: saved 2, current 2\nC.ldr: saved 1, current 1\nMain.ldr: saved 3, current 3\n"))
	{
		qCritical().noquote() << Compared.Error << Counts;
		return false;
	}

	// Reading scene properties must leave the inactive model's editor state unchanged.
	const lcModel& Inactive = *File.GetModels()[1];
	const lcStep CurrentStep = Inactive.GetCurrentStep();
	const lcVector3 LightPosition = Inactive.GetLights().front()->GetPosition();
	if (!Run(QStringLiteral("check_scene(); check_model_writes(); check_piece_writes(); check_camera_writes(); check_light_writes()")) || !Run(QStringLiteral("check_collections()")) || !Run(QStringLiteral("check_selection_api()")) ||
	    !Run(QStringLiteral("check_add_keys()")) || !lcPythonTestInventory(Runtime, File) ||
	    Inactive.GetCurrentStep() != CurrentStep || Inactive.GetLights().front()->GetPosition().x != LightPosition.x)
		return false;

	if (Application.GetAddKeys())
		return false;

	if (Gui && gMainWindow->mActions[LC_VIEW_TIME_ADD_KEYS]->isChecked())
		return false;

	if (Gui)
	{
		gMainWindow->HandleCommand(LC_VIEW_TIME_ADD_KEYS);
		if (!Application.GetAddKeys() || !gMainWindow->mActions[LC_VIEW_TIME_ADD_KEYS]->isChecked() || !Run("assert leocad.get_add_keys()"))
			return false;
		Application.SetAddKeys(false);
	}

	if (!lcPythonTestCollectionHistory(*File.GetMainModel(), Run, Gui) || !lcPythonTestPieceHistory(*File.GetMainModel(), Run) ||
	    !lcPythonTestEdits(Application, File, Run) || Questions || FileDialogs)
		return false;

	const lcPythonRuntime::ExecutionResult Abandoned = Runtime.Execute(
		QStringLiteral("unfinished = main.edit('unfinished', add_keys=True); unfinished.__enter__(); rotated.color = 14\n"
		               "child.edit('also unfinished').__enter__(); camera.name = 'Temporary'"),
		QStringLiteral("unfinished.py"), Namespace, {}, {});

	if (Abandoned.Succeeded || !Abandoned.Error.contains("rolled back") || File.HasActiveBatchEdit() ||
	    File.GetMainModel()->GetAddKeysForEdit() != Application.GetAddKeys() ||
	    !Run("assert rotated.color == 4 and camera.name == 'Detail' and not document.modified\n"
	         "with check.assertRaises(DocumentError): unfinished.__exit__(None, None, None)"))
		return false;

	File.SetActiveModel(1, Gui);
	File.MarkAsModified();

	if (!Run(Gui ? QStringLiteral("check_cancel(True)") : QStringLiteral("check_cancel(False)")) ||
	    Questions != (Gui ? 4 : 0) || FileDialogs)
		return false;

	Answer = QMessageBox::No;
	if (Gui && (!Run(QStringLiteral("check_discard_switch()")) || Questions != 5 || FileDialogs))
		return false;

	Responder.stop();

	if (!Run(QStringLiteral("check_selection()")) || !lcPythonCompareScene(Runtime, Namespace, File))
		return false;

	QFile SelectLights(QStringLiteral(":/select_lights.py"));
	const quint64 BeforeSelection = File.GetActiveModel()->GetCurrentHistoryHeadRevision();

	if (!SelectLights.open(QIODevice::ReadOnly) || !Run(QString::fromUtf8(SelectLights.readAll())) ||
	    !Run("assert tuple(child.selection) == tuple(child.lights) and child.focus == light"))
		return false;

	File.GetActiveModel()->UndoAction();

	if (File.GetActiveModel()->GetCurrentHistoryHeadRevision() != BeforeSelection)
		return false;

	lcLight& Light = *File.GetActiveModel()->GetLights().front();
	const lcLightType OriginalType = Light.GetLightType();
	for (int Index = 0; Index < static_cast<int>(lcLightType::Count); Index++)
	{
		Light.SetLightType(static_cast<lcLightType>(Index));
		if (!lcPythonCompareScene(Runtime, Namespace, File))
			return false;
	}
	Light.SetLightType(OriginalType);

	QFile Example(QStringLiteral(":/list_models.py"));
	if (!Example.open(QIODevice::ReadOnly))
		return false;

	QString Output;
	const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(QString::fromUtf8(Example.readAll()),
		QStringLiteral("list_models.py"), QStringLiteral("__main__"), [&Output](const QString& Text) { Output += Text; }, {});
	QString Expected = File.GetFileName() + QLatin1Char('\n');
	for (const std::unique_ptr<lcModel>& Model : File.GetModels())
	{
		const QChar Marker = Model.get() == File.GetActiveModel() ? QLatin1Char('*') : QLatin1Char(' ');
		Expected += QStringLiteral("%1 %2 (step %3)\n").arg(Marker).arg(Model->GetFileName()).arg(Model->GetCurrentStep());
	}

	if (!Result.Succeeded || Output != Expected)
	{
		qCritical().noquote() << Result.Error << Output << "Expected" << Expected;
		return false;
	}
	if (Gui)
	{
		lcModel& Child = *File.GetActiveModel();
		if (!Run(QStringLiteral("child.current_step = 2; check_step(2)")) || !lcPythonCompareScene(Runtime, Namespace, File))
			return false;

		const lcObjectId PieceId = Child.GetPieces().front()->GetId();
		const lcObjectId CameraId = Child.GetCameras().front()->GetId();
		const lcObjectId LightId = Child.GetLights().front()->GetId();
		Child.SetSelectionAndFocusAction({ Child.GetPieces().front().get(), Child.GetCameras().front().get(),
			Child.GetLights().front().get() }, nullptr, LC_OBJECT_SECTION_INVALID, lcSelectionMode::Single);
		Child.DeleteSelectedObjects();
		if (!Run(QStringLiteral("check_deleted()")))
			return false;

		Child.UndoAction();
		if (!Run(QStringLiteral("check_undo()")) || Child.GetPieces().front()->GetId() != PieceId ||
		    Child.GetCameras().front()->GetId() != CameraId || Child.GetLights().front()->GetId() != LightId)
			return false;

		Child.RedoAction();
		if (!Run(QStringLiteral("check_redo()")))
			return false;
		File.SetActiveModel(2, true);
		QTimer::singleShot(0, lcPythonEditModelList);
		File.ShowModelListDialog();
		if (!Run(QStringLiteral("check_model_list()")))
			return false;

		File.SetActiveModel(1, true);
		lcModel& Source = *File.GetActiveModel();
		Source.SetSelectionAndFocusAction({ Source.GetPieces().front().get() }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
		Source.MoveSelectionToModel(&Child);
		if (!Run(QStringLiteral("check_transfer()")))
			return false;
	}

	const auto Replace = [&Application](const QString& Path)
	{
		const lcResult<bool> Result = Application.ReplaceProject(Application.GetProject(), Path);
		return Result && Result.value();
	};

	const lcResult<bool> Saved = Application.SaveProjectAs(Loaded.value(), Directory.filePath(QStringLiteral("saved.mpd")));

	if (!Saved || !Saved.value() || !Run(QStringLiteral("assert document == get_current_file() and child.name")))
		return false;

	const QByteArray Layout = Gui ? gMainWindow->GetTabLayout() : QByteArray();
	lcModel* Original = File.GetActiveModel();

	if (!Run(QStringLiteral("alias = get_current_file(); before = alias.active_model")) ||
	    Replace(Directory.filePath("missing.ldr")) || Replace(Invalid) ||
	    lcGetActiveProject() != &File ||
	    File.GetActiveModel() != Original || File.IsModified() || (Gui && gMainWindow->GetTabLayout() != Layout) ||
	    !Run(QStringLiteral("assert before == document.active_model and before.name")))
		return false;

	if (!Replace(Single) || lcGetActiveProject() != &File || File.IsModified() ||
	    File.GetActiveModel() != File.GetMainModel() || File.GetMainModel()->GetProject() != &File ||
	    File.HasFileChangedOnDisk() || File.GetEmbeddedData().size() != 1 ||
	    File.FindEmbeddedData("unused.bin") != File.GetEmbeddedData().front() ||
	    File.GetEmbeddedData().front()->RawBlock != DataBlock || !Run(QStringLiteral("check_reload()")))
		return false;

	// Reload matching names and check the model piece index after candidate destruction.
	if (!Replace(Mpd) || !Run(QStringLiteral("capture_scene()")) || !Replace(Mpd) ||
	    !File.GetEmbeddedData().empty() || File.FindEmbeddedData("unused.bin") || !Run(QStringLiteral("check_scene_expired()")))
		return false;

	for (const std::unique_ptr<lcModel>& Model : File.GetModels())
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData());

		if (Model->GetProject() != &File || File.FindPieceData(Name) != Model->GetPieceData() ||
		    !Model->GetAssetSourceState().Directories.empty())
			return false;
	}

	// Projects with identical model names retain independent tab selections.
	std::shared_ptr<Project> A = Application.CreateProject();
	std::shared_ptr<Project> B = Application.CreateProject();

	if (!A->Load(Mpd) || !B->Load(Mpd))
		return false;

	Application.SetProject(A);
	if (Gui)
	{
		lcGetActiveProject()->SetActiveModel(1, true);
		lcModel* Model = lcGetActiveProject()->GetActiveModel();
		Model->SetSelectionAndFocusAction({ Model->GetPieces().front().get() }, nullptr, LC_PIECE_SECTION_POSITION, lcSelectionMode::Single);
	}
	Application.SetProject(B);
	if (Gui)
		lcGetActiveProject()->SetActiveModel(2, true);

	Application.SetProject(A);
	if (Gui && (lcGetActiveProject()->GetActiveModel() != lcGetActiveProject()->GetModels()[1].get() ||
	            gMainWindow->GetCurrentTabModel() != lcGetActiveProject()->GetActiveModel() ||
	            !lcGetActiveProject()->GetActiveModel()->GetPieces().front()->IsSelected()))
		return false;

	Application.SetProject(B);
	if (Gui && lcGetActiveProject()->GetActiveModel() != lcGetActiveProject()->GetModels()[2].get())
		return false;

	if (Gui)
	{
		B->SetActiveModel(0, true);

		if (!lcPythonTestBatchRename(*B))
			return false;
	}

	std::shared_ptr<Project> UntitledA = Application.CreateProject();
	std::shared_ptr<Project> UntitledB = Application.CreateProject();
	Application.SetProject(UntitledA);
	if (Gui)
	{
		lcPythonCurrentTab()->GetAnyViewWidget()->setFocus();
		gMainWindow->SplitVertical();
		if (!lcPythonCheckSplit(Qt::Horizontal))
			return false;
	}

	Application.SetProject(UntitledB);
	if (Gui)
	{
		if (lcPythonCurrentTab()->findChild<QSplitter*>())
			return false;

		lcPythonCurrentTab()->GetAnyViewWidget()->setFocus();
		gMainWindow->SplitHorizontal();
	}

	Application.SetProject(UntitledA);
	if (Gui && !lcPythonCheckSplit(Qt::Horizontal))
		return false;

	Application.SetProject(UntitledB);
	if (Gui && !lcPythonCheckSplit(Qt::Vertical))
		return false;

	Application.SetProject(Application.CreateProject());
	if (!Run(QStringLiteral("check_replacement()")) || !Loaded.value()->Close() ||
	    !Run(QStringLiteral("check_closed()")) || !Run(QStringLiteral("capture_orphan()")))
		return false;

	Application.SetProject(Application.CreateProject());
	if (!Run(QStringLiteral("check_orphan()")) || !Replace(Mpd) ||
	    !Run(QStringLiteral("capture_worker_file()")))
		return false;

	DeferredModel = lcGetActiveProject()->GetMainModel()->GetHandleLifetime();
	Application.SetProject(Application.CreateProject());

	// Check immediately after join, without processing the queued native deletion.
	return Run(QStringLiteral("release_on_worker()")) && !DeferredModel.expired() && Runtime.DestroyNamespace(Namespace);
}

static bool lcPythonExportApi(lcPythonRuntime& Runtime)
{
	QFile Script(QStringLiteral(":/export_api.py"));

	if (!Script.open(QIODevice::ReadOnly))
		return false;

	QString Output;
	const lcPythonRuntime::ExecutionResult Result = Runtime.Execute(QString::fromUtf8(Script.readAll()),
		QStringLiteral("export_api.py"), QStringLiteral("__main__"), [&Output](const QString& Text) { Output += Text; }, {});

	if (!Result.Succeeded)
	{
		qCritical().noquote() << Result.Error;
		return false;
	}

	const QByteArray Data = Output.toUtf8();
	return fwrite(Data.constData(), 1, Data.size(), stdout) == size_t(Data.size());
}

int main(int argc, char** argv)
{
	if (argc != 2 && (argc != 3 || QByteArray(argv[2]) != "--gui"))
	{
		qCritical() << "Usage: leocad_python_bindings_test <library.bin> [--gui] | --export-api";
		return 2;
	}

	const QString LibraryPath = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
	const bool Gui = argc == 3;
	const bool ExportApi = !Gui && QByteArray(argv[1]) == "--export-api";
	argc = 1;
	QTemporaryDir Settings;
	if (!Settings.isValid())
		return 1;

	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, Settings.path());
	QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, Settings.path());
	QCoreApplication::setOrganizationName(QStringLiteral("LeoCAD Python Test"));
	QCoreApplication::setApplicationName(QStringLiteral("LeoCAD File and Model Test"));
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	lcApplication Application(argc, argv);
	Application.setQuitOnLastWindowClosed(false);
	std::weak_ptr<lcHandleTarget::Lifetime> DeferredModel;
	bool Passed = ExportApi ? lcPythonExportApi(*Application.GetPythonRuntime()) : lcPythonTestBindings(Application, LibraryPath, Gui, DeferredModel);
	std::weak_ptr<Project> Active = Application.GetProject();

	Application.Shutdown();
	Passed &= Active.expired() && DeferredModel.expired();
	return Passed ? 0 : 1;
}
