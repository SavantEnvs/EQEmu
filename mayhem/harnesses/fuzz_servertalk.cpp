// Fuzz the inter-server TCP protocol (servertalk) as world's listener sees it
// (common/net/servertalk_server_connection.cpp: ProcessReadBuffer / ProcessOldReadBuffer framing,
// ProcessHandshake identification + credential check, ProcessMessage dispatch).
//
// OnRead is private, so the input is delivered like a peer does it: a real loopback TCP connection
// to an in-process EQ::Net::ServertalkServer, then the event loop is pumped so libuv accepts and
// reads it. The input is written as-is; the connection is then closed and the loop pumped until
// the server has actually dropped it from both its unidentified and identified connection lists,
// so no connection (or its half-parsed read buffer) from one input survives into the next
// (see the end of LLVMFuzzerTestOneInput for the one case where upstream itself never drops it).
//
// ServertalkServer has no public accessor (or removal callback, for unidentified connections), so
// its two connection containers are read directly: every header servertalk_server.h depends on is
// included first, then only that one header is included with `private` mapped to `public`. This
// changes no layout and no upstream code.
#include "common/event/event_loop.h"
#include "common/net/servertalk_server_connection.h"
#include "common/net/tcp_server.h"

#include <map>
#include <vector>

#define private public
#include "common/net/servertalk_server.h"
#undef private

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>

static std::unique_ptr<EQ::Net::ServertalkServer> g_server;
static int g_port;

static void Pump(int n)
{
	for (int i = 0; i < n; ++i) {
		EQ::EventLoop::Get().Process();
	}
}

static size_t LiveConnections()
{
	size_t n = g_server->m_unident_connections.size();
	for (auto &kv : g_server->m_ident_connections) {
		n += kv.second.size();
	}
	return n;
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	EQ::Net::ServertalkServerOptions opts;
	g_port = 30000 + (getpid() % 10000);
	opts.port = g_port;
	opts.credentials = "fuzz-credentials";
	g_server = std::make_unique<EQ::Net::ServertalkServer>();
	for (const char *type : {"World", "Zone", "UCS", "QueryServ", "Login", "Launcher"}) {
		g_server->OnConnectionIdentified(type, [](std::shared_ptr<EQ::Net::ServertalkServerConnection>) {});
		g_server->OnConnectionRemoved(type, [](std::shared_ptr<EQ::Net::ServertalkServerConnection>) {});
	}
	g_server->Listen(opts);
	Pump(2);
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0) {
		return 0;
	}
	sockaddr_in dst{};
	dst.sin_family = AF_INET;
	dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	dst.sin_port = htons(g_port);
	if (connect(s, (sockaddr *)&dst, sizeof(dst)) != 0) {
		close(s);
		return 0;
	}
	size_t off = 0;
	while (off < size) {
		ssize_t w = send(s, data + off, size - off, MSG_NOSIGNAL);
		if (w <= 0) {
			break;
		}
		off += (size_t)w;
		Pump(2);
	}
	Pump(6);
	// Half-close and wait for the server's EOF: that proves the server accepted this connection
	// and has torn down its socket, so a zero count below cannot just mean "not accepted yet".
	shutdown(s, SHUT_WR);
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	for (;;) {
		char buf[4096];
		ssize_t r = recv(s, buf, sizeof(buf), MSG_DONTWAIT);
		if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
			break;
		}
		if (r < 0) {
			Pump(1);
		}
		if (std::chrono::steady_clock::now() > deadline) {
			fprintf(stderr, "fuzz_servertalk: server never closed the connection\n");
			abort();
		}
	}
	close(s);
	// The server's uv_close callback (which calls ServertalkServer::ConnectionDisconnected) runs in
	// the same loop iteration that read our EOF; pump a little more for good measure.
	Pump(2);
	if (LiveConnections() != 0) {
		// Upstream leak, not a harness fault: when ProcessHandshake rejects the credentials (or the
		// credential read throws) it has already set m_identifier, so ConnectionDisconnected looks
		// in the identified map, misses, and the closed connection stays in m_unident_connections
		// forever. Its socket is closed (we saw the server's EOF) so it is inert; drop it here so
		// nothing from this input survives into the next one.
		g_server->m_unident_connections.clear();
		for (auto &kv : g_server->m_ident_connections) {
			kv.second.clear();
		}
	}
	return 0;
}
