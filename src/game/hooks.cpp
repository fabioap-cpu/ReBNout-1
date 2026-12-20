#include "gpu/burnout/NativeOptions.h"
#include "app/app.h"
#include "core/input.h"
#include "cpu/x86_ops.h"
#include "kernel/memory.h"
#include "xdk/hle.h"
#include <atomic>
#include <cstddef>
#include <cstring>
#include <algorithm>
#include <cstdio>
#include <mutex>


// Original European XBE. Front-end lists have a 16-byte header and 16-byte entries.
// Only the Options list has spare slots between +100 and +180. Keep Credits last.
namespace {
struct Row {
    uint32_t label, flags, value, action;
};
struct List {
    uint32_t count, rows, selected, reserved;
};
static_assert(sizeof(Row) == 16 && sizeof(List) == 16);
struct Profile {
    const char *name;
    unsigned scale, aa, af, shadows;
};
constexpr Profile profiles[] = {{"Very Low", 50, 1, 0, 0},
                                {"Low", 75, 1, 0, 0},
                                {"Original", 100, 1, 0, 1},
                                {"Medium", 100, 1, 4, 1},
                                {"High", 125, 2, 8, 2},
                                {"Very High", 150, 2, 16, 2},
                                {"Maximum", 200, 4, 16, 2}};
constexpr app::Mode modes[] = {{0, 0},       {640, 480},   {960, 540},   {1024, 768},  {1280, 720},
                               {1280, 960},  {1366, 768},  {1600, 900},  {1920, 1080}, {1920, 1200},
                               {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 2160}};
constexpr unsigned af[] = {0, 2, 4, 8, 16}, aa[] = {1, 2, 4}, scales[] = {50, 65, 75, 100, 125, 150, 200};
constexpr const char *shadowNames[] = {"Off", "Original", "Soft"};
constexpr const char *screenNames[] = {"Fullscreen", "Borderless", "Window"};
uint32_t labels, pauseList, pauseOwner;
void ResetPause();
Row original[7];
unsigned optionCount;
int page;
bool dirty;
std::atomic<bool> back;
std::atomic<bool> editing;
app::Settings draft;
std::mutex changes;
bool queued;
app::Settings saved;
template <class T, size_t N> unsigned Next(const T (&)[N], unsigned pos, int dir) {
    return (pos + N + dir) % N;
}
template <size_t N> unsigned Cycle(const unsigned (&values)[N], unsigned v, int dir) {
    for (unsigned i = 0; i < N; ++i)
        if (values[i] == v)
            return values[Next(values, i, dir)];
    return values[0];
}
int ProfileIndex() {
    for (int i = 0; i < int(std::size(profiles)); ++i) {
        auto q = profiles[i];
        if (q.scale == draft.render_percent && q.aa == draft.ssaa && q.af == draft.aniso &&
            q.shadows == draft.car_shadows)
            return i;
    }
    return -1;
}
List *Options(uint8_t *base, uint32_t self) {
    uint32_t root = X86_MEM32(self + 0x23c);
    if (root != self + 4 && root != self + 0x210)
        return nullptr;
    auto tabs = X86_PTR(List, root);
    if (tabs->selected >= tabs->count)
        return nullptr;
    auto list = X86_PTR(List, tabs->rows) + tabs->selected;
    return list->rows == self + 0x100 ? list : nullptr;
}
// The art direction is independent of the quality preset and the output size.
bool CanChangeStyle() {
#ifdef BO2_LOCAL_STAGES
    return draft.renderer == app::Renderer::D3D12 && ::burnout::NativeOption("BO2_NATIVE_MATERIALS");
#else
    return false;
#endif
}
const char* StyleLabel() {
    if (!CanChangeStyle()) return "DX12 only";
    return draft.visual_style == app::VisualStyle::Remaster ? "Style Remaster" : "Style Original";
}
void Refresh(uint8_t *base, List *list) {
    dirty = true;
    auto rows = X86_PTR(Row, list->rows);
    auto label = [&](int i, const char *fmt, auto... args) {
        auto addr = labels + 64 * (i + 1);
        if constexpr (sizeof...(args))
            std::snprintf(X86_PTR(char, addr), 64, fmt, args...);
        else
            std::snprintf(X86_PTR(char, addr), 64, "%s", fmt);
        rows[i] = {addr, 0, 0, 0};
    };
    if (page == 2) {
        list->count = 4;
        if (draft.width)
            label(0, "Resolution  %u x %u", draft.width, draft.height);
        else
            label(0, "Resolution  Auto");
        label(1, "Mode  %s", screenNames[unsigned(draft.display_mode)]);
        label(2, "Scale  %u%%", draft.render_percent);
        label(3, "Back");
    } else {
        list->count = 7;
        int n = ProfileIndex();
        label(0, "Preset  %s %u%%", n < 0 ? "Custom" : profiles[n].name, draft.render_percent);
        label(1, StyleLabel());
        if (draft.ssaa == 1)
            label(2, "SSAA  Off");
        else
            label(2, "SSAA  %ux", draft.ssaa);
        if (!draft.aniso)
            label(3, "Anisotropic  Original");
        else
            label(3, "Anisotropic  %ux", draft.aniso);
        label(4, "Shadows  %s", shadowNames[draft.car_shadows]);
        label(5, "Display");
        label(6, "Back");
    }
}
void Leave(uint8_t *base, List *list) {
    if (pauseOwner) { ResetPause(); return; }
    dirty = true;
    std::memcpy(base + list->rows, original, sizeof(original));
    list->count = optionCount;
    list->selected = optionCount - 2;
    page = 0;
    editing = false;
}
enum class Setting { Preset, Style, Antialiasing, Filtering, Shadows, Resolution, Mode, Scale };
constexpr Setting mainItems[] = {Setting::Preset, Setting::Style, Setting::Antialiasing,
                                 Setting::Filtering, Setting::Shadows};
constexpr Setting qualityItems[] = {Setting::Preset, Setting::Antialiasing, Setting::Filtering, Setting::Shadows};
constexpr Setting displayItems[] = {Setting::Resolution, Setting::Mode, Setting::Scale};

void Adjust(Setting item, int dir) {
    switch (item) {
    case Setting::Mode:
        draft.display_mode = app::DisplayMode(Next(screenNames, unsigned(draft.display_mode), dir));
        break;
    case Setting::Scale:
        draft.render_percent = Cycle(scales, draft.render_percent, dir);
        break;
    case Setting::Style:
        if (!CanChangeStyle()) return;
        draft.visual_style = draft.visual_style == app::VisualStyle::Original
            ? app::VisualStyle::Remaster : app::VisualStyle::Original;
        break;
    case Setting::Preset: {
        int n = ProfileIndex();
        auto q = profiles[n < 0 ? (dir > 0 ? 0 : std::size(profiles) - 1) : Next(profiles, n, dir)];
        draft.render_percent = q.scale;
        draft.ssaa = q.aa;
        draft.aniso = q.af;
        draft.car_shadows = q.shadows;
        break;
    }
    case Setting::Resolution: {
        unsigned i = 0;
        for (unsigned j = 0; j < std::size(modes); ++j)
            if (modes[j].width == draft.width && modes[j].height == draft.height)
                i = j;
        auto m = modes[Next(modes, i, dir)];
        draft.width = m.width;
        draft.height = m.height;
        break;
    }
    case Setting::Antialiasing:
        draft.ssaa = Cycle(aa, draft.ssaa, dir);
        break;
    case Setting::Filtering:
        draft.aniso = Cycle(af, draft.aniso, dir);
        break;
    case Setting::Shadows:
        draft.car_shadows = Next(shadowNames, draft.car_shadows, dir);
        break;
    }
    // Publish the last change at the next host frame boundary.
    std::lock_guard lock(changes);
    saved = draft;
    queued = true;
}

void Change(uint8_t *base, List *list, int dir, bool confirm) {
    auto row = list->selected;
    if (page == 2 && row == std::size(displayItems) && confirm) {
        page = 1;
        list->selected = 5;
    } else if (page == 1 && row == 5 && confirm) {
        page = 2;
        list->selected = 0;
    } else if (page == 1 && row == 6 && confirm) {
        Leave(base, list);
        return;
    } else if (page == 2 && row < std::size(displayItems)) {
        Adjust(displayItems[row], dir);
    } else if (page == 1 && row < std::size(mainItems)) {
        Adjust(mainItems[row], dir);
    }
    Refresh(base, list);
}
} // namespace
void GraphicsPad(int port, input::Pad &p) {
    static std::atomic<bool> held;
    if (!port) {
        bool pressed = p.analog[1] > 30;
        if (!held.exchange(pressed) && pressed && editing)
            back = true;
        if (editing)
            p.analog[1] = 0;
    }
}
// Commit at the end of the host frame so target recreation never splits a draw.
void CommitGraphics(double) {
    std::lock_guard lock(changes);
    if (!queued)
        return;
    queued = false;
    auto &g = app::Get();
    bool resize = g.width != saved.width || g.height != saved.height || g.display_mode != saved.display_mode;
    g.width = saved.width;
    g.height = saved.height;
    g.display_mode = saved.display_mode;
    g.render_percent = saved.render_percent;
    g.ssaa = saved.ssaa;
    g.aniso = saved.aniso;
    g.car_shadows = saved.car_shadows;
    g.visual_style = saved.visual_style;
    app::Save();
    if (resize)
        app::ApplyDisplay();
}
X86_EXTERN_FUNC(__imp__sub_000436B0);
X86_FUNC(sub_000436B0) {
    uint32_t self = ctx.ecx;
    __imp__sub_000436B0(ctx, base);
    page = 0;
    dirty = false;
    editing = false;
    back = false;
    if (!labels)
        labels = mem::AllocSystem(512);
    if (!labels)
        return;
    std::strcpy(X86_PTR(char, labels), "Graphics");
    auto list = X86_PTR(List, self + 0x30);
    if (list->rows != self + 0x100 || (list->count != 6 && list->count != 5))
        return;
    auto rows = X86_PTR(Row, list->rows);
    auto last = list->count - 1;
    rows[last + 1] = rows[last];
    rows[last] = {labels, 0, 0, 0};
    optionCount = ++list->count;
    auto locked = X86_PTR(List, self + 0x22c);
    if (locked->rows == list->rows)
        locked->count = optionCount;
}
X86_EXTERN_FUNC(__imp__sub_00044070);
X86_FUNC(sub_00044070) {
    if (page && back.exchange(false)) {
        if (auto l = Options(base, ctx.ecx)) {
            if (page == 2) {
                page = 1;
                l->selected = 5;
                Refresh(base, l);
            } else
                Leave(base, l);
        }
    }
    auto root = X86_MEM32(ctx.ecx + 0x23c);
    __imp__sub_00044070(ctx, base);
    if (dirty) {
        dirty = false;
        // The native menu caches its labels. Rebind the list as the title does at 0x44011.
        auto savedContext = ctx;
        ctx.ecx = X86_MEM32(0x4cb344);
        auto method = X86_MEM32(X86_MEM32(ctx.ecx) + 12);
        X86_PUSH32(root);
        X86_PUSH32(0x44014);
        x86_icall(ctx, base, method);
        ctx = savedContext;
    }
}
X86_EXTERN_FUNC(__imp__sub_000D5FE0);
X86_FUNC(sub_000D5FE0) {
    auto caller = X86_MEM32(ctx.esp);
    __imp__sub_000D5FE0(ctx, base);
    if (!ctx.eax || caller != 0x443cb)
        return;
    auto l = Options(base, ctx.esi);
    if (!l)
        return;
    if (page)
        Change(base, l, 1, true);
    else if (labels && l->count == optionCount && l->selected + 2 == optionCount &&
             X86_MEM32(l->rows + 16 * l->selected) == labels) {
        std::memcpy(original, base + l->rows, sizeof(original));
        {
            std::lock_guard lock(changes);
            draft = queued ? saved : app::Get();
        }
        l->selected = 0;
        page = 1;
        back = false;
        editing = true;
        Refresh(base, l);
    } else
        return;
    ctx.eax = 0;
}
#define GRAPHICS_DIRECTION(fn, site, step)                                                                   \
    X86_EXTERN_FUNC(__imp__##fn);                                                                            \
    X86_FUNC(fn) {                                                                                           \
        auto caller = X86_MEM32(ctx.esp);                                                                    \
        __imp__##fn(ctx, base);                                                                              \
        if (page && caller == site && ctx.eax)                                                               \
            if (auto l = Options(base, ctx.esi)) {                                                           \
                Change(base, l, step, false);                                                                \
                ctx.eax = 0;                                                                                 \
            }                                                                                                \
    }
GRAPHICS_DIRECTION(sub_000D6100, 0x442bc, -1)
GRAPHICS_DIRECTION(sub_000D6140, 0x442fb, 1)

// The pause controller keeps a pointer to its active list at +118.
// Its six inline slots cannot hold the full graphics page.
namespace {
void BindPause(X86Context& ctx, uint8_t* base, uint32_t self, uint32_t list) {
    auto entry = ctx;
    X86_MEM32(self + 0x118) = list;
    ctx.ecx = X86_MEM32(0x4cb374);
    const auto bind = X86_MEM32(X86_MEM32(ctx.ecx) + 12);
    X86_PUSH32(list);
    X86_PUSH32(0x46fb1);
    x86_icall(ctx, base, bind);
    ctx = entry;
    dirty = false;
}
void ResetPause() {
    if (!pauseOwner) return;
    pauseOwner = 0;
    page = 0;
    dirty = false;
    editing = false;
    back = false;
}
}
X86_EXTERN_FUNC(__imp__sub_00046F60);
X86_FUNC(sub_00046F60) {
    ResetPause();
    __imp__sub_00046F60(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_000478E0);
X86_FUNC(sub_000478E0) {
    if (pauseOwner == ctx.ecx) {
        X86_MEM32(ctx.ecx + 0x118) = ctx.ecx + 4;
        ResetPause();
    }
    __imp__sub_000478E0(ctx, base);
}

namespace {
enum { OptionsPage = 3, GraphicsPage, QualityPage, DisplayPage };
void PauseLabels(uint8_t* base, List* list) {
    auto rows = X86_PTR(Row, list->rows);
    list->count = 0;
    auto add = [&](const char* fmt, auto... args) {
        auto slot = list->count++;
        auto text = labels + 64 * (slot+1);
        if constexpr (sizeof...(args)) std::snprintf(X86_PTR(char,text),64,fmt,args...);
        else std::snprintf(X86_PTR(char,text),64,"%s",fmt);
        rows[slot] = {text,0,0,0};
    };
    if (page == OptionsPage) {
        add("Game Options"); add("Graphics"); add("Back");
    } else if (page == GraphicsPage) {
        add("Quality"); add("Display"); add(StyleLabel()); add("Back");
    } else if (page == QualityPage) {
        int n = ProfileIndex();
        add("%s %u%%", n < 0 ? "Custom" : profiles[n].name, draft.render_percent);
        if (draft.ssaa == 1) add("SSAA Off"); else add("SSAA %ux", draft.ssaa);
        if (!draft.aniso) add("AF Original"); else add("AF %ux", draft.aniso);
        add("Shadow %s",draft.car_shadows==1 ? "Std" : shadowNames[draft.car_shadows]);
        add("Back");
    } else {
        if (draft.width) add("%ux%u",draft.width,draft.height); else add("Res Auto");
        add("%s",screenNames[unsigned(draft.display_mode)]);
        add("Scale %u%%",draft.render_percent);
        add("Back");
    }
}
}
X86_EXTERN_FUNC(__imp__sub_00046DB0);
X86_FUNC(sub_00046DB0) {
    if (!labels) labels = mem::AllocSystem(512);
    if (!pauseList) pauseList = mem::AllocSystem(sizeof(List) + 7 * sizeof(Row));
    if (!labels || !pauseList || X86_MEM32(ctx.esp)!=0x47ad6) {
        __imp__sub_00046DB0(ctx,base);
        return;
    }
    pauseOwner = ctx.ecx;
    auto list = X86_PTR(List,pauseList);
    *list = {0,pauseList+uint32_t(sizeof(List)),0,0};
    page = OptionsPage;
    back = false;
    editing = true;
    PauseLabels(base,list);
    BindPause(ctx,base,pauseOwner,pauseList);
    ctx.esp += 4;
}
X86_EXTERN_FUNC(__imp__sub_00047AE0);
X86_FUNC(sub_00047AE0) {
    const auto self = ctx.ecx;
    const auto input = X86_MEM32(self+0x120);
    if (!input || self!=pauseOwner || X86_MEM32(self+0x118)!=pauseList || X86_MEM32(self+0x2178)) {
        __imp__sub_00047AE0(ctx,base);
        return;
    }
    auto list = X86_PTR(List,pauseList);
    const auto row = list->selected;
    const bool confirm = X86_MEM16(input+0x60)!=0;
    const int dir = int(X86_MEM16(input+0x3c)!=0) - int(X86_MEM16(input+0x30)!=0);
    const bool cancel = back.exchange(false) || X86_MEM16(input+0x6c) || X86_MEM16(input+0x90);
    if (!cancel && !confirm && !dir) {
        __imp__sub_00047AE0(ctx,base);
        return;
    }
    if (page == OptionsPage) {
        if (cancel || (confirm && row==2)) ResetPause();
        else if (confirm && row==0) {
            ResetPause();
            X86_MEM32(self+0x118)=self+4;
            auto entry = ctx;
            X86_PUSH32(0x47ad6);
            __imp__sub_00046DB0(ctx,base);
            ctx=entry;
            ctx.esp+=8;
            return;
        } else if (confirm && row==1) {
            std::lock_guard lock(changes);
            draft=queued?saved:app::Get();
            page=GraphicsPage;
            list->selected=0;
        }
    } else if (page == GraphicsPage) {
        if (cancel || (confirm && row + 1 == list->count)) {
            page=OptionsPage;
            list->selected=1;
        } else if (confirm && row<2) {
            page=row==0 ? QualityPage : DisplayPage;
            list->selected=0;
        } else if (row == 2 && (confirm || dir)) {
            Adjust(Setting::Style, confirm ? 1 : dir);
        }
    } else if (cancel || (confirm && row + 1 == list->count)) {
        list->selected=page==QualityPage ? 0 : 1;
        page=GraphicsPage;
    } else if (row + 1 < list->count) {
        if (page == QualityPage && row < std::size(qualityItems))
            Adjust(qualityItems[row], confirm ? 1 : dir);
        else if (page == DisplayPage && row < std::size(displayItems))
            Adjust(displayItems[row], confirm ? 1 : dir);
    }
    if (pauseOwner) PauseLabels(base,list);
    BindPause(ctx,base,self,pauseOwner ? pauseList : self+4);
    ctx.esp+=8;
}

// European build. The engine submits pending materials before each mesh.
// Keep that ordering and the outgoing volatile registers of the guest ABI.
#include "xdk/d3d8.h"
#include <cstdlib>
X86_EXTERN_FUNC(__imp__sub_000ED570);
namespace d3d {
bool FlushBurnoutMaterials(X86Context& ctx);
}
namespace {
bool NativeBurnoutState();
enum class MeshSource { Indexed, IndexedMemory, Stream, Memory };
template<MeshSource source>
void SubmitMesh(X86Context& ctx, uint8_t* base, uint32_t resume,
                void (*original)(X86Context&, uint8_t*)) {
    static const bool enabled = ::burnout::NativeOption("BO2_ENGINE_MESH");
    if (!enabled) return original(ctx, base);
    static const bool trace = std::getenv("BO2_MATERIAL_TRACE") != nullptr;
    if (trace) {
        static thread_local unsigned calls = 0;
        if (++calls == 1 || calls % 10000 == 0)
            LOGR("Engine mesh %x count %u", resume, calls);
    }
    const bool native = NativeBurnoutState() && d3d::FlushBurnoutMaterials(ctx);
    if (trace) {
        static thread_local unsigned totals[2]{};
        auto& n = totals[native];
        if (++n == 1 || n % 100000 == 0)
            LOGR("GPU material %x direct %d count %u", resume, int(native), n);
    }
    if (!native) {
        X86_PUSH32(resume);
        __imp__sub_000ED570(ctx, base);
    }
    const uint32_t topology = X86_MEM32(ctx.esp + 4);
    const uint32_t arg2 = X86_MEM32(ctx.esp + 8);
    const uint32_t arg3 = X86_MEM32(ctx.esp + 12);
    constexpr bool indexed = source == MeshSource::Indexed || source == MeshSource::IndexedMemory;
    constexpr bool memory = source == MeshSource::Memory || source == MeshSource::IndexedMemory;
    const uint32_t first = source == MeshSource::Stream ? arg2 : 0;
    const uint32_t count = source == MeshSource::Stream ? arg3 : arg2;
    const uint32_t vertices = !memory ? 0 : indexed ? X86_MEM32(ctx.esp + 16) : arg3;
    const uint32_t stride = memory ? X86_MEM32(ctx.esp + (indexed ? 20 : 16)) : 0;
    ctx.ecx = memory ? (indexed ? topology : arg3) : arg2;
    ctx.edx = memory ? (indexed ? arg3 : arg2) : topology;
    if (memory && (!vertices || !stride)) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    d3d::SubmitBurnoutMesh(topology, first, count, indexed ? arg3 : 0, vertices, stride);


    kernel::Return(ctx, 0, 0);
}
}
#define BO2_MESH(fn, kind, resume) \
    X86_EXTERN_FUNC(__imp__##fn); \
    X86_FUNC(fn) { SubmitMesh<MeshSource::kind>(ctx, base, resume, __imp__##fn); }
BO2_MESH(sub_000EE140, Indexed,       0xEE145)
BO2_MESH(sub_000EE160, IndexedMemory, 0xEE165)
BO2_MESH(sub_000EE190, Stream,        0xEE195)
BO2_MESH(sub_000EE1B0, Memory,        0xEE1B5)
#undef BO2_MESH

// European SetVertexDataColor. The title expects a stdcall return, the next
// push cursor in EAX, alpha/green in ECX, and the converted colour in EDX.
namespace d3d {
uint32_t TryBurnoutVertexColor(uint32_t slot, uint32_t rgba);
}
X86_EXTERN_FUNC(__imp__sub_002199F0);
X86_FUNC(sub_002199F0) {
    static const bool enabled = ::burnout::NativeOption("BO2_NATIVE_COLOR");
    if (!enabled) return __imp__sub_002199F0(ctx, base);
    const uint32_t slot = X86_MEM32(ctx.esp + 4);
    const uint32_t argb = X86_MEM32(ctx.esp + 8);
    const uint32_t ag = argb & 0xFF00FF00u;
    const uint32_t rgba = ag | ((argb & 0xFF) << 16) | ((argb >> 16) & 0xFF);
    const uint32_t cursor = d3d::TryBurnoutVertexColor(slot, rgba);
    static const bool trace = std::getenv("BO2_MATERIAL_TRACE") != nullptr;
    if (trace) {
        static thread_local unsigned direct = 0, queued = 0;
        if (cursor) ++direct;
        else ++queued;
        if (direct + queued == 1 || (direct + queued) % 10000 == 0)
            LOGR("Vertex color direct %u queued %u", direct, queued);
    }
    if (!cursor) return __imp__sub_002199F0(ctx, base);
    ctx.ecx = ag;
    ctx.edx = rgba;
    kernel::Return(ctx, cursor, 2);
}

namespace d3d {
uint32_t TryBurnoutVisibility(bool begin, uint32_t index, uint32_t& page, uint32_t& serial);
}
namespace {
bool DirectVisibility(bool begin, X86Context& ctx, uint8_t* base) {
    static const bool enabled = ::burnout::NativeOption("BO2_NATIVE_VISIBILITY");
    if (!enabled) return false;
    uint32_t page = 0, serial = 0;
    const auto cursor = d3d::TryBurnoutVisibility(begin, begin ? 0 : X86_MEM32(ctx.esp + 4), page, serial);
    static const bool trace = std::getenv("BO2_MATERIAL_TRACE") != nullptr;
    if (trace) {
        static thread_local unsigned direct[2]{}, queued[2]{};
        ++(cursor ? direct : queued)[begin];
        unsigned count = direct[begin]+queued[begin];
        if (count < 3 || !(count % 500))
            LOGR("Visibility begin %d direct %u queued %u", int(begin), direct[begin], queued[begin]);
    }
    if (!cursor) return false;
    ctx.ecx = begin ? 1 : serial;
    if (!begin) ctx.edx = page;
    kernel::Return(ctx, begin ? cursor : 0, begin ? 0 : 1);
    return true;
}
}
X86_EXTERN_FUNC(__imp__sub_002168A0);
X86_EXTERN_FUNC(__imp__sub_00216940);
X86_FUNC(sub_002168A0) {
    if (!DirectVisibility(true, ctx, base)) __imp__sub_002168A0(ctx, base);
}
X86_FUNC(sub_00216940) {
    if (!DirectVisibility(false, ctx, base)) __imp__sub_00216940(ctx, base);
}

namespace d3d {
bool TryBurnoutScissor(uint32_t, uint32_t, uint32_t);
bool TryBurnoutBufferLock(uint32_t, uint32_t, uint32_t&);
bool TryBurnoutViewport(uint32_t, uint32_t, uint32_t&);
}
namespace {
bool NativeBurnoutState() {
    static const bool enabled = ::burnout::NativeOption("BO2_NATIVE_STATE");
    return enabled;
}
void TraceBurnoutState(const char* label, bool direct) {
    static const bool trace = std::getenv("BO2_MATERIAL_TRACE") != nullptr;
    if (trace) {
        static thread_local unsigned hits[3][2]{};
        auto& n = hits[label[0] == 's' ? 0 : label[0] == 'b' ? 1 : 2][direct];
        if (++n == 1 || !(n % 1000)) LOGR("GPU state %s direct %d count %u", label, int(direct), n);
    }
}
}
// Material updates outside the four mesh wrappers, including inline draws.
X86_FUNC(sub_000ED570) {
    if (!NativeBurnoutState()) return __imp__sub_000ED570(ctx, base);
    const bool direct = d3d::FlushBurnoutMaterials(ctx);
    static const bool trace = std::getenv("BO2_MATERIAL_TRACE") != nullptr;
    if (trace) {
        static thread_local unsigned hits[2]{};
        if (++hits[direct] == 1) LOGR("GPU standalone material direct %d", int(direct));
    }
    if (!direct) return __imp__sub_000ED570(ctx, base);
    ctx.esp += 4;
}
X86_EXTERN_FUNC(__imp__sub_00216A60);
X86_FUNC(sub_00216A60) {
    if (!NativeBurnoutState()) return __imp__sub_00216A60(ctx, base);
    const auto count = X86_MEM32(ctx.esp + 4);
    const auto exclusive = X86_MEM32(ctx.esp + 8);
    bool ok = d3d::TryBurnoutScissor(count, exclusive, X86_MEM32(ctx.esp + 12));
    TraceBurnoutState("scissor", ok);
    if (!ok) return __imp__sub_00216A60(ctx, base);
    ctx.ecx = count;
    ctx.edx = exclusive;
    kernel::Return(ctx, count * 16, 3);
}
X86_EXTERN_FUNC(__imp__sub_0021BE00);
X86_FUNC(sub_0021BE00) {
    if (!NativeBurnoutState()) return __imp__sub_0021BE00(ctx, base);
    uint32_t data = 0;
    bool ok = d3d::TryBurnoutBufferLock(X86_MEM32(ctx.esp + 4), X86_MEM32(ctx.esp + 8), data);
    TraceBurnoutState("buffer", ok);
    if (!ok) return __imp__sub_0021BE00(ctx, base);
    kernel::Return(ctx, data, 2);
}
X86_EXTERN_FUNC(__imp__sub_00218120);
X86_FUNC(sub_00218120) {
    if (!NativeBurnoutState()) return __imp__sub_00218120(ctx, base);
    uint32_t flags = 0;
    bool ok = d3d::TryBurnoutViewport(ctx.ecx, ctx.edx, flags);
    TraceBurnoutState("viewport", ok);
    if (!ok) return __imp__sub_00218120(ctx, base);
    const uint32_t end = ctx.edx + 32;
    ctx.edx = X86_MEM32(ctx.ecx + 0xAC4);  // Y loaded by the FFP path at 0x218227
    ctx.ecx = flags;
    kernel::Return(ctx, end, 0);
}

// European public resource references and texture-level surface views.
X86_EXTERN_FUNC(sub_00128BBF);
namespace {
constexpr uint32_t kPublicRefMask = 0xFFFF;
constexpr uint32_t kResourceTypeMask = 0x70000;
constexpr uint32_t kSurfaceType = 0x50000;
constexpr uint32_t kSurfaceViewFlags = 0x01000000;
constexpr uint32_t kSurfaceAddressMask = 0x0FFFFFFF;

// A view owns this header. Its parent owns the texels.
struct SurfaceViewHeader {
    uint32_t common, data, lock, format, size, parent;
};
static_assert(sizeof(SurfaceViewHeader) == 24);

struct SurfaceViewArgs {
    uint32_t format, size, parent, address;
};

void InitializeSurfaceView(uint8_t* base, uint32_t view, const SurfaceViewArgs& args) {
    const SurfaceViewHeader header{
        kSurfaceViewFlags | kSurfaceType | 1u, args.address & kSurfaceAddressMask,
        0, args.format, args.size, args.parent
    };
    std::memcpy(base + view, &header, sizeof(header));
}

uint32_t FirstReferenceParent(uint8_t* base, uint32_t resource) {
    const uint32_t common = X86_MEM32(resource);
    if ((common & kResourceTypeMask) != kSurfaceType || (common & kPublicRefMask)) return 0;
    return X86_MEM32(resource + offsetof(SurfaceViewHeader, parent));
}

// The original AddRef saves ESI on each level. Use those frames to walk
// the chain without growing the host stack. Keep the caller-visible stack
// contents, return addresses and volatile registers in this adapter.
struct PublicReferenceFrames {
    X86Context& ctx;
    uint8_t* base;
    const uint32_t end;

    PublicReferenceFrames(X86Context& cpu, uint8_t* memory)
        : ctx(cpu), base(memory), end(cpu.esp + 8) {
        X86_PUSH32(ctx.esi);
        ctx.esi = X86_MEM32(ctx.esp + 8);
    }
    uint32_t resource() const { return ctx.esi; }
    void enterParent(uint32_t parent) {
        X86_PUSH32(parent);
        X86_PUSH32(0x217307u);
        X86_PUSH32(ctx.esi);
        ctx.esi = parent;
    }
    bool leave(uint32_t common) {
        ctx.edx = common;
        ctx.eax = common & kPublicRefMask;
        ctx.esi = X86_MEM32(ctx.esp);
        ctx.esp += 12; // saved ESI, return address, resource
        return ctx.esp != end;
    }
};

bool AddBurnoutPublicReference(X86Context& ctx, uint8_t* base) {
    PublicReferenceFrames frames(ctx, base);
    bool acquiredParent = false;
    while (const uint32_t parent = FirstReferenceParent(base, frames.resource())) {
        frames.enterParent(parent);
        acquiredParent = true;
    }
    // Acquire ancestors before children. Preserve the original carry into
    // the whole common word when the low 16-bit counter wraps.
    for (;;) {
        const uint32_t resource = frames.resource();
        const uint32_t common = X86_MEM32(resource) + 1u;
        X86_MEM32(resource) = common;
        if (!frames.leave(common)) return acquiredParent;
    }
}

void TraceSurfaceView(bool acquiredParent) {
    static const bool trace = std::getenv("BO2_MATERIAL_TRACE") != nullptr;
    if (!trace) return;
    static thread_local unsigned hits[2]{};
    auto& count = hits[acquiredParent];
    if (++count == 1 || count % 10000 == 0)
        LOGR("GPU surface view native parentChain %u count %u", unsigned(acquiredParent), count);
}
} // namespace

X86_EXTERN_FUNC(__imp__sub_002172E0);
X86_FUNC(sub_002172E0) {
    if (!NativeBurnoutState()) return __imp__sub_002172E0(ctx, base);
    AddBurnoutPublicReference(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_002173F0);
X86_FUNC(sub_002173F0) {
    if (!NativeBurnoutState()) return __imp__sub_002173F0(ctx, base);
    constexpr uint32_t allocationTag = 0x64800000;
    X86_PUSH32(ctx.esi);
    X86_PUSH32(allocationTag);
    X86_PUSH32(sizeof(SurfaceViewHeader));
    X86_PUSH32(0x2173FDu);
    sub_00128BBF(ctx, base);
    const uint32_t view = ctx.eax;
    if (view) {
        const SurfaceViewArgs args{X86_MEM32(ctx.esp + 8), X86_MEM32(ctx.esp + 12),
                                   X86_MEM32(ctx.esp + 16), X86_MEM32(ctx.esp + 20)};
        InitializeSurfaceView(base, view, args);
        ctx.esi = view;
        ctx.ecx = args.format;
        X86_PUSH32(args.parent);
        X86_PUSH32(0x21743Bu);
        const bool acquiredParent = AddBurnoutPublicReference(ctx, base);
        ctx.eax = view;
        TraceSurfaceView(acquiredParent);
    }
    ctx.esi = X86_MEM32(ctx.esp);
    ctx.esp += 8 + sizeof(SurfaceViewArgs); // saved ESI, return address, arguments
}
