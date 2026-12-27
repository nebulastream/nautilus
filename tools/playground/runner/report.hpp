// What a compile reports besides its stages, for the driver (driver.cpp) and the tool mode (tool.cpp): the functions
// with their signatures, the statistics and the explanation. Uses internal headers of nautilus.
#pragma once

#include "manifest.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <cstdint>
#include <cstdio>
#include <nautilus/CompilationStatistics.hpp>
#include <nautilus/Engine.hpp>
#include <nautilus/ModuleExplanation.hpp>
#include <nautilus/ModuleImage.hpp>
#include <string>
#include <variant>
#include <vector>

namespace playground {

/// The statistics as JSON values: counters are numbers, timings (milliseconds) keep sub-ms precision, text stays text.
inline std::vector<StatEntry> encodeStatistics(const nautilus::compiler::CompilationStatistics* statistics) {
	std::vector<StatEntry> entries;
	if (statistics == nullptr) {
		return entries;
	}
	for (const auto& [key, value] : *statistics) {
		StatEntry entry;
		entry.key = key;
		if (const auto* counter = std::get_if<int64_t>(&value)) {
			entry.type = "counter";
			entry.valueJson = std::to_string(*counter);
		} else if (const auto* duration = std::get_if<double>(&value)) {
			entry.type = "duration";
			char buf[32];
			std::snprintf(buf, sizeof(buf), "%.6g", *duration);
			entry.valueJson = buf;
		} else {
			entry.type = "text";
			entry.valueJson = "\"" + jsonEscape(std::get<std::string>(value)) + "\"";
		}
		entries.push_back(std::move(entry));
	}
	return entries;
}

/// The functions of the module with their signatures, which is what a caller needs to know to call one.
inline std::string functionsJson(const nautilus::engine::CompiledModule& compiled) {
	const auto persistence = compiled.getState()->persistence;
	if (persistence == nullptr || persistence->module == nullptr) {
		return "[]";
	}
	std::string out;
	for (const auto& f : nautilus::inspectModule(nautilus::persist::writeModule(*persistence->module, {})).functions) {
		out += std::string(out.empty() ? "" : ",") + "{\"name\":\"" + jsonEscape(f.name) + "\",\"signature\":\"" +
		       jsonEscape(f.signatureText) + "\",\"exported\":" + (f.exported ? "true" : "false") + "}";
	}
	return "[" + out + "]";
}

inline CompileReport reportOf(const nautilus::engine::CompiledModule& compiled) {
	return {encodeStatistics(compiled.getStatistics().get()), functionsJson(compiled), compiled.explain().toString()};
}

} // namespace playground
