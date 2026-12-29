#include "lc_global.h"
#include "lc_pythoncollection.h"
#include "lc_pythontransform.h"
#include "lc_qutils.h"
#include "lc_modelhistory.h"
#include "light.h"

static std::string lcPythonLightGetName(const lcPythonLight& Self)
{
	return Self.Get().GetName().toStdString();
}

static QString lcPythonLightReadName(pybind11::handle Value)
{
	const QString Name = lcPythonEditText(Value);

	if (Name.contains('"'))
		throw pybind11::value_error("A light name cannot contain double quotes.");

	return Name;
}

static void lcPythonLightSetName(const lcPythonLight& Self, pybind11::handle Value)
{
	const QString Name = lcPythonLightReadName(Value);
	auto [Model, Light] = Self.GetWithModel();

	lcPythonCheckUniqueName(Model.GetLights(), Light, Name);
	lcPythonDocumentResult(Model.SetObjectsProperty({ &Light }, lcObjectPropertyId::LightName, Name, lcModelHistoryEditMerge::None));
}

static void lcPythonLightSetProperty(const lcPythonLight& Self, lcObjectPropertyId Property, const QVariant& Value)
{
	auto [Model, Light] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetObjectsProperty({ &Light }, Property, Value, lcModelHistoryEditMerge::None));
}

static lcVector3 lcPythonLightReadColor(pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const lcVector3 Color = lcPythonReadVector<lcVector3>(Value, 3);

	for (int Axis = 0; Axis < 3; Axis++)
		if (Color[Axis] < 0.0f || Color[Axis] > 1.0f)
			throw pybind11::value_error("Light color components must be between 0 and 1.");

	return Color;
}

static void lcPythonLightSetColor(const lcPythonLight& Self, pybind11::handle Value)
{
	lcPythonLightSetProperty(Self, lcObjectPropertyId::LightColor, QVariant::fromValue(lcPythonLightReadColor(Value)));
}

static int lcPythonLightEnumIndex(const pybind11::object& Enum, const pybind11::tuple& Members, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();

	if (!pybind11::type::of(Value).is(Enum))
		throw pybind11::type_error("Expected a " + Enum.attr("__qualname__").cast<std::string>() + " member.");

	return Members.attr("index")(Value).cast<int>();
}

void lcPythonRegisterLight(pybind11::module_& Module)
{
	using Id = lcObjectPropertyId;
	pybind11::class_<lcPythonLight> LightClass(Module, "Light", pybind11::is_final(),
		"A non-owning model light. Values follow the owning model's current step. Keep the file alive.");

	// Members are in the same order as the native enums used by the Properties panel.
	const auto AddEnum = [&LightClass](const char* Name, Id Property, const pybind11::object& Enum, const char* Doc)
	{
		const pybind11::tuple Members(Enum);

		LightClass.def_property(Name, [Members, Property](const lcPythonLight& Self) -> pybind11::object
		{
			return Members[Self.Get().GetPropertyValue(Property, Self.GetStep()).toInt()];
		}, [Enum, Members, Property](const lcPythonLight& Self, pybind11::handle Value)
		{
			lcPythonLightSetProperty(Self, Property, lcPythonLightEnumIndex(Enum, Members, Value));
		}, Doc);
	};

	const auto AddFloat = [&LightClass](const char* Name, Id Property, const char* Doc, float Maximum = FLT_MAX)
	{
		LightClass.def_property(Name, [Property](const lcPythonLight& Self)
		{
			return Self.Get().GetPropertyValue(Property, Self.GetStep()).toFloat();
		}, [Property, Maximum](const lcPythonLight& Self, pybind11::handle Value)
		{
			lcPythonRuntime::CheckApi();
			const float Number = lcPythonReadFloat(Value);

			if (Number < 0.0f || Number > Maximum)
				throw pybind11::value_error("Light value outside the allowed range.");

			lcPythonLightSetProperty(Self, Property, Number);
		}, Doc);
	};

	const auto AddGrid = [&LightClass](const char* Name, Id Property, const char* Doc)
	{
		LightClass.def_property(Name, [Property](const lcPythonLight& Self)
		{
			return Self.Get().GetPropertyValue(Property, Self.GetStep()).toInt();
		}, [Property](const lcPythonLight& Self, pybind11::handle Value)
		{
			lcPythonRuntime::CheckApi();

			if (!PyLong_Check(Value.ptr()) || PyBool_Check(Value.ptr()))
				throw pybind11::type_error("Expected an integer grid size.");

			int Overflow;
			const long Size = PyLong_AsLongAndOverflow(Value.ptr(), &Overflow);

			if (Overflow || Size < 1 || Size > LC_MAX_AREA_LIGHT_GRID)
				throw pybind11::value_error("Grid size must be between 1 and 64.");

			lcPythonLightSetProperty(Self, Property, static_cast<int>(Size));
		}, Doc);
	};

	lcPythonLight::RegisterHandle(LightClass);
	LightClass.def("__eq__", &lcPythonLight::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property("selected", &lcPythonLight::IsSelected, &lcPythonLight::SetSelected,
			"Whether this light is selected in its owning model.")
		.def_property("focused", &lcPythonLight::IsFocused, &lcPythonLight::SetFocused,
			"Whether this light has focus. New focus selects its position. Existing focus keeps its section.")
		.def_property("name", lcPythonLightGetName, lcPythonLightSetName,
			"Name unique among lights in this model. Assign a nonempty single line without surrounding whitespace or NUL. Double quotes are invalid.")
		.def_property("color", [](const lcPythonLight& Self)
		{
			return lcPythonVector(Self.Get().GetColorAtStep(Self.GetStep()));
		}, lcPythonLightSetColor, "Red, green and blue components, each from 0 to 1.")
		.def_property("cast_shadow", [](const lcPythonLight& Self) { return Self.Get().GetCastShadow(); },
			[](const lcPythonLight& Self, pybind11::handle Value)
		{
			lcPythonRuntime::CheckApi();

			if (!PyBool_Check(Value.ptr()))
				throw pybind11::type_error("cast_shadow must be a bool.");

			lcPythonLightSetProperty(Self, Id::LightCastShadow, Value.ptr() == Py_True);
		}, "Whether this light casts shadows.");

	lcPythonRegisterTransform(LightClass);
	const pybind11::object Type = lcPythonRegisterEnum(LightClass, "Type", "POINT SPOT DIRECTIONAL AREA", "Light kind.");
	AddEnum("type", Id::LightType, Type,
		"Light kind as a Light.Type member. Changing it preserves the light and its stored settings.");
	AddEnum("area_shape", Id::LightAreaShape, lcPythonRegisterEnum(LightClass, "AreaShape", "RECTANGLE SQUARE DISK ELLIPSE", "Shape of an area light."),
		"Area light shape as a Light.AreaShape member.");
	AddFloat("spot_cone_angle", Id::LightSpotConeAngle, "Spot beam angle in degrees, from 0 to 179.9.", lcLight::MaxSpotAngle);
	AddFloat("spot_penumbra_angle", Id::LightSpotPenumbraAngle, "Spot falloff angle in degrees, from 0 to 179.9.", lcLight::MaxSpotAngle);
	AddFloat("area_size_x", Id::LightAreaSizeX, "Nonnegative area width in LDraw units.");
	AddFloat("area_size_y", Id::LightAreaSizeY, "Nonnegative area height in LDraw units. Ignored for squares and disks.");
	AddFloat("blender_power", Id::LightBlenderPower, "Nonnegative Blender power in watts.");
	AddFloat("blender_radius", Id::LightBlenderRadius, "Nonnegative Blender shadow radius.");
	AddFloat("blender_angle", Id::LightBlenderAngle, "Blender angular diameter in degrees, from 0 to 180.", lcLight::MaxBlenderAngle);
	AddFloat("povray_power", Id::LightPOVRayPower, "Nonnegative POV-Ray intensity multiplier.");
	AddFloat("povray_fade_distance", Id::LightPOVRayFadeDistance, "Nonnegative POV-Ray fade distance.");
	AddFloat("povray_fade_power", Id::LightPOVRayFadePower, "Nonnegative POV-Ray falloff exponent.");
	AddFloat("povray_spot_tightness", Id::LightPOVRaySpotTightness, "Nonnegative POV-Ray spotlight tightness.");
	AddGrid("povray_area_grid_x", Id::LightPOVRayAreaGridX, "POV-Ray area light samples along X, from 1 to 64.");
	AddGrid("povray_area_grid_y", Id::LightPOVRayAreaGridY, "POV-Ray area light samples along Y, from 1 to 64.");

	lcPythonLightCollection::Register(Module, "LightCollection", "Live model lights in insertion order.", "light")
		.def("add", [Type, Members = pybind11::tuple(Type)](const lcPythonLightCollection& Self, pybind11::handle Kind,
		              pybind11::handle Position, pybind11::handle Name, pybind11::handle Color, pybind11::handle Rotation)
		{
			const lcLightType LightType = static_cast<lcLightType>(lcPythonLightEnumIndex(Type, Members, Kind));
			const lcVector3 Location = lcPythonReadVector<lcVector3>(Position, 3);
			const lcVector3 RGB = lcPythonLightReadColor(Color);
			const lcMatrix33 Basis = lcPythonRotation(lcPythonReadVector<lcVector3>(Rotation, 3), lcMatrix44Identity());
			lcModel& Model = Self.Model.Get();
			std::unique_ptr<lcLight> Light = std::make_unique<lcLight>(Location, LightType);

			if (!Name.is_none())
			{
				const QString Text = lcPythonLightReadName(Name);
				lcPythonCheckUniqueName(Model.GetLights(), *Light, Text);
				Light->SetName(Text);
			}

			const lcStep Step = Model.GetCurrentStep();
			Light->SetColor(RGB, Step, false);
			Light->SetRotation(Basis, Step, false);
			Light->UpdatePosition(Step);
			return Self.Insert(std::move(Light), &lcModel::AddLight, lcModel::tr("Add Light"));
		}, pybind11::arg("type"), pybind11::kw_only(), pybind11::arg("position"), pybind11::arg("name") = pybind11::none(),
		   pybind11::arg("color") = pybind11::make_tuple(1, 1, 1), pybind11::arg("rotation") = pybind11::make_tuple(0, 0, 0),
		   "Create a light at a model-local position with RGB color and XYZ rotation in degrees. Omitting the name generates a unique light name.");
}
