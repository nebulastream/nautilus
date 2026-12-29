// Runs each case of plugins/lint/test/real-headers/noreturn-in-traced-branch.cpp directly and compiled (mlir) with
// valid data, each in a child process. Prints one line per case and mode: the result, or how it ended.
#include NORETURN_CASES // the case file of nautilus-noreturn-in-traced-branch
#include <csignal>
#include <cstdio>
#include <cstring>
#include <functional>
#include <nautilus/Engine.hpp>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

using namespace nautilus;
using namespace nautilus::lint::test;

template <typename Fn, typename... Args>
void run(const char* name, Fn fn, Args... args) {
	for (bool compile : {false, true}) {
		fflush(stdout);
		int fds[2];
		pipe(fds);
		pid_t pid = fork();
		if (pid == 0) {
			close(fds[0]);
			std::string r;
			try {
				engine::Options options;
				options.setOption("engine.Compilation", compile);
				if (compile)
					options.setOption("engine.backend", std::string("mlir"));
				engine::NautilusEngine engine(options);
				auto f = engine.registerFunction(fn);
				r = std::to_string(f(args...));
			} catch (const std::exception& e) {
				r = std::string("EXCEPTION: ") + e.what();
			}
			write(fds[1], r.data(), r.size());
			_exit(0);
		}
		close(fds[1]);
		char buf[512] = {};
		ssize_t n = read(fds[0], buf, sizeof(buf) - 1);
		close(fds[0]);
		int status = 0;
		waitpid(pid, &status, 0);
		std::string r = n > 0 ? std::string(buf, n) : "";
		if (WIFSIGNALED(status))
			r = std::string("CRASH: ") + strsignal(WTERMSIG(status));
		else if (WIFEXITED(status) && WEXITSTATUS(status) != 0)
			r = "EXIT " + std::to_string(WEXITSTATUS(status));
		std::printf("%-36s %-9s %s\n", name, compile ? "compiled" : "direct", r.substr(0, 90).c_str());
	}
}

int main() {
	run("assertTraced [WARN]", assertTraced, int64_t {5});
	run("assertPlain", std::function<val<int64_t>(val<int64_t>)>([](val<int64_t> x) { return assertPlain(x, 3); }), int64_t {5});
	run("abortOnTracedCondition [WARN]", abortOnTracedCondition, int64_t {5});
	run("throwOnTracedCondition [WARN]", throwOnTracedCondition, int64_t {5});
	run("throwInsideInvoke", throwInsideInvoke, int64_t {5});
	run("throwOnPlainCondition", std::function<val<int64_t>(val<int64_t>)>([](val<int64_t> x) { return throwOnPlainCondition(x, true); }), int64_t {5});
	run("throwOnPlainConditionInTracedLoop", std::function<val<int64_t>(val<int64_t>)>([](val<int64_t> n) { return throwOnPlainConditionInTracedLoop(n, true); }), int64_t {5});
	run("exitInTracedLoop [WARN]", exitInTracedLoop, int64_t {5});
	run("clampOnVals [WARN]", clampOnVals, int64_t {5});
	run("clampInsideInvoke", clampInsideInvoke, int64_t {5});
	run("callsCheckPositive [WARN]", callsCheckPositive, int64_t {5});
}
