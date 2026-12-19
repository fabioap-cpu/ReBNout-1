#pragma once
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <map>

// Offline generator. Reference shaders are reserved for bytecode comparison
// by the caller. No replay or capture is needed to generate a known stage.
struct VertexVariant {
    const char* material;
    const char* inputs;
    bool quad = false;
};

inline const auto& BurnoutVertexVariants() {
    static const auto definitions = [] {
        std::map<std::string,VertexVariant> variants = {
            {"1ac61c845742662f", {"WORLD", "FLOAT_NORMAL HAS_COLOUR HAS_UV", true}},
            {"78e162672c59a365", {"WORLD", "FLOAT_NORMAL HAS_COLOUR HAS_UV"}},
            {"c62d8e19fb741cc1", {"WORLD", "HAS_COLOUR HAS_UV"}},
            {"7d1c521880f886b1", {"SCREEN", "HAS_COLOUR HAS_UV", true}},
            {"ac85a769ebe7c9cc", {"SCREEN", "HAS_COLOUR HAS_UV"}},
            {"c72fb4c121300abd", {"PULSE", "HAS_COLOUR HAS_UV"}},
            {"fc5bdf24c7961e80", {"MATERIAL", "HAS_UV"}},
            {"ea4a3181923ebe60", {"DEPTH_FADE", "HAS_COLOUR"}},
            {"ba8e666d9db8ca44", {"SOLID", ""}},
            {"8ac1274d364649ec", {"MATERIAL", "PACKED_NORMAL HAS_UV MORPH_INPUT"}},
            {"670f15ab933753e8", {"OPACITY", "HAS_UV"}},
            {"a8ac86f9c503d765", {"SCROLL", "HAS_COLOUR HAS_UV"}},
            {"d85254680935719a", {"COLOUR", "HAS_COLOUR HAS_UV"}},
            {"b142b0bf736e5f18", {"LAMBERT", "PACKED_NORMAL HAS_UV"}},
            {"32fad479756827dc", {"BODY", "PACKED_NORMAL HAS_UV MORPH_INPUT"}},
            {"a34866b637ed8041", {"BODY MORPH", "PACKED_NORMAL HAS_UV MORPH_INPUT"}},
            {"1c05ba856c4327c1", {"BODY MORPH RADIAL", "PACKED_NORMAL HAS_UV MORPH_INPUT"}},
            {"c7dedcbbe8d08b61", {"GLOSS", "PACKED_NORMAL HAS_COLOUR HAS_UV"}},
            {"12009458f8cfd63c", {"GLOSS SPHERE", "PACKED_NORMAL HAS_COLOUR"}},
        };
        static constexpr const char* worldMeshes[] = {
            "01a7ffeda038ff3b", "81caaf6e3b0c5875", "8d79080c76bbfc50",
            "1ecf45230d489993", "8edaa245ad085743", "7798308a9c663e91", "2cf9c62d820facd4",
            "08c908686f876d9d", "211589e74f1e39cc", "27b5ac003bb04452",
            "2a6fc11689ef8b52", "2c75fa0927aff48d", "2fcd0ef203ee1b20",
            "350a7a380a8703f7", "674b471d6a4bd94e", "b3facaae1be2aac7", "ee67fc317fb7d7ba"
        };
        for (auto key : worldMeshes)
            variants.emplace(key, VertexVariant{"WORLD", "PACKED_NORMAL HAS_COLOUR HAS_UV"});
        return variants;
    }();
    return definitions;
}

inline std::string BurnoutVertexSource(const std::string& id, const std::string& = {}) {
    const auto& variants = BurnoutVertexVariants();
    auto match = variants.find(id);
    if (match == variants.end()) return {};
    auto config = match->second;
    static const std::string body = [] {
        std::ifstream input("../../../../sdk/runtime/gpu/burnout/Vertex.hlsl", std::ios::binary);
        if (!input) throw std::runtime_error("Missing Vertex.hlsl");
        std::string source(std::istreambuf_iterator<char>(input), {});
        // QuadHlsl inserts the edge correction after literal LF-terminated lines.
        std::erase(source, '\r');
        return source;
    }();
    std::string flags;
    std::istringstream names(std::string(config.material) + " " + config.inputs);
    for (std::string name; names >> name;) flags += "#define " + name + " 1\n";
    return flags + body;
}
