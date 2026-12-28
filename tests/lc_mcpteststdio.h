#pragma once

#include "lc_mcpstdio.h"
#include <QtTest/QtTest>

// Shared by the unit tests for the transports of MCP.

// Replaces the threads that use the standard streams.
class lcMcpTestStdio : public lcMcpStdio
{
public:
	explicit lcMcpTestStdio(lcMcpMessageHandler* Handler, int CloseTimeout = 1000)
		: lcMcpStdio(Handler, CloseTimeout)
	{
		connect(this, &lcMcpStdio::Closed, this, [this]() { ClosedCount++; });
	}

	void Send(const QByteArray& Text)
	{
		QVERIFY(mQueue->Push({ Text, false }));
		ScheduleLine();
	}

	void SendTooLong()
	{
		QVERIFY(mQueue->Push({ QByteArray(), true }));
		ScheduleLine();
	}

	void Close()
	{
		mQueue->Close();
		ScheduleLine();
	}

	// Returns the ids of the replies.
	QList<int> GetIds() const
	{
		QList<int> Ids;

		for (const QByteArray& Line : Output)
			Ids.append(QJsonDocument::fromJson(Line).object()["id"].toInt(-1));

		return Ids;
	}

	QList<QByteArray> Output;
	bool Broken = false;
	int ClosedCount = 0;

protected:
	void Write(const QByteArray& Data) override
	{
		Output.append(Data);
		WriteFinished(!Broken);
	}
};

// Uses a directory for the runtime files that is only used by the test.
struct lcMcpTestRuntimeDirectory
{
	lcMcpTestRuntimeDirectory()
	{
		for (const char* Name : { "XDG_RUNTIME_DIR", "XDG_DATA_HOME" })
		{
			Values[Name] = qgetenv(Name);
			qputenv(Name, QFile::encodeName(Directory.path()));
		}
	}

	~lcMcpTestRuntimeDirectory()
	{
		for (const auto& [Name, Value] : Values)
		{
			if (Value.isNull())
				qunsetenv(Name);
			else
				qputenv(Name, Value);
		}
	}

	QTemporaryDir Directory;
	std::map<const char*, QByteArray> Values;
};

template<typename Function>
bool lcMcpStdioWaitFor(const Function& Condition, int Timeout = 5000)
{
	QElapsedTimer Timer;
	Timer.start();

	while (!Condition())
	{
		if (Timer.elapsed() > Timeout)
			return false;

		QTest::qWait(1);
	}

	return true;
}
