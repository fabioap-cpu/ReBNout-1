#pragma once
#include <cstdint>
#include <string>

namespace gpu::burnout {
// Identifiers select a material. The shader itself only uses the material
// family, texture bindings, blend operations and coordinate convention.
enum Family { Surface, Shadow, SoftShadow, NoShadow, Composite, Reflection, Tinted, BrightTint, Edge, Specular };
enum Operation { None, Vertex = 2, Texture, Multiply, Twice, FourTimes, Add };
enum Binding { Untextured, ColourMap, RenderTarget, WideGlow, ScreenImage };
enum Feature : unsigned { Cutout=1, AlphaTest=2, CubeMap=4, Projected=8, Quad=16 };
constexpr std::uint64_t MaterialKey(const char* id) {
    std::uint64_t value = 0;
    for (int i = 0; i < 16; ++i) {
        const auto digit = id[i];
        value = value * 16 + (digit >= 'a' ? digit - 'a' + 10 : digit - '0');
    }
    return value;
}

struct Material {
    const char* id;
    Family family;
    Binding binding;
    Operation colour, opacity;
    unsigned features;
    std::uint64_t key = MaterialKey(id);
};
inline constexpr Material materials[] = {
    {"05842a7d0dfe6a99", Tinted, ColourMap, None, None, 0},
    {"07a8aa7832e188ee", Surface, ColourMap, Twice, Twice, Cutout | Projected},
    {"0f71d180cfc5309a", Surface, ColourMap, Twice, Multiply, CubeMap | Projected},
    {"10ae268d39b1fbcf", Surface, Untextured, Vertex, Vertex, Projected},
    {"14f8b02ded7e94bb", Surface, ColourMap, Twice, Vertex, Projected},
    {"17c92e0c84d97435", Surface, Untextured, Vertex, Vertex, 0},
    {"20bb96ba9c073490", Reflection, ColourMap, None, None, Cutout | CubeMap},
    {"20f0156ba7e638de", Surface, Untextured, Vertex, Vertex, Quad},
    {"240ff1941ba3de60", Surface, ColourMap, Twice, FourTimes, Projected},
    {"374e8bf98762844e", Surface, ColourMap, Multiply, Multiply, 0},
    {"3f5bf5aa0c16f183", Surface, ColourMap, Twice, Multiply, Cutout},
    {"43014b70b5dcf832", BrightTint, ColourMap, None, None, 0},
    {"450759129cbf7d8b", Surface, ColourMap, Twice, Texture, Projected},
    {"46756360931b4544", Reflection, ColourMap, None, None, 0},
    {"475ac585ed7da951", Surface, Untextured, Vertex, Vertex, 0},
    {"48cfeb3c0118c684", Composite, ScreenImage, Texture, Vertex, Quad},
    {"4c69c0263cf366a9", Surface, ColourMap, Multiply, Multiply, Cutout},
    {"5097a0dd0b01836c", Surface, Untextured, Vertex, Vertex, 0},
    {"50f7153ea05ac6c9", Reflection, Untextured, None, None, 0},
    {"54c79bad1f8ab90c", Surface, ColourMap, Multiply, Multiply, Quad},
    {"0907a8f3d8fe89c4", SoftShadow, RenderTarget, Multiply, Multiply, Cutout},
    {"a515656b28830010", NoShadow, RenderTarget, Multiply, Multiply, Cutout},
    {"56ca0ed0e8ca92a2", Shadow, RenderTarget, Multiply, Multiply, Cutout},
    {"5903df5e2a925585", Surface, Untextured, Vertex, Vertex, Cutout | Quad},
    {"5d4df0ca125f8b97", Surface, ColourMap, Multiply, Twice, Cutout | AlphaTest},
    {"5fc31dec9bf9f890", Surface, ColourMap, Add, Multiply, 0},
    {"6fea0667f3810fd3", Edge, ColourMap, None, None, 0},
    {"766f1ae651eabbe2", Surface, ColourMap, Multiply, Multiply, Quad},
    {"859614eb5e45d48c", Surface, Untextured, Vertex, Vertex, Quad},
    {"87dcb2d4ae021b4a", Reflection, ColourMap, None, None, Cutout},
    {"8c649c9654843b80", Surface, Untextured, Vertex, Vertex, Cutout | Projected},
    {"92f9a060430525ad", Surface, ColourMap, Multiply, Multiply, 0},
    {"93b3ffac6f367545", Surface, WideGlow, Texture, Texture, Quad},
    {"973c02b1d52e2180", Surface, ColourMap, Texture, Vertex, Quad},
    {"9c8ec4b34bccd543", Surface, ColourMap, Twice, Multiply, Cutout | AlphaTest | Projected},
    {"a460deea2438ac85", Surface, Untextured, Vertex, Vertex, Projected},
    {"ad4794a28f36b33c", Surface, ColourMap, Texture, Texture, Quad},
    {"af93e6c46ce02e02", Reflection, Untextured, None, None, CubeMap},
    {"b5115f0790493723", Surface, ColourMap, Multiply, Texture, 0},
    {"bed4a99fc78816cc", Surface, ColourMap, Twice, Texture, Cutout | AlphaTest | Projected},
    {"cfd8c4ad51c66a7b", Surface, ColourMap, Twice, FourTimes, Cutout | AlphaTest | Projected},
    {"d281e86f02235b52", Reflection, ColourMap, None, None, CubeMap},
    {"d65f67011a43fc29", Edge, ColourMap, None, None, Cutout | AlphaTest},
    {"df7695b1003646a4", Specular, ColourMap, None, None, 0},
    {"e29f68374537a182", Surface, Untextured, Vertex, Vertex, Projected},
    {"e64a0ad5f8ce80c3", Surface, ColourMap, Twice, Multiply, Projected},
    {"eb6aa1617d62fbf9", Surface, RenderTarget, Multiply, Multiply, Cutout},
    {"f458298cea9f5e5e", Surface, ColourMap, Multiply, Multiply, Cutout | AlphaTest},
    {"f4f76f582e1728d9", Surface, Untextured, Vertex, Vertex, Quad},
};
std::string MaterialSource(const Material& material);
}  // namespace gpu::burnout
