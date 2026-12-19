#pragma once
#include <cstdlib>
#include <cstring>

namespace burnout {
// Only the native target enables these options without a launcher.
// Explicit values still allow comparison with the compatibility path.
inline bool NativeOption(const char* name) {
    const char* value = std::getenv(name);
#if defined(BO2_NATIVE_RENDERER)
    if (!value) return true;
#endif
    return value && std::strcmp(value, "1") == 0;
}
}
