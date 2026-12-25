#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "lc_library.h"
#include "lc_modelhistory.h"
#include "lc_piecedata.h"
#include "piece.h"

static std::string lcPythonPieceGetPartId(const lcPythonPiece& Self)
{
	return Self.Get().GetID().toStdString();
}

static void lcPythonPieceSetPartId(const lcPythonPiece& Self, pybind11::handle Value)
{
	const QString Id = lcPythonEditText(Value);
	auto [Model, Piece] = Self.GetWithModel();

	if (Id == Piece.GetID())
		return;

	const QByteArray Name = Id.toLatin1();

	if (Name.size() >= LC_PIECE_NAME_LEN)
		throw pybind11::value_error("Part identifier is too long.");

	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	const lcPieceDataRef Data = Library->AcquirePieceData(Name.constData(), Model.GetProject(), lcAcquirePieceDataFlags());

	if (!Data || Data->IsProject() || Data->GetAssetState() == lcAssetState::Failed)
		throw pybind11::value_error("Expected a known part or a submodel in this file.");

	if (Data->IsModel())
	{
		const lcModel* Child = Data->GetModel();

		if (Child->GetProject() != Model.GetProject() || Child->GetFileName().compare(Id, Qt::CaseInsensitive) != 0 || Child->IncludesModel(&Model))
			throw pybind11::value_error("Invalid or cyclic submodel reference.");
	}
	else if (!Library->WaitForPieceData(Data))
		throw pybind11::value_error("Cannot load this part.");

	lcPythonDocumentResult(Model.SetObjectsProperty({ &Piece }, lcObjectPropertyId::PieceId, QVariant::fromValue<void*>(Data.Get()), lcModelHistoryEditMerge::None));
}

static lcStep lcPythonPieceGetStepShow(const lcPythonPiece& Self)
{
	return Self.Get().GetStepShow();
}

static void lcPythonPieceSetStepShow(const lcPythonPiece& Self, pybind11::handle Value)
{
	auto [Model, Piece] = Self.GetWithModel();
	const lcStep Step = lcPythonStep(Model, Value);

	if (Step >= Piece.GetStepHide())
		throw pybind11::value_error("step_show must be earlier than step_hide.");

	lcPythonDocumentResult(Model.SetPieceStep(Piece, lcObjectPropertyId::PieceStepShow, Step));
}

static std::optional<lcStep> lcPythonPieceGetStepHide(const lcPythonPiece& Self)
{
	const lcStep Step = Self.Get().GetStepHide();

	if (Step == LC_STEP_MAX)
		return std::nullopt;

	return Step;
}

static void lcPythonPieceSetStepHide(const lcPythonPiece& Self, pybind11::handle Value)
{
	auto [Model, Piece] = Self.GetWithModel();
	const lcStep Step = Value.is_none() ? LC_STEP_MAX : lcPythonStep(Model, Value);

	if (Step <= Piece.GetStepShow())
		throw pybind11::value_error("step_hide must be later than step_show.");

	lcPythonDocumentResult(Model.SetPieceStep(Piece, lcObjectPropertyId::PieceStepHide, Step));
}

static quint32 lcPythonPieceGetColor(const lcPythonPiece& Self)
{
	return Self.Get().GetColorCode();
}

static void lcPythonPieceSetColor(const lcPythonPiece& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();

	if (!PyLong_Check(Value.ptr()) || PyBool_Check(Value.ptr()))
		throw pybind11::type_error("Expected an integer color code.");

	quint32 Code;

	try
	{
		Code = Value.cast<quint32>();
	}
	catch (const pybind11::cast_error&)
	{
		throw pybind11::value_error("Color code must fit in an unsigned 32-bit integer.");
	}

	const int ColorIndex = lcFindColorIndex(Code);

	if (ColorIndex == -1)
		throw pybind11::value_error("Unknown LDraw color code.");

	auto [Model, Piece] = Self.GetWithModel();

	lcPythonDocumentResult(Model.SetObjectsProperty({ &Piece }, lcObjectPropertyId::PieceColor, ColorIndex, lcModelHistoryEditMerge::None));
}

static lcPythonVector3 lcPythonPieceGetPosition(const lcPythonPiece& Self)
{
	return lcPythonVector(Self.Get().GetWorldMatrixAtStep(Self.GetStep()).GetTranslation());
}

using lcPythonVector4 = pybind11::typing::Tuple<float, float, float, float>;
using lcPythonMatrix3 = pybind11::typing::Tuple<lcPythonVector3, lcPythonVector3, lcPythonVector3>;
using lcPythonMatrix4 = pybind11::typing::Tuple<lcPythonVector4, lcPythonVector4, lcPythonVector4, lcPythonVector4>;

static pybind11::tuple lcPythonComponents(pybind11::handle Value, size_t Count)
{
	if (!PyTuple_Check(Value.ptr()) && !PyList_Check(Value.ptr()))
		throw pybind11::type_error("Expected a tuple or list.");

	pybind11::tuple Components = pybind11::reinterpret_steal<pybind11::tuple>(PySequence_Tuple(Value.ptr()));

	if (!Components)
		throw pybind11::error_already_set();

	if (Components.size() != Count)
		throw pybind11::value_error("Incorrect number of components.");

	return Components;
}

template<typename T>
static T lcPythonReadVector(pybind11::handle Value, int Count)
{
	const pybind11::tuple Components = lcPythonComponents(Value, Count);
	T Vector;

	for (int Index = 0; Index < Count; Index++)
	{
		pybind11::handle Number = Components[Index];

		if (PyBool_Check(Number.ptr()) || (!PyFloat_Check(Number.ptr()) && !PyLong_Check(Number.ptr())))
			throw pybind11::type_error("Expected numeric components.");

		const double Component = PyFloat_AsDouble(Number.ptr());

		if (PyErr_Occurred())
			throw pybind11::error_already_set();

		if (!std::isfinite(Component) || std::abs(Component) > std::numeric_limits<float>::max())
			throw pybind11::value_error("Expected finite single-precision components.");

		Vector[Index] = static_cast<float>(Component);
	}

	return Vector;
}

static void lcPythonCheckRotation(const lcMatrix33& Rotation)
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

static void lcPythonPieceSetPosition(const lcPythonPiece& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const lcVector3 Position = lcPythonReadVector<lcVector3>(Value, 3);
	auto [Model, Piece] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetPieceTransform(Piece, &Position, nullptr));
}

static lcVector3 lcPythonPieceAngles(lcMatrix44 Matrix)
{
	// A rounded axis can otherwise put the pitch sine just outside its domain.
	Matrix[0][2] = lcClamp(Matrix[0][2], -1.0f, 1.0f);
	return lcMatrix44ToEulerAngles(Matrix) * LC_RTOD;
}

static lcPythonVector3 lcPythonPieceGetRotation(const lcPythonPiece& Self)
{
	return lcPythonVector(lcPythonPieceAngles(Self.Get().GetWorldMatrixAtStep(Self.GetStep())));
}

static void lcPythonPieceSetRotation(const lcPythonPiece& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	lcVector3 Degrees = lcPythonReadVector<lcVector3>(Value, 3);
	auto [Model, Piece] = Self.GetWithModel();
	const lcMatrix44 Current = Piece.GetWorldMatrixAtStep(Model.GetCurrentStep());
	lcMatrix33 Rotation(Current);

	// Reading and writing the displayed angles must preserve the exact basis when inserting a key.
	const lcVector3 Angles = lcPythonPieceAngles(Current);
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

	lcPythonDocumentResult(Model.SetPieceTransform(Piece, nullptr, &Rotation));
}

static lcPythonMatrix3 lcPythonPieceGetRotationMatrix(const lcPythonPiece& Self)
{
	const lcMatrix33 Rotation(Self.Get().GetWorldMatrixAtStep(Self.GetStep()));
	return pybind11::make_tuple(lcPythonVector(Rotation[0]), lcPythonVector(Rotation[1]), lcPythonVector(Rotation[2]));
}

static void lcPythonPieceSetRotationMatrix(const lcPythonPiece& Self, pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();
	const pybind11::tuple Rows = lcPythonComponents(Value, 3);
	lcMatrix33 Rotation;

	for (int Row = 0; Row < 3; Row++)
		Rotation[Row] = lcPythonReadVector<lcVector3>(Rows[Row], 3);

	lcPythonCheckRotation(Rotation);
	auto [Model, Piece] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetPieceTransform(Piece, nullptr, &Rotation));
}

static lcPythonMatrix4 lcPythonPieceGetTransform(const lcPythonPiece& Self)
{
	const lcMatrix44 Matrix = Self.Get().GetWorldMatrixAtStep(Self.GetStep());
	lcPythonMatrix4 Rows(4);

	for (int Row = 0; Row < 4; Row++)
		Rows[Row] = pybind11::make_tuple(Matrix[Row][0], Matrix[Row][1], Matrix[Row][2], Matrix[Row][3]);

	return Rows;
}

static void lcPythonPieceSetTransform(const lcPythonPiece& Self, pybind11::handle Value)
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
	auto [Model, Piece] = Self.GetWithModel();
	lcPythonDocumentResult(Model.SetPieceTransform(Piece, &Position, &Rotation));
}

void lcPythonRegisterPiece(pybind11::module_& Module)
{
	pybind11::class_<lcPythonPiece>(Module, "Piece", pybind11::is_final(),
		"A non-owning piece placement in a model. Removal, transfer or loss of the owning model invalidates it.")
		.def("__eq__", &lcPythonPiece::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property("selected", &lcPythonPiece::IsSelected, &lcPythonPiece::SetSelected,
			"Whether this piece is selected in its owning model.")
		.def_property("focused", &lcPythonPiece::IsFocused, &lcPythonPiece::SetFocused,
			"Whether this piece has focus. New focus selects its position. Existing focus keeps its section.")
		.def_property("id", lcPythonPieceGetPartId, lcPythonPieceSetPartId,
			"LDraw part identifier or submodel filename. Replaces the part in place, preserving this handle.")
		.def_property("part_id", lcPythonPieceGetPartId, lcPythonPieceSetPartId,
			"Alias for id. Assign an LDraw part identifier or a submodel filename from this file.")
		.def_property("color", lcPythonPieceGetColor, lcPythonPieceSetColor,
			"LDraw color code, including 16 for inherited color. Assign an integer code from the loaded palette.")
		.def_property("step_show", lcPythonPieceGetStepShow, lcPythonPieceSetStepShow,
			"First visible step, starting at 1. Changing this can reorder the model's pieces.")
		.def_property("step_hide", lcPythonPieceGetStepHide, lcPythonPieceSetStepHide,
			"First hidden step, later than step_show. Set to None to keep the piece visible.")
		.def_property("position", lcPythonPieceGetPosition, lcPythonPieceSetPosition,
			"Model-local (x, y, z) in LDraw units at the current step, with positive Z up.")
		.def_property("rotation", lcPythonPieceGetRotation, lcPythonPieceSetRotation,
			"Absolute X, Y and Z Euler angles in degrees, as displayed in the Properties panel.")
		.def_property("rotation_matrix", lcPythonPieceGetRotationMatrix, lcPythonPieceSetRotationMatrix,
			"Three orthonormal rows of the upper-left 3 by 3 block of transform. Mirrored placements are supported.")
		.def_property("transform", lcPythonPieceGetTransform, lcPythonPieceSetTransform,
			"Four rows of the piece-local to model-local matrix at the current step. Multiply (x, y, z, 1) on the left. The last row holds translation in LDraw units. "
			"Assign an orthonormal basis and last column (0, 0, 0, 1) to update position and rotation together.");
}
