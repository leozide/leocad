#pragma once

#include "lc_pythonobjecthandle.h"

template<typename T, lcObjectType Type, auto GetObjects>
struct lcPythonCollection
{
	using Handle = lcPythonObjectHandle<T, Type>;
	using Snapshot = pybind11::typing::Tuple<Handle, pybind11::ellipsis>;

	lcPythonModel Model;

	const std::vector<std::unique_ptr<T>>& Objects() const
	{
		return (Model.Get().*GetObjects)();
	}

	template<typename F>
	void Edit(const QString& Description, F Apply) const
	{
		lcModel& Owner = Model.Get();
		const bool Standalone = !Owner.IsBatchEditActive();

		if (Standalone && !Owner.BeginEdit())
			throw lcPythonDocumentError("The model already has an edit in progress.");

		Apply(Owner);

		if (Standalone)
			Owner.EndEdit(Description);
	}

	Handle Insert(std::unique_ptr<T> Object, void (lcModel::*Add)(std::unique_ptr<T>), const QString& Description) const
	{
		Handle Result(Model, *Object);
		Edit(Description, [&](lcModel& Owner) { (Owner.*Add)(std::move(Object)); });
		return Result;
	}

	Handle At(Py_ssize_t Index) const
	{
		const std::vector<std::unique_ptr<T>>& Items = Objects();
		const Py_ssize_t Size = static_cast<Py_ssize_t>(Items.size());

		if (Index < 0)
			Index += Size;

		if (Index < 0 || Index >= Size)
			throw pybind11::index_error("Collection index out of range.");

		return Handle(Model, *Items[Index]);
	}

	Snapshot Slice(const pybind11::slice& Slice) const
	{
		lcPythonRuntime::CheckApi();
		Py_ssize_t Start, Stop, Step;

		// Slice indices can run Python. Resolve the model after converting them.
		if (PySlice_Unpack(Slice.ptr(), &Start, &Stop, &Step) < 0)
			throw pybind11::error_already_set();

		const std::vector<std::unique_ptr<T>>& Items = Objects();
		const Py_ssize_t Count = PySlice_AdjustIndices(Items.size(), &Start, &Stop, Step);
		Snapshot Result(Count);

		for (Py_ssize_t Index = 0; Index < Count; Index++)
			Result[Index] = Handle(Model, *Items[Start + Index * Step]);

		return Result;
	}

	bool Contains(pybind11::handle Value) const
	{
		const std::vector<std::unique_ptr<T>>& Items = Objects();

		if (!pybind11::isinstance<Handle>(Value))
			return false;

		const Handle& Other = Value.cast<const Handle&>();
		return std::any_of(Items.begin(), Items.end(), [&](const std::unique_ptr<T>& Item) { return Handle(Model, *Item) == Other; });
	}

	void Remove(const Handle& Value) const
	{
		auto [Owner, Object] = Value.GetWithModel();

		if (&Owner != &Model.Get())
			throw pybind11::value_error("The object belongs to a different model.");

		Edit(lcModel::tr("Delete"), [Removed = &Object](lcModel& Target)
		{
			Target.RemoveObjects([Removed](const lcObject& Item) { return &Item == Removed; });
		});
	}

	void Clear() const
	{
		if (Objects().empty())
			return;

		Edit(lcModel::tr("Delete"), [](lcModel& Owner)
		{
			Owner.RemoveObjects([](const lcObject& Item) { return Item.GetType() == Type; });
		});
	}

	static pybind11::class_<lcPythonCollection> Register(pybind11::module_& Module, const char* Name, const char* Doc, const char* ItemName)
	{
		pybind11::class_<lcPythonCollection> Class(Module, Name, pybind11::is_final(), Doc);
		Class.def("__len__", [](const lcPythonCollection& Self) { return Self.Objects().size(); }, "Current number of objects.")
			.def("__getitem__", &lcPythonCollection::At, pybind11::arg("index").noconvert(), "Get a handle by index. Negative indices count from the end.")
			.def("__getitem__", &lcPythonCollection::Slice, pybind11::arg("index"), "Return a tuple of handles for a slice.")
			.def("__iter__", [](const lcPythonCollection& Self) -> pybind11::object
			{
				return pybind11::iter(Self.Slice(pybind11::slice()));
			}, "Iterate a snapshot of handles in model order, even if the collection changes.")
			.def("__contains__", &lcPythonCollection::Contains, pybind11::arg("object"), "Whether this handle is in the collection.")
			.def("remove", &lcPythonCollection::Remove, pybind11::arg(ItemName), "Remove one object from this model. Its handle becomes invalid.")
			.def("clear", &lcPythonCollection::Clear, "Remove all objects in this collection in one edit.");

		return Class;
	}
};

using lcPythonPieceCollection = lcPythonCollection<lcPiece, lcObjectType::Piece, &lcModel::GetPieces>;
using lcPythonCameraCollection = lcPythonCollection<lcCamera, lcObjectType::Camera, &lcModel::GetCameras>;
using lcPythonLightCollection = lcPythonCollection<lcLight, lcObjectType::Light, &lcModel::GetLights>;
