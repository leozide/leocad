#pragma once

#include "lc_pythonobjecthandle.h"

template<typename T>
static lcPythonVector3 lcPythonGetPosition(const T& Self)
{
	return lcPythonVector(Self.Get().GetWorldMatrixAtStep(Self.GetStep()).GetTranslation());
}

using lcPythonVector4 = pybind11::typing::Tuple<float, float, float, float>;
using lcPythonMatrix3 = pybind11::typing::Tuple<lcPythonVector3, lcPythonVector3, lcPythonVector3>;
using lcPythonMatrix4 = pybind11::typing::Tuple<lcPythonVector4, lcPythonVector4, lcPythonVector4, lcPythonVector4>;

inline void lcPythonCheckRotation(const lcMatrix33& Rotation)
{
	// Allow rounding in LDraw files and mirrored placements, but reject scale and shear.
	for (int Row = 0; Row < 3; Row++)
		for (int Other = 0; Other <= Row; Other++)
		{
			const float Expected = Row == Other ? 1.0f : 0.0f;

			if (std::abs(lcDot(Rotation[Row], Rotation[Other]) - Expected) > 0.001f)
				throw pybind11::value_error("Expected orthonormal axes.");
		}
}

template<typename T>
static void lcPythonSetPosition(const T& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const lcVector3 Position = lcPythonReadVector<lcVector3>(Value, 3);
	auto [Model, Object] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetObjectTransform(Object, &Position, nullptr));
}

inline lcVector3 lcPythonAngles(lcMatrix44 Matrix)
{
	// A rounded axis can otherwise put the pitch sine just outside its domain.
	Matrix[0][2] = lcClamp(Matrix[0][2], -1.0f, 1.0f);
	return lcMatrix44ToEulerAngles(Matrix) * LC_RTOD;
}

template<typename T>
static lcPythonVector3 lcPythonGetRotation(const T& Self)
{
	return lcPythonVector(lcPythonAngles(Self.Get().GetWorldMatrixAtStep(Self.GetStep())));
}

inline lcMatrix33 lcPythonRotation(lcVector3 Degrees, const lcMatrix44& Current)
{
	lcMatrix33 Rotation(Current);

	// Reading and writing the displayed angles must preserve the exact basis when inserting a key.
	const lcVector3 Angles = lcPythonAngles(Current);
	bool Changed = false;

	for (int Axis = 0; Axis < 3; Axis++)
	{
		if (fmodf(Degrees[Axis] - Angles[Axis], 360.0f) != 0.0f)
			Changed = true;

		Degrees[Axis] = remainderf(Degrees[Axis], 360.0f);
	}

	if (Changed)
	{
		Rotation = lcMatrix33(lcMatrix44FromEulerAngles(Degrees * LC_DTOR));
		Rotation.SnapToAxisAligned();
	}

	return Rotation;
}

template<typename T>
static void lcPythonSetRotation(const T& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	lcVector3 Degrees = lcPythonReadVector<lcVector3>(Value, 3);
	auto [Model, Object] = Self.GetWithModel();
	const lcMatrix44 Current = Object.GetWorldMatrixAtStep(Model.GetCurrentStep());
	const lcMatrix33 Rotation = lcPythonRotation(Degrees, Current);

	lcPythonDocumentResult(Model.SetObjectTransform(Object, nullptr, &Rotation));
}

template<typename T>
static lcPythonMatrix3 lcPythonGetRotationMatrix(const T& Self)
{
	const lcMatrix33 Rotation(Self.Get().GetWorldMatrixAtStep(Self.GetStep()));
	return pybind11::make_tuple(lcPythonVector(Rotation[0]), lcPythonVector(Rotation[1]), lcPythonVector(Rotation[2]));
}

template<typename T>
static void lcPythonSetRotationMatrix(const T& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const pybind11::tuple Rows = lcPythonComponents(Value, 3);
	lcMatrix33 Rotation;

	for (int Row = 0; Row < 3; Row++)
		Rotation[Row] = lcPythonReadVector<lcVector3>(Rows[Row], 3);

	lcPythonCheckRotation(Rotation);
	auto [Model, Object] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetObjectTransform(Object, nullptr, &Rotation));
}

inline lcPythonMatrix4 lcPythonMatrix(const lcMatrix44& Matrix)
{
	lcPythonMatrix4 Rows(4);

	for (int Row = 0; Row < 4; Row++)
		Rows[Row] = pybind11::make_tuple(Matrix[Row][0], Matrix[Row][1], Matrix[Row][2], Matrix[Row][3]);

	return Rows;
}

template<typename T>
static lcPythonMatrix4 lcPythonGetTransform(const T& Self)
{
	return lcPythonMatrix(Self.Get().GetWorldMatrixAtStep(Self.GetStep()));
}

template<typename T>
static void lcPythonSetTransform(const T& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const pybind11::tuple Rows = lcPythonComponents(Value, 4);
	lcMatrix44 Matrix;

	for (int Row = 0; Row < 4; Row++)
	{
		Matrix[Row] = lcPythonReadVector<lcVector4>(Rows[Row], 4);

		if (Matrix[Row][3] != (Row == 3 ? 1.0f : 0.0f))
			throw pybind11::value_error("Expected an affine matrix with last column (0, 0, 0, 1).");
	}

	const lcMatrix33 Rotation(Matrix);
	const lcVector3 Position = Matrix.GetTranslation();
	lcPythonCheckRotation(Rotation);
	auto [Model, Object] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetObjectTransform(Object, &Position, &Rotation));
}

template<typename T>
void lcPythonRegisterTransform(pybind11::class_<T>& Class)
{
	const char* PositionDoc = "Model-local (x, y, z) in LDraw units at the current step, with positive Z up.";

	if constexpr (std::is_same_v<T, lcPythonPiece>)
		PositionDoc = "Model-local (x, y, z) in LDraw units at the current step, Z up. For upright standard bricks and plates, "
			"place the top-center origin at support Z + 24 for a brick or support Z + 8 for a plate. Studs fit inside the next piece.";

	Class.def_property("position", lcPythonGetPosition<T>, lcPythonSetPosition<T>, PositionDoc)
		.def_property("rotation", lcPythonGetRotation<T>, lcPythonSetRotation<T>,
			"Absolute X, Y and Z Euler angles in degrees, as displayed in the Properties panel.")
		.def_property("rotation_matrix", lcPythonGetRotationMatrix<T>, lcPythonSetRotationMatrix<T>,
			"Three orthonormal rows of the upper-left 3 by 3 block of transform. Mirrored placements are supported.")
		.def_property("transform", lcPythonGetTransform<T>, lcPythonSetTransform<T>,
			"Four rows of the object-local to model-local matrix at the current step. Multiply (x, y, z, 1) on the left. The last row holds translation in LDraw units. "
			"Assign an orthonormal basis and last column (0, 0, 0, 1) to update position and rotation together.");
}
