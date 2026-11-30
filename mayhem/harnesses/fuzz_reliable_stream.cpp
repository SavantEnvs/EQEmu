// Fuzz the client-facing UDP session layer (common/net/reliable_stream_connection.cpp): every
// datagram a game client sends hits ReliableStreamConnectionManager's receive callback ->
// ProcessPacket -> ReliableStreamConnection::ProcessPacket (session request, CRC, XOR/zlib decode,
// combined / app-combined packets, fragments, sequencing and acks).
//
// ProcessPacket is private, so input is delivered the way a client does it: over a real loopback
// UDP socket to the manager's bound port, then the event loop is pumped so libuv reads it.
//
// Input: byte 0 selects one of three managers (server encode passes: none / zlib / zlib+XOR, the
// combinations the zone and world servers negotiate). The rest is a list of datagrams, each a
// 2-byte little-endian length followed by that many bytes.
//
// State: the managers live for the whole process, but no session outlives its input. Each input
// uses a fresh client socket (a new source port), every connection the manager creates is recorded
// in OnNewConnection, and at the end of the input each one is Close()d and the loop pumped until
// the manager has dropped it (the manager's map is the only other owner, so our weak_ptr expires
// exactly when it is erased). The managers tick at 1 kHz with connection_close_time = 0 so that
// teardown takes ~1-2 ms instead of the production 2 s linger.
#include "common/event/event_loop.h"
#include "common/net/reliable_stream_connection.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace EQ::Net;

static std::unique_ptr<ReliableStreamConnectionManager> g_mgr[3];
static int g_port[3];
// Connections opened during the current input (filled by OnNewConnection).
static std::vector<std::shared_ptr<ReliableStreamConnection>> g_new_conns;

static void Pump()
{
	for (int i = 0; i < 4; ++i) {
		EQ::EventLoop::Get().Process();
	}
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	const ReliableStreamEncodeType passes[3][2] = {
		{EncodeNone, EncodeNone},
		{EncodeCompression, EncodeNone},
		{EncodeCompression, EncodeXOR},
	};
	int base = 20000 + (getpid() % 4000) * 3;
	for (int i = 0; i < 3; ++i) {
		ReliableStreamConnectionManagerOptions opts;
		opts.port = base + i;
		opts.encode_passes[0] = passes[i][0];
		opts.encode_passes[1] = passes[i][1];
		opts.connect_stale_ms = 200;
		opts.stale_connection_ms = 1000;
		opts.connection_close_time = 0;
		opts.tic_rate_hertz = 1000.0;
		g_port[i] = opts.port;
		g_mgr[i] = std::make_unique<ReliableStreamConnectionManager>(opts);
		g_mgr[i]->OnNewConnection([](std::shared_ptr<ReliableStreamConnection> c) { g_new_conns.push_back(c); });
		g_mgr[i]->OnPacketRecv([](std::shared_ptr<ReliableStreamConnection> c, const Packet &p) {
			(void)p.ToString();
			if (p.Length() >= 2) {
				// The application layer reads the opcode first; mirror that.
				(void)p.GetUInt16(0);
			}
		});
	}
	Pump();
	return 0;
}

// Close every connection this input opened and pump until the managers have dropped all of them,
// so no session, timer or half-assembled fragment from this input survives into the next one.
static void TearDownSessions()
{
	std::vector<std::weak_ptr<ReliableStreamConnection>> pending;
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	for (;;) {
		Pump();
		// Late datagrams of this input may still open sessions while we pump; close those too.
		for (auto &c : g_new_conns) {
			c->Close();
			pending.push_back(c);
		}
		g_new_conns.clear();
		size_t alive = 0;
		for (auto &w : pending) {
			if (!w.expired()) {
				++alive;
			}
		}
		if (alive == 0) {
			return;
		}
		if (std::chrono::steady_clock::now() > deadline) {
			fprintf(stderr, "fuzz_reliable_stream: %zu session(s) not dropped after Close()\n", alive);
			abort();
		}
	}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size < 1) {
		return 0;
	}
	const int which = data[0] % 3;
	data++;
	size--;

	int s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0) {
		return 0;
	}
	sockaddr_in local{};
	local.sin_family = AF_INET;
	local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	local.sin_port = 0;
	bind(s, (sockaddr *)&local, sizeof(local));

	sockaddr_in dst{};
	dst.sin_family = AF_INET;
	dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	dst.sin_port = htons(g_port[which]);

	size_t off = 0;
	int sent = 0;
	while (off + 2 <= size) {
		size_t len = data[off] | (data[off + 1] << 8);
		off += 2;
		if (len > size - off) {
			len = size - off;
		}
		sendto(s, data + off, len, 0, (sockaddr *)&dst, sizeof(dst));
		off += len;
		if (++sent % 16 == 0) {
			Pump();
		}
	}
	TearDownSessions();
	close(s);
	return 0;
}
