#include "gpu/burnout/Material.h"
#include "gpu/burnout/Vertex.h"
#include "gpu/shaders.h"
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
using namespace gpu;
std::string compile(std::string src,const char* profile,const char* entry="main"){
 ID3DBlob *b=nullptr,*err=nullptr;
 auto hr=D3DCompile(src.data(),src.size(),nullptr,nullptr,nullptr,entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL1,0,&b,&err);
 if(FAILED(hr)){puts((char*)err->GetBufferPointer());exit(1);}
 if(err)err->Release();
 std::string bytes((char*)b->GetBufferPointer(),b->GetBufferSize()); b->Release();return bytes;
}

#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>
#include <string_view>
// No captured state participates in vertex emission. Validation, if enabled,
// runs independently and aborts on a byte mismatch before publication.
static int emitVertices(std::ostream& out, std::ostream& table, bool validate) {
    constexpr auto profile = "vs_5_0";
    const auto seed = Hash("main",4,Hash(profile,6));
    std::map<std::string,std::string> compiled;
    int checked=0;
    for(const auto& [id,variant] : BurnoutVertexVariants()) {
        auto source=BurnoutVertexSource(id);
        if(variant.quad)source=QuadHlsl(std::move(source));
        auto hash=Hash(source.data(),source.size(),seed);
        auto [entry,first]=compiled.try_emplace(source,"vs"+id);
        const auto& var=entry->second;
        if(first || validate) {
            auto bytes=compile(source,profile);
            if(validate) {
                std::ifstream reference("../probe/v"+id+".hlsl",std::ios::binary);
                if(reference) {
                    std::string original(std::istreambuf_iterator<char>(reference),{});
                    if(variant.quad)original=QuadHlsl(std::move(original));
                    if(bytes!=compile(original,profile)) {
                        fprintf(stderr,"Vertex DXBC mismatch %s\n",id.c_str());
                        return -1;
                    }
                    ++checked;
                }
            }
            if(first) {
                out<<"static const unsigned char "<<var<<"[]={\n";
                int n=0;
                for(unsigned char c:bytes){out<<unsigned(c)<<",";if(++n%32==0)out<<"\n";}
                out<<"};\n";
            }
        }
        table<<"{0x"<<id<<"ull,"<<hash<<"ull,1,"<<var<<",sizeof("<<var<<")},\n";
    }
    if(validate && checked!=BurnoutVertexVariants().size())return -1;
    printf("%zu vertex keys, %zu unique native sources, %d exact DXBC checks\n",
           BurnoutVertexVariants().size(),compiled.size(),checked);
    return int(BurnoutVertexVariants().size());
}

static std::string readSceneSource(const char* name) {
    std::string path = "../../../../sdk/runtime/gpu/burnout/remaster/";
    std::ifstream file(path + name, std::ios::binary);
    if (!file) throw std::runtime_error(std::string("Missing ") + name);
    std::string source(std::istreambuf_iterator<char>(file), {});
    std::erase(source, '\r');
    return source;
}

// The Remaster compiler consumes vertex declarations and material bindings
// only. No original program, capture or runtime compiler is involved.
static std::string sceneTypes() {
    std::string result;
#define BO2_MATERIAL(name,id,roughness,f0,emission) \
    result += "static const uint SURFACE_" #name "=" #id ";\n"; \
    result += "static const float4 PROFILE_" #name "=float4(" #id "," #roughness "," #f0 "," #emission ");\n";
#include "gpu/burnout/remaster/Surfaces.def"
#undef BO2_MATERIAL
    return result;
}

static std::string sceneMesh(const VertexVariant& layout) {
    std::istringstream flags(std::string(layout.material)+" "+layout.inputs);
    std::string source;
    for (std::string word; flags >> word;) source += "#define " + word + " 1\n";
    if (layout.quad) source += "#define RECTANGLE 1\n";
    return source + readSceneSource("Interface.hlsl") + "\n" + readSceneSource("../RemasterBody.hlsl");
}

static std::string sceneMaterial(const burnout::Material& m, bool deferred) {
    using namespace gpu::burnout;
    std::string program;
    auto define = [&](const char* name, unsigned value) {
        program += std::string("#define ") + name + " " + std::to_string(value) + "\n";
    };
    bool vehicle = m.family == Reflection || m.family == Edge || m.family == Tinted ||
                   m.family == BrightTint || m.family == Specular;
    define("DEFERRED", deferred);
    define("RECTANGLE", !!(m.features & Quad));
    define("NO_MAP", m.binding == Untextured);
    define("CUBE", !!(m.features & CubeMap));
    define("TARGET", m.binding == RenderTarget || m.binding == WideGlow || m.binding == ScreenImage);
    define("TEXEL_UNITS", m.binding == WideGlow || m.binding == ScreenImage);
    define("DOWNSAMPLE", m.binding == WideGlow);
    define("PROJECTIVE", vehicle || !!(m.features & Projected));
    define("COLOUR_SOURCE", m.colour);
    define("COVERAGE_SOURCE", m.opacity);
    define("TEST_ALPHA", !!(m.features & AlphaTest));
    define("CUTOUT", !!(m.features & Cutout));
    define("TINT", m.family == Tinted || m.family == BrightTint);
    define("BRIGHT_TINT", m.family == BrightTint);
    define("GLOSS_EDGE", m.family == Edge);
    define("GLOSS_COVERAGE", m.family == Specular);
    define("LEGACY_PROJECTION", m.family == Shadow || m.family == SoftShadow || m.family == NoShadow);
    auto append = [&](const char* path) { program += readSceneSource(path) + "\n"; };
    program += sceneTypes();
    append("Interface.hlsl");
    append("Fragment.hlsl");
    if (deferred) append("Geometry.hlsl");
    append(vehicle ? "../RemasterVehicle.hlsl" : "../RemasterSurface.hlsl");
    // Only the projected diffuse binding used by the panorama needs a
    // cloud program. Actual dome draws are identified by their transform.
    if (std::string_view(m.id) == "450759129cbf7d8b") {
        define("SKY_MATERIAL", 1);
        append("Sky.hlsl");
    }
    append("Output.hlsl");
    return program;
}

static void emitShadowPrograms() {
    const auto body = readSceneSource("ShadowVertex.hlsl");
    std::ostringstream result, programs;
    auto write = [&](const std::string& name, const std::string& bytes) {
        result << "static constexpr unsigned char " << name << "[]={\n";
        size_t col = 0;
        for (unsigned char byte : bytes) {
            result << unsigned(byte) << ",";
            if (++col % 32 == 0) result << "\n";
        }
        result << "};\n";
    };
    write("cutout", compile(readSceneSource("ShadowCutout.hlsl"), "ps_5_0"));
    std::map<std::string,std::string> compiled;
    for (const auto& [id, layout] : BurnoutVertexVariants()) {
        if (std::string_view(layout.material).starts_with("SCREEN")) continue;
        auto src = "#define main SceneTransform\n" + sceneMesh(layout) + "\n" + body;
        auto [it, first] = compiled.try_emplace(src, "shadowVS" + id);
        auto& name = it->second;
        if (first) write(name, compile(src, "vs_5_0"));
        programs << "{0x" << id << "ull, {" << name << ",sizeof(" << name << ")}},\n";
    }
    result << "static constexpr CasterProgram casters[]={\n" << programs.str() << "};\n";
    std::ofstream out("remaster_shadow.inc", std::ios::binary);
    out << result.str();
    out.close();
    if (!out) throw std::runtime_error("Cannot write remaster_shadow.inc");
    printf("Remaster sunlight: %zu distinct caster programs and alpha-tested silhouettes\n", compiled.size());
}

// The scene graph has its own programs and root signature. It never uses
// the game's material keys or the runtime compiler to build these passes.
static void emitFrameGraph() {
    std::string source = sceneTypes();
    for (const auto* module : {"Frame.hlsl","Asphalt.hlsl","Reflectance.hlsl","LocalLights.hlsl","Lighting.hlsl","Composition.hlsl"})
        source += readSceneSource(module) + "\n";
    std::ostringstream result;
    result << "// Offline DXBC generated from remaster/Frame.hlsl\n";
    for (const char* entry : {"fullscreen", "ambientVisibility", "lightScene", "lightSources",
                              "blurHorizontal", "blurVertical", "compositeScene"}) {
        const auto profile = std::string_view(entry) == "fullscreen" ? "vs_5_0" : "ps_5_0";
        auto bytes = compile(source, profile, entry);
        result << "static constexpr unsigned char " << entry << "[]={\n";
        size_t column = 0;
        for (unsigned char byte : bytes) {
            result << unsigned(byte) << ",";
            if (++column % 32 == 0) result << "\n";
        }
        result << "};\n";
    }
    std::ofstream out("remaster_frame.inc", std::ios::binary);
    out << result.str();
    out.close();
    if (!out) throw std::runtime_error("Cannot write remaster_frame.inc");
    puts("Remaster scene: fullscreen vertex stage and six lighting/composition passes");
}

static void emitRemaster(std::ostream& out) {
    std::ostringstream forward, deferred;
    std::map<std::string,std::string> compiled;
    std::set<std::pair<bool,std::string>> keys;
    auto emit = [&](bool vertex, const std::string& id, const std::string& source, bool mrt=false) {
        if (!mrt && !keys.emplace(vertex,id).second)
            throw std::runtime_error("Duplicate Remaster stage " + id);
        auto profile = vertex ? "vs_5_0" : "ps_5_0";
        auto hash = Hash(source.data(), source.size(), Hash("main",4,Hash(profile,6)));
        auto [it, first] = compiled.try_emplace(source, (vertex ? "meshVS" : mrt ? "deferredPS" : "forwardPS") + id);
        const auto& name = it->second;
        if (first) {
            auto bytes = compile(source, profile);
            out << "static const unsigned char " << name << "[]={\n";
            unsigned n = 0;
            for (unsigned char byte : bytes) {
                out << unsigned(byte) << ",";
                if (++n % 32 == 0) out << "\n";
            }
            out << "};\n";
        }
        auto& table = mrt ? deferred : forward;
        table << "{0x" << id << "ull," << hash << "ull," << int(vertex)
              << "," << name << ",sizeof(" << name << ")},\n";
    };
    for (const auto& [id, layout] : BurnoutVertexVariants())
        emit(true,id,sceneMesh(layout));
    const auto vertices = keys.size();
    unsigned materials = 0;
    for (const auto& m : burnout::materials) {
        emit(false,m.id,sceneMaterial(m,false));
        const bool solid = (m.family == burnout::Surface && m.binding == burnout::ColourMap) ||
                           m.family == burnout::Reflection || m.family == burnout::Tinted ||
                           m.family == burnout::BrightTint || m.family == burnout::Edge ||
                           m.family == burnout::Specular;
        if (solid && !(m.features & burnout::Quad)) {
            emit(false,m.id,sceneMaterial(m,true),true);
            ++materials;
        }
    }
    out << "static const LocalStage remasterStages[]={\n" << forward.str() << "};\n";
    out << "static const LocalStage remasterDeferred[]={\n" << deferred.str() << "};\n";
    printf("Remaster: %zu layouts, %zu forward bindings, %u deferred bindings, %zu distinct programs\n",
           vertices, keys.size()-vertices, materials, compiled.size());
}

int main(int argc,char** argv){
 g_reversed_depth=true;
 const bool vertexOnly=argc==2 && std::string(argv[1])=="--vertices-only";
 const bool check=argc==2 && std::string(argv[1])=="--check-vertices";
 const bool validate=argc==2 && std::string(argv[1])=="--validate";
 if(argc!=1 && !vertexOnly && !check && !validate)return 5;
 std::ostringstream table;
 std::ofstream out((vertexOnly||check)?"vertex-candidate.inc":"candidate.inc");
 int vs=emitVertices(out,table,validate||check);
 if(vs<=0)return 3;
 if(vertexOnly||check) {
    out<<"static const LocalStage stages[]={\n"<<table.str()<<"};\n";
    return !out;
 }
 int ps=0;
 std::map<std::string,std::string> compiled;
 for(const auto& material:burnout::materials){
    const std::string id=material.id;
    auto source=burnout::MaterialSource(material);
    const char* profile="ps_5_0";
    auto bytes=compile(source,profile);
    if(validate) {
        const bool derived = material.family==burnout::SoftShadow || material.family==burnout::NoShadow;
        std::ifstream input("../probe/geo"+(derived?"56ca0ed0e8ca92a2":id)+".bin",std::ios::binary);
        PixelKey k{};
        if(!input.read((char*)&k,sizeof(k)))return 2;
        if(derived) k.mask=material.family==burnout::SoftShadow?PixelKey::Mask::Soft:PixelKey::Mask::Disabled;
        if(Hash(&k,sizeof(k))!=std::stoull(id,nullptr,16))return 2;
        // Compare against the generic generator, independent of the native material sources.
        auto reference=PixelHlsl(k);
        if(bytes!=compile(reference,profile)){
            fprintf(stderr,"Material mismatch %s\n",id.c_str());return 6;
        }
    }
    ++ps;
    auto hash=Hash(source.data(),source.size(),Hash("main",4,Hash(profile,6)));
    auto [entry,first]=compiled.try_emplace(source,"ps"+id);
    const auto& var=entry->second;
    if(first){
        out<<"static const unsigned char "<<var<<"[]={\n";
        int n=0;
        for(unsigned char c:bytes){out<<unsigned(c)<<",";if(++n%32==0)out<<"\n";}
        out<<"};\n";
    }
    table<<"{0x"<<id<<"ull,"<<hash<<"ull,0,"<<var<<",sizeof("<<var<<")},\n";
 }
 printf("%d pixel keys, %zu unique native sources\n",ps,compiled.size());
 out<<"static const LocalStage stages[]={\n"<<table.str()<<"};\n";
 emitRemaster(out);
 emitFrameGraph();
 emitShadowPrograms();
 printf("%d vertex, %d pixel shaders\n",vs,ps);return !vs||!ps||!out;
}
