#include "lc_global.h"
#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "project.h"
#include "lc_application.h"

lcPythonFile::lcPythonFile(const std::shared_ptr<Project>& Owner)
	: mProject(Owner)
{
}

const std::shared_ptr<Project>& lcPythonFile::Get() const
{
	lcPythonRuntime::CheckApi();
	if (!mProject || mProject->IsClosed())
		throw lcPythonInvalidHandle();

	return mProject;
}

bool lcPythonFile::operator==(const lcPythonFile& Other) const
{
	lcPythonRuntime::CheckApi();
	return mProject == Other.mProject;
}

QString lcPythonFilePath(pybind11::handle Path)
{
	lcPythonRuntime::CheckApi();
	pybind11::object Name = pybind11::reinterpret_steal<pybind11::object>(PyOS_FSPath(Path.ptr()));

	if (!Name)
		throw pybind11::error_already_set();

	if (!PyUnicode_Check(Name.ptr()))
		throw pybind11::type_error("Expected str or os.PathLike[str].");

	const QString FileName = QString::fromStdString(Name.cast<std::string>());

	if (FileName.isEmpty() || FileName.contains(QChar::Null))
		throw pybind11::value_error("A file path cannot be empty or contain NUL.");

	return FileName;
}

lcPythonFile lcPythonCreateFile()
{
	lcPythonRuntime::CheckApi();

	if (!lcGetPiecesLibrary())
		throw lcPythonDocumentError("The parts library is unavailable.");

	return lcPythonFile(gApplication->CreateProject());
}

static lcPythonFile lcPythonLoadFile(pybind11::handle Path)
{
	const QString FileName = lcPythonFilePath(Path);

	if (!lcGetPiecesLibrary())
		throw lcPythonDocumentError("The parts library is unavailable.");

	return lcPythonFile(lcPythonDocumentResult(gApplication->LoadProject(FileName)));
}

void lcPythonCheckFileEdit(const std::shared_ptr<Project>& Target)
{
	if (Target && Target->HasActiveBatchEdit())
		throw lcPythonDocumentError("The file has an active edit group.");
}

static bool lcPythonFileOpen(const lcPythonFile& Self, pybind11::handle Path)
{
	lcPythonCheckFileEdit(Self.Get());
	const QString FileName = lcPythonFilePath(Path);

	// __fspath__ can run Python and close the receiver through another alias.
	return lcPythonDocumentResult(gApplication->ReplaceProject(Self.Get(), FileName));
}

static bool lcPythonFileSave(const lcPythonFile& Self)
{
	return lcPythonDocumentResult(gApplication->SaveProject(Self.Get()));
}

static bool lcPythonFileSaveAs(const lcPythonFile& Self, pybind11::handle Path)
{
	lcPythonCheckFileEdit(Self.Get());
	const QString FileName = lcPythonFilePath(Path);

	return lcPythonDocumentResult(gApplication->SaveProjectAs(Self.Get(), FileName));
}

void lcPythonFile::Close() const
{
	lcPythonRuntime::CheckApi();
	lcPythonDocumentResult(mProject->Close());
}

static const lcPythonFile& lcPythonFileEnter(const lcPythonFile& Self)
{
	Self.Get();
	return Self;
}

void lcPythonFile::Exit(pybind11::handle, pybind11::handle, pybind11::handle) const
{
	lcPythonRuntime::CheckApi();

	if (mProject.get() != lcGetActiveProject())
		Close();
}

static std::optional<std::string> lcPythonFileGetPath(const lcPythonFile& Self)
{
	const QString Path = Self.Get()->GetFileName();

	if (Path.isEmpty())
		return std::nullopt;

	return Path.toStdString();
}

static std::string lcPythonFileGetTitle(const lcPythonFile& Self)
{
	return Self.Get()->GetTitle().toStdString();
}

static bool lcPythonFileGetModified(const lcPythonFile& Self)
{
	return Self.Get()->IsModified();
}

struct lcPythonModelCollection
{
	using Snapshot = pybind11::typing::Tuple<lcPythonModel, pybind11::ellipsis>;
	std::weak_ptr<Project> File;

	std::shared_ptr<Project> Get() const
	{
		lcPythonRuntime::CheckApi();
		std::shared_ptr<Project> Owner = File.lock();

		if (!Owner || Owner->IsClosed())
			throw lcPythonInvalidHandle();

		return Owner;
	}

	std::shared_ptr<Project> GetForEdit() const
	{
		std::shared_ptr<Project> Owner = Get();

		for (const std::unique_ptr<lcModel>& Model : Owner->GetModels())
			if (Model->IsEditActive())
				throw lcPythonDocumentError("The file has an edit in progress.");

		return Owner;
	}

	lcPythonModel At(Py_ssize_t Index) const
	{
		const std::shared_ptr<Project> Owner = Get();
		const std::vector<std::unique_ptr<lcModel>>& Models = Owner->GetModels();
		const Py_ssize_t Size = static_cast<Py_ssize_t>(Models.size());

		if (Index < 0)
			Index += Size;

		if (Index < 0 || Index >= Size)
			throw pybind11::index_error("Model index out of range.");

		return lcPythonModel(Owner, *Models[Index]);
	}

	lcPythonModel Named(const pybind11::str& Name) const
	{
		const std::shared_ptr<Project> Owner = Get();
		const std::string Key = Name.cast<std::string>();
		lcModel* Model = Owner->GetModel(QString::fromStdString(Key));

		if (!Model)
			throw pybind11::key_error(Key);

		return lcPythonModel(Owner, *Model);
	}

	Snapshot Models() const
	{
		const std::shared_ptr<Project> Owner = Get();
		const std::vector<std::unique_ptr<lcModel>>& Models = Owner->GetModels();
		Snapshot Result(Models.size());

		for (size_t Index = 0; Index < Models.size(); Index++)
			Result[Index] = lcPythonModel(Owner, *Models[Index]);

		return Result;
	}

	lcPythonModel Add(const pybind11::str& Name, const lcModel* Source) const
	{
		const std::shared_ptr<Project> Owner = GetForEdit();
		const lcResult<lcModel*> Result = Owner->AddModel(lcPythonEditText(Name), Source);

		if (!Result)
			throw pybind11::value_error(Result.error().toStdString());

		return lcPythonModel(Owner, *Result.value());
	}

	void Remove(const lcPythonModel& Model) const
	{
		const lcResult<void> Result = GetForEdit()->RemoveModel(Model.Get());

		if (!Result)
			throw pybind11::value_error(Result.error().toStdString());
	}
};

static std::optional<lcPythonModel> lcPythonOptionalModel(const std::shared_ptr<Project>& Owner, lcModel* Model)
{
	if (!Model)
		return std::nullopt;

	return lcPythonModel(Owner, *Model);
}

static std::optional<lcPythonModel> lcPythonFileGetMainModel(const lcPythonFile& Self)
{
	const std::shared_ptr<Project>& Owner = Self.Get();
	return lcPythonOptionalModel(Owner, Owner->GetMainModel());
}

static std::optional<lcPythonModel> lcPythonFileGetActiveModel(const lcPythonFile& Self)
{
	const std::shared_ptr<Project>& Owner = Self.Get();
	return lcPythonOptionalModel(Owner, Owner->GetActiveModel());
}

void lcPythonRegisterFile(pybind11::module_& Module)
{
	using Collection = lcPythonModelCollection;
	pybind11::class_<Collection>(Module, "ModelCollection", pybind11::is_final(),
		"Live models in file order. Structural changes mark the file modified and are outside model undo.")
		.def("__len__", [](const Collection& Self) { return Self.Get()->GetModels().size(); }, "Current number of models.")
		.def("__getitem__", &Collection::At, pybind11::arg("index").noconvert(), "Get a model by index. Negative indices count from the end.")
		.def("__getitem__", &Collection::Named, pybind11::arg("index"), "Look up an exact filename including its extension. Missing names raise KeyError.")
		.def("__getitem__", [](const Collection& Self, const pybind11::slice& Index) -> Collection::Snapshot
		{
			return Self.Models()[Index];
		}, pybind11::arg("index"), "Return a tuple of model handles for a slice.")
		.def("__iter__", [](const Collection& Self) -> pybind11::object { return pybind11::iter(Self.Models()); },
		     "Iterate a snapshot of handles in file order.")
		.def("__contains__", [](const Collection& Self, pybind11::handle Value)
		{
			const std::shared_ptr<Project> Owner = Self.Get();

			if (!pybind11::isinstance<lcPythonModel>(Value))
				return false;

			const lcPythonModel& Other = Value.cast<const lcPythonModel&>();
			const std::vector<std::unique_ptr<lcModel>>& Models = Owner->GetModels();
			return std::any_of(Models.begin(), Models.end(), [&](const std::unique_ptr<lcModel>& Model) { return lcPythonModel(Owner, *Model) == Other; });
		}, pybind11::arg("object"), "Whether this model handle belongs to the file.")
		.def("add", [](const Collection& Self, const pybind11::str& Name) { return Self.Add(Name, nullptr); },
		     pybind11::arg("name"), "Append an empty model using Submodels dialog naming rules. Keep the active model.")
		.def("duplicate", [](const Collection& Self, const lcPythonModel& Model, const pybind11::str& Name) { return Self.Add(Name, &Model.Get()); },
		     pybind11::arg("model"), pybind11::arg("name"), "Append a copy of a model from this file without copying its undo history.")
		.def("remove", &Collection::Remove, pybind11::arg("model"),
		     "Remove a model and invalidate its handles. Existing placements become unresolved. The last model cannot be removed.");

	pybind11::class_<lcPythonFile> File(Module, "File", pybind11::is_final(),
		"An owning document handle. File() and File(path) create background files. Keep a file while using its models and scene objects.");
	File.def(pybind11::init(&lcPythonCreateFile),
			"Create an untitled background file with one model.")
		.def(pybind11::init(&lcPythonLoadFile), pybind11::arg("path"),
			"Load a background file without changing the window. Raise DocumentError if loading fails.")
		.def("open", lcPythonFileOpen, pybind11::arg("path"),
			"Replace contents in place. Return True and invalidate old children on success. File aliases stay valid. "
			"Return False on cancellation. A modified background file or failed load raises DocumentError.")
		.def("save", lcPythonFileSave,
			"Save this file and preserve handles. Return True on success or False on cancellation. "
			"An untitled background file raises DocumentError. Use save_as to supply a path.")
		.def("save_as", lcPythonFileSaveAs, pybind11::arg("path"),
			"Write this file and adopt the path on success. Return True or raise DocumentError. Handles remain valid.")
		.def("close", &lcPythonFile::Close,
			"Close a background file without saving and invalidate all aliases and children. "
			"Repeated close is harmless. Closing the displayed file raises DocumentError.")
		.def("__enter__", lcPythonFileEnter, pybind11::return_value_policy::reference,
			"Return this live file for use in a with statement.")
		.def("__exit__", &lcPythonFile::Exit, pybind11::arg("exc_type"), pybind11::arg("exc_value"), pybind11::arg("traceback"), pybind11::pos_only(),
			"Close without saving if still in the background. Leave a displayed file open and propagate exceptions.")
		.def("__eq__", &lcPythonFile::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property_readonly("path", lcPythonFileGetPath,
			"Stored file path, or None for an untitled file.")
		.def_property_readonly("title", lcPythonFileGetTitle,
			"Display title, including the default title of an untitled file.")
		.def_property_readonly("modified", lcPythonFileGetModified,
			"True if the file or any of its models has unsaved changes.")
		.def_property_readonly("models", [](const lcPythonFile& Self) { return Collection{ Self.Get() }; },
			"Live collection of models in file order. Keep the file alive while using it.")
		.def_property_readonly("main_model", lcPythonFileGetMainModel,
			"First model in file order, or None if the file has no models.")
		.def_property_readonly("active_model", lcPythonFileGetActiveModel,
			"Selected model in this file, or None if no model is selected.");
}
