#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

// The CMake build derives these edits from its own translation of the
// European XBE. The install needs neither Python nor the translated sources.
namespace app::bo2_geometry {
struct Edit {
    size_t position, removed;
    std::string_view replacement;
};
struct Partition {
    unsigned number;
    std::string_view input, output, marker;
    std::vector<Edit> edits;
    std::string name() const { return "x86_recomp." + std::to_string(number); }
};
inline const Partition plan[] = {
#include "bo2_geometry.inc"
};
static_assert(std::size(plan) == 5);

inline bool NativeObject(const std::string& name) {
    for (const auto& part : plan)
        if (part.name() == name) return true;
    return false;
}

inline bool Read(const std::filesystem::path& path, std::string& bytes) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() <= 0 || file.tellg() > 128 * 1024 * 1024) return false;
    bytes.resize(size_t(file.tellg()));
    file.seekg(0);
    return bool(file.read(bytes.data(), bytes.size()));
}

// A generic DLL can have a valid date and XBE stamp. Each transformed
// partition exports a different name tied to its exact generated code.
inline bool Matches(const std::filesystem::path& path) {
    std::string image;
    if (!Read(path, image)) return false;
    for (const auto& part : plan)
        if (image.find(part.marker) == std::string::npos) return false;
    return true;
}

template<class Digest>
bool Prepare(const std::filesystem::path& directory, Digest sha1) {
    for (const auto& part : plan) {
        auto path = directory / (part.name() + ".cpp");
        std::string text;
        if (!Read(path, text)) return false;
        std::erase(text, '\r');
        auto digest = [&] { return sha1(std::vector<uint8_t>(text.begin(), text.end())); };
        const auto initial = digest();
        if (initial == part.output) continue;
        if (initial != part.input) return false;
        size_t limit = text.size();
        for (const auto& edit : part.edits) {
            if (edit.position > limit || edit.removed > limit - edit.position) return false;
            text.replace(edit.position, edit.removed, edit.replacement);
            limit = edit.position;
        }
        if (digest() != part.output) return false;
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), text.size());
        out.close();
        if (!out) return false;
    }
    return true;
}
}  // namespace app::bo2_geometry
