#pragma once

class lcApplication;

class lcMcpReader : public QThread
{
	Q_OBJECT

public:
	bool mSuccess = true;

signals:
	void Request(const QByteArray& Line);

private:
	void run() override;
};

bool lcPrepareMcpOutput(int Argc, char** Argv, QFile& Output);
int lcRunMcp(lcApplication& Application, QFile& Output);
