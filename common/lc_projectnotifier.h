#pragma once

class lcModel;
class Project;

enum class lcModelChange
{
	Pieces,
	Properties // Everything else that is part of the model, including the data for the building instructions.
};

// Tells windows that show models next to the main window what has changed, so that the models don't need to know about them.
// The signals are sent in the middle of a change, so whoever gets one must not change a model, and should look at the models later.
class lcProjectNotifier : public QObject
{
	Q_OBJECT

signals:
	// After each change that can be undone, and after undo and redo. Not for the selection, the current step, and changes that aren't finished yet.
	void ModelChanged(const lcModel* Model, lcModelChange Change);

	// Models were added, removed, renamed or replaced. Pointers to models from before can only be compared with the ones of the project.
	void ModelsChanged(const Project* CurrentProject);

	// The project that is open is going to be deleted. The next signal is ProjectOpened, and there are no events in between.
	void ProjectClosing();
	void ProjectOpened(Project* NewProject);

	// Parts look different, because of the preferences or the colors.
	void AppearanceChanged();
};
