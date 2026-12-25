#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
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

static float lcPythonCameraGetFovDegrees(const lcPythonCamera& Self)
{
	return Self.Get().m_fovy;
}

static bool lcPythonCameraGetOrthographic(const lcPythonCamera& Self)
{
	return Self.Get().GetProjection() == lcCameraProjection::Orthographic;
}

void lcPythonRegisterCamera(pybind11::module_& Module)
{
	pybind11::class_<lcPythonCamera>(Module, "Camera", pybind11::is_final(),
		"A non-owning model camera. Values follow the owning model's current step. Keep the file alive.")
		.def("__eq__", &lcPythonCamera::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property("selected", &lcPythonCamera::IsSelected, &lcPythonCamera::SetSelected,
			"Whether this camera is selected in its owning model.")
		.def_property("focused", &lcPythonCamera::IsFocused, &lcPythonCamera::SetFocused,
			"Whether this camera has focus. New focus selects its position. Existing focus keeps its section.")
		.def_property("name", lcPythonCameraGetName, lcPythonCameraSetName,
			"Name unique among cameras in this model. Assign a nonempty single line without surrounding whitespace or NUL.")
		.def_property_readonly("position", lcPythonCameraGetPosition,
			"Model-local camera position (x, y, z) in LDraw units, with positive Z up.")
		.def_property_readonly("target", lcPythonCameraGetTarget,
			"Model-local point the camera looks at, in LDraw units.")
		.def_property_readonly("up", lcPythonCameraGetUp,
			"Camera up direction as a model-local (x, y, z) vector.")
		.def_property_readonly("fov_degrees", lcPythonCameraGetFovDegrees,
			"Vertical field of view in degrees.")
		.def_property_readonly("orthographic", lcPythonCameraGetOrthographic,
			"True for orthographic projection and False for perspective.");
}
