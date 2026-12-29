#include "lc_global.h"
#include "lc_pythoncollection.h"
#include "lc_pythontransform.h"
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

static std::optional<lcPythonModel> lcPythonPieceGetSubmodel(const lcPythonPiece& Self)
{
	lcModel* Submodel = Self.Get().mPieceData->GetModel();

	if (!Submodel)
		return std::nullopt;

	return lcPythonModel(Self.GetOwner(), *Submodel);
}

static lcPieceDataRef lcPythonResolvePiece(lcModel& Model, const QString& Id, bool AllowSubmodel)
{
	const QByteArray Name = Id.toLatin1();

	if (Name.size() >= LC_PIECE_NAME_LEN)
		throw pybind11::value_error("Part identifier is too long.");

	lcPiecesLibrary* Library = lcGetPiecesLibrary();
	lcPieceDataRef Data = Library->AcquirePieceData(Name.constData(), Model.GetProject(), lcAcquirePieceDataFlags());

	if (!Data || Data->IsProject() || Data->GetAssetState() == lcAssetState::Failed)
		throw pybind11::value_error("Expected a known part or a submodel in this file.");

	if (Data->IsModel())
	{
		const lcModel* Child = Data->GetModel();

		if (!AllowSubmodel || Child->GetProject() != Model.GetProject() || Child->GetFileName().compare(Id, Qt::CaseInsensitive) != 0 || Child->IncludesModel(&Model))
			throw pybind11::value_error("Invalid or cyclic submodel reference.");
	}
	else if (!Library->WaitForPieceData(Data))
		throw pybind11::value_error("Cannot load this part.");

	return Data;
}

static void lcPythonPieceSetPartId(const lcPythonPiece& Self, pybind11::handle Value)
{
	const QString Id = lcPythonEditText(Value);
	auto [Model, Piece] = Self.GetWithModel();

	if (Id == Piece.GetID())
		return;

	const lcPieceDataRef Data = lcPythonResolvePiece(Model, Id, true);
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

int lcPythonReadColorIndex(pybind11::handle Value)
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

	return ColorIndex;
}

static void lcPythonPieceSetColor(const lcPythonPiece& Self, pybind11::handle Value)
{
	const int ColorIndex = lcPythonReadColorIndex(Value);
	auto [Model, Piece] = Self.GetWithModel();

	lcPythonDocumentResult(Model.SetObjectsProperty({ &Piece }, lcObjectPropertyId::PieceColor, ColorIndex, lcModelHistoryEditMerge::None));
}

static lcPythonPiece lcPythonAddPiece(const lcPythonPieceCollection& Self, pybind11::handle PartId, pybind11::handle Color,
                                      pybind11::handle Position, pybind11::handle Rotation, pybind11::handle StepShow, pybind11::handle StepHide)
{
	lcPythonRuntime::CheckApi();
	const lcVector3 Translation = lcPythonReadVector<lcVector3>(Position, 3);
	const lcMatrix33 Basis = lcPythonRotation(lcPythonReadVector<lcVector3>(Rotation, 3), lcMatrix44Identity());
	const int ColorIndex = lcPythonReadColorIndex(Color);
	lcModel& Model = Self.Model.Get();
	const lcStep Show = StepShow.is_none() ? Model.GetCurrentStep() : lcPythonStep(Model, StepShow);
	const lcStep Hide = StepHide.is_none() ? LC_STEP_MAX : lcPythonStep(Model, StepHide);

	if (Show >= Hide)
		throw pybind11::value_error("step_show must be earlier than step_hide.");

	lcPieceDataRef Data;

	if (pybind11::isinstance<lcPythonModel>(PartId))
	{
		lcModel& Child = PartId.cast<const lcPythonModel&>().Get();

		if (Child.GetProject() != Model.GetProject() || Child.IncludesModel(&Model))
			throw pybind11::value_error("Expected a submodel in this file that does not create a cycle.");

		Data = lcPieceDataRef(Child.GetPieceData());
	}
	else
		Data = lcPythonResolvePiece(Model, lcPythonEditText(PartId), false);

	std::unique_ptr<lcPiece> Piece = std::make_unique<lcPiece>(std::move(Data));
	Piece->Initialize(lcMatrix44(Basis, Translation), Show);
	Piece->SetStepHide(Hide);
	Piece->SetColorIndex(ColorIndex);
	return Self.Insert(std::move(Piece), &lcModel::AddPiece, lcModel::tr("Add Piece"));
}

void lcPythonRegisterPiece(pybind11::module_& Module)
{
	pybind11::class_<lcPythonPiece> PieceClass(Module, "Piece", pybind11::is_final(),
		"A non-owning piece placement in a model. Removal, transfer or loss of the owning model invalidates it.");

	lcPythonPiece::RegisterHandle(PieceClass);
	PieceClass.def("__eq__", &lcPythonPiece::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property("selected", &lcPythonPiece::IsSelected, &lcPythonPiece::SetSelected,
			"Whether this piece is selected in its owning model.")
		.def_property("focused", &lcPythonPiece::IsFocused, &lcPythonPiece::SetFocused,
			"Whether this piece has focus. New focus selects its position. Existing focus keeps its section.")
		.def_property_readonly("submodel", lcPythonPieceGetSubmodel,
			"The model referenced by this instance, or None for a library part or unresolved reference.")
		.def_property("part_id", lcPythonPieceGetPartId, lcPythonPieceSetPartId,
			"LDraw part identifier or submodel filename from this file. Replacement preserves the placement handle.")
		.def_property("color", lcPythonPieceGetColor, lcPythonPieceSetColor,
			"LDraw color code, including 16 for inherited color. Assign an integer code from the loaded palette.")
		.def_property("step_show", lcPythonPieceGetStepShow, lcPythonPieceSetStepShow,
			"First visible step, starting at 1. Changing this can reorder the model's pieces.")
		.def_property("step_hide", lcPythonPieceGetStepHide, lcPythonPieceSetStepHide,
			"First hidden step, later than step_show. Set to None to keep the piece visible.");

	lcPythonRegisterTransform(PieceClass);

	lcPythonPieceCollection::Register(Module, "PieceCollection", "Live placements in step order, including instances of submodels.", "piece")
		.def("add", lcPythonAddPiece, pybind11::arg("part_id"), pybind11::kw_only(), pybind11::arg("color") = 16,
			pybind11::arg("position") = pybind11::make_tuple(0, 0, 0), pybind11::arg("rotation") = pybind11::make_tuple(0, 0, 0),
			pybind11::arg("step_show") = pybind11::none(), pybind11::arg("step_hide") = pybind11::none(),
			"Insert a library part or a Model from this file. Rotation uses XYZ degrees. The first visible step defaults to the current step. "
			"New placements follow existing ones at that step. No hide step is set by default.");
}
