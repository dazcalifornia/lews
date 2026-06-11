#pragma once

#include <cstddef>
#include <cstdint>

// ---------------------------------------------------------------------------
// Core scalar aliases
// ---------------------------------------------------------------------------
// Short, fixed-width names used across the engine. Keeping them in one place
// means a single spot to reason about sizes when we start serializing data
// (save/load, Phase 3) or talking to the GPU.

namespace lews {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

using usize = std::size_t;

using f32 = float;
using f64 = double;

}  // namespace lews
