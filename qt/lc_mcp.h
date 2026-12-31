#pragma once

class lcApplication;

bool lcPrepareMcpOutput(int Argc, char** Argv, QFile& Output);
int lcRunMcp(lcApplication& Application, QFile& Output);
