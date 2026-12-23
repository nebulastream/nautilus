#pragma once

#include "nautilus/gpu/runtime.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include "runtime/Device.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nautilus::gpu {

/// The device part of a module: its kernels and the functions they call, in the form the emitters read. Every call is
/// an internal function or an intrinsic named by the extension table, none can unwind, and no division can trap.
struct DeviceProgram {
	nir::Module module;
	struct Kernel {
		std::string name;
		uint32_t function = 0;
		std::vector<runtime::Kernel::Param> params;
		uint32_t sharedBytes = 0;
		bool interleaves = false;
	};
	std::vector<Kernel> kernels;
};

/// The name of the intrinsic that an intrinsic callee of `module` calls, without its version; empty for another callee.
std::string_view intrinsicOf(const nir::Module& module, const nir::CalleeRecord& callee);

/// Raises a diagnostic of the plugin, `NAUT-G…`, as a GPUCompileError.
[[noreturn]] void deviceRuleViolated(std::string_view code, std::string_view function, const std::string& message);

/// The intrinsic behind every callee of `module`, or an empty name: an intrinsic callee by its name, an external one by
/// its address, which is how the tracer records them.
std::vector<std::string> intrinsicsOfCallees(const nir::Module& module, const engine::Options& options);

/// The kernels of a module and the functions they reach, checked against the rules of device code.
class DeviceCode {
public:
	/// `kernels` are function indices of `in`, which must outlive this object. Throws GPUCompileError if the code
	/// breaks a rule that holds on every device, or one of the device `kind`.
	DeviceCode(const nir::Module& in, std::vector<uint32_t> kernels, const std::vector<std::string>& intrinsics,
	           DeviceKind kind);

	/// The kernels and the functions they call (indices in `in`), callees before their callers.
	[[nodiscard]] const std::vector<uint32_t>& functions() const {
		return functions_;
	}
	[[nodiscard]] const std::vector<DeviceProgram::Kernel>& kernels() const {
		return kernels_;
	}

	/// The body of function `f` as device code: no call unwinds, no division traps, and every shared array has its
	/// place. `tables` has the tables of `in` and possibly more; callees are still those of `in`.
	[[nodiscard]] passes::MutableFunction lower(uint32_t f, nir::Module& tables) const;

	/// The device code as a module of its own, in canonical form.
	[[nodiscard]] DeviceProgram program() const;

private:
	void visit(uint32_t f, std::vector<char>& state);
	void check(uint32_t f, const passes::MInst& mi) const;
	void placeSharedMemory();
	std::string where(uint32_t f, const passes::MInst& mi) const;

	const nir::Module& in_;
	const std::vector<std::string>& intrinsics_;
	DeviceKind kind_;
	std::vector<uint32_t> functions_;
	std::vector<DeviceProgram::Kernel> kernels_; ///< `function` is an index in `in`
	/// Offset of a shared array in the shared memory of the block, by the function and the uid of its call.
	std::map<std::pair<uint32_t, uint32_t>, uint32_t> sharedOffsets_;
};

} // namespace nautilus::gpu
