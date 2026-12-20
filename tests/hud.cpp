// Standalone CPU checks. No disc, emulator or local game data is required.
// clang++ -std=c++20 -O2 -Isdk/runtime tests/hud.cpp sdk/runtime/gpu/burnout/remaster/Hud.cpp -ld2d1 -lole32 -lwindowscodecs -o hud-test.exe
#include "gpu/burnout/remaster/Hud.h"
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

using namespace gpu::remaster::hud;

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

int main(int argc, char** argv) {
    constexpr uint64_t keys[] = {
        0xf3d64fd3fc601596ULL,0xc5872af1c6ddf41fULL,0x57c458c19f8decc4ULL,0xe10ce23b61ffdff8ULL,
        0x1dfcd3e81ae9c379ULL,0xf15126601b033266ULL,0x7d5e442e56900ac6ULL,0x64544f8bacf98c18ULL,
        0x15ee2796a419695fULL,0x81c44529b71f4627ULL,0xbb883dca978af7e5ULL,0xe8710185f425d5b1ULL,
        0xcbb1e0a6f9800cb6ULL,0xcd50fa21cc0f9ce5ULL,0x07de7e880f10c850ULL,0xb352c08b51981366ULL,
        0x8046014a3d7b786fULL,0xee92eb40c7f8279aULL,0xa52f9b3f8547648aULL
    };
    constexpr bool twins[] = {false,false,true,false,false,true,false,false,true,false,true,true,false,true,true,true};
    const std::array<uint8_t,16> grid = {0,0,255,255, 0,255,0,0, 0,255,0,0, 255,0,0,0};
    require(halfSize(grid,2,2)==std::vector<uint8_t>({0,0,255,64}), "transparency fringe");
    require(halfSize(grid,3,2).empty() && halfSize(grid,0,2).empty(), "unexpected mip shape");
    unsigned char redMin = 255;
    for (unsigned index = 0; index < std::size(keys); ++index) {
        auto key = keys[index];
        unsigned w = index==16 || index==17 ? 128:256;
        unsigned h = index==18 ? 256:index==17 ? 64:128;
        std::vector<uint8_t> blocks(w*h);
        // A synthetic BC3 cell at a controller symbol that must retain its source alpha.
        if (index==18) blocks[((244 / 4) * 64 + 8 / 4) * 16] = 137;
        Atlas a;
        require(!known(key^0x10000,w,h) && !known(key,w,h*2), "accepted an unrelated texture");
        require(!rasterize(key,w,h,{blocks.data(),blocks.size()-1},a),"accepted truncated texture");
        require(known(key,w,h) && rasterize(key,w,h,blocks,a),"rasterize failed");
        require(a.width==6*w && a.height==6*h && a.bgra.size()==4ull*a.width*a.height,"dimensions");
        unsigned red=0,opaque=0,thin=0,white=0;
        unsigned lo=1000,hi=0;
        for (size_t i=0;i<a.bgra.size();i+=4) {
            unsigned x=unsigned(i/4%a.width)/6;
            uint8_t b=a.bgra[i],g=a.bgra[i+1],r=a.bgra[i+2],alpha=a.bgra[i+3];
            if (alpha>180 && r>90 && g<48 && b<48) {
                ++red;
                lo=std::min(lo,x);
                hi=std::max(hi,x);
                redMin=std::min(r,redMin);
            }
            if (alpha>238) ++opaque;
            if (alpha>0 && alpha<240) ++thin;
            if (alpha>204 && r>210 && g>210 && b>210) ++white;
        }
        auto pixel=[&](unsigned x,unsigned y,int channel=3) { return a.bgra[4*((6*y+3)*a.width+x*6+3)+channel]; };
        require(opaque>1000 && thin>250,"empty atlas or no antialiasing");
        if (index<16) {
            require(white>3000 && red>1900,"missing dial detail");
            require(twins[index] ? lo>=143 && hi<=166 : lo>=82 && hi<=122,"wrong redline position");
            require(pixel(244,35)>206 && pixel(244,35,0)>205 && pixel(233,35)==0,"missing needle or needle bleed");
            require(pixel(188,83)==0 && pixel(69,58)==0,"dial centre or gutter not transparent");
            require(pixel(136,105)>=120 && pixel(136,105)<=136,"speed window opacity");
        }
        if (index==16) {
            require(pixel(55,20)>=122 && pixel(55,20)<=131,"boost window");
            require(pixel(55,51,0)>120 && pixel(105,50,2)>100,"boost colour bands");
            require(pixel(55,117)>250 && pixel(4,108)==0,"boost mask");
        }
        if (index==17) require(pixel(22,20)>=122 && pixel(22,20)<=132,"crash window");
        if (index==18) require(white>130000 && pixel(5,245)==0 && pixel(9,245)==137,"lettering");
        auto half=halfSize(a.bgra,a.width,a.height);
        auto quarter=halfSize(half,a.width/2,a.height/2);
        require(half.size()==a.bgra.size()/4 && quarter.size()==half.size()/4,"wrong mip size");
        if (index==18) {
            for (size_t i=0;i<quarter.size();i+=4)
                require(quarter[i]==255 && quarter[i+1]==255 && quarter[i+2]==255,"dark type gutter");
        }
        if (argc==2) {
            std::ofstream out(std::string(argv[1]) + "/" + std::to_string(index) + ".bgra",std::ios::binary);
            out.write(reinterpret_cast<const char*>(a.bgra.data()),a.bgra.size());
            require(out.good(),"diagnostic output failure");
        }
        std::printf("PASS %u %u %u %u %u\n",index,opaque,thin,white,red);
    }
    std::printf("PASS 16 instruments, 2 bars, 1 type atlas. Red minimum %u\n",redMin);
}
