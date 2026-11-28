// The host tests' TLS server: net_server's interface (components/net_server) over an in-memory server a test drives — what start was
// given and how often it and stop were asked, the TXT item, and FakeServerReady() and FakeSession() to tell the deck what the server's
// task would; FakeSessionLine() hands the deck a session's line as the server's task does.
#pragma once
#include <cstring>
#include <string>
#include <vector>

#include "net_server/net_server.h"

struct FakeServer {
    bool running = false;
    bool session = false;
    int starts = 0;
    int stops = 0;
    std::string hostname;
    std::string service;
    uint16_t port = 0;
    std::string key_hex;  // the auth key start() was given, in hex
    std::string txt_key;
    std::string txt_value;
    std::vector<std::string> written;  // write_line's lines: what went out on the session
    net_server::Config config = {};    // the callbacks start() was given
};
inline FakeServer g_fake_server;

// The server listening: on_ready with `fingerprint`, as its task tells it.
inline void FakeServerReady(const char *fingerprint)
{
    if (g_fake_server.config.on_ready != nullptr) {
        g_fake_server.config.on_ready(fingerprint);
    }
}

// A session's line, as the server's task hands it on.
inline void FakeSessionLine(const char *line)
{
    if (g_fake_server.config.on_line != nullptr) {
        g_fake_server.config.on_line(line, std::strlen(line));
    }
}

// A session up, its challenge answered, or over.
inline void FakeSession(bool up)
{
    g_fake_server.session = up;
    if (g_fake_server.config.on_session != nullptr) {
        g_fake_server.config.on_session(up);
    }
}
