#include "app/app.h"
#include "core/input.h"
#include "cpu/x86_ops.h"
#include "kernel/memory.h"
#include "xdk/hle.h"
#include <atomic>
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
        list->count = 3;
        label(0, "Mode  %s", screenNames[unsigned(draft.display_mode)]);
        label(1, "Scale  %u%%", draft.render_percent);
        label(2, "Back");
    } else {
        list->count = 7;
        int n = ProfileIndex();
        label(0, "Preset  %s %u%%", n < 0 ? "Custom" : profiles[n].name, draft.render_percent);
        if (draft.width)
            label(1, "Resolution  %u x %u", draft.width, draft.height);
        else
            label(1, "Resolution  Auto");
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
void Adjust(bool display, unsigned row, int dir) {
    if (display) {
        if (row >= 2) return;
        if (row == 0)
            draft.display_mode = app::DisplayMode(Next(screenNames, unsigned(draft.display_mode), dir));
        if (row == 1)
            draft.render_percent = Cycle(scales, draft.render_percent, dir);
    } else if (row == 0) {
        int n = ProfileIndex();
        auto q = profiles[n < 0 ? (dir > 0 ? 0 : std::size(profiles) - 1) : Next(profiles, n, dir)];
        draft.render_percent = q.scale;
        draft.ssaa = q.aa;
        draft.aniso = q.af;
        draft.car_shadows = q.shadows;
    } else if (row == 1) {
        unsigned i = 0;
        for (unsigned j = 0; j < std::size(modes); ++j)
            if (modes[j].width == draft.width && modes[j].height == draft.height)
                i = j;
        auto m = modes[Next(modes, i, dir)];
        draft.width = m.width;
        draft.height = m.height;
    } else if (row == 2)
        draft.ssaa = Cycle(aa, draft.ssaa, dir);
    else if (row == 3)
        draft.aniso = Cycle(af, draft.aniso, dir);
    else if (row == 4)
        draft.car_shadows = Next(shadowNames, draft.car_shadows, dir);
    else return;
    // Publish the last change at the next host frame boundary.
    std::lock_guard lock(changes);
    saved = draft;
    queued = true;
}

void Change(uint8_t *base, List *list, int dir, bool confirm) {
    auto row = list->selected;
    if (page == 2 && row == 2 && confirm) {
        page = 1;
        list->selected = 5;
    } else if (page == 1 && row == 5 && confirm) {
        page = 2;
        list->selected = 0;
    } else if (page == 1 && row == 6 && confirm) {
        Leave(base, list);
        return;
    } else {
        Adjust(page == 2, row, dir);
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
        add("Quality"); add("Display"); add("Back");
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
        if (cancel || (confirm && row==2)) {
            page=OptionsPage;
            list->selected=1;
        } else if (confirm && row<2) {
            page=row==0 ? QualityPage : DisplayPage;
            list->selected=0;
        }
    } else if (cancel || (confirm && row + 1 == list->count)) {
        list->selected=page==QualityPage ? 0 : 1;
        page=GraphicsPage;
    } else if (row + 1 < list->count) {
        constexpr unsigned quality[] = {0, 2, 3, 4};
        if (page == QualityPage && row < std::size(quality))
            Adjust(false, quality[row], confirm ? 1 : dir);
        else if (page == DisplayPage && row < 3)
            Adjust(row != 0, row ? row - 1 : 1, confirm ? 1 : dir);
    }
    if (pauseOwner) PauseLabels(base,list);
    BindPause(ctx,base,self,pauseOwner ? pauseList : self+4);
    ctx.esp+=8;
}
