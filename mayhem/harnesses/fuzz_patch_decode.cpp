// Fuzz the per-client-version struct decoders (common/patches/{titanium,sof,sod,uf,rof,rof2}.cpp):
// every application packet a client sends is translated from its wire struct to the server's
// struct by the StructStrategy of the patch its stream was identified as.
//
// Path (the public one the servers use): RegisterAllPatches(EQStreamIdentifier) loads the shipped
// utils/patches/patch_*.conf opcode tables; a stream is added to the identifier, which hands back
// an EQStreamProxy for the matched patch; EQStreamProxy::PopPacket() maps the wire opcode to the
// emu opcode (that patch's opcode manager) and runs the decoder. The stream below the proxy is a
// stand-in for the UDP layer (fuzzed separately by fuzz_reliable_stream): it delivers the
// fuzzer's packets and matches whichever patch signature byte 0 selects.
//
// Input: byte 0 picks the signature (6 patches x world/zone), then packets of
// [u16 wire opcode LE][u16 length LE][payload].
//
// State: the identifier, its patches and opcode tables are built once and only read afterwards;
// each input gets its own stream and proxy, deleted at the end.
#include "common/eq_packet.h"
#include "common/eq_stream_ident.h"
#include "common/eq_stream_intf.h"
#include "common/eqemu_logsys.h"
#include "common/opcodemgr.h"
#include "common/path_manager.h"
#include "common/patches/patches.h"

#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <unistd.h>

// The patch encoders pull in common/shareddb.cpp, which dynamic_casts to zone's `Client`; zone is
// not linked here, so supply that class's RTTI. No object of this type ever exists, so every such
// cast in common fails exactly as it would for a non-Client object.
class Client {
public:
	virtual ~Client();
};
Client::~Client() {}

namespace {

class FuzzStream : public EQStreamInterface {
public:
	FuzzStream(int want) : m_want(want) {}
	std::deque<std::pair<uint16, std::string>> packets;

	void QueuePacket(const EQApplicationPacket *, bool) override {}
	void FastQueuePacket(EQApplicationPacket **p, bool) override { delete *p; *p = nullptr; }
	EQApplicationPacket *PopPacket() override
	{
		if (packets.empty()) {
			return nullptr;
		}
		auto pk = std::move(packets.front());
		packets.pop_front();
		EmuOpcode emu = (m_opm && *m_opm) ? (*m_opm)->EQToEmu(pk.first) : OP_Unknown;
		return new EQApplicationPacket(emu, reinterpret_cast<const unsigned char *>(pk.second.data()), pk.second.size());
	}
	void Close() override {}
	void ReleaseFromUse() override {}
	void RemoveData() override {}
	std::string GetRemoteAddr() const override { return "127.0.0.1"; }
	uint32 GetRemoteIP() const override { return 0x0100007f; }
	uint16 GetRemotePort() const override { return 0; }
	bool CheckState(EQStreamState state) override { return state == ESTABLISHED; }
	std::string Describe() const override { return "fuzz"; }
	MatchState CheckSignature(const Signature *) override { return m_seen++ == m_want ? MatchSuccessful : MatchFailed; }
	EQStreamState GetState() override { return ESTABLISHED; }
	void SetOpcodeManager(OpcodeManager **opm) override { m_opm = opm; }
	OpcodeManager *GetOpcodeManager() const override { return m_opm ? *m_opm : nullptr; }
	Stats GetStats() const override { return Stats{}; }
	void ResetStats() override {}
	EQStreamManagerInterface *GetManager() const override { return nullptr; }

private:
	int m_want;
	int m_seen = 0;
	OpcodeManager **m_opm = nullptr;
};

EQStreamIdentifier *g_ident;

} // namespace

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	EQEmuLogSys::Instance()->LoadLogSettingsDefaults();
	// Point the path manager at the opcode tables shipped beside the binary (/mayhem/utils/patches)
	// via a minimal eqemu_config.json in a private scratch dir (PathManager reads it from cwd).
	char exe[PATH_MAX] = {0};
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	std::string root = n > 0 ? std::filesystem::path(std::string(exe, n)).parent_path().string() : std::string(".");
	const char *tmp = getenv("TMPDIR");
	std::string dir = std::string(tmp && *tmp ? tmp : "/tmp") + "/eqemu-fuzz-XXXXXX";
	if (!mkdtemp(&dir[0])) {
		abort();
	}
	FILE *f = fopen((dir + "/eqemu_config.json").c_str(), "w");
	if (!f) {
		abort();
	}
	fprintf(f, "{\"server\":{\"directories\":{\"patches\":\"%s/utils/patches/\",\"opcodes\":\"%s/utils/patches/\"}}}\n",
		root.c_str(), root.c_str());
	fclose(f);
	const auto cwd = std::filesystem::current_path();
	if (chdir(dir.c_str()) != 0) {
		abort();
	}
	PathManager::Instance()->Init();
	g_ident = new EQStreamIdentifier();
	RegisterAllPatches(*g_ident); // loads every patch's opcode table now, relative to dir
	// Back to the caller's cwd so the engine's relative corpus/artifact paths keep working.
	std::filesystem::current_path(cwd);
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size < 1) {
		return 0;
	}
	auto stream = std::make_shared<FuzzStream>(data[0] % 12);
	size_t off = 1;
	while (off + 4 <= size) {
		uint16 op = data[off] | (data[off + 1] << 8);
		size_t len = data[off + 2] | (data[off + 3] << 8);
		off += 4;
		if (len > size - off) {
			len = size - off;
		}
		stream->packets.emplace_back(op, std::string(reinterpret_cast<const char *>(data + off), len));
		off += len;
	}
	g_ident->AddStream(stream);
	stream.reset();
	g_ident->Process();
	EQStreamInterface *proxy = g_ident->PopIdentified();
	if (!proxy) {
		return 0;
	}
	while (EQApplicationPacket *p = proxy->PopPacket()) {
		delete p;
	}
	delete proxy;
	return 0;
}
