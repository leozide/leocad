#include "lc_global.h"
#include "lc_pythoncollection.h"
#include "camera.h"
#include "lc_colors.h"
#include "lc_commandline.h"
#include "lc_piecedata.h"
#include "lc_profile.h"
#include "lc_qutils.h"
#include "light.h"
#include "piece.h"
#include "project.h"

lcPythonModel::lcPythonModel(const std::shared_ptr<Project>& Owner, lcModel& Model)
	: mModel(&Model), mProject(Owner), mModelLifetime(Model.GetHandleLifetime())
{
}

std::pair<lcModel&, std::shared_ptr<Project>> lcPythonModel::GetWithOwner() const
{
	lcPythonRuntime::CheckApi();
	std::shared_ptr<Project> Owner = mProject.lock();

	if (!Owner || mModelLifetime.expired() || mModel->GetProject() != Owner.get())
		throw lcPythonInvalidHandle();

	return { *mModel, std::move(Owner) };
}

lcModel& lcPythonModel::Get() const
{
	return GetWithOwner().first;
}

bool lcPythonModel::operator==(const lcPythonModel& Other) const
{
	lcPythonRuntime::CheckApi();
	return !mModelLifetime.owner_before(Other.mModelLifetime) && !Other.mModelLifetime.owner_before(mModelLifetime) &&
	       !mProject.owner_before(Other.mProject) && !Other.mProject.owner_before(mProject);
}

QString lcPythonEditText(pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();

	if (!PyUnicode_Check(Value.ptr()))
		throw pybind11::type_error("Expected a string.");

	const QString Text = QString::fromStdString(Value.cast<std::string>());

	if (Text.isEmpty() || Text.trimmed() != Text || Text.contains(QChar::Null) || Text.contains('\r') || Text.contains('\n'))
		throw pybind11::value_error("Expected nonempty single-line text without surrounding whitespace or NUL.");

	return Text;
}

bool lcPythonEdit::Begin()
{
	auto [Target, ProjectOwner] = Model.GetWithOwner();

	if (!Target.BeginEdit(lcEditMode::Batch, AddKeysOverride))
		return false;

	Owner = std::move(ProjectOwner);
	return true;
}

void lcPythonEdit::Finish(bool Accept)
{
	if (Accept)
		Model.Get().EndEdit(Label);
	else
		Model.Get().CancelEdit();

	Owner.reset();
}

static void lcPythonExitEdit(const std::shared_ptr<lcPythonEdit>& Edit, pybind11::handle Type, pybind11::handle, pybind11::handle)
{
	lcPythonRuntime::ExitEdit(Edit, Type.is_none());
}

static lcPythonEdit lcPythonModelEdit(const lcPythonModel& Self, pybind11::handle Label, pybind11::handle AddKeys)
{
	Self.Get();
	std::optional<bool> AddKeysOverride;

	if (!AddKeys.is_none())
	{
		if (!PyBool_Check(AddKeys.ptr()))
			throw pybind11::type_error("add_keys must be True, False, or None.");

		AddKeysOverride = AddKeys.ptr() == Py_True;
	}

	return lcPythonEdit{ Self, lcPythonEditText(Label), AddKeysOverride, nullptr };
}

static std::string lcPythonModelGetName(const lcPythonModel& Self)
{
	return Self.Get().GetFileName().toStdString();
}

static void lcPythonModelSetName(const lcPythonModel& Self, pybind11::handle Value)
{
	auto [Model, Owner] = Self.GetWithOwner();
	const lcResult<void> Result = Owner->RenameModel(Model, lcPythonEditText(Value));

	if (!Result)
		throw pybind11::value_error(Result.error().toStdString());
}

static lcStep lcPythonModelGetCurrentStep(const lcPythonModel& Self)
{
	return Self.Get().GetCurrentStep();
}

lcStep lcPythonStep(const lcModel& Model, pybind11::handle Value)
{
	if (!PyLong_Check(Value.ptr()) || PyBool_Check(Value.ptr()))
		throw pybind11::type_error("Expected an integer step.");

	lcStep Step;

	try
	{
		Step = Value.cast<lcStep>();
	}
	catch (const pybind11::cast_error&)
	{
		throw pybind11::value_error("Step must fit in an unsigned 32-bit integer.");
	}

	// The timeline allocates a row for every step, including empty steps.
	if (!Step || (Step > 100000 && Step > Model.GetLastStep()))
		throw pybind11::value_error("Expected a positive step up to 100000 or the last model step, whichever is greater.");

	return Step;
}

static int lcPythonImageDimension(pybind11::handle Value, LC_PROFILE_KEY Preference)
{
	if (!Value.is_none() && (!PyLong_Check(Value.ptr()) || PyBool_Check(Value.ptr())))
		throw pybind11::type_error("Image dimensions must be integers or None.");

	int Dimension;

	try
	{
		Dimension = Value.is_none() ? lcGetProfileInt(Preference) : Value.cast<int>();
	}
	catch (const pybind11::cast_error&)
	{
		throw pybind11::value_error("Image dimensions must fit in an integer.");
	}

	if (Dimension < 1 || Dimension > LC_MAX_IMAGE_DIMENSION)
		throw pybind11::value_error("Image dimensions must be between 1 and 32768 pixels.");

	return Dimension;
}

static lcPythonPieceCollection::Snapshot lcPythonModelAddPieces(const lcPythonModel& Self, pybind11::handle Pieces)
{
	lcPythonRuntime::CheckApi();
	const pybind11::object Add = pybind11::cast(lcPythonPieceCollection{ Self }).attr("add");
	const std::shared_ptr<lcPythonEdit> Edit = std::make_shared<lcPythonEdit>(lcPythonEdit{ Self, lcModel::tr("Add Pieces"), std::nullopt, nullptr });
	lcPythonPieceCollection::Snapshot Result;
	pybind11::list Added;
	pybind11::object PartId;

	lcPythonRuntime::EnterEdit(Edit);

	try
	{
		for (pybind11::handle Placement : pybind11::iter(Pieces))
		{
			if (!PyDict_Check(Placement.ptr()))
				throw pybind11::type_error("pieces[" + std::to_string(Added.size()) + "]: Expected a dictionary of PieceCollection.add arguments.");

			const pybind11::dict Arguments = pybind11::reinterpret_borrow<pybind11::dict>(Placement);
			const pybind11::handle Id = PyDict_GetItemString(Placement.ptr(), "part_id");

			if (Id && pybind11::isinstance<lcPythonModel>(Id))
				PartId = Id.attr("name");
			else if (Id && PyUnicode_Check(Id.ptr()))
				PartId = pybind11::reinterpret_borrow<pybind11::object>(Id);

			Added.append(Add(**Arguments));
			PartId = pybind11::object();
		}

		Result = lcPythonPieceCollection::Snapshot(Added);
	}
	catch (const pybind11::error_already_set& Error)
	{
		lcPythonRuntime::ExitEdit(Edit, false);
		pybind11::str Context = pybind11::str("pieces[{}]").format(Added.size());

		if (PartId)
			Context = pybind11::str("{} (part_id={!r})").format(Context, PartId);

		// Retain the exception type and traceback, including exceptions from iterators.
		const pybind11::tuple Args = Error.value().attr("args");

		if (Args.size() == 1 && PyUnicode_Check(Args[0].ptr()))
			Error.value().attr("args") = pybind11::make_tuple(pybind11::str("{}: {}").format(Context, Args[0]));
		else
			Error.value().attr("add_note")(Context);

		throw;
	}
	catch (...)
	{
		lcPythonRuntime::ExitEdit(Edit, false);
		throw;
	}

	lcPythonRuntime::ExitEdit(Edit, true);
	return Result;
}

static std::vector<std::tuple<std::string, quint32, int>> lcPythonModelGetPartsList(const lcPythonModel& Self)
{
	lcPartsList PartsList;
	Self.Get().GetPartsList(gDefaultColor, true, false, PartsList);

	std::vector<std::tuple<std::string, quint32, int>> Counts;

	for (const auto& [Part, Colors] : PartsList)
	{
		const std::string PartId = QString::fromLatin1(Part->mFileName).toStdString();

		for (const auto& [ColorIndex, Quantity] : Colors)
			Counts.emplace_back(PartId, lcGetColorCode(ColorIndex), Quantity);
	}

	std::sort(Counts.begin(), Counts.end());
	return Counts;
}

std::vector<lcVector3> lcPythonVisiblePoints(const lcModel& Model)
{
	lcPythonDocumentResult(Model.EnsureAssetsReady());
	return Model.GetPiecesBoundingBoxPointsAtStep(Model.GetCurrentStep(), lcGeometryBoundsMode::AvailableOnly);
}

static std::optional<lcBoundingBox> lcPythonModelGetBounds(const lcPythonModel& Self)
{
	const std::vector<lcVector3> Points = lcPythonVisiblePoints(Self.Get());

	if (Points.empty())
		return std::nullopt;

	lcBoundingBox Bounds{ Points.front(), Points.front() };

	for (const lcVector3& Point : Points)
	{
		Bounds.Min = lcMin(Bounds.Min, Point);
		Bounds.Max = lcMax(Bounds.Max, Point);
	}

	return Bounds;
}

QSize lcPythonImageSize(pybind11::handle Width, pybind11::handle Height)
{
	return QSize(lcPythonImageDimension(Width, LC_PROFILE_IMAGE_WIDTH), lcPythonImageDimension(Height, LC_PROFILE_IMAGE_HEIGHT));
}

static bool lcPythonModelSaveImage(const lcPythonModel& Self, pybind11::handle Path, pybind11::handle Width, pybind11::handle Height,
                                   pybind11::handle Step, pybind11::handle FirstStep, pybind11::handle LastStep, pybind11::handle Transparent,
                                   const std::optional<lcPythonCamera>& Camera, pybind11::handle Viewpoint,
                                   pybind11::handle Latitude, pybind11::handle Longitude)
{
	const QString FileName = lcPythonFilePath(Path);

	// __fspath__ can reload or close the file, so resolve the model afterwards.
	auto [Model, Owner] = Self.GetWithOwner();
	lcPythonCheckFileEdit(Owner);

	const QSize Size = lcPythonImageSize(Width, Height);

	lcStep Start = Model.GetCurrentStep();
	lcStep End = Start;

	if (!Step.is_none())
	{
		if (!FirstStep.is_none() || !LastStep.is_none())
			throw pybind11::value_error("step cannot be combined with first_step or last_step.");

		FirstStep = Step;
	}

	if (!FirstStep.is_none() || !LastStep.is_none())
	{
		Start = lcPythonStep(Model, FirstStep.is_none() ? LastStep : FirstStep);
		End = FirstStep.is_none() || LastStep.is_none() ? Start : lcPythonStep(Model, LastStep);

		if (End < Start || End > Model.GetLastStep())
			throw pybind11::value_error("Expected an ordered range within the model's steps.");
	}

	if (!PyBool_Check(Transparent.ptr()))
		throw pybind11::type_error("transparent must be a bool.");

	const bool Angles = !Latitude.is_none() || !Longitude.is_none();

	if (Latitude.is_none() != Longitude.is_none())
		throw pybind11::value_error("Supply latitude and longitude together.");

	if ((Camera && (!Viewpoint.is_none() || Angles)) || (Angles && !Viewpoint.is_none()))
		throw pybind11::value_error("Choose a camera, a viewpoint or a pair of angles.");

	const lcCamera* RenderCamera = nullptr;
	std::optional<lcCamera> Fitted;

	if (Camera)
	{
		auto [CameraModel, ModelCamera] = Camera->GetWithModel();

		if (&CameraModel != &Model)
			throw pybind11::value_error("The camera must belong to this model.");

		RenderCamera = &ModelCamera;
	}
	else if (!Viewpoint.is_none() || Angles)
	{
		Fitted.emplace(true);

		if (Angles)
		{
			const float Lat = lcPythonReadFloat(Latitude);
			const float Lon = lcPythonReadFloat(Longitude);

			if (std::abs(Lat) > 360.0f || std::abs(Lon) > 360.0f)
				throw pybind11::value_error("Camera angles must be between -360 and 360 degrees.");

			Fitted->SetAngles(Lat, Lon, 1.0f);
		}
		else
		{
			const pybind11::object Enum = pybind11::type::of<lcPythonCamera>().attr("Viewpoint");

			if (!pybind11::type::of(Viewpoint).is(Enum))
				throw pybind11::type_error("Expected a Camera.Viewpoint member.");

			Fitted->SetViewpoint(static_cast<lcViewpoint>(pybind11::tuple(Enum).attr("index")(Viewpoint).cast<int>()));
		}

		lcPythonDocumentResult(Model.EnsureAssetsReady());
		Fitted->ZoomExtents(static_cast<float>(Size.width()) / Size.height(),
			Model.GetPiecesBoundingBoxPointsAtStep(End, lcGeometryBoundsMode::AvailableOnly), End, false, true);
		RenderCamera = &*Fitted;
	}

	const lcBackgroundOptions Background{ Transparent.ptr() == Py_True ? lcBackgroundMode::Transparent : lcBackgroundMode::Opaque };
	const QString Frame = lcCommandLineOptions::GetImageFrameName(FileName, Start != End);
	lcPythonDocumentResult(Model.SaveStepImages(Frame, Start != End, Size.width(), Size.height(), Start, End, Background, RenderCamera));
	return true;
}

static void lcPythonModelSetCurrentStep(const lcPythonModel& Self, pybind11::handle Value)
{
	lcModel& Model = Self.Get();
	const lcStep Step = lcPythonStep(Model, Value);

	if (Step != Model.GetCurrentStep())
		Model.SetCurrentStep(Step, true);
}

template<typename Collection>
static Collection lcPythonModelCollection(const lcPythonModel& Self)
{
	Self.Get();
	return Collection{ Self };
}

struct lcPythonSelection
{
	lcPythonModel Model;

	std::vector<lcObject*> GetObjects() const
	{
		int Flags;
		std::vector<lcObject*> Objects;
		lcObject* Focus;
		Model.Get().GetSelectionInformation(&Flags, Objects, &Focus);
		return Objects;
	}
};

template<typename Handle>
static lcObject* lcPythonCheckedObject(lcModel& Model, pybind11::handle Value)
{
	auto [Owner, Object] = Value.cast<const Handle&>().GetWithModel();

	if (&Owner != &Model)
		throw pybind11::value_error("The object belongs to a different model.");

	return &Object;
}

static lcObject* lcPythonSelectionGetObject(lcModel& Model, pybind11::handle Value)
{
	if (pybind11::isinstance<lcPythonPiece>(Value))
		return lcPythonCheckedObject<lcPythonPiece>(Model, Value);

	if (pybind11::isinstance<lcPythonCamera>(Value))
		return lcPythonCheckedObject<lcPythonCamera>(Model, Value);

	if (pybind11::isinstance<lcPythonLight>(Value))
		return lcPythonCheckedObject<lcPythonLight>(Model, Value);

	throw pybind11::type_error("Expected a Piece, Camera, or Light handle.");
}

static pybind11::object lcPythonSelectionHandle(const lcPythonModel& Model, lcObject* Object)
{
	if (!Object)
		return pybind11::none();

	switch (Object->GetType())
	{
	case lcObjectType::Piece:
		return pybind11::cast(lcPythonPiece(Model, *static_cast<lcPiece*>(Object)));

	case lcObjectType::Camera:
		return pybind11::cast(lcPythonCamera(Model, *static_cast<lcCamera*>(Object)));

	case lcObjectType::Light:
		return pybind11::cast(lcPythonLight(Model, *static_cast<lcLight*>(Object)));

	default:
		return pybind11::none();
	}
}

static pybind11::object lcPythonSelectionIter(const lcPythonSelection& Self)
{
	const std::vector<lcObject*> Objects = Self.GetObjects();
	pybind11::tuple Snapshot(Objects.size());

	for (size_t Index = 0; Index < Objects.size(); Index++)
		Snapshot[Index] = lcPythonSelectionHandle(Self.Model, Objects[Index]);

	return pybind11::iter(Snapshot);
}

static bool lcPythonSelectionContains(const lcPythonSelection& Self, pybind11::handle Value)
{
	return lcPythonSelectionGetObject(Self.Model.Get(), Value)->IsSelected();
}

static void lcPythonSelectionAdd(const lcPythonSelection& Self, pybind11::handle Value)
{
	lcModel& Model = Self.Model.Get();
	lcPythonCheckSelection(Model.AddToSelectionAction({ lcPythonSelectionGetObject(Model, Value) }));
}

static void lcPythonSelectionDiscard(const lcPythonSelection& Self, pybind11::handle Value)
{
	lcModel& Model = Self.Model.Get();
	lcPythonCheckSelection(Model.RemoveFromSelectionAction({ lcPythonSelectionGetObject(Model, Value) }));
}

static void lcPythonSelectionClear(const lcPythonSelection& Self)
{
	lcPythonCheckSelection(Self.Model.Get().ClearSelectionAction());
}

static void lcPythonModelSetSelection(const lcPythonModel& Self, pybind11::handle Values, pybind11::handle FocusValue)
{
	Self.Get();
	// Iteration can run Python and reload the file. Resolve handles only after it finishes.
	const pybind11::tuple Items(pybind11::reinterpret_borrow<pybind11::object>(Values));
	lcModel& Model = Self.Get();
	std::vector<lcObject*> Objects;
	Objects.reserve(Items.size());

	for (pybind11::handle Value : Items)
		Objects.emplace_back(lcPythonSelectionGetObject(Model, Value));

	// Assignment keeps focus if the object remains selected after group expansion.
	lcObject* Focus = nullptr;
	quint32 Section = 0;

	if (!FocusValue)
	{
		Focus = Model.GetFocusObject();
		Section = LC_OBJECT_SECTION_INVALID;
	}
	else if (!FocusValue.is_none())
	{
		Focus = lcPythonSelectionGetObject(Model, FocusValue);

		if (Focus->IsFocused())
			Section = Focus->GetFocusSection();
	}

	lcPythonCheckSelection(Model.SetSelectionAndFocusAction(Objects, Focus, Section, lcSelectionMode::Single));
}

static void lcPythonModelReplaceSelection(const lcPythonModel& Self, pybind11::handle Values)
{
	lcPythonModelSetSelection(Self, Values, pybind11::handle());
}

static pybind11::object lcPythonModelGetFocus(const lcPythonModel& Self)
{
	return lcPythonSelectionHandle(Self, Self.Get().GetFocusObject());
}

void lcPythonRegisterModel(pybind11::module_& Module)
{
	pybind11::class_<lcPythonSelection>(Module, "Selection", pybind11::is_final(),
		"Mutable set-like view of selected piece, camera and light handles owned by one model.")
		.def("__iter__", lcPythonSelectionIter, "Iterate selected handles in native selection order.")
		.def("__len__", [](const lcPythonSelection& Self) { return Self.GetObjects().size(); }, "Number of selected handles.")
		.def("__contains__", lcPythonSelectionContains, pybind11::arg("object"), "Whether an object is selected.")
		.def("add", lcPythonSelectionAdd, pybind11::arg("object"), "Select an object in this model, including its entire piece group.")
		.def("discard", lcPythonSelectionDiscard, pybind11::arg("object"), "Deselect an object in this model, including its entire piece group.")
		.def("clear", lcPythonSelectionClear, "Clear selection and focus.");

	pybind11::class_<lcPythonEdit, std::shared_ptr<lcPythonEdit>>(Module, "_Edit", pybind11::is_final())
		.def("__enter__", lcPythonRuntime::EnterEdit)
		.def("__exit__", lcPythonExitEdit);

	pybind11::class_<lcPythonModel>(Module, "Model", pybind11::is_final(),
		"A non-owning model handle from a file. Keep its File alive. Reloading or removing the model invalidates the handle.")
		.def("__eq__", &lcPythonModel::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property_readonly("_identity", [](const lcPythonModel& Self) { return Self.Get().GetHandleLifetime().lock()->Id; })
		.def("edit", lcPythonModelEdit,
			pybind11::arg("label"), pybind11::kw_only(), pybind11::arg("add_keys") = pybind11::none(),
			"Group writes to this model into one undo entry. Use with model.edit(label) and a nonempty single-line label. "
			"add_keys accepts only True, False, or None; None or omission inherits the global Add Keys setting "
			"for this group's writes. "
			"An escaping exception rolls back this group. Other models can be edited independently. "
			"Reentering the same model, saving, reloading or closing its file, switching files and leocad.exit() raise DocumentError.")
		.def("add_pieces", lcPythonModelAddPieces, pybind11::arg("pieces"),
			"Append placements in one edit and return the new pieces in input order. Each dictionary supplies PieceCollection.add arguments. "
			"Use LDraw color codes, positions in LDraw units with Z up and XYZ rotations in degrees. "
			"Plan each layer before placing pieces. Upright standard bricks and plates have their origin at the top center below the studs. "
			"Add the height of the NEW piece to the supporting surface Z. From Z=0, a brick, brick, plate and brick stack at Z=24, 48, 56, 80. "
			"A brick spans local Z=[-24, 4]. The studs fit inside the next piece, so spacing bricks by 28 leaves them disconnected. "
			"Stud pitch is 20. Adjacent identical 2x4 bricks running along X have centers 80 apart along X or 40 apart along Y. "
			"Rotating both 90 degrees around Z swaps those distances. Check support under each piece. "
			"A failed batch adds nothing. "
			"Placement errors include the zero-based index and part ID when available.")
		.def("get_parts_list", lcPythonModelGetPartsList,
			"Return a list of (part_id, color, quantity) tuples sorted by part ID and LDraw color code. "
			"Counts cover the completed model regardless of the current step. "
			"Submodel instances contribute their parts with inherited colors resolved. Hidden parts and parts with a hide step are excluded.")
		.def("save_image", lcPythonModelSaveImage, pybind11::arg("path"), pybind11::kw_only(),
			pybind11::arg("width") = pybind11::none(), pybind11::arg("height") = pybind11::none(),
			pybind11::arg("step") = pybind11::none(), pybind11::arg("first_step") = pybind11::none(), pybind11::arg("last_step") = pybind11::none(),
			pybind11::arg("transparent") = true, pybind11::arg("camera") = pybind11::none(),
			pybind11::arg("viewpoint") = pybind11::none(), pybind11::arg("latitude") = pybind11::none(), pybind11::arg("longitude") = pybind11::none(),
			"Save this model at the specified step or the current step by default without changing the active view. "
			"Pass a Camera from this model to evaluate its position, target and up vector at each step. "
			"Use viewpoint or both latitude and longitude (-360 to 360 degrees) instead of camera to fit the last requested step without adding a camera. Otherwise use the active view camera or an automatically framed home view when no view is active. "
			"Dimensions default to the image preferences and must be 1 to 32768 pixels. Set transparent=False for the configured background. "
			"Use step for one image or first_step and last_step for an inclusive range. A single endpoint also selects one step. "
			"Do not combine step with either endpoint. Explicit steps must be between 1 and the last model step. "
			"Multiple images have numbered filenames (build01.png, build02.png). "
			"The extension selects the format, with PNG for no extension. Return True or raise DocumentError on render or write failure.")
		.def_property("name", lcPythonModelGetName, lcPythonModelSetName,
			"Rename the model and its references using the Submodels dialog rules. A missing extension defaults to .ldr. Renames cannot be undone and survive edit group rollback.")
		.def_property("current_step", lcPythonModelGetCurrentStep, lcPythonModelSetCurrentStep,
			"Navigate without undo or modification. Steps start at 1 and extend to 100000 or the last model step, whichever is greater.")
		.def_property_readonly("bounds", lcPythonModelGetBounds,
			"Axis-aligned bounds of visible geometry at the current step in model coordinates, including submodel instances. None if empty.")
		.def_property_readonly("last_step", [](const lcPythonModel& Self) { return Self.Get().GetLastStep(); },
			"Last construction step, including piece, camera and light keyframes. An empty model has one step.")
		.def_property("selection", [](const lcPythonModel& Self) { Self.Get(); return lcPythonSelection{ Self }; }, lcPythonModelReplaceSelection,
			"Mutable set-like view of selected piece, camera and light handles. Iteration follows native selection order. "
			"Assign an iterable to replace selection. Grouped pieces are selected together. Focus stays on its object if it remains selected.")
		.def_property_readonly("focus", lcPythonModelGetFocus,
			"Focused piece, camera or light, or None if nothing has focus.")
		.def("set_selection", lcPythonModelSetSelection, pybind11::arg("objects"), pybind11::kw_only(), pybind11::arg("focus") = pybind11::none(),
			"Replace selection and focus together. Validate all handles before changing anything. The focused object is included in the selection.")
		.def_property_readonly("pieces", lcPythonModelCollection<lcPythonPieceCollection>,
			"Live placements ordered by first visible step, including hidden pieces and submodel instances.")
		.def_property_readonly("cameras", lcPythonModelCollection<lcPythonCameraCollection>,
			"Live cameras in insertion order, excluding temporary view cameras.")
		.def_property_readonly("lights", lcPythonModelCollection<lcPythonLightCollection>,
			"Live lights in insertion order.");
}
