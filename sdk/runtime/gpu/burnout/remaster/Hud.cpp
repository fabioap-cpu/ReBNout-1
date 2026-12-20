// Instrument geometry for the optional Remaster. Render once, in the coordinate
// system of the original UVs. No external images, system fonts or per-frame CPU
// drawing. The cached atlas is sampled by the title's regular D3D12 UI batch.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string_view>
#include <utility>
#include "Hud.h"
#include "HudType.h"

namespace gpu::remaster::hud {
namespace {
using Microsoft::WRL::ComPtr;
using Point = D2D1_POINT_2F;
using Color = D2D1::ColorF;
constexpr unsigned magnification = 6;
constexpr uint64_t boostKey = 0x8046014a3d7b786fULL;
constexpr uint64_t crashKey = 0xee92eb40c7f8279aULL;
constexpr uint64_t lettersKey = 0xa52f9b3f8547648aULL;

enum class Face { Single, Twin };
struct Dial {
    uint64_t key;
    Face face;
    int thousands;
    float warningDegrees;
    unsigned red;
};
// Measured per vehicle. Warning position is independent of the last label.
// Screen angles increase clockwise from the positive horizontal axis.
constexpr Dial variants[] = {
    {0xf3d64fd3fc601596ULL, Face::Single,  8, -30, 0x9c0302}, // classic, gangsta
    {0xc5872af1c6ddf41fULL, Face::Single,  8,  -4, 0x9b0301}, // compact
    {0x57c458c19f8decc4ULL, Face::Twin,   10, -18, 0x9b0301}, // compact custom
    {0xe10ce23b61ffdff8ULL, Face::Single, 11, -63, 0x9b0301}, // police
    {0x1dfcd3e81ae9c379ULL, Face::Single,  8,   1, 0x9d0301}, // coupe
    {0xf15126601b033266ULL, Face::Twin,   10, -31, 0x9a0301}, // coupe custom
    {0x7d5e442e56900ac6ULL, Face::Single, 11, -54, 0x9b0301}, // driving school
    {0x64544f8bacf98c18ULL, Face::Single,  8, -52, 0x9b0301}, // hot rod, muscle
    {0x15ee2796a419695fULL, Face::Twin,   10, -31, 0x980302}, // Japanese muscle
    {0x81c44529b71f4627ULL, Face::Single,  8, -14, 0x9b0201}, // pickup, roadster, SUV
    {0xbb883dca978af7e5ULL, Face::Twin,   10,  -3, 0x9b0301}, // pickup, SUV custom
    {0xe8710185f425d5b1ULL, Face::Twin,   10,   4, 0x911514}, // roadster custom
    {0xcbb1e0a6f9800cb6ULL, Face::Single,  8, -25, 0x9b0201}, // sport
    {0xcd50fa21cc0f9ce5ULL, Face::Twin,   10,   3, 0x940603}, // sport custom
    {0x07de7e880f10c850ULL, Face::Twin,   10, -45, 0x921717}, // stock, muscle custom
    {0xb352c08b51981366ULL, Face::Twin,   12,  10, 0x8c0503}, // super
};

const Dial* findDial(uint64_t key) {
    for (const auto& d : variants) if (d.key == key) return &d;
    return nullptr;
}

Point radial(Point center, float radius, float degrees) {
    float a = degrees * 0.017453292519943295f;
    return {center.x + radius * std::cos(a), center.y + radius * std::sin(a)};
}

// One software vector canvas per new instrument. COM remains owned by the
// caller if the render thread was already initialised in another apartment.
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

struct Path {
    ComPtr<ID2D1PathGeometry> geometry;
    ComPtr<ID2D1GeometrySink> sink;
    bool closed = false;
    explicit Path(ID2D1Factory& factory) {
        if (SUCCEEDED(factory.CreatePathGeometry(&geometry)) && SUCCEEDED(geometry->Open(&sink)))
            sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
    }
    void move(Point v) { if (sink) sink->BeginFigure(v, D2D1_FIGURE_BEGIN_FILLED); }
    void line(Point v) { if (sink) sink->AddLine(v); }
    void curve(Point a, Point b, Point p) {
        if (sink) sink->AddBezier(D2D1::BezierSegment(a,b,p));
    }
    void end(bool close = true) {
        if (sink) sink->EndFigure(close ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    }
    void arc(Point center, float radius, float start, float stop, bool first=true) {
        if (first) move(radial(center, radius, start));
        if (sink) sink->AddArc(D2D1::ArcSegment(radial(center,radius,stop), {radius,radius}, 0,
            stop > start ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
            std::abs(stop-start) > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
    }
    bool finish() {
        if (!closed && sink) {
            closed = SUCCEEDED(sink->Close());
            sink.Reset();
        }
        return closed;
    }
};

struct Canvas {
    ID2D1Factory& factory;
    ID2D1RenderTarget& target;
    ComPtr<ID2D1SolidColorBrush> ink;
    bool valid = true;

    Canvas(ID2D1Factory& f, ID2D1RenderTarget& t) : factory(f), target(t) {
        valid = SUCCEEDED(t.CreateSolidColorBrush(Color(0u), &ink));
    }
    ID2D1Brush* colour(unsigned rgb, float alpha = 1) {
        ink->SetColor(Color(rgb,alpha));
        return ink.Get();
    }
    ComPtr<ID2D1LinearGradientBrush> metal(Point a, Point b) {
        const D2D1_GRADIENT_STOP stops[] = {
            {0,Color(0x9c9b9bu)}, {.19f,Color(0xebebebu)}, {.42f,Color(0x888888u)},
            {.76f,Color(0x3e3e3eu)}, {1,Color(0x6a6a6au)}
        };
        ComPtr<ID2D1GradientStopCollection> table;
        ComPtr<ID2D1LinearGradientBrush> result;
        if (FAILED(target.CreateGradientStopCollection(stops, UINT32(std::size(stops)), &table)) ||
            FAILED(target.CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a,b),
                                                     table.Get(), &result))) valid=false;
        return result;
    }
    void line(Point start, Point stop, unsigned rgb, float width, float alpha=1) {
        target.DrawLine(start, stop, colour(rgb,alpha), width);
    }
    void stroke(Path& path, ID2D1Brush* brush, float width) {
        if (!path.finish() || !brush) { valid=false; return; }
        target.DrawGeometry(path.geometry.Get(), brush, width);
    }
    void fill(Path& path, unsigned rgb, float alpha=1) {
        if (!path.finish()) { valid=false; return; }
        target.FillGeometry(path.geometry.Get(), colour(rgb,alpha));
    }
    void arc(Point center, float radius, float from, float to, ID2D1Brush* brush, float width) {
        Path p(factory);
        p.arc(center, radius, from, to);
        p.end(false);
        stroke(p, brush, width);
    }
    void disk(Point center, float radius, unsigned rgb, float alpha=1) {
        target.FillEllipse({center,radius,radius},colour(rgb,alpha));
    }
    void ring(Point center, float radius, float start, float stop, float redBeg, unsigned red) {
        auto shine = metal({center.x-radius*.76f, center.y-radius*.83f},
                            {center.x+radius*.64f, center.y+radius*.76f});
        arc(center, radius-11.f, start, stop, colour(0, .51f), 8.5f);
        if (redBeg < stop) {
            arc(center, radius-11.f, redBeg, stop, colour(0x130606), 8.6f);
            arc(center, radius-11.f, redBeg+.65f, stop-1.6f, colour(red), 7.25f);
        }
        arc(center, radius-4.1f, start, stop, colour(0x030303), 8.2f);
        arc(center, radius-3.25f, start, stop, shine.Get(), 2.45f);
        arc(center, radius-2.67f, start, stop, colour(0xffffff,.30f), .45f);
        arc(center, radius-7.12f, start, stop, colour(0xa6a6a6,.60f), 1.15f);
        line(radial(center,radius-15,start),radial(center,radius-.6f,start),0,1.05f);
        line(radial(center,radius-15,stop),radial(center,radius-.6f,stop),0,1.25f);
    }
};

// Lettering on the dial is squarer and lighter than the game's score font.
// The two drawings share the same outlines but use different slant and widths.
// Each pair encodes one point on a 10 by 14 design grid. A second closed
// contour cuts out a counter. These are geometry, not a stored pixel atlas.
const char* outline(char ch) {
    switch (ch) {
    case '0': return "20 80 A2 AC 8E 2E 0C 02|33 73 7B 3B";
    case '1': return "10 60 6E 3E 33 13";
    case '2': return "00 80 A2 A6 88 38 3B AB AE 0E 07 25 75 73 03";
    case '3': return "00 80 A2 A5 86 A8 AC 8E 0E 0B 7B 78 38 35 75 73 03";
    case '4': return "50 A0 AE 7E 7B 0B 08|73 38 78";
    case '5': return "00 A0 A3 33 35 85 A7 AC 8E 0E 0B 7B 78 08";
    case '6': return "20 90 93 33 35 85 A7 AC 8E 2E 0C 02|38 78 7B 3B";
    case '7': return "00 A0 A4 5E 1E 73 03";
    case '8': return "20 80 A2 A5 87 A9 AC 8E 2E 0C 09 27 05 02|33 73 75 35|39 79 7B 3B";
    case '9': return "20 80 A2 AC 8E 1E 1B 7B 79 29 07 02|33 73 76 36";
    case 'x': return "04 34 57 74 A4 79 AE 7E 5B 3E 0E 39";
    case 'r': return "04 A4 A7 37 3E 0E";
    case 'p': return "04 84 A6 AA 8C 3C 3F 0F|37 77 79 39";
    case 'm': return "04 84 A6 AE 8E 87 67 6E 4E 47 27 2E 0E";
    case 'M': return "00 40 56 60 A0 AE 7E 77 6E 4E 37 3E 0E";
    case 'P': return "00 80 A2 A7 89 39 3E 0E|33 73 76 36";
    case 'H': return "00 30 35 75 70 A0 AE 7E 78 38 3E 0E";
    default: return "";
    }
}

void legend(Canvas& c, Point center, std::string_view text, float width, float height, float slant,
            float border, float tracking = .85f) {
    Path p(c.factory);
    float start = center.x - ((width + tracking) * float(text.size()) - tracking) * .5f;
    const auto unit = [](char u) { return float(u <= '9' ? u - '0' : 10 + u - 'A'); };
    for (char ch : text) {
        const char* data = outline(ch);
        bool first = true;
        while (*data) {
            if (*data=='|') { p.end(); ++data; first=true; continue; }
            if (*data==' ') { ++data; continue; }
            const float x = unit(*data++) * .1f, y = unit(*data++) / 14.f;
            Point v{start + width*x + slant*(.5f-y), center.y + (y-.5f)*height};
            if (first) p.move(v); else p.line(v);
            first = false;
        }
        if (!first) p.end();
        start += width + tracking;
    }
    c.stroke(p, c.colour(0x020202,.98f), 2*border);
    c.fill(p,0xf6f6f6);
}

void digits(Canvas& c, Point at, int value, float width, float height, float slant, float outlineWidth) {
    char text[3]{char('0'+value/100),char('0'+(value/10)%10),char('0'+value%10)};
    int start = value>=100 ? 0 : (value>=10 ? 1 : 2);
    legend(c,at,std::string_view(text+start,3-start),width,height,slant,outlineWidth);
}

void tick(Canvas& c, Point center, float radius, float degrees, bool major) {
    const auto inside = radial(center, radius-(major ? 14.7f : 11.6f), degrees);
    const auto outside = radial(center, radius-7.5f, degrees);
    c.line(inside,outside,0x141414,major ? 2.28f : 1.65f,.7f);
    c.line(inside,outside,0xf5f5f5,major ? 1.36f : .89f);
}

void single(Canvas& c, const Dial& d) {
    constexpr Point origin{67.85f,64.1f};
    // The lower edge joins the curved bezel to the translucent speed window.
    Path panel(c.factory);
    panel.move({54.0f,117.8f});
    panel.line({56.2f,107.4f});
    panel.curve({63,106.0f},{73.2f,87},{85.8f,87});
    panel.line({165.7f,87});
    panel.line({165.7f,120.9f});
    panel.line({65.5f,120.9f});
    panel.line({54.0f,117.8f});
    panel.end();
    c.fill(panel,0,.51f);

    c.ring(origin,60.65f,103.8f,378.5f,360+d.warningDegrees,d.red);
    Path trim(c.factory);
    trim.move(radial(origin,58.04f,104.6f));
    trim.curve({57.8f,121.5f},{62.4f,121.2f},{67.85f,121.2f});
    trim.line({162.9f,121.2f});
    trim.curve({165.1f,121.2f},{165.4f,120.2f},{165.4f,117.3f});
    trim.line({165.4f,90.4f});
    trim.curve({165.4f,88.9f},{164.9f,88.5f},{163.1f,88.5f});
    trim.line({88.3f,88.5f});
    trim.curve({74.7f,88.5f},{65.5f,106.1f},{57.1f,107.2f});
    trim.end(false);
    c.stroke(trim,c.colour(0x030303),5.2f);
    Path highlight(c.factory);
    highlight.move(radial(origin,57.4f,104.6f));
    highlight.curve({58.0f,120.8f},{62,120.4f},{68,120.4f});
    highlight.line({162.5f,120.4f});
    highlight.curve({164.8f,120.4f},{165.25f,119.4f},{165.25f,117.05f});
    highlight.line({165.25f,90.8f});
    highlight.end(false);
    c.stroke(highlight,c.colour(0x939393),1.0f);
    // Bridge the polar and horizontal parts at the zero mark.
    c.arc(origin,57.4f,103.1f,105.45f,c.colour(0x939393),1.35f);

    const float step = 256.f / float(d.thousands);
    for (int i=0; i<=d.thousands; ++i) {
        float a = 104 + i*step;
        tick(c,origin,60.65f,a,true);
        if (i<d.thousands) tick(c,origin,60.65f,a+step*.5f,false);
        Point pos = radial(origin, d.thousands==8 ? 38.6f : 39.f, a);
        pos.y += .8f;
        if (i==0) pos.y-=2.f;
        if (i==1) pos.x-=.48f;
        if (i==d.thousands) pos.y+=.9f;
        if (i>=10) pos.x-=2.2f;
        digits(c,pos,i,i>=10?5.3f:(i==1?4.7f:6.15f),7.2f,1.9f,.93f);
    }
    tick(c,origin,60.65f, d.thousands==8 ? 376.f : 371.64f,false);
    legend(c, {66.5f,44.5f}, "x1000rpm",3.42f,5.25f,.76f,.7f,.80f);
}

void twin(Canvas& c, const Dial& d) {
    constexpr Point left{66.5f,68.f};
    constexpr Point right{120.5f,98.5f};
    constexpr float speedRadius=64.25f, revRadius=52.15f;
    // The primary dial ends behind the rev counter. Its clipped rim never
    // crosses the secondary scale or the digital read-out.
    c.ring(left,speedRadius,124.f,340.f,400.f,0);
    for (int v=0; v<=8; ++v) {
        float a=125.f+v*23.65f;
        tick(c,left,speedRadius,a,true);
        tick(c,left,speedRadius,a+11.825f,false);
        digits(c,radial(left,42.9f,a),v*20,4.35f,7.35f,0,.76f);
    }
    legend(c,{64.75f,48.5f},"MPH",5.55f,10.7f,0,1.0f,1.1f);
    Path shade(c.factory);
    shade.move({40.0f,100.f});
    shade.line({105.5f,100.f});
    shade.curve({105.8f,79.7f},{135.5f,79.7f},{135.6f,100.f});
    shade.line({167.f,100.f});
    shade.line({159.8f,124.f});
    shade.line({35.9f,124.f});
    shade.line({40.0f,115.f});
    shade.end();
    c.fill(shade,0,.5f);
    c.ring(right,revRadius,150.0f,392.f,360+d.warningDegrees,d.red);
    float step=d.thousands==12 ? 20.25f : 24.f;
    float start=d.thousands==12 ? 157.9f : 162.f;
    for (int v=1; v<=d.thousands; ++v) {
        float a=start+(v-1)*step;
        tick(c,right,revRadius,a,true);
        if (v!=d.thousands) tick(c,right,revRadius,a+step*.5f,false);
        auto at=radial(right,34.4f,a);
        if (v>=10) at.x-=1.4f;
        digits(c,at,v,4.35f,7.42f,0,.82f);
    }
    c.disk({139.4f,114.4f},4.75f,0);
    c.disk({139.4f,114.4f},3.65f,0x383838);
    for (int i=10;i>4;--i) c.disk({244.2f,116.25f},float(i),0xffffff,.07f);
    c.disk({244.2f,116.25f},4.35f,0xffffff);
}

// Both needles have individual UV ranges. The wider one fades into its tip.
// No position, angular velocity or simulated RPM is inferred by the renderer.
void needles(Canvas& c) {
    Path shaft(c.factory);
    shaft.move({242.9f,4.9f});
    shaft.line({245.1f,4.9f});
    shaft.line({246.0f,68.85f});
    shaft.line({242.0f,68.85f});
    shaft.end();
    c.stroke(shaft,c.colour(0x020202),1.96f);
    c.fill(shaft,0xffffff);
    const D2D1_GRADIENT_STOP stops[]={
        {0,Color(0xecececu,.05f)}, {.18f,Color(0xeeeeeeu,.33f)}, {.52f,Color(0xffffffu,.90f)},
        {1,Color(0xffffffu)}
    };
    ComPtr<ID2D1GradientStopCollection> table;
    ComPtr<ID2D1LinearGradientBrush> brush;
    if (FAILED(c.target.CreateGradientStopCollection(stops, UINT32(std::size(stops)), &table)) ||
        FAILED(c.target.CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({220,4},{220,69}),
                                                  table.Get(), &brush))) { c.valid=false; return; }
    Path faded(c.factory);
    faded.move({215.2f,4.8f});
    faded.line({224.7f,4.8f});
    faded.line({222.2f,68.8f});
    faded.line({217.8f,68.8f});
    faded.end();
    c.stroke(faded,c.colour(0,.35f),1.7f);
    c.target.FillGeometry(faded.geometry.Get(),brush.Get());
    c.line({217.5f,69},{222.5f,69},0,1.3f);
}

void boost(Canvas& c) {
    // All four slices matter. The game animates a separate fill through the
    // bottom mask. Clipping it or replacing the gradient changes gameplay cues.
    auto edge=c.metal({21,3},{126,22});
    for (unsigned row=0; row<4; ++row) {
        float y=float(row*32);
        Path panel(c.factory);
        panel.move({6.35f,y+27.9f});
        panel.curve({9,y+15.2f},{24.8f,y+5.9f},{37.6f,y+5.9f});
        panel.line({126,y+5.9f});
        panel.line({126,y+27.9f});
        panel.end();
        if (row==3) { c.fill(panel,0); continue; }
        c.fill(panel,row==0 ? 0u : (row==1 ? 0x000097u : 0x10137au), row==0?.50f:1.f);
        if (row) c.target.FillRectangle({90,y+5.75f,126,y+28.0f},c.colour(row==1 ? 0x813c16u:0x200b05u));
        if (row==2 && panel.finish()) {
            ComPtr<ID2D1Layer> layer;
            if (FAILED(c.target.CreateLayer(&layer))) { c.valid=false; return; }
            c.target.PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(),panel.geometry.Get()),layer.Get());
            for (float x=6;x<126;x+=4) {
                c.target.FillRectangle({x,y+6,x+2.86f,y+28},c.colour(x>=90?0xcf6221:0x849fde));
            }
            c.target.PopLayer();
        }
        Path top(c.factory);
        top.move({3.75f,y+29.75f});
        top.curve({6.2f,y+14.1f},{23.1f,y+3.46f},{37.5f,y+3.46f});
        top.line({126,y+3.46f});
        top.end(false);
        c.stroke(top,c.colour(0x030303),5.04f);
        c.stroke(top,edge.Get(),2.12f);
        c.line({1.14f,y+29.96f},{126,y+29.96f},0x030303,4.03f);
        c.line({3.12f,y+29.65f},{125.88f,y+29.65f},0x858585,1.07f);
    }
}

void crashPanel(Canvas& c) {
    c.target.FillRectangle({1,1,125,48},c.colour(0,.5f));
    for (float y : {2.65f,45.55f}) {
        c.line({1,y},{125,y},0,4.8f);
        c.line({1,y},{125,y},y<5?0xcacaca:0x8e8e8e,1.68f);
    }
}

// Read only alpha for the remaining symbols (such as controller prompts)
// outside the redrawn letter cells. The local game's BC3 block has a pair of
// endpoints followed by sixteen three-bit indices.
uint8_t glyphAlpha(const uint8_t* block, unsigned x, unsigned y) {
    unsigned n=3*((x&3)+4*(y&3));
    const unsigned pair=unsigned(block[2+n/8]) | (unsigned(block[3+n/8])<<8);
    const unsigned i=(pair>>(n%8))&7;
    if (i<2) return block[i];
    unsigned a=block[0], b=block[1];
    if (a>b) return uint8_t(((8-i)*a+(i-1)*b+3)/7);
    if (i>=6) return i==6?0:255;
    return uint8_t(((6-i)*a+(i-1)*b+2)/5);
}

void preserveSymbols(Atlas& out, std::span<const uint8_t> blocks) {
    constexpr unsigned scale=magnification;
    for (unsigned y=0;y<256;++y) for (unsigned x=0;x<256;++x) {
        if (hasGlyph(x,y)) continue;
        const auto* block=blocks.data()+((y/4)*64+x/4)*16;
        const uint8_t a=glyphAlpha(block,x,y);
        if (!a) continue;
        for (unsigned dy=0;dy<scale;++dy) {
            uint8_t* pixel=out.bgra.data()+4*((y*scale+dy)*out.width+x*scale);
            for (unsigned dx=0;dx<scale;++dx, pixel+=4) {
                pixel[0]=pixel[1]=pixel[2]=255;
                pixel[3]=a;
            }
        }
    }
}

} // namespace

// Filter in premultiplied space, then return the straight alpha expected by
// the game's blend state. White gutters stay white around the letter shapes.
std::vector<uint8_t> halfSize(std::span<const uint8_t> input, uint32_t width, uint32_t height) {
    if (!width || !height || ((width | height) & 1) || size_t(width) * height != input.size() / 4 ||
        input.size() % 4) return {};
    std::vector<uint8_t> pixels(size_t(width) * height);
    const auto stride = size_t(width) * 4;
    auto* out = pixels.data();
    for (uint32_t y = 0; y < height; y += 2) {
        const auto* top = input.data() + size_t(y) * stride;
        const auto* bottom = top + stride;
        for (uint32_t x = 0; x < width; x += 2, top += 8, bottom += 8, out += 4) {
            const unsigned alpha = top[3] + top[7] + bottom[3] + bottom[7];
            out[3] = uint8_t((alpha + 2) / 4);
            for (int i = 0; i < 3; ++i) {
                unsigned colour = top[i] * top[3] + top[4+i] * top[7] +
                                  bottom[i] * bottom[3] + bottom[4+i] * bottom[7];
                out[i] = alpha ? uint8_t((colour + alpha / 2) / alpha) : top[i];
            }
        }
    }
    return pixels;
}

bool known(uint64_t key, uint32_t width, uint32_t height) {
    if (width==128)
        return (height==128 && key==boostKey) || (height==64 && key==crashKey);
    if (width!=256) return false;
    return (height==128 && findDial(key)) || (height==256 && key==lettersKey);
}

bool rasterize(uint64_t key, uint32_t width, uint32_t height, std::span<const uint8_t> blocks, Atlas& atlas) {
    if (!known(key,width,height) || blocks.size()!=size_t(width)*height) return false;
    Apartment apartment;
    if (FAILED(apartment.result) && apartment.result!=RPC_E_CHANGED_MODE) return false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1RenderTarget> target;
    const UINT w=width*magnification, h=height*magnification;
    constexpr float dpi=96.f*magnification;
    const auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),dpi,dpi);
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bitmap)) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf())) ||
        FAILED(factory->CreateWicBitmapRenderTarget(bitmap.Get(),props,&target))) return false;

    Canvas canvas(*factory.Get(),*target.Get());
    if (!canvas.valid) return false;
    target->BeginDraw();
    target->Clear(Color(0u,0.f));
    if (const auto* dial=findDial(key)) {
        if (dial->face==Face::Single) single(canvas,*dial);
        else twin(canvas,*dial);
        needles(canvas);
    } else if (key==boostKey) boost(canvas);
    else if (key==crashKey) crashPanel(canvas);
    else drawType(*target.Get(),*factory.Get());
    if (FAILED(target->EndDraw()) || !canvas.valid) return false;
    Atlas out{w,h,std::vector<uint8_t>(4*w*h)};
    if (FAILED(bitmap->CopyPixels(nullptr,4*w,UINT(out.bgra.size()),out.bgra.data()))) return false;
    // The title blends straight alpha. Preserve white outside letter contours
    // to avoid a secondary dark stroke when the atlas is sampled bilinearly.
    for (size_t i=0;i<out.bgra.size();i+=4) {
        auto* p=out.bgra.data()+i;
        const unsigned a=p[3];
        if (key==lettersKey) {
            p[0]=p[1]=p[2]=255;
        } else if (a && a<255) {
            for (unsigned j=0;j<3;++j) p[j]=uint8_t(std::min(255u,(p[j]*255u+a/2)/a));
        }
    }
    if (key==lettersKey) preserveSymbols(out,blocks);
    atlas=std::move(out);
    return true;
}
} // namespace gpu::remaster::hud
