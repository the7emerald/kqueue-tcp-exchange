#pragma once

#include <string>

const std::string DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;

bool parsePort(const std::string& text, int& port);

int connectToServer(const std::string& host, int port);

bool isAllowedCommand(const std::string& command);

int runClient(int sock, const std::string& host, int port,
              const std::string& initialMessage);
