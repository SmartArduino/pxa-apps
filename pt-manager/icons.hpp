// SPDX-License-Identifier: MIT
#pragma once
#include <pxa/canvas.hpp>
namespace files {
enum class Icon {
    exit_app,
    sun,
    stop,
    menu,
    more,
    back,
    forward,
    plus,
    sync,
    up,
    search,
    sort,
    folder,
    storage,
    file,
    copy,
    move,
    rename,
    trash,
    info,
    reload,
    check,
    cancel,
    all,
    invert,
    similar,
    image,
    package,
    bookmark,
    open_as,
    unpack,
    archive,
    audio,
    video,
    binary,
    save,
    undo,
    redo
};
template <class C> void icon(C &c, Icon glyph, int x, int y, uint32_t color) {
    auto l = [&](int a, int b, int d, int e) { c.line(x + a, y + b, x + d, y + e, color, 2); };
    auto r = [&](int a, int b, int w, int h, int radius = 0) { c.rect(x + a, y + b, w, h, color, radius); };
    auto ring = [&](int a, int b, int radius) { c.arc(x + a, y + b, radius, 0, 359, color, 2); };
    switch (glyph) {
    case Icon::exit_app:
        l(0, -8, -7, -8);
        l(-7, -8, -7, 8);
        l(-7, 8, 0, 8);
        l(-2, 0, 8, 0);
        l(3, -5, 8, 0);
        l(8, 0, 3, 5);
        break;
    case Icon::sun:
        ring(0, 0, 4);
        l(0, -10, 0, -7); l(0, 7, 0, 10);
        l(-10, 0, -7, 0); l(7, 0, 10, 0);
        l(-7, -7, -5, -5); l(5, 5, 7, 7);
        l(7, -7, 5, -5); l(-5, 5, -7, 7);
        break;
    case Icon::stop:
        ring(0, 0, 9);
        r(-4, -4, 8, 8, 1);
        break;
    case Icon::save:
        c.rect(x - 8, y - 8, 16, 16, 0, 2, 2, color);
        l(-4, -7, -4, -1);
        l(-4, -1, 4, -1);
        l(4, -1, 4, -7);
        l(-4, 7, -4, 3);
        l(-4, 3, 4, 3);
        l(4, 3, 4, 7);
        break;
    case Icon::undo:
    case Icon::redo: {
        int d = glyph == Icon::undo ? 1 : -1;
        l(-8 * d, -2, 0, -2);
        l(0, -2, 6 * d, 1);
        l(6 * d, 1, 7 * d, 6);
        l(-8 * d, -2, -3 * d, -7);
        l(-8 * d, -2, -3 * d, 3);
        break;
    }
    case Icon::menu:
        for (int dy : {-6, 0, 6})
            r(-9, dy, 18, 2);
        break;
    case Icon::more:
        for (int dy : {-6, 0, 6})
            c.circle(x, y + dy, 2, color);
        break;
    case Icon::back:
    case Icon::forward: {
        int d = glyph == Icon::back ? -1 : 1;
        l(-3 * d, -7, 4 * d, 0);
        l(4 * d, 0, -3 * d, 7);
        break;
    }
    case Icon::plus:
        l(0, -8, 0, 8);
        l(-8, 0, 8, 0);
        break;
    case Icon::sync:
        l(-8, -4, 8, -4);
        l(8, -4, 4, -8);
        l(8, -4, 4, 0);
        l(8, 4, -8, 4);
        l(-8, 4, -4, 0);
        l(-8, 4, -4, 8);
        break;
    case Icon::up:
        l(0, 9, 0, -8);
        l(0, -8, -7, -1);
        l(0, -8, 7, -1);
        break;
    case Icon::sort:
        l(-8, -6, 8, -6);
        l(-8, 0, 3, 0);
        l(-8, 6, -2, 6);
        break;
    case Icon::search:
        ring(-2, -2, 6);
        l(3, 3, 9, 9);
        break;
    case Icon::folder:
        r(-8, -6, 7, 5, 1);
        r(-8, -4, 17, 11, 2);
        break;
    case Icon::storage:
        c.rect(x - 8, y - 7, 16, 14, 0, 2, 2, color);
        l(-6, 2, 6, 2);
        r(3, 4, 2, 2);
        break;
    case Icon::file:
        c.rect(x - 6, y - 9, 13, 18, 0, 2, 2, color);
        l(-3, -2, 4, -2);
        l(-3, 2, 4, 2);
        break;
    case Icon::copy:
        c.rect(x - 8, y - 7, 12, 13, 0, 2, 2, color);
        r(-3, -3, 12, 13, 2);
        break;
    case Icon::move:
        l(-9, 1, 6, 1);
        l(2, -4, 7, 1);
        l(2, 6, 7, 1);
        l(9, -8, 9, 8);
        break;
    case Icon::rename:
        l(-7, 6, 5, -6);
        l(-5, 8, 7, -4);
        l(-8, 9, -6, 3);
        l(3, -7, 7, -3);
        break;
    case Icon::trash:
        l(-8, -5, 8, -5);
        l(-3, -8, 3, -8);
        c.rect(x - 6, y - 3, 12, 12, 0, 1, 2, color);
        break;
    case Icon::info:
        ring(0, 0, 9);
        r(-1, -4, 2, 2);
        r(-1, 0, 2, 6);
        break;
    case Icon::reload:
        c.arc(x, y, 7, 45, 331, color, 2);
        l(7, -6, 7, 0);
        l(7, 0, 2, -1);
        break;
    case Icon::check:
        l(-8, 0, -2, 6);
        l(-2, 6, 9, -6);
        break;
    case Icon::cancel:
        l(-6, -6, 6, 6);
        l(6, -6, -6, 6);
        break;
    case Icon::all:
        c.rect(x - 8, y - 8, 16, 16, 0, 2, 2, color);
        l(-5, 0, -1, 4);
        l(-1, 4, 6, -4);
        break;
    case Icon::invert:
        c.rect(x - 8, y - 8, 16, 16, 0, 2, 2, color);
        r(-6, -6, 6, 12);
        break;
    case Icon::similar:
        r(-8, -7, 6, 6, 1);
        r(2, -7, 6, 6, 1);
        r(-8, 3, 6, 6, 1);
        break;
    case Icon::image:
        c.rect(x - 9, y - 7, 18, 14, 0, 2, 2, color);
        l(-7, 5, -2, -1);
        l(-2, -1, 2, 3);
        l(2, 3, 5, 0);
        break;
    case Icon::package:
        c.rect(x - 8, y - 8, 16, 16, 0, 3, 2, color);
        r(-4, -4, 3, 3, 1);
        r(2, -4, 3, 3, 1);
        r(-4, 2, 3, 3, 1);
        r(2, 2, 3, 3, 1);
        break;
    case Icon::bookmark:
        l(-6, -8, 6, -8);
        l(-6, -8, -6, 8);
        l(6, -8, 6, 8);
        l(-6, 8, 0, 4);
        l(0, 4, 6, 8);
        break;
    case Icon::open_as:
        l(-8, -5, -8, 7);
        l(-8, 7, 5, 7);
        l(-2, 1, 7, -8);
        l(1, -8, 7, -8);
        l(7, -8, 7, -2);
        break;
    case Icon::unpack:
        l(-7, 2, -7, 8);
        l(-7, 8, 7, 8);
        l(7, 8, 7, 2);
        l(0, -9, 0, 3);
        l(-4, -1, 0, 3);
        l(0, 3, 4, -1);
        break;
    case Icon::archive:
        l(-7, -7, 7, -7);
        l(-7, 7, 7, 7);
        for (int i = 0; i < 4; ++i)
            r(i % 2 ? -3 : 0, -5 + i * 3, 4, 2);
        break;
    case Icon::audio:
        l(-3, -6, -3, 5);
        l(-3, -6, 7, -8);
        l(7, -8, 7, 3);
        c.circle(x - 5, y + 5, 3, color);
        c.circle(x + 5, y + 3, 3, color);
        break;
    case Icon::video:
        l(-4, -7, 6, 0);
        l(6, 0, -4, 7);
        l(-4, 7, -4, -7);
        break;
    case Icon::binary:
        l(-4, -5, -8, 0);
        l(-8, 0, -4, 5);
        l(4, -5, 8, 0);
        l(8, 0, 4, 5);
        break;
    }
}
} // namespace files
