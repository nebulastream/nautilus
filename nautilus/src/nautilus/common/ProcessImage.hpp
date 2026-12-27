#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

/// What the nautilus library needs to know about the address space of its process
/// (docs/plans/nautilus-0.4/07-serialization.md §3, §5): where an address lies in a loaded ELF object, and whether a
/// number can be an address at all.
namespace nautilus::process {

/// An address as the identity of a loaded ELF object and an offset in it: pointers of mode 2.
struct ElfLocation {
	/// The GNU build id of the object, as lowercase hex.
	std::string buildId;
	/// The distance from the load bias of the object.
	uint64_t offset;
};

/// The location of @p address in a loaded ELF object that has a GNU build id and maps the address in a `PT_LOAD`
/// segment. Nothing for an address on the heap or the stack, in an object without a build id, and on platforms that are
/// not ELF.
std::optional<ElfLocation> locateInElf(const void* address);

/// The address of @p offset in the loaded object with @p buildId, or null if no such object is loaded or the offset is
/// outside its segments.
void* resolveInElf(std::string_view buildId, uint64_t offset);

/// Identifies the code of this process that a trace can come from, so that a process of another build of it has another
/// identity: the main executable, the object with this library and every loaded object whose dynamic symbols name
/// Nautilus, which one with traced functions has to (on macOS every loaded object that is not part of the system). An
/// object counts with its GNU build id (the UUID on macOS), or with the content of its read-only segments if it has
/// none. Loading another such object changes the identity. Nothing where that cannot be told. Cheap while no object is
/// loaded or unloaded.
std::optional<std::string> tracedCodeIdentity();

/// Whether the page of @p address is mapped in this process (`mincore`). Used to recognise integers that are addresses.
/// False on platforms without it, where the check is not available (`canTestMappedAddresses`).
bool isMapped(uint64_t address);

/// Whether `isMapped` can answer on this platform.
bool canTestMappedAddresses();

} // namespace nautilus::process
