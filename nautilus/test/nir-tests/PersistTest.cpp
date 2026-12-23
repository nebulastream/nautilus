// Eligibility (docs/plans/nautilus-0.4/07-serialization.md §5, plan M5.3), self-contained export (13 §8.5, M5.4) and
// the summary of `inspectImage` (M5.5).
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Inspect.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Bundle.hpp"
#include <catch2/catch_all.hpp>
#include <memory>

using namespace nautilus;
using nir::Module;

namespace {

Module parseOk(const std::string& text) {
	auto r = nir::parse(text);
	std::string all;
	if (r.error) {
		all += r.error->str() + "\n";
	}
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

const char* const identity = R"(nir 1.0
module "m"
func export @f : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}
)";

bool has(const nir::EligibilityReport& report, const std::string& code) {
	for (const auto& issue : report.issues) {
		if (issue.code == code) {
			return true;
		}
	}
	return false;
}

} // namespace

TEST_CASE("a module without addresses is eligible", "[nir][eligibility]") {
	const auto report = nir::scanEligibility(parseOk(identity));
	REQUIRE(report.eligible());
	REQUIRE(report.reason().empty());
}

TEST_CASE("a raw pointer of any kind makes a module ineligible", "[nir][eligibility]") {
	const auto report = nir::scanEligibility(parseOk(R"(nir 1.0
module "m"
pointer #p0 = address local 0x1000 raw
func export @f : () -> ptr {
^b0:
  %0 = ptr.const #p0
  ret %0
}
)"));
	REQUIRE_FALSE(report.eligible());
	REQUIRE(has(report, "pointer.processLocal"));
	REQUIRE(report.reason() == "pointer.processLocal");
	REQUIRE(report.describe().find("#p0") != std::string::npos);
}

TEST_CASE("a named or build-id pointer, and a constant table, keep a module eligible", "[nir][eligibility]") {
	const auto report = nir::scanEligibility(parseOk(R"(nir 1.0
module "m"
pointer #p0 = address symbol "global_state"
pointer #p1 = address image "0123456789abcdef" + 0x2f40
data #d0 align 8 = x"0102030405060708"
func export @f : () -> ptr {
^b0:
  %0 = ptr.const #p0
  %1 = ptr.const #p1
  %2 = data.addr #d0
  ret %2
}
)"));
	REQUIRE(report.eligible());
}

TEST_CASE("constants: raw process values and encoded addresses are caught, audited values are the user's word",
          "[nir][eligibility]") {
	auto m = parseOk(identity);
	m.consts.intern(nir::TypeId::I64, nir::Provenance::Literal, 12345); // an ordinary literal
	REQUIRE(nir::scanEligibility(m).eligible());

	m.consts.intern(nir::TypeId::I64, nir::Provenance::RawProcessValue, 7);
	const auto raw = nir::scanEligibility(m);
	REQUIRE(has(raw, "constant.rawProcessValue"));

	if (process::canTestMappedAddresses()) {
		auto n = parseOk(identity);
		auto heap = std::make_unique<int64_t>(5);
		const auto address = reinterpret_cast<uint64_t>(heap.get());
		n.consts.intern(nir::TypeId::I64, nir::Provenance::Literal, address);
		REQUIRE(has(nir::scanEligibility(n), "constant.encodedAddress"));
		REQUIRE(nir::scanEligibility(n, {.encodedAddresses = false}).eligible());

		auto audited = parseOk(identity);
		audited.consts.intern(nir::TypeId::I64, nir::Provenance::AuditedInvariant, address);
		REQUIRE(nir::scanEligibility(audited).eligible());
	}
}

namespace {

const char* const exporterText = R"(nir 1.0
module "lib.math"
binding #b0 = "state" : void size 8 align 8
callee #c0 = internal @helper : (i64) -> i64
func export @hash : (i64) -> i64 {
^b0(%0: i64):
  %1 = bind.addr #b0
  %2 = call #c0(%0)
  ret %2
}
func @helper : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 7:i64
  ret %1
}
)";

std::string importerText(uint32_t bindingSize) {
	return R"(nir 1.0
module "app"
import #i0 = "lib.math" :: "hash" : (i64) -> i64
binding #b0 = "state" : void size )" +
	       std::to_string(bindingSize) + R"( align 8
callee #c0 = imported #i0 : (i64) -> i64
func export @run : (i64) -> i64 {
^b0(%0: i64):
  %1 = bind.addr #b0
  %2 = call #c0(%0)
  ret %2
}
)";
}

} // namespace

TEST_CASE("bundling copies the closure of the imports as internal functions", "[nir][bundle]") {
	const auto exporter = parseOk(exporterText);
	const auto importer = parseOk(importerText(8));
	passes::BundleExporter node;
	node.module = &exporter;
	const std::vector<const passes::BundleExporter*> exporters {&node};
	const auto bundled = passes::bundleImports(importer, exporters);

	REQUIRE(bundled.imports.empty());
	std::vector<std::string> names;
	for (const auto& f : bundled.functions) {
		names.emplace_back(bundled.name(f.nameId));
	}
	REQUIRE(names == std::vector<std::string> {"run", "lib.math::hash", "lib.math::helper"});
	REQUIRE(bundled.functions[0].visibility == static_cast<uint8_t>(nir::Visibility::Exported));
	REQUIRE(bundled.functions[1].visibility == static_cast<uint8_t>(nir::Visibility::Internal));
	// the runtime bindings are merged by name
	REQUIRE(bundled.bindings.size() == 1);
	for (const auto& c : bundled.callees) {
		REQUIRE(c.kind != static_cast<uint8_t>(nir::CalleeKind::Imported));
	}

	nir::VerifyOptions options;
	options.deserialized = true; // an image has no imports (13 §6.1, invariant 9)
	std::string problems;
	for (const auto& d : nir::verify(bundled, options)) {
		problems += d.str() + "\n";
	}
	INFO(problems);
	REQUIRE(problems.empty());

	// the canonical image of the bundle loads
	const auto image = nir::writeImage(nir::canonicalize(bundled));
	const auto loaded = nir::loadImage(image);
	REQUIRE(loaded.ok());
}

TEST_CASE("bundling keeps the intrinsics that the modules call apart", "[nir][bundle]") {
	const auto exporter = parseOk(R"(nir 1.0
module "lib.memory"
callee #c0 = intrinsic core.memmove : (ptr, ptr, i64) -> ptr
func export @move : (ptr, ptr) -> ptr {
^b0(%0: ptr, %1: ptr):
  %2 = call #c0(%0, %1, 8:i64) unwind caller
  ret %2
}
)");
	const auto importer = parseOk(R"(nir 1.0
module "app"
import #i0 = "lib.memory" :: "move" : (ptr, ptr) -> ptr
callee #c0 = intrinsic core.memcpy : (ptr, ptr, i64) -> ptr
callee #c1 = imported #i0 : (ptr, ptr) -> ptr
func export @run : (ptr, ptr) -> ptr {
^b0(%0: ptr, %1: ptr):
  %2 = call #c0(%0, %1, 8:i64) unwind caller
  %3 = call #c1(%0, %1) unwind caller
  ret %3
}
)");
	passes::BundleExporter node;
	node.module = &exporter;
	const auto bundled = passes::bundleImports(importer, std::vector<const passes::BundleExporter*> {&node});
	std::vector<std::string> intrinsics;
	for (const auto& c : bundled.callees) {
		if (c.kind == static_cast<uint8_t>(nir::CalleeKind::Intrinsic)) {
			intrinsics.emplace_back(bundled.name(bundled.extensions.at(c.target).nameId));
		}
	}
	REQUIRE(intrinsics == std::vector<std::string> {"core.memcpy@1", "core.memmove@1"});
}

TEST_CASE("bundling a name that two modules bind with different schemas fails", "[nir][bundle]") {
	const auto exporter = parseOk(exporterText);
	const auto importer = parseOk(importerText(16));
	passes::BundleExporter node;
	node.module = &exporter;
	const std::vector<const passes::BundleExporter*> exporters {&node};
	REQUIRE_THROWS_AS(passes::bundleImports(importer, exporters), passes::BundleError);
}

TEST_CASE("bundling takes a function once however often it is imported, and follows imports of exporters",
          "[nir][bundle]") {
	const auto leaf = parseOk(exporterText);
	const auto middle = parseOk(R"(nir 1.0
module "lib.mid"
import #i0 = "lib.math" :: "hash" : (i64) -> i64
callee #c0 = imported #i0 : (i64) -> i64
func export @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = call #c0(%1)
  ret %2
}
)");
	const auto importer = parseOk(R"(nir 1.0
module "app"
import #i0 = "lib.mid" :: "twice" : (i64) -> i64
callee #c0 = imported #i0 : (i64) -> i64
func export @run : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  ret %1
}
)");
	passes::BundleExporter leafNode, middleNode;
	leafNode.module = &leaf;
	middleNode.module = &middle;
	middleNode.imports = {&leafNode};
	const std::vector<const passes::BundleExporter*> exporters {&middleNode};
	const auto bundled = passes::bundleImports(importer, exporters);
	REQUIRE(bundled.imports.empty());
	// run, lib.mid::twice, lib.math::hash, lib.math::helper: one copy of hash for both calls
	REQUIRE(bundled.functions.size() == 4);
}

TEST_CASE("inspectImage summarizes the image without materializing it", "[nir][image][inspect]") {
	const auto local = nir::writeImage(nir::canonicalize(parseOk(R"(nir 1.0
module "m"
pointer #p0 = address local 0x1000 raw
pointer #p1 = address symbol "named"
binding #b0 = "state" : void size 8 align 8
func export @f : () -> ptr {
^b0:
  %0 = ptr.const #p0
  %1 = ptr.const #p1
  %2 = bind.addr #b0
  ret %0
}
)")));
	nir::InspectOptions options;
	options.summary = true;
	const auto text = nir::inspectImage(local, options);
	INFO(text);
	REQUIRE(text.find("pointers: 1 raw, 1 by name, 0 by build id") != std::string::npos);
	REQUIRE(text.find("process-local: yes") != std::string::npos);
	REQUIRE(text.find("bindings: 1") != std::string::npos);
	REQUIRE(text.find("imports: 0") != std::string::npos);

	const auto portable = nir::writeImage(nir::canonicalize(parseOk(identity)));
	REQUIRE(nir::inspectImage(portable, options).find("process-local: no") != std::string::npos);
	// without the option the output is what it was
	REQUIRE(nir::inspectImage(portable).find("process-local") == std::string::npos);
}
