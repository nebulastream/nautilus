// Runs every case in plain C++ (reference), directly with val (engine.Compilation=false) and compiled by every
// backend, for all four values of the static flags S1, S2 and all inputs. Each mode runs in a child process, so a
// crash or a hang in one mode is a result, not the end of the run. Prints one JSON line per case and flag value.
//
// Usage: bool-difftest [--shard i/n] [--filter substring] [--modes direct,mlir,...] [--timeout seconds]
#include "Handwritten.hpp"
#include "HostSources.hpp"
#include "HostObjects.hpp"
#include "HostControlFlow.hpp"
#include "HostState.hpp"
#include "Registry.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <nautilus/Engine.hpp>
#include <nautilus/config.hpp>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#define BDT_HAND_ENTRY(fn) BDT_ENTRY(bdt::hand, fn),
#define BDT_HOST_ENTRY(fn) BDT_ENTRY(bdt::host, fn),
#define BDT_SOURCES_ENTRY(fn) BDT_ENTRY(bdt::sources, fn),
#define BDT_OBJECTS_ENTRY(fn) BDT_ENTRY(bdt::objects, fn),
#define BDT_CONTROLFLOW_ENTRY(fn) BDT_ENTRY(bdt::controlflow, fn),

/// Defined by the generated cases (gen.py), if they are built in
__attribute__((weak)) void addGeneratedCases(std::vector<Case>&) {
}

static std::vector<Case> allCases() {
	std::vector<Case> cases {BDT_HANDWRITTEN_CASES(BDT_HAND_ENTRY) BDT_HOST_STATE_CASES(BDT_HOST_ENTRY)
	                             BDT_HOST_SOURCES_CASES(BDT_SOURCES_ENTRY) BDT_HOST_OBJECTS_CASES(BDT_OBJECTS_ENTRY)
	                                 BDT_HOST_CONTROLFLOW_CASES(BDT_CONTROLFLOW_ENTRY)};
	addGeneratedCases(cases);
	return cases;
}

static constexpr int64_t INPUTS[] = {-2, -1, 0, 1, 2};
static constexpr int64_t OUT_INIT[8] = {0, 1, 0, 1, 0, 1, 0, 1};

/// "ret|o0,o1,...,o7" for each input pair, separated by spaces
template <class Run>
static std::string runAll(Run&& run) {
	std::ostringstream s;
	for (int64_t a : INPUTS) {
		for (int64_t b : INPUTS) {
			int64_t out[8];
			std::memcpy(out, OUT_INIT, sizeof(out));
			int64_t ret = run(a, b, out);
			s << ret << '|';
			for (int i = 0; i < 8; ++i) {
				s << out[i] << (i < 7 ? "," : " ");
			}
		}
	}
	return s.str();
}

/// Runs the traced function in a child process; returns its output or CRASH/TIMEOUT/EXCEPTION
static std::string runInChild(TracedFn fn, const std::string& mode, int timeoutSeconds) {
	int pipeFd[2];
	if (pipe(pipeFd) != 0) {
		return "HARNESS:pipe";
	}
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		close(pipeFd[0]);
		std::string result;
		try {
			nautilus::engine::Options options;
			options.setOption("engine.Compilation", mode != "direct");
			/// BDT_OPTIONS="name=value,...": more options (true/false as bool, digits as int, else a string)
			if (const char* extra = std::getenv("BDT_OPTIONS")) {
				std::stringstream list(extra);
				for (std::string item; std::getline(list, item, ',');) {
					const auto eq = item.find('=');
					if (eq == std::string::npos)
						continue;
					const std::string name = item.substr(0, eq), value = item.substr(eq + 1);
					if (value == "true" || value == "false")
						options.setOption(name, value == "true");
					else if (!value.empty() && std::all_of(value.begin(), value.end(), ::isdigit))
						options.setOption(name, std::stoi(value));
					else
						options.setOption(name, value);
				}
			}
			if (mode != "direct") {
				options.setOption("engine.backend", mode);
			}
			auto engine = nautilus::engine::NautilusEngine(options);
			auto compiled = engine.registerFunction(fn);
			result = runAll([&](int64_t a, int64_t b, int64_t* out) { return compiled(a, b, out); });
		} catch (const std::exception& e) {
			result = std::string("EXCEPTION:") + e.what();
		} catch (...) {
			result = "EXCEPTION:unknown";
		}
		size_t written = 0;
		while (written < result.size()) {
			ssize_t n = write(pipeFd[1], result.data() + written, result.size() - written);
			if (n <= 0) {
				break;
			}
			written += static_cast<size_t>(n);
		}
		_exit(0);
	}
	close(pipeFd[1]);
	std::string result;
	char buffer[4096];
	bool timedOut = false;
	for (;;) {
		pollfd p {pipeFd[0], POLLIN, 0};
		int ready = poll(&p, 1, timeoutSeconds * 1000);
		if (ready == 0) {
			timedOut = true;
			kill(pid, SIGKILL);
			break;
		}
		ssize_t n = read(pipeFd[0], buffer, sizeof(buffer));
		if (n <= 0) {
			break;
		}
		result.append(buffer, static_cast<size_t>(n));
	}
	close(pipeFd[0]);
	int status = 0;
	waitpid(pid, &status, 0);
	if (timedOut) {
		return "TIMEOUT";
	}
	if (WIFSIGNALED(status)) {
		return "CRASH:" + std::string(strsignal(WTERMSIG(status)));
	}
	if (result.size() > 300 && result.rfind("EXCEPTION:", 0) == 0) {
		result.resize(300);
	}
	return result;
}

static std::string jsonEscape(const std::string& s) {
	std::string r;
	for (char c : s) {
		if (c == '"' || c == '\\') {
			r += '\\';
			r += c;
		} else if (c == '\n') {
			r += "\\n";
		} else if (static_cast<unsigned char>(c) >= 0x20) {
			r += c;
		}
	}
	return r;
}

int main(int argc, char** argv) {
	int shard = 0, shards = 1, timeoutSeconds = 60;
	std::string filter;
	std::vector<std::string> modes {"direct", "mlir", "cpp", "bc", "tbc", "asmjit"};
	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--shard" && i + 1 < argc) {
			std::sscanf(argv[++i], "%d/%d", &shard, &shards);
		} else if (arg == "--filter" && i + 1 < argc) {
			filter = argv[++i];
		} else if (arg == "--timeout" && i + 1 < argc) {
			timeoutSeconds = std::stoi(argv[++i]);
		} else if (arg == "--modes" && i + 1 < argc) {
			modes.clear();
			std::stringstream list(argv[++i]);
			for (std::string m; std::getline(list, m, ',');) {
				modes.push_back(m);
			}
		}
	}
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	const char* shortCircuit = "on";
#else
	const char* shortCircuit = "off";
#endif
	auto cases = allCases();
	for (size_t index = 0; index < cases.size(); ++index) {
		if (static_cast<int>(index % shards) != shard) {
			continue;
		}
		const auto& c = cases[index];
		if (!filter.empty() && c.name.find(filter) == std::string::npos) {
			continue;
		}
		for (int flags = 0; flags < 4; ++flags) {
			std::string reference = runAll([&](int64_t a, int64_t b, int64_t* out) { return c.ref[flags](a, b, out); });
			std::printf("{\"case\":\"%s\",\"S1\":%d,\"S2\":%d,\"shortCircuit\":\"%s\",\"hostOpt\":\"%s\",\"reference\":\"%s\"",
			            c.name.c_str(), flags >> 1, flags & 1, shortCircuit, BDT_HOST_OPT, reference.c_str());
			for (const auto& mode : modes) {
				std::string result = runInChild(c.traced[flags], mode, timeoutSeconds);
				std::printf(",\"%s\":\"%s\"", mode.c_str(), jsonEscape(result).c_str());
			}
			std::printf("}\n");
			std::fflush(stdout);
		}
	}
}
