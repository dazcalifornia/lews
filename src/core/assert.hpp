#pragma once

#include "core/log.hpp"

#include <cstdlib>

// ---------------------------------------------------------------------------
// LEWS_ASSERT(cond, msg)
// ---------------------------------------------------------------------------
// Debug-only invariant check. On failure it logs the condition, a message, and
// the source location, then aborts. Compiles to nothing when NDEBUG is set, so
// release builds pay zero cost. Use it for "this must never happen" invariants,
// not for recoverable runtime errors (those should log::error and degrade).

#ifdef NDEBUG
  #define LEWS_ASSERT(cond, msg) ((void)0)
#else
  #define LEWS_ASSERT(cond, msg)                                           \
      do {                                                                 \
          if (!(cond)) {                                                   \
              ::lews::log::error("assert failed: (%s) — %s  [%s:%d]",      \
                                 #cond, (msg), __FILE__, __LINE__);        \
              std::abort();                                                \
          }                                                                \
      } while (0)
#endif
