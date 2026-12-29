#pragma once

#include "lc_result.h"
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <memory>
#include <optional>
#include <vector>

class QSocketNotifier;

// What an instance of LeoCAD publishes about its MCP server, for other processes of the same user.
struct lcMcpRuntimeInfo
{
	QByteArray Token; // Empty if the server doesn't require one.
	QByteArray Secret; // Never sent, the server uses it to prove that it wrote the file.
	qint64 ProcessId = 0;
	qint64 StartTime = 0; // Another process can get the same id later.
};

// Returns a token that can't be guessed.
QByteArray lcMcpCreateToken();

// Returns the answer of the server at a port to a challenge, which only processes that can read its runtime file can check.
QByteArray lcMcpMakeProof(const QByteArray& Secret, quint16 Port, const QByteArray& Challenge);

// Returns when a process of this user started, in a unit that depends on the system. Returns 0 if there is no such process or if it's not known.
qint64 lcMcpGetProcessStartTime(qint64 ProcessId);

// Returns the file that describes the server at a port, or an empty string if there is no safe directory for it.
// Creates the directory, which only the user can write to.
QString lcMcpGetRuntimeFileName(quint16 Port);

// Replaces the file, which can only be left from a process that didn't exit normally if the caller is listening on the port.
lcResult<void> lcMcpWriteRuntimeFile(quint16 Port, const QByteArray& Token, const QByteArray& Secret);

// Removes the file if it was written by this process.
void lcMcpRemoveRuntimeFile(quint16 Port);

// Returns nothing if the file is missing, if another user could have written or read it, or if the process that wrote it is gone.
// Removes the file in the last case.
std::optional<lcMcpRuntimeInfo> lcMcpReadRuntimeFile(quint16 Port);

// Returns true after a request to end the process, also before the event loop has reported it. Something that takes long can stop then.
bool lcMcpIsQuitRequested();

// Returns the exit status that systems use for a process that was ended by the last request: 128 and the number of the signal, or the one
// of Ctrl+C on Windows. Returns 0 if there was no request.
int lcMcpGetQuitStatus();

// The tools don't change the project while there is one of these. For code that uses the models and processes events in between.
class lcMcpProjectUse
{
public:
	explicit lcMcpProjectUse(const QString& Title);
	~lcMcpProjectUse();

	lcMcpProjectUse(const lcMcpProjectUse&) = delete;
	lcMcpProjectUse& operator=(const lcMcpProjectUse&) = delete;

	// Returns the first one, or nullptr if there is none.
	static const lcMcpProjectUse* GetCurrent();

	const QString& GetTitle() const
	{
		return mTitle;
	}

	// What it's doing at the moment, such as the page.
	void SetStatus(const QString& Status)
	{
		mStatus = Status;
	}

	const QString& GetStatus() const
	{
		return mStatus;
	}

	// How long the project is used until now.
	int GetSeconds() const
	{
		return static_cast<int>(mTimer.elapsed() / 1000);
	}

protected:
	static std::vector<const lcMcpProjectUse*> mCurrent;

	QString mTitle;
	QString mStatus;
	QElapsedTimer mTimer;
};

// Reports requests of the system or of an MCP client to end the process, from the event loop where everything is allowed.
// There can only be one object at a time.
class lcMcpSignalHandler : public QObject
{
	Q_OBJECT

public:
	lcMcpSignalHandler();
	~lcMcpSignalHandler();

signals:
	void QuitRequested();

protected:
	void HandleSignal();

	std::unique_ptr<QSocketNotifier> mNotifier;
};
