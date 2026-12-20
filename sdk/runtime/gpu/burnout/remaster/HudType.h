#pragma once

#include <d2d1.h>
#include <initializer_list>
#include <wrl/client.h>

namespace gpu::remaster::hud {

// Integer texel bounds of the rebuilt UV cells. Shared transparent gutters
// are included. Ligatures, special letters, button symbols and the remaining
// pictograms are copied from the original atlas by the caller.
inline bool hasGlyph(unsigned x, unsigned y) {
    if (x == 0 || x >= 256 || y == 0 || y % 30 == 0) return false;
    if (y < 30) return x < 254;                     // a-u, including ordinal suffixes
    if (y < 60) return x < 255;                     // v-z, A-O, comma
    if (y < 90) return x < 254;                     // P-Z, 0-7, period
    if (y < 120) return x < 104 || (x >= 124 && x < 225) || (x >= 239 && x < 251);
    if (y < 150) return x < 65 || (x >= 79 && x < 143) || (x >= 157 && x < 254);
    if (y < 180) return x < 16 || (x >= 36 && x < 128) || (x >= 143 && x < 220) ||
                        (x >= 238 && x < 255);
    if (y < 210) return x < 53 || (x >= 140 && x < 151);
    return y < 240 && x >= 173 && x < 230;          // opponent position marker
}

namespace type_detail {

// Local coordinates start at the cap line. The baseline is at 21, the
// lowercase shoulder at 3 and the two descenders reach 23. One atlas unit
// equals six output pixels. Counters are closed subpaths with alternate fill.
struct Pen {
    ID2D1GeometrySink& sink;
    float left = 0, top = 0;

    void origin(float x, float y) { left = x; top = y; }
    D2D1_POINT_2F point(float x, float y) const { return {left + x, top + y}; }
    void move(float x, float y) { sink.BeginFigure(point(x, y), D2D1_FIGURE_BEGIN_FILLED); }
    void line(float x, float y) { sink.AddLine(point(x, y)); }
    void curve(float a, float b, float c, float d, float x, float y) {
        const D2D1_BEZIER_SEGMENT arc{point(a, b), point(c, d), point(x, y)};
        sink.AddBezier(&arc);
    }
    void close() { sink.EndFigure(D2D1_FIGURE_END_CLOSED); }
    void outline(std::initializer_list<D2D1_POINT_2F> points) {
        auto it = points.begin();
        move(it->x, it->y);
        while (++it != points.end()) line(it->x, it->y);
        close();
    }
    void box(float x0, float y0, float x1, float y1) {
        outline({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
    }
    // Narrow, round-ended counter in the O, Q and tabular digits.
    void slot(float y0, float y1) {
        move(5, y0 + 1.2f);
        curve(5, y0 + .35f, 5.35f, y0, 6, y0);
        curve(6.65f, y0, 7, y0 + .35f, 7, y0 + 1.2f);
        line(7, y1 - 1.2f);
        curve(7, y1 - .35f, 6.65f, y1, 6, y1);
        curve(5.35f, y1, 5, y1 - .35f, 5, y1 - 1.2f);
        close();
    }
    // The left side of the counter is flat where it meets a vertical stem.
    void bowl(float y0, float y1) {
        move(5, y0);
        curve(6.65f, y0, 7, y0 + .2f, 7, y0 + 1.55f);
        line(7, y1 - 1.55f);
        curve(7, y1 - .2f, 6.65f, y1, 5, y1);
        close();
    }
    void roundBody(float shoulder) {
        move(6, 0);
        curve(10.09f, 0, 12, 2.08f, 12, shoulder);
        line(12, 21 - shoulder);
        curve(12, 18.92f, 10.09f, 21, 6, 21);
        curve(1.91f, 21, 0, 18.92f, 0, 21 - shoulder);
        line(0, shoulder);
        curve(0, 2.08f, 1.91f, 0, 6, 0);
        close();
    }
};

inline void digits(Pen& p) {
    p.origin(155, 66); // 0
    p.roundBody(5.3f);
    p.slot(3, 18);

    p.origin(168, 66); // 1
    p.move(5.75f, 0);
    p.line(8, 0); p.line(8, 21); p.line(3, 21); p.line(3, 5.45f);
    p.curve(2.2f, 5.2f, 1.15f, 5.1f, 0, 5.08f);
    p.line(0, 3.02f);
    p.curve(2.85f, 2.8f, 4.72f, 1.8f, 5.75f, 0);
    p.close();

    p.origin(177, 66); // 2
    p.move(0, 7); p.line(0, 5.9f);
    p.curve(0, 1.82f, 1.59f, 0, 5.35f, 0);
    p.curve(9.06f, 0, 11, 2.15f, 11, 5.65f);
    p.curve(11, 8.14f, 9.69f, 10.61f, 7.87f, 13.96f);
    p.line(5.58f, 18); p.line(11, 18); p.line(11, 21); p.line(0, 21);
    p.curve(0, 18.27f, .88f, 16.4f, 2.59f, 13.55f);
    p.line(4.83f, 9.15f);
    p.curve(5.72f, 7.32f, 6.35f, 5.86f, 6.35f, 4.41f);
    p.curve(6.35f, 3.5f, 6, 3, 5.12f, 3);
    p.curve(4.26f, 3, 4, 3.52f, 4, 4.68f);
    p.line(4, 7); p.close();

    p.origin(189, 66); // 3
    p.move(0, 7); p.line(0, 5.55f);
    p.curve(0, 1.37f, 1.5f, 0, 5.35f, 0);
    p.curve(9.7f, 0, 11, 1.96f, 11, 5.35f);
    p.curve(11, 7.88f, 10.5f, 8.88f, 8.6f, 9.55f);
    p.curve(10.55f, 10.19f, 11, 11.48f, 11, 14.28f);
    p.line(11, 15.72f);
    p.curve(11, 19.2f, 9.38f, 21, 5.51f, 21);
    p.curve(1.8f, 21, 0, 19.06f, 0, 15.65f);
    p.line(0, 12); p.line(4, 12); p.line(4, 16.55f);
    p.curve(4, 17.55f, 4.29f, 18, 5, 18);
    p.curve(5.75f, 18, 6, 17.54f, 6, 16.48f);
    p.line(6, 13.23f);
    p.curve(6, 11.35f, 5.52f, 11, 3, 11);
    p.line(3, 8);
    p.curve(5.54f, 8, 6, 7.68f, 6, 5.98f);
    p.line(6, 4.43f);
    p.curve(6, 3.45f, 5.68f, 3, 5, 3);
    p.curve(4.32f, 3, 4, 3.47f, 4, 4.47f);
    p.line(4, 7); p.close();

    p.origin(201, 66); // 4
    p.outline({{3.66f, 0}, {10, 0}, {10, 12}, {12, 12}, {12, 17},
               {10, 17}, {10, 21}, {5, 21}, {5, 17}, {0, 17}, {0, 11.76f}});
    p.outline({{5, 3.02f}, {5, 12}, {2.52f, 12}});

    p.origin(214, 66); // 5
    p.move(0, 0); p.line(11, 0); p.line(11, 3); p.line(5, 3); p.line(5, 7.41f);
    p.curve(5.7f, 6.51f, 6.48f, 6, 7.85f, 6);
    p.curve(10.16f, 6, 11, 7.45f, 11, 10.78f);
    p.line(11, 15.42f);
    p.curve(11, 19.45f, 9.46f, 21, 5.45f, 21);
    p.curve(1.8f, 21, 0, 18.98f, 0, 15.53f);
    p.line(0, 13); p.line(4, 13); p.line(4, 16.41f);
    p.curve(4, 17.59f, 4.31f, 18, 5, 18);
    p.curve(5.69f, 18, 6, 17.56f, 6, 16.41f);
    p.line(6, 10.36f);
    p.curve(6, 9.43f, 5.63f, 9, 5, 9);
    p.curve(4.33f, 9, 4, 9.47f, 4, 10.31f);
    p.line(4, 11); p.line(0, 11); p.close();

    p.origin(226, 66); // 6
    p.move(12, 6); p.line(7, 6); p.line(7, 4.39f);
    p.curve(7, 3.5f, 6.7f, 3, 6, 3);
    p.curve(5.3f, 3, 5, 3.5f, 5, 4.57f);
    p.line(5, 8.86f);
    p.curve(5.86f, 7.65f, 6.89f, 7, 8.49f, 7);
    p.curve(10.99f, 7, 12, 8.62f, 12, 11.7f);
    p.line(12, 15.72f);
    p.curve(12, 19.27f, 10.13f, 21, 6, 21);
    p.curve(1.8f, 21, 0, 19, 0, 15.24f);
    p.line(0, 5.93f);
    p.curve(0, 1.9f, 1.82f, 0, 6, 0);
    p.curve(10.18f, 0, 12, 1.95f, 12, 5.55f);
    p.close();
    p.slot(10, 18);

    p.origin(239, 66); // 7
    p.outline({{0, 0}, {10, 0}, {10, 3.56f}, {6.03f, 21}, {1, 21},
               {5.46f, 3}, {0, 3}});

    p.origin(1, 96); // 8
    p.move(6, 0);
    p.curve(10.25f, 0, 12, 1.7f, 12, 5.65f);
    p.curve(12, 7.8f, 11.38f, 8.87f, 9.93f, 9.49f);
    p.curve(11.48f, 10.21f, 12, 11.54f, 12, 13.38f);
    p.line(12, 15.9f);
    p.curve(12, 19.38f, 10.27f, 21, 6, 21);
    p.curve(1.73f, 21, 0, 19.38f, 0, 15.9f);
    p.line(0, 13.38f);
    p.curve(0, 11.54f, .52f, 10.21f, 2.07f, 9.49f);
    p.curve(.62f, 8.87f, 0, 7.8f, 0, 5.65f);
    p.curve(0, 1.7f, 1.75f, 0, 6, 0);
    p.close();
    p.slot(3, 8); p.slot(11, 18);

    p.origin(14, 96); // 9
    p.move(0, 15); p.line(5, 15); p.line(5, 16.55f);
    p.curve(5, 17.56f, 5.28f, 18, 6, 18);
    p.curve(6.72f, 18, 7, 17.56f, 7, 16.44f);
    p.line(7, 12.21f);
    p.curve(6.16f, 13.42f, 5.09f, 14, 3.46f, 14);
    p.curve(1.05f, 14, 0, 12.48f, 0, 9.22f);
    p.line(0, 5.18f);
    p.curve(0, 1.76f, 1.88f, 0, 6, 0);
    p.curve(10.21f, 0, 12, 1.9f, 12, 5.93f);
    p.line(12, 15.2f);
    p.curve(12, 19.09f, 10.17f, 21, 6, 21);
    p.curve(1.83f, 21, 0, 19.07f, 0, 15.48f);
    p.close();
    p.slot(3, 11);
}

inline void capitalA(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{4, 0}, {10.83f, 0}, {14.44f, 21}, {9.28f, 21}, {9.36f, 17},
               {5.64f, 17}, {5.72f, 21}, {.56f, 21}});
    p.outline({{7.5f, 3.65f}, {8.86f, 13}, {6.1f, 13}});
}

inline void capitalC(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(12, 9); p.line(7, 9); p.line(7, 5.29f);
    p.curve(7, 4.41f, 6.65f, 4, 6, 4);
    p.curve(5.35f, 4, 5, 4.41f, 5, 5.29f);
    p.line(5, 15.71f);
    p.curve(5, 16.59f, 5.35f, 17, 6, 17);
    p.curve(6.65f, 17, 7, 16.59f, 7, 15.71f);
    p.line(7, 12); p.line(12, 12); p.line(12, 15.14f);
    p.curve(12, 18.84f, 10, 21, 6, 21);
    p.curve(2, 21, 0, 18.84f, 0, 15.14f);
    p.line(0, 5.86f);
    p.curve(0, 2.03f, 1.97f, 0, 6, 0);
    p.curve(10.03f, 0, 12, 2.03f, 12, 5.86f);
    p.close();
}

inline void capitalE(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{0, 0}, {8, 0}, {8, 4}, {5, 4}, {5, 8}, {8, 8}, {8, 12},
               {5, 12}, {5, 17}, {9, 17}, {9, 21}, {0, 21}});
}

inline void capitalN(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{0, 0}, {4, 0}, {6.55f, 9.1f}, {7, 0}, {12, 0}, {12, 21},
               {8, 21}, {5.45f, 11.9f}, {5, 21}, {0, 21}});
}

inline void capitalO(Pen& p, float x, float y) {
    p.origin(x, y);
    p.roundBody(6.1f); p.slot(4, 17);
}

inline void capitalU(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(0, 0); p.line(5, 0); p.line(5, 15.49f);
    p.curve(5, 16.55f, 5.31f, 17, 6, 17);
    p.curve(6.69f, 17, 7, 16.55f, 7, 15.49f);
    p.line(7, 0); p.line(12, 0); p.line(12, 15.39f);
    p.curve(12, 19.24f, 10.14f, 21, 6, 21);
    p.curve(1.86f, 21, 0, 19.24f, 0, 15.39f);
    p.close();
}

inline void capitalY(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{0, 0}, {4.7f, 0}, {5.91f, 7.75f}, {6.5f, 9.77f}, {7.09f, 7.75f}, {8.3f, 0}, {13, 0}, {9, 13.45f},
               {9, 21}, {4, 21}, {4, 13.45f}});
}

inline void capitals(Pen& p) {
    capitalA(p, 70, 36);

    p.origin(86, 36); // B
    p.move(0, 0); p.line(6.7f, 0);
    p.curve(10.49f, 0, 12, 1.24f, 12, 5);
    p.line(12, 6.25f);
    p.curve(12, 8.27f, 11.39f, 9.07f, 9.47f, 9.6f);
    p.curve(11.45f, 10.1f, 12, 11.32f, 12, 13.45f);
    p.line(12, 16.19f);
    p.curve(12, 19.89f, 10.93f, 21, 7.12f, 21);
    p.line(0, 21); p.close();
    p.bowl(4, 8); p.bowl(12, 17);

    capitalC(p, 99, 36);

    p.origin(112, 36); // D
    p.move(0, 0); p.line(5.62f, 0);
    p.curve(10.44f, 0, 12, 1.23f, 12, 5.53f);
    p.line(12, 15.66f);
    p.curve(12, 19.83f, 10.94f, 21, 6.26f, 21);
    p.line(0, 21); p.close(); p.bowl(4, 17);

    capitalE(p, 125, 36);
    p.origin(135, 36); // F
    p.outline({{0, 0}, {9, 0}, {9, 4}, {5, 4}, {5, 8}, {9, 8}, {9, 12},
               {5, 12}, {5, 21}, {0, 21}});

    p.origin(145, 36); // G
    p.move(12, 8); p.line(7, 8); p.line(7, 5.3f);
    p.curve(7, 4.39f, 6.68f, 4, 6, 4);
    p.curve(5.32f, 4, 5, 4.39f, 5, 5.3f);
    p.line(5, 15.7f);
    p.curve(5, 16.61f, 5.32f, 17, 6, 17);
    p.curve(6.68f, 17, 7, 16.61f, 7, 15.7f);
    p.line(7, 13); p.line(6, 13); p.line(6, 10); p.line(12, 10);
    p.line(12, 21); p.line(9, 21); p.line(8.7f, 19.98f);
    p.curve(7.96f, 20.68f, 6.86f, 21, 5.41f, 21);
    p.curve(1.73f, 21, 0, 19.05f, 0, 15.07f);
    p.line(0, 6.09f);
    p.curve(0, 1.99f, 1.96f, 0, 6, 0);
    p.curve(10.04f, 0, 12, 1.99f, 12, 6.09f);
    p.close();

    p.origin(158, 36); // H
    p.outline({{0, 0}, {5, 0}, {5, 8}, {7, 8}, {7, 0}, {12, 0}, {12, 21},
               {7, 21}, {7, 12}, {5, 12}, {5, 21}, {0, 21}});
    p.origin(171, 36); // I
    p.box(0, 0, 5, 21);
    p.origin(177, 36); // J
    p.move(2, 0); p.line(7, 0); p.line(7, 17);
    p.curve(7, 19.54f, 5.75f, 21, 3.58f, 21);
    p.line(0, 21); p.line(0, 17);
    p.curve(1.73f, 17, 2, 16.85f, 2, 15.22f);
    p.close();

    p.origin(185, 36); // K
    p.outline({{0, 0}, {5, 0}, {5, 8.4f}, {7.49f, 0}, {12.51f, 0}, {9.45f, 10},
               {12.51f, 21}, {7.49f, 21}, {5, 11.9f}, {5, 21}, {0, 21}});
    p.origin(199, 36); // L
    p.outline({{0, 0}, {5, 0}, {5, 17}, {8, 17}, {8, 21}, {0, 21}});
    p.origin(208, 36); // M
    p.outline({{0, 0}, {6.77f, 0}, {8.5f, 9.75f}, {10.23f, 0}, {16, 0}, {16, 21},
               {11, 21}, {10.69f, 7.57f}, {9.05f, 21}, {6.95f, 21}, {5.31f, 7.57f}, {5, 21}, {0, 21}});
    capitalN(p, 225, 36);
    capitalO(p, 238, 36);

    p.origin(1, 66); // P
    p.move(0, 0); p.line(6.42f, 0);
    p.curve(10.53f, 0, 12, 1.35f, 12, 5.26f);
    p.line(12, 8.49f);
    p.curve(12, 11.93f, 10.85f, 13, 7, 13);
    p.line(5, 13); p.line(5, 21); p.line(0, 21);
    p.close(); p.bowl(4, 9);

    p.origin(14, 66); // Q
    p.move(6, 0);
    p.curve(10.04f, 0, 12, 2.08f, 12, 6.12f);
    p.line(12, 14.94f);
    p.curve(12, 17.65f, 11.28f, 19.05f, 8.64f, 19.77f);
    p.curve(8.67f, 20.86f, 9.4f, 21, 10.55f, 21);
    p.line(12, 21); p.line(12, 23); p.line(8.77f, 23);
    p.curve(6.24f, 23, 5.1f, 22.75f, 5, 20.97f);
    p.curve(1.58f, 20.76f, 0, 19, 0, 15.13f);
    p.line(0, 6.12f);
    p.curve(0, 2.08f, 1.91f, 0, 6, 0);
    p.close(); p.slot(4, 17);

    p.origin(27, 66); // R
    p.move(0, 0); p.line(6.43f, 0);
    p.curve(10.5f, 0, 12, 1.18f, 12, 5.23f);
    p.line(12, 7.16f);
    p.curve(12, 9.06f, 11.42f, 9.87f, 9.59f, 10.36f);
    p.curve(11.47f, 10.83f, 12, 11.87f, 12, 14.06f);
    p.line(12, 21); p.line(7, 21); p.line(7, 13.79f);
    p.curve(7, 12.35f, 6.67f, 12, 5, 12);
    p.line(5, 21); p.line(0, 21);
    p.close(); p.bowl(4, 8);

    p.origin(40, 66); // S
    p.move(12, 6); p.line(7, 6); p.line(7, 5.2f);
    p.curve(7, 4.31f, 6.71f, 4, 6, 4);
    p.curve(5.26f, 4, 5, 4.44f, 5, 5.24f);
    p.curve(5, 6.11f, 5.66f, 6.44f, 7.58f, 7.73f);
    p.line(9.58f, 9.21f);
    p.curve(12.16f, 11.16f, 13, 12.25f, 13, 15.19f);
    p.curve(13, 19.65f, 11.24f, 21, 6.47f, 21);
    p.curve(1.74f, 21, 0, 19.19f, 0, 15.31f);
    p.line(0, 14); p.line(5, 14); p.line(5, 15.56f);
    p.curve(5, 16.64f, 5.39f, 17, 6.5f, 17);
    p.curve(7.57f, 17, 8, 16.57f, 8, 15.52f);
    p.curve(8, 14.31f, 7.5f, 13.99f, 6.25f, 12.98f);
    p.line(3.12f, 10.88f);
    p.curve(.84f, 9.18f, 0, 7.95f, 0, 5.5f);
    p.curve(0, 1.22f, 1.69f, 0, 6, 0);
    p.curve(10.54f, 0, 12, 1.44f, 12, 5.31f);
    p.close();

    p.origin(54, 66); // T
    p.outline({{0, 0}, {11, 0}, {11, 4}, {8, 4}, {8, 21}, {3, 21}, {3, 4}, {0, 4}});
    capitalU(p, 66, 66);

    p.origin(79, 66); // V
    p.outline({{0, 0}, {5, 0}, {6.5f, 14.9f}, {8, 0}, {13, 0}, {9.76f, 21}, {3.24f, 21}});
    p.origin(93, 66); // W
    p.outline({{0, 0}, {5, 0}, {6.43f, 14.9f}, {8.27f, 0}, {12.73f, 0}, {14.57f, 14.9f},
               {16, 0}, {21, 0}, {18.29f, 21}, {12.38f, 21}, {10.5f, 9.03f},
               {8.62f, 21}, {2.71f, 21}});
    p.origin(115, 66); // X
    p.outline({{0, 0}, {3.91f, 0}, {6.47f, 6.59f}, {9.34f, 0}, {13.69f, 0}, {9.45f, 9.31f},
               {13.44f, 21}, {9.12f, 21}, {6.42f, 11.82f}, {3.91f, 21}, {0, 21},
               {0, 19.5f}, {3.51f, 9.31f}, {0, 1.14f}});
    capitalY(p, 130, 66);
    p.origin(144, 66); // Z
    p.outline({{1, 0}, {10, 0}, {10, 4}, {5.42f, 17}, {10, 17},
               {10, 21}, {0, 21}, {0, 17.99f}, {4.86f, 4}, {1, 4}});
}

inline void units(Pen& p) {
    p.origin(87, 6); // h
    p.move(0, 0); p.line(5, 0); p.line(5, 4.67f);
    p.curve(5.83f, 3.5f, 6.84f, 3, 8.48f, 3);
    p.curve(11.04f, 3, 12, 4.65f, 12, 7.68f);
    p.line(12, 21); p.line(7, 21); p.line(7, 7.35f);
    p.curve(7, 6.4f, 6.65f, 6, 6, 6);
    p.curve(5.35f, 6, 5, 6.4f, 5, 7.35f);
    p.line(5, 21); p.line(0, 21); p.close();

    p.origin(113, 6); // k
    p.outline({{0, 0}, {5, 0}, {5.5f, 8.65f}, {8.49f, 3}, {12, 3},
               {7.96f, 10.61f}, {12, 21}, {8.49f, 21}, {5.5f, 12.91f}, {5, 21}, {0, 21}});

    p.origin(132, 6); // m
    p.move(0, 3); p.line(5, 3); p.line(5, 4.94f);
    p.curve(5.83f, 3.63f, 7, 3, 8.48f, 3);
    p.curve(10.03f, 3, 11, 3.63f, 11.6f, 4.99f);
    p.curve(12.56f, 3.56f, 13.72f, 3, 15.43f, 3);
    p.curve(18.04f, 3, 19, 4.65f, 19, 7.68f);
    p.line(19, 21); p.line(14, 21); p.line(14, 7.35f);
    p.curve(14, 6.4f, 13.65f, 6, 13, 6);
    p.curve(12.35f, 6, 12, 6.4f, 12, 7.35f);
    p.line(12, 21); p.line(7, 21); p.line(7, 7.35f);
    p.curve(7, 6.4f, 6.65f, 6, 6, 6);
    p.curve(5.35f, 6, 5, 6.4f, 5, 7.35f);
    p.line(5, 21); p.line(0, 21); p.close();

    p.origin(178, 6); // p
    p.move(0, 3); p.line(5, 3); p.line(5, 4.86f);
    p.curve(5.88f, 3.61f, 7.03f, 3, 8.55f, 3);
    p.curve(11.08f, 3, 12, 4.59f, 12, 7.56f);
    p.line(12, 16.44f);
    p.curve(12, 19.41f, 11.08f, 21, 8.55f, 21);
    p.curve(7.03f, 21, 5.88f, 20.39f, 5, 19.14f);
    p.line(5, 23); p.line(0, 23); p.close(); p.slot(6, 18);

    p.origin(140, 185); // /
    p.outline({{6.5f, 0}, {10.6f, 0}, {4.57f, 22}, {.48f, 22}});
}


// Lowercase paths use the x-height as their origin. Reuse these exact
// outlines under the accent marks so a word keeps the same stroke weight.
inline void smallA(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(0, 7); p.line(0, 5);
    p.curve(0, 1.83f, 1.98f, 0, 6, 0);
    p.curve(10.27f, 0, 12, 1.62f, 12, 5.57f);
    p.line(12, 18); p.line(7, 18); p.line(7, 16.37f);
    p.curve(6.11f, 17.56f, 5.1f, 18, 3.64f, 18);
    p.curve(1.02f, 18, 0, 16.49f, 0, 13.95f);
    p.line(0, 11.96f);
    p.curve(0, 9.6f, 1.08f, 9.02f, 3.21f, 8.31f);
    p.line(5.26f, 7.6f);
    p.curve(6.66f, 7.09f, 7, 6.87f, 7, 5.81f);
    p.line(7, 4.36f);
    p.curve(7, 3.45f, 6.66f, 3, 6, 3);
    p.curve(5.32f, 3, 5, 3.45f, 5, 4.36f);
    p.line(5, 7); p.close();
    p.move(7, 9.43f);
    p.curve(5.82f, 10.02f, 5, 10.62f, 5, 11.7f);
    p.line(5, 13.72f);
    p.curve(5, 14.59f, 5.35f, 15, 6, 15);
    p.curve(6.65f, 15, 7, 14.59f, 7, 13.72f); p.close();
}

inline void smallC(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(11, 7); p.line(7, 7); p.line(7, 4.29f);
    p.curve(7, 3.41f, 6.65f, 3, 6, 3);
    p.curve(5.35f, 3, 5, 3.41f, 5, 4.29f);
    p.line(5, 13.71f);
    p.curve(5, 14.59f, 5.35f, 15, 6, 15);
    p.curve(6.65f, 15, 7, 14.59f, 7, 13.71f);
    p.line(7, 10); p.line(11, 10); p.line(11, 12.62f);
    p.curve(11, 15.91f, 9.12f, 18, 5.52f, 18);
    p.curve(1.88f, 18, 0, 15.86f, 0, 12.62f);
    p.line(0, 5.38f);
    p.curve(0, 1.91f, 1.82f, 0, 5.52f, 0);
    p.curve(9.16f, 0, 11, 2.12f, 11, 5.38f);
    p.close();
}

inline void smallE(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(12, 9); p.line(5, 9); p.line(5, 13.65f);
    p.curve(5, 14.59f, 5.3f, 15, 6, 15);
    p.curve(6.7f, 15, 7, 14.59f, 7, 13.65f);
    p.line(7, 10); p.line(12, 10); p.line(12, 12.67f);
    p.curve(12, 16.21f, 10.02f, 18, 6, 18);
    p.curve(1.91f, 18, 0, 16.16f, 0, 12.66f);
    p.line(0, 5.34f);
    p.curve(0, 1.95f, 1.92f, 0, 6, 0);
    p.curve(10.03f, 0, 12, 1.95f, 12, 5.34f);
    p.close();
    p.move(5, 6); p.line(5, 4.31f);
    p.curve(5, 3.4f, 5.32f, 3, 6, 3);
    p.curve(6.68f, 3, 7, 3.4f, 7, 4.31f);
    p.line(7, 6); p.close();
}

inline void smallN(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(0, 0); p.line(5, 0); p.line(5, 1.89f);
    p.curve(5.88f, .61f, 7.03f, 0, 8.55f, 0);
    p.curve(11.08f, 0, 12, 1.59f, 12, 4.56f);
    p.line(12, 18); p.line(7, 18); p.line(7, 4.35f);
    p.curve(7, 3.4f, 6.65f, 3, 6, 3);
    p.curve(5.35f, 3, 5, 3.4f, 5, 4.35f);
    p.line(5, 18); p.line(0, 18); p.close();
}

inline void smallO(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(6, 0);
    p.curve(10, 0, 12, 1.94f, 12, 5.44f);
    p.line(12, 12.56f);
    p.curve(12, 16.06f, 10, 18, 6, 18);
    p.curve(2, 18, 0, 16.06f, 0, 12.56f);
    p.line(0, 5.44f);
    p.curve(0, 1.94f, 2, 0, 6, 0);
    p.close(); p.slot(3, 15);
}

inline void smallU(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(0, 0); p.line(5, 0); p.line(5, 13.65f);
    p.curve(5, 14.6f, 5.35f, 15, 6, 15);
    p.curve(6.65f, 15, 7, 14.6f, 7, 13.65f);
    p.line(7, 0); p.line(12, 0); p.line(12, 18);
    p.line(7, 18); p.line(7, 16.11f);
    p.curve(6.12f, 17.39f, 4.97f, 18, 3.45f, 18);
    p.curve(.92f, 18, 0, 16.41f, 0, 13.44f);
    p.close();
}

inline void smallY(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(0, 0); p.line(4.72f, 0); p.line(6.57f, 12.3f);
    p.line(7.17f, 0); p.line(11.7f, 0); p.line(9.75f, 16.42f);
    p.curve(9.42f, 19.25f, 7.89f, 20, 4.97f, 20);
    p.line(1, 20); p.line(1, 17); p.line(3.95f, 17);
    p.close();
}

inline void lowercase(Pen& p) {
    smallA(p, 1, 9);
    p.origin(14, 9); // b
    p.move(0, -3); p.line(5, -3); p.line(5, 1.65f);
    p.curve(5.88f, .61f, 7.03f, 0, 8.55f, 0);
    p.curve(11.08f, 0, 12, 1.59f, 12, 4.56f);
    p.line(12, 13.44f);
    p.curve(12, 16.41f, 11.08f, 18, 8.55f, 18);
    p.curve(7.03f, 18, 5.88f, 17.39f, 5, 16.35f);
    p.line(5, 18); p.line(0, 18); p.close(); p.slot(3, 15);
    smallC(p, 27, 9);
    p.origin(39, 9); // d
    p.move(12, -3); p.line(12, 18); p.line(7, 18); p.line(7, 16.35f);
    p.curve(6.12f, 17.39f, 4.97f, 18, 3.45f, 18);
    p.curve(.92f, 18, 0, 16.41f, 0, 13.44f);
    p.line(0, 4.56f);
    p.curve(0, 1.59f, .92f, 0, 3.45f, 0);
    p.curve(4.97f, 0, 6.12f, .61f, 7, 1.65f);
    p.line(7, -3); p.close(); p.slot(3, 15);
    smallE(p, 52, 9);
    p.origin(65, 9); // f
    p.move(1, 18); p.line(1, 4); p.line(0, 4); p.line(0, 1); p.line(1, 1);
    p.curve(1, -2.29f, 1.9f, -3, 4.86f, -3);
    p.line(8, -3); p.line(8, 0); p.line(6.59f, 0);
    p.curve(5.69f, 0, 5.32f, .22f, 5.32f, 1);
    p.line(8, 1); p.line(8, 4); p.line(6, 4); p.line(6, 18); p.close();
    p.origin(74, 9); // g
    p.move(12, 0); p.line(12, 15.26f);
    p.curve(12, 18.59f, 10.37f, 20, 6.02f, 20);
    p.curve(1.89f, 20, 0, 18.78f, 0, 16);
    p.line(5, 16);
    p.curve(5, 16.73f, 5.35f, 17, 6, 17);
    p.curve(6.65f, 17, 7, 16.61f, 7, 15.8f);
    p.line(7, 13.34f);
    p.curve(6.12f, 14.39f, 4.97f, 15, 3.45f, 15);
    p.curve(.92f, 15, 0, 13.41f, 0, 10.44f);
    p.line(0, 4.56f);
    p.curve(0, 1.59f, .92f, 0, 3.45f, 0);
    p.curve(4.97f, 0, 6.12f, .61f, 7, 1.65f);
    p.line(7, 0); p.close(); p.slot(3, 12);
    p.origin(100, 9); // i
    p.box(0, -3, 5, 0); p.box(0, 1, 5, 18);
    p.origin(106, 9); // j
    p.box(1, -3, 6, 0);
    p.move(1, 1); p.line(6, 1); p.line(6, 16.95f);
    p.curve(6, 19.23f, 4.97f, 20, 2.45f, 20);
    p.line(0, 20); p.line(0, 17); p.line(1, 17); p.close();
    p.origin(126, 9); // l
    p.box(0, -3, 5, 18);
    smallN(p, 152, 9);
    smallO(p, 165, 9);
    p.origin(191, 9); // q
    p.move(12, 0); p.line(12, 20); p.line(7, 20); p.line(7, 16.35f);
    p.curve(6.12f, 17.39f, 4.97f, 18, 3.45f, 18);
    p.curve(.92f, 18, 0, 16.41f, 0, 13.44f);
    p.line(0, 4.56f);
    p.curve(0, 1.59f, .92f, 0, 3.45f, 0);
    p.curve(4.97f, 0, 6.12f, .61f, 7, 1.65f);
    p.line(7, 0); p.close(); p.slot(3, 15);
    p.origin(204, 9); // r
    p.move(0, 0); p.line(5, 0); p.line(5, 1.96f);
    p.curve(5.77f, .62f, 6.74f, 0, 8, 0);
    p.line(8, 5);
    p.curve(5.67f, 5, 5, 5.46f, 5, 7.69f);
    p.line(5, 18); p.line(0, 18); p.close();
    p.origin(213, 9); // s
    p.move(11, 6); p.line(7, 6); p.line(7, 4.2f);
    p.curve(7, 3.34f, 6.7f, 3, 6, 3);
    p.curve(5.3f, 3, 5, 3.34f, 5, 4.2f);
    p.curve(5, 5.77f, 5.28f, 6.16f, 7.31f, 7.34f);
    p.curve(10.43f, 9.16f, 11, 10.25f, 11, 12.96f);
    p.curve(11, 16.26f, 9.26f, 18, 5.51f, 18);
    p.curve(1.73f, 18, 0, 16.44f, 0, 13.28f);
    p.line(0, 12); p.line(4, 12); p.line(4, 13.74f);
    p.curve(4, 14.63f, 4.36f, 15, 5, 15);
    p.curve(5.64f, 15, 6, 14.63f, 6, 13.74f);
    p.curve(6, 12.23f, 5.69f, 11.94f, 3.52f, 10.61f);
    p.curve(.65f, 8.86f, 0, 7.85f, 0, 5.08f);
    p.curve(0, 1.64f, 1.68f, 0, 5.47f, 0);
    p.curve(9.26f, 0, 11, 1.64f, 11, 5.08f);
    p.close();
    p.origin(225, 9); // t
    p.move(1, -2); p.line(6, -2); p.line(6, 1); p.line(8, 1); p.line(8, 4);
    p.line(6, 4); p.line(6, 14.04f);
    p.curve(6, 14.89f, 6.35f, 15, 8, 15);
    p.line(8, 18); p.line(4.87f, 18);
    p.curve(1.9f, 18, 1, 17.29f, 1, 14.35f);
    p.line(1, 4); p.line(0, 4); p.line(0, 1); p.line(1, 1); p.close();
    smallU(p, 234, 9);
    p.origin(1, 39); // v
    p.outline({{0, 0}, {4.81f, 0}, {6.5f, 13.8f}, {8.19f, 0}, {13, 0}, {10, 18}, {3, 18}});
    p.origin(15, 39); // w
    p.outline({{0, 0}, {3.95f, 0}, {5.48f, 11.63f}, {7.21f, 0}, {9.79f, 0},
               {11.52f, 11.63f}, {13.05f, 0}, {17, 0}, {14.74f, 18}, {10.3f, 18},
               {8.5f, 8.48f}, {6.7f, 18}, {2.26f, 18}});
    p.origin(33, 39); // x
    p.outline({{0, 0}, {4.72f, 0}, {6.5f, 6.76f}, {8.28f, 0}, {13, 0}, {10, 8.66f},
               {13, 18}, {8.28f, 18}, {6.5f, 11.24f}, {4.72f, 18}, {0, 18}, {3, 8.66f}});
    smallY(p, 47, 39);
    p.origin(60, 39); // z
    p.outline({{0, 0}, {9, 0}, {9, 3.3f}, {5.17f, 15}, {9, 15}, {9, 18}, {0, 18},
               {0, 15}, {3.88f, 3}, {0, 3}});
}

// The cell-specific offsets account for the narrow i/I and the wide capitals.
// Marks have their own bearings; centring every mark on the cell would shift
// several of them by one or two original texels.
inline void grave(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{0, 0}, {5, 0}, {7, 4}, {4, 4}});
}

inline void acute(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{2, 0}, {7, 0}, {3, 4}, {0, 4}});
}

inline void circumflex(Pen& p, float x, float y) {
    p.origin(x, y);
    p.outline({{0, 4}, {4, 0}, {7, 0}, {11, 4}, {6.86f, 4}, {5.5f, 2.08f}, {4.14f, 4}});
}

inline void diaeresis(Pen& p, float x, float y) {
    p.origin(x, y);
    p.box(0, 0, 3, 3); p.box(6, 0, 9, 3);
}

inline void tilde(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(0, 3.18f);
    p.curve(.65f, .92f, 1.94f, 0, 3.75f, 0);
    p.curve(5.69f, 0, 7.03f, 1, 8.04f, 1);
    p.curve(8.7f, 1, 9.02f, .66f, 9.46f, 0);
    p.line(11, .8f);
    p.curve(10.49f, 2.91f, 9.44f, 4, 7.35f, 4);
    p.curve(5.36f, 4, 4.12f, 3, 3.1f, 3);
    p.curve(2.46f, 3, 2.02f, 3.33f, 1.56f, 4); p.close();
}

inline void ring(Pen& p, float x, float y, float outer, float inner) {
    p.origin(x, y);
    for (float radius : {outer, inner}) {
        const float k = .55228475f * radius;
        p.move(0, -radius);
        p.curve(k, -radius, radius, -k, radius, 0);
        p.curve(radius, k, k, radius, 0, radius);
        p.curve(-k, radius, -radius, k, -radius, 0);
        p.curve(-radius, -k, -k, -radius, 0, -radius);
        p.close();
    }
}

inline void cedilla(Pen& p, float x, float y) {
    p.origin(x, y);
    p.move(4, 0); p.line(6.75f, 0);
    p.curve(7.59f, .46f, 8, 1.31f, 8, 2);
    p.curve(8, 2.76f, 7.46f, 3, 6.14f, 3);
    p.line(2, 3); p.line(2.45f, 2); p.line(5.85f, 2);
    p.curve(6.31f, 1.63f, 6.08f, 1, 5.32f, 1);
    p.line(4, 1); p.close();
}

inline void accentedLetters(Pen& p) {
    for (float x : {27.f, 40.f, 53.f, 66.f, 79.f, 92.f}) smallA(p, x, 99);
    grave(p, 29, 94); acute(p, 44, 94); circumflex(p, 54, 94);
    tilde(p, 67, 94); diaeresis(p, 81, 95); ring(p, 98, 95, 3, 1.04f);

    smallC(p, 124, 99); cedilla(p, 124, 117);
    for (float x : {136.f, 149.f, 162.f, 175.f}) smallE(p, x, 99);
    grave(p, 138, 94); acute(p, 153, 94); circumflex(p, 163, 94); diaeresis(p, 177, 95);
    for (float x : {190.f, 196.f, 207.f, 218.f}) {
        p.origin(x, 99); p.box(0, 0, 5, 18);
    }
    grave(p, 188, 94); acute(p, 196, 94); circumflex(p, 204, 94); diaeresis(p, 216, 95);
    smallN(p, 239, 99); tilde(p, 240, 94);

    for (float x : {1.f, 14.f, 27.f, 40.f, 53.f}) smallO(p, x, 129);
    grave(p, 3, 124); acute(p, 18, 124); circumflex(p, 28, 124);
    tilde(p, 41, 124); diaeresis(p, 55, 125);
    for (float x : {79.f, 92.f, 105.f, 118.f}) smallU(p, x, 129);
    grave(p, 80, 124); acute(p, 96, 124); circumflex(p, 106, 124); diaeresis(p, 120, 125);
    smallY(p, 131, 129); acute(p, 135, 124);
    smallY(p, 157, 129); diaeresis(p, 159, 125);

    for (float x : {170.f, 186.f, 202.f, 218.f, 234.f}) capitalA(p, x, 126);
    grave(p, 173, 121); acute(p, 191, 121); circumflex(p, 204, 121);
    tilde(p, 220, 121); diaeresis(p, 237, 122);
    capitalA(p, 1, 156); ring(p, 8.5f, 153.5f, 2.5f, .51f);
    capitalC(p, 36, 156); cedilla(p, 36, 177);
    for (float x : {49.f, 59.f, 70.f, 81.f}) capitalE(p, x, 156);
    grave(p, 49, 151); acute(p, 61, 151); circumflex(p, 69, 151); diaeresis(p, 81, 152);
    for (float x : {93.f, 99.f, 110.f, 121.f}) {
        p.origin(x, 156); p.box(0, 0, 5, 21);
    }
    grave(p, 91, 151); acute(p, 99, 151); circumflex(p, 107, 151); diaeresis(p, 119, 152);
    capitalN(p, 143, 156); tilde(p, 144, 151);
    for (float x : {156.f, 169.f, 182.f, 195.f, 208.f}) capitalO(p, x, 156);
    grave(p, 158, 151); acute(p, 172, 151); circumflex(p, 183, 151);
    tilde(p, 196, 151); diaeresis(p, 210, 152);
    capitalU(p, 238, 156); grave(p, 240, 151);
    for (float x : {1.f, 14.f, 27.f}) capitalU(p, x, 186);
    acute(p, 5, 181); circumflex(p, 15, 181); diaeresis(p, 29, 182);
    capitalY(p, 40, 186); acute(p, 45, 181);
}

inline void raceMarks(Pen& p) {
    p.origin(250, 83); p.box(0, 0, 4, 4); // period in the position list
    p.origin(250, 133); // minutes and seconds
    p.box(0, 0, 4, 4); p.box(0, 10, 4, 14);
    p.origin(251, 163); p.box(0, 0, 4, 4);
    for (float y : {53.f, 173.f}) { // comma, semicolon
        p.origin(251, y);
        p.move(0, 0); p.line(4, 0); p.line(4, 3.22f);
        p.curve(3.68f, 5.06f, 2.77f, 6.31f, 0, 7);
        p.line(0, 5.44f);
        p.curve(.58f, 4.94f, .9f, 4.38f, .95f, 4);
        p.line(0, 4); p.close();
    }
    // Drawn beneath the ordinal number above each opponent. The last two
    // texels of the UV span touch the neighbouring symbol and are preserved.
    p.origin(173, 211);
    p.outline({{0, 0}, {57, 0}, {57, .5f}, {28.5f, 29}, {0, .5f}});
}

} // namespace type_detail

// The caller owns BeginDraw/EndDraw, the transparent clear and the target DPI.
// Submit the complete lettering as a single white fill. Colour, outline and
// shadow belong to the HUD's draw calls, not to the atlas.
inline void drawType(ID2D1RenderTarget& target, ID2D1Factory& factory) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory.CreatePathGeometry(path.GetAddressOf())) ||
        FAILED(path->Open(sink.GetAddressOf()))) return;
    sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
    type_detail::Pen pen{*sink.Get()};
    type_detail::digits(pen);
    type_detail::capitals(pen);
    type_detail::units(pen);
    type_detail::lowercase(pen);
    type_detail::accentedLetters(pen);
    type_detail::raceMarks(pen);
    if (FAILED(sink->Close())) return;
    ComPtr<ID2D1SolidColorBrush> white;
    const D2D1_COLOR_F color{1, 1, 1, 1};
    if (FAILED(target.CreateSolidColorBrush(&color, nullptr, white.GetAddressOf()))) return;
    target.FillGeometry(path.Get(), white.Get());
}

} // namespace gpu::remaster::hud
