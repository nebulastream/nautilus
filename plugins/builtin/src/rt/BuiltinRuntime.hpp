#pragma once

/// The library `nautilus-builtin-rt`: the functions of the `builtin` plugin that compiled code calls because no backend
/// has instructions for them. They are apart from the rest of the plugin so that code compiled ahead of time finds them
/// without `nautilus` (docs/plans/nautilus-0.4/21-aot.md §4.5); the plugin itself links the library as well.

namespace nautilus::builtin::detail {

struct int128_data;

extern "C" {

// D10 (06 §4): a division or remainder by zero, and the minimum divided by -1, throw ArithmeticException like the
// checked `div`/`rem` of the core, instead of the trap or the undefined behavior of the C++ operator.
void nautilus_builtin_rt_i128_div(int128_data* out, const int128_data* a, const int128_data* b);
void nautilus_builtin_rt_i128_rem(int128_data* out, const int128_data* a, const int128_data* b);

} // extern "C"

} // namespace nautilus::builtin::detail
