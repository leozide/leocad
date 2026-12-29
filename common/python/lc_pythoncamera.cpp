#include "lc_global.h"
#include "lc_pythoncollection.h"
#include "lc_modelhistory.h"
#include "camera.h"

static std::string lcPythonCameraGetName(const lcPythonCamera& Self)
{
	return Self.Get().GetName().toStdString();
}

static void lcPythonCameraSetName(const lcPythonCamera& Self, pybind11::handle Value)
{
	const QString Name = lcPythonEditText(Value);
	auto [Model, Camera] = Self.GetWithModel();

	lcPythonCheckUniqueName(Model.GetCameras(), Camera, Name);
	lcPythonDocumentResult(Model.SetObjectsProperty({ &Camera }, lcObjectPropertyId::CameraName, Name, lcModelHistoryEditMerge::None));
}

static lcPythonVector3 lcPythonCameraGetPosition(const lcPythonCamera& Self)
{
	return lcPythonVector(Self.Get().GetPositionAtStep(Self.GetStep()));
}

static lcPythonVector3 lcPythonCameraGetTarget(const lcPythonCamera& Self)
{
	return lcPythonVector(Self.Get().GetTargetPositionAtStep(Self.GetStep()));
}

static lcPythonVector3 lcPythonCameraGetUp(const lcPythonCamera& Self)
{
	return lcPythonVector(Self.Get().GetUpVectorAtStep(Self.GetStep()));
}

template<lcCameraSection Section>
static void lcPythonCameraSetVector(const lcPythonCamera& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	lcVector3 Vector = lcPythonReadVector<lcVector3>(Value, 3);
	auto [Model, Camera] = Self.GetWithModel();

	if (Section == LC_CAMERA_SECTION_UPVECTOR && Vector != Camera.GetUpVectorAtStep(Model.GetCurrentStep()) &&
	    Vector.LengthSquared() > 0.0f && std::isfinite(Vector.LengthSquared()))
		Vector.Normalize();

	lcPythonDocumentResult(Model.SetObjectTransform(Camera, Section == LC_CAMERA_SECTION_POSITION ? &Vector : nullptr,
	                                               Section == LC_CAMERA_SECTION_TARGET ? &Vector : nullptr,
	                                               Section == LC_CAMERA_SECTION_UPVECTOR ? &Vector : nullptr));
}

static float lcPythonCameraGetFovDegrees(const lcPythonCamera& Self)
{
	return Self.Get().m_fovy;
}

template<lcObjectPropertyId Property>
static float lcPythonCameraReadFloat(pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const float Number = lcPythonReadFloat(Value);

	if (Property == lcObjectPropertyId::CameraFOV && (Number < lcCamera::MinFOV || Number > lcCamera::MaxFOV))
		throw pybind11::value_error("Field of view must be between 0.1 and 179.9 degrees.");

	if (Property != lcObjectPropertyId::CameraFOV && Number < lcCamera::MinClipDistance)
		throw pybind11::value_error("Clipping distances must be at least 0.1.");

	return Number;
}

template<lcObjectPropertyId Property>
static void lcPythonCameraSetFloat(const lcPythonCamera& Self, pybind11::handle Value)
{
	const float Number = lcPythonCameraReadFloat<Property>(Value);
	auto [Model, Camera] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetObjectsProperty({ &Camera }, Property, Number, lcModelHistoryEditMerge::None));
}

static lcCameraProjection lcPythonCameraReadProjection(const pybind11::object& Projection, pybind11::handle Value)
{
	if (!pybind11::type::of(Value).is(Projection))
		throw pybind11::type_error("Expected a Camera.Projection member.");

	return Value.is(Projection.attr("ORTHOGRAPHIC")) ? lcCameraProjection::Orthographic : lcCameraProjection::Perspective;
}

static void lcPythonCameraApplyViewpoint(const lcPythonCamera& Self, const lcCamera& Pose)
{
	auto [Model, Camera] = Self.GetWithModel();
	const lcVector3 Position = Pose.GetPositionAtStep(1);
	const lcVector3 Target = Pose.GetTargetPositionAtStep(1);
	const lcVector3 Up = Pose.GetUpVectorAtStep(1);

	if (!Up.IsFinite() || Up.LengthSquared() == 0.0f)
		throw pybind11::value_error("Expected a nonzero viewing direction and a nonparallel up vector.");

	lcPythonDocumentResult(Model.SetObjectTransform(Camera, &Position, &Target, &Up));
}

static void lcPythonCameraFrame(const lcPythonCamera& Self, pybind11::handle Width, pybind11::handle Height)
{
	auto [Model, Camera] = Self.GetWithModel();
	const QSize Size = lcPythonImageSize(Width, Height);
	const std::vector<lcVector3> Points = lcPythonVisiblePoints(Model);

	if (Points.empty())
		return;

	const lcStep Step = Model.GetCurrentStep();

	// Evaluate the camera keys on a copy so the model records a single transform edit.
	lcCamera Fitted(false);
	Fitted.CopyPosition(&Camera);
	Fitted.UpdatePosition(Step);
	Fitted.ZoomExtents(static_cast<float>(Size.width()) / Size.height(), Points, Step, true, false);

	const lcVector3 Position = Fitted.GetPositionAtStep(Step);
	const lcVector3 Target = Fitted.GetTargetPositionAtStep(Step);
	lcPythonDocumentResult(Model.SetObjectTransform(Camera, &Position, &Target, nullptr));
}

void lcPythonRegisterCamera(pybind11::module_& Module)
{
	pybind11::class_<lcPythonCamera> CameraClass(Module, "Camera", pybind11::is_final(),
		"A non-owning model camera. Values follow the owning model's current step. Keep the file alive.");
	const pybind11::object Projection = lcPythonRegisterEnum(CameraClass, "Projection", "PERSPECTIVE ORTHOGRAPHIC", "Camera projection mode.");

	// Keep the members in lcViewpoint order.
	const pybind11::object Viewpoint = lcPythonRegisterEnum(CameraClass, "Viewpoint", "FRONT BACK TOP BOTTOM LEFT RIGHT HOME", "Standard camera viewpoints.");

	lcPythonCamera::RegisterHandle(CameraClass);
	CameraClass.def("__eq__", &lcPythonCamera::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def("set_viewpoint", [Viewpoint, Members = pybind11::tuple(Viewpoint)](const lcPythonCamera& Self, const pybind11::str& Value)
		{
			lcPythonRuntime::CheckApi();

			if (!pybind11::type::of(Value).is(Viewpoint))
				throw pybind11::type_error("Expected a Camera.Viewpoint member.");

			lcCamera Pose(true);
			Pose.SetViewpoint(static_cast<lcViewpoint>(Members.attr("index")(Value).cast<int>()));
			lcPythonCameraApplyViewpoint(Self, Pose);
		}, pybind11::arg("viewpoint").noconvert(), "Look at the origin from a standard Camera.Viewpoint. Call frame() to fit the visible geometry.")
		.def("set_viewpoint", [](const lcPythonCamera& Self, pybind11::handle Position)
		{
			lcPythonRuntime::CheckApi();
			lcCamera Pose(true);
			Pose.SetViewpoint(lcPythonReadVector<lcVector3>(Position, 3));
			lcPythonCameraApplyViewpoint(Self, Pose);
		}, pybind11::arg("position"), "Look at the origin from a nonzero model-local position with an automatically chosen up direction.")
		.def("set_viewpoint", [](const lcPythonCamera& Self, pybind11::handle Position, pybind11::handle Target, pybind11::handle Up)
		{
			lcPythonRuntime::CheckApi();
			lcCamera Pose(true);
			Pose.SetViewpoint(lcPythonReadVector<lcVector3>(Position, 3), lcPythonReadVector<lcVector3>(Target, 3), lcPythonReadVector<lcVector3>(Up, 3));
			lcPythonCameraApplyViewpoint(Self, Pose);
		}, pybind11::arg("position"), pybind11::arg("target"), pybind11::arg("up"),
			"Look from position toward target in model coordinates. The up vector is made perpendicular to the viewing direction.")
		.def("frame", lcPythonCameraFrame, pybind11::kw_only(), pybind11::arg("width") = pybind11::none(), pybind11::arg("height") = pybind11::none(),
			"Fit visible geometry at the current step without changing the viewing direction. Width and height use the same defaults as Model.save_image(). Does nothing for an empty model.")
		.def_property("selected", &lcPythonCamera::IsSelected, &lcPythonCamera::SetSelected,
			"Whether this camera is selected in its owning model.")
		.def_property("focused", &lcPythonCamera::IsFocused, &lcPythonCamera::SetFocused,
			"Whether this camera has focus. New focus selects its position. Existing focus keeps its section.")
		.def_property("name", lcPythonCameraGetName, lcPythonCameraSetName,
			"Name unique among cameras in this model. Assign a nonempty single line without surrounding whitespace or NUL.")
		.def_property("position", lcPythonCameraGetPosition, lcPythonCameraSetVector<LC_CAMERA_SECTION_POSITION>,
			"Model-local camera position (x, y, z) in LDraw units, with positive Z up.")
		.def_property("target", lcPythonCameraGetTarget, lcPythonCameraSetVector<LC_CAMERA_SECTION_TARGET>,
			"Model-local point the camera looks at, in LDraw units.")
		.def_property("up", lcPythonCameraGetUp, lcPythonCameraSetVector<LC_CAMERA_SECTION_UPVECTOR>,
			"Model-local up direction. The view uses a fallback axis for a zero or parallel up direction.")
		.def_property("fov_degrees", lcPythonCameraGetFovDegrees, lcPythonCameraSetFloat<lcObjectPropertyId::CameraFOV>,
			"Vertical field of view in degrees, from 0.1 to 179.9.")
		.def_property("near_plane", [](const lcPythonCamera& Self) { return Self.Get().m_zNear; }, lcPythonCameraSetFloat<lcObjectPropertyId::CameraNear>,
			"Near clipping distance in LDraw units, at least 0.1.")
		.def_property("far_plane", [](const lcPythonCamera& Self) { return Self.Get().m_zFar; }, lcPythonCameraSetFloat<lcObjectPropertyId::CameraFar>,
			"Far clipping distance in LDraw units, at least 0.1.")
		.def_property("projection", [Projection](const lcPythonCamera& Self) -> pybind11::object
		{
			return Projection.attr(Self.Get().GetProjection() == lcCameraProjection::Orthographic ? "ORTHOGRAPHIC" : "PERSPECTIVE");
		}, [Projection](const lcPythonCamera& Self, pybind11::handle Value)
		{
			auto [Model, Camera] = Self.GetWithModel();

			const lcCameraProjection Mode = lcPythonCameraReadProjection(Projection, Value);
			lcPythonDocumentResult(Model.SetObjectsProperty({ &Camera }, lcObjectPropertyId::CameraProjection, static_cast<int>(Mode), lcModelHistoryEditMerge::None));
		}, "Assign Camera.Projection.PERSPECTIVE or Camera.Projection.ORTHOGRAPHIC.");

	lcPythonCameraCollection::Register(Module, "CameraCollection", "Live model cameras in insertion order.", "camera")
		.def("add", [Projection](const lcPythonCameraCollection& Self, pybind11::handle Position, pybind11::handle Target,
		                         pybind11::handle Up, pybind11::handle Name, pybind11::handle Mode, pybind11::handle Fov)
		{
			lcPythonRuntime::CheckApi();
			const lcVector3 Eye = lcPythonReadVector<lcVector3>(Position, 3);
			const lcVector3 Aim = lcPythonReadVector<lcVector3>(Target, 3);
			lcVector3 UpVector = lcPythonReadVector<lcVector3>(Up, 3);
			const lcCameraProjection CameraMode = lcPythonCameraReadProjection(Projection, Mode);
			const float Degrees = lcPythonCameraReadFloat<lcObjectPropertyId::CameraFOV>(Fov);
			lcModel& Model = Self.Model.Get();
			std::unique_ptr<lcCamera> Camera = std::make_unique<lcCamera>(false);

			if (!Name.is_none())
			{
				const QString Text = lcPythonEditText(Name);
				lcPythonCheckUniqueName(Model.GetCameras(), *Camera, Text);
				Camera->SetName(Text);
			}

			if (UpVector.LengthSquared() > 0.0f && std::isfinite(UpVector.LengthSquared()))
				UpVector.Normalize();

			const lcStep Step = Model.GetCurrentStep();
			Camera->SetPosition(Eye, Step, false);
			Camera->SetTargetPosition(Aim, Step, false);
			Camera->SetUpVector(UpVector, Step, false);
			Camera->SetProjection(CameraMode);
			Camera->SetFOV(Degrees);
			Camera->UpdatePosition(Step);
			return Self.Insert(std::move(Camera), &lcModel::AddCamera, lcModel::tr("Add Camera"));
		}, pybind11::kw_only(), pybind11::arg("position"), pybind11::arg("target"), pybind11::arg("up") = pybind11::make_tuple(0, 0, 1),
		   pybind11::arg("name") = pybind11::none(), pybind11::arg_v("projection", Projection.attr("PERSPECTIVE"), "Camera.Projection.PERSPECTIVE"),
		   pybind11::arg("fov_degrees") = lcCamera::DefaultFOV,
		   "Create a model camera with model-local position and target. Omitting the name generates a unique camera name.");
}
