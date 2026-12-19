#include "gpu/burnout/Material.h"
#include "gpu/burnout/Vertex.h"
#include "gpu/shaders.h"
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
using namespace gpu;
std::string compile(std::string src,const char* profile){
 ID3DBlob *b=nullptr,*err=nullptr;
 auto hr=D3DCompile(src.data(),src.size(),nullptr,nullptr,nullptr,"main",profile,D3DCOMPILE_OPTIMIZATION_LEVEL1,0,&b,&err);
 if(FAILED(hr)){puts((char*)err->GetBufferPointer());exit(1);}
 if(err)err->Release();
 std::string bytes((char*)b->GetBufferPointer(),b->GetBufferSize()); b->Release();return bytes;
}

#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>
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
 printf("%d vertex, %d pixel shaders\n",vs,ps);return !vs||!ps||!out;
}
