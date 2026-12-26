#include "nautilus/config.hpp"

#ifdef ENABLE_LOGGING

#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>
#include <memory>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>
#include <sstream>
#include <string>

namespace nautilus::engine {

// An option of an earlier version is ignored, which must not go unnoticed. The warning appears once per process, so no
// other test may set this option.
TEST_CASE("A Removed Option Logs One Warning") {
	std::ostringstream log;
	const auto previous = spdlog::default_logger();
	spdlog::set_default_logger(
	    std::make_shared<spdlog::logger>("removed-options", std::make_shared<spdlog::sinks::ostream_sink_mt>(log)));
	Options options;
	options.setOption("tbc.immediates", false);
	for (int i = 0; i < 2; ++i) {
		const NautilusEngine engine(options);
	}
	spdlog::set_default_logger(previous);

	const std::string message = "The option 'tbc.immediates' was removed and is ignored";
	const auto first = log.str().find(message);
	REQUIRE(first != std::string::npos);
	CHECK(log.str().find(message, first + 1) == std::string::npos);
}

} // namespace nautilus::engine

#endif
