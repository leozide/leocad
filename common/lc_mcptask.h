#pragma once

#include "lc_mcpprotocol.h"

class lcModel;
enum class lcModelChange;
class Project;

// What a tool that works on another thread does. The functions of the thread must not use the model or the library.
struct lcMcpModelWork
{
	// Reads the model, and returns the function for the other thread. It can stop early when the flag is set, nobody uses its result then.
	std::function<std::function<void()>(const std::shared_ptr<const std::atomic<bool>>& Cancel)> Read;

	// Called after the function has returned, and only if the model is still the same.
	std::function<lcMcpToolResult()> GetResult;

	// Runs the functions that use the model.
	std::function<lcMcpToolResult(const std::function<lcMcpToolResult()>& Function)> RunGuarded;

	// Also stop after changes that don't matter for the geometry, such as other steps.
	bool AnyChange = false;
};

// Reads a model as soon as its parts are loaded, works on another thread, and returns the result on the thread of the window. The user can go on with the
// model, but the tool ends with an error if it changes.
class lcMcpModelTask : public lcMcpTask
{
public:
	lcMcpModelTask(const lcModel* Model, const QString& ToolName, lcMcpModelWork Work);
	~lcMcpModelTask();

	void Start();
	lcMcpToolResult Run() override;

	// The window waits for the global pool when it converts large pictures, so a tool must not keep the threads of that one.
	static QThreadPool* GetThreadPool();

protected:
	void Cancel() override;

	void ReadModel();
	void WorkFinished();
	void ModelChanged(const lcModel* Model, lcModelChange Change);
	void CheckModel();

	const lcModel* const mModel; // Only valid until a signal says that it's gone.
	const QString mToolName;
	const lcMcpModelWork mWork;
	QTimer mReadTimer;
	QTimer mChangeTimer;
	bool mChanged = false;
	quint64 mRevision = 0; // Zero if the model wasn't read yet.
	QFutureWatcher<bool> mWatcher;
	std::shared_ptr<std::atomic<bool>> mCancel;
};
