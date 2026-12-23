#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "piece.h"

static std::string lcPythonPieceGetPartId(const lcPythonPiece& Self)
{
	return Self.Get().GetID().toStdString();
}

static quint32 lcPythonPieceGetColorCode(const lcPythonPiece& Self)
{
	return Self.Get().GetColorCode();
}

static pybind11::tuple lcPythonPieceGetPosition(const lcPythonPiece& Self)
{
	return lcPythonVector(Self.Get().GetWorldMatrixAtStep(Self.GetStep()).GetTranslation());
}

static pybind11::tuple lcPythonPieceGetRotation(const lcPythonPiece& Self)
{
	const lcMatrix33 Rotation(Self.Get().GetWorldMatrixAtStep(Self.GetStep()));
	return pybind11::make_tuple(lcPythonVector(Rotation[0]), lcPythonVector(Rotation[1]), lcPythonVector(Rotation[2]));
}

static pybind11::tuple lcPythonPieceGetTransform(const lcPythonPiece& Self)
{
	const lcMatrix44 Matrix = Self.Get().GetWorldMatrixAtStep(Self.GetStep());
	pybind11::tuple Rows(4);

	for (int Row = 0; Row < 4; Row++)
		Rows[Row] = pybind11::make_tuple(Matrix[Row][0], Matrix[Row][1], Matrix[Row][2], Matrix[Row][3]);

	return Rows;
}

void lcPythonRegisterPiece(pybind11::module_& Module)
{
	pybind11::class_<lcPythonPiece>(Module, "Piece", pybind11::is_final())
		.def("__eq__", &lcPythonPiece::operator==, pybind11::is_operator())
		.def_property_readonly("part_id", lcPythonPieceGetPartId)
		.def_property_readonly("color_code", lcPythonPieceGetColorCode)
		.def_property_readonly("position", lcPythonPieceGetPosition)
		.def_property_readonly("rotation", lcPythonPieceGetRotation)
		.def_property_readonly("transform", lcPythonPieceGetTransform);
}
