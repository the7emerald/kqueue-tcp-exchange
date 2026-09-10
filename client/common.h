#pragma once

#include <string>

const std::string DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;

// Typed input is sent verbatim, with no newline added - except that every
// '@' you type is converted to a real newline byte first. This lets you
// control newlines explicitly: type "LOGIN alice" with no '@' to send a
// partial message the server must buffer, or type "LOGIN alice@BUY JNST 1
// 100@" to send two complete, newline-terminated messages in a single
// send() call.
const char NEWLINE_MARKER = '@';

// Parses a decimal port in 1..65535. Returns false (and prints to stderr)
// on anything else.
bool parsePort(const std::string& text, int& port);

// Creates a TCP socket and connects it to host:port. Returns the connected
// fd, or -1 after printing the error.
int connectToServer(const std::string& host, int port);

// Runs the interactive loop: multiplexes stdin and the socket with poll(),
// forwards typed lines (after '@' -> '\n' conversion) to the server and
// prints whatever the server sends back. If initialMessage is non-empty it
// is sent verbatim before the loop starts. Closes the socket on return.
int runClient(int sock, const std::string& host, int port,
              const std::string& initialMessage);
