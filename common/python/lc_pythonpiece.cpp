#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "lc_modelhistory.h"
#include "lc_colors.h"
#include "piece.h"

static std::string lcPythonPieceGetPartId(const lcPythonPiece& Self)
{
	return Self.Get().GetID().toStdString();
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

static lcPythonMatrix3 lcPythonPieceGetRotation(const lcPythonPiece& Self)
{
	const lcMatrix33 Rotation(Self.Get().GetWorldMatrixAtStep(Self.GetStep()));
	return pybind11::make_tuple(lcPythonVector(Rotation[0]), lcPythonVector(Rotation[1]), lcPythonVector(Rotation[2]));
}

static lcPythonMatrix4 lcPythonPieceGetTransform(const lcPythonPiece& Self)
{
	const lcMatrix44 Matrix = Self.Get().GetWorldMatrixAtStep(Self.GetStep());
	lcPythonMatrix4 Rows(4);

	for (int Row = 0; Row < 4; Row++)
		Rows[Row] = pybind11::make_tuple(Matrix[Row][0], Matrix[Row][1], Matrix[Row][2], Matrix[Row][3]);

	return Rows;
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
		.def_property_readonly("part_id", lcPythonPieceGetPartId,
			"LDraw part identifier or submodel filename.")
		.def_property("color", lcPythonPieceGetColor, lcPythonPieceSetColor,
			"LDraw color code, including 16 for inherited color. Assign an integer code from the loaded palette.")
		.def_property_readonly("position", lcPythonPieceGetPosition,
			"Model-local (x, y, z) in LDraw units at the current step, with positive Z up.")
		.def_property_readonly("rotation", lcPythonPieceGetRotation,
			"Three rows of the upper-left 3 by 3 block of transform, in row-vector order.")
		.def_property_readonly("transform", lcPythonPieceGetTransform,
			"Four rows of the piece-local to model-local matrix at the current step. Multiply (x, y, z, 1) on the left. The last row holds translation in LDraw units.");
}
