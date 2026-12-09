// SPDX-License-Identifier: MIT
void switch_pane(int side) {
    if (active != side) {
        active = side;
        status.clear();
        refresh();
    }
}
void activate_item(int index, bool context_menu) {
    auto &p = panes[active];
    auto &item = p.rows[index];
    if (context_menu) {
        if (selected().empty()) {
            held_index = index;
            held_side = active;
            held_revision = p.revision;
        }
        item.selected = true;
        menu();
    } else if (!selected().empty()) {
        item.selected = !item.selected;
        refresh();
    } else
        run(open_item(active, index));
}
void activate_choice(int index, bool remove = false) {
    Action option = choices[index].first;
    if (option == Action::set_order) {
        screen = Screen::list;
        run(set_order(active, Order(index)));
    } else if (option == Action::go_bookmark) {
        screen = Screen::list;
        auto slot = bookmark_slots[index];
        run(remove ? remove_bookmark(slot) : visit_bookmark(slot));
    } else
        action(option);
}
void open_result(size_t index) {
    if (index >= hits.size())
        return;
    auto path = std::move(hits[index].path);
    hits.clear();
    screen = Screen::list;
    run(locate_hit(active, std::move(path)));
}
void confirm(bool accepted) {
    show(Screen::list);
    if (!accepted) {
        release_held_item();
        return;
    }
    run(confirm_action == Action::external_default ? external_view(active, dispatch_index, true)
        : confirm_action == Action::external_view ? external_view(active, selected().front())
        : confirm_action == Action::extract_zip ? extract_external()
        : confirm_action == Action::extract || confirm_action == Action::extract_all ? extract(confirm_action)
                                                                                   : batch(confirm_action));
}
void focus_item(int delta) {
    auto &p = panes[active];
    if (p.rows.empty())
        return;
    layout_scroll(p);
    const int last = int(p.rows.size()) - 1;
    const int first = std::clamp(p.scroll.first() - parent_rows(p), 0, last);
    const int row = p.focus >= 0 ? p.focus + parent_rows(p) : -1;
    const bool on_screen = row >= 0 && p.scroll.y(row) < bottom() && p.scroll.y(row + 1) > list_top;
    p.focus = std::clamp(on_screen || p.scroll.easing ? p.focus + delta : first, 0, last);
    p.scroll.ensure(p.focus + parent_rows(p));
    refresh_pane(active);
}
void controller_list(uint32_t key) {
    using namespace pxa::input;
    if (key == controller_left || key == controller_right) {
        switch_pane(key == controller_right);
        focus_item(0);
    } else if (key == controller_up || key == controller_down)
        focus_item(key == controller_down ? 1 : -1);
    else if (key == controller_l || key == controller_r) {
        const auto &p = panes[active];
        const bool forward = key == controller_r;
        if (p.page || p.more)
            turn_page(forward);
        else
            travel(forward ? 1 : -1);
    } else if (key == controller_select)
        menu(false, true);
    else if (key == controller_start)
        menu();
    else if (key == controller_a || key == controller_x || key == controller_y) {
        focus_item(0);
        auto &p = panes[active];
        if (p.focus < 0)
            return;
        if (key == controller_y) {
            p.rows[p.focus].selected = !p.rows[p.focus].selected;
            refresh();
        } else if (key == controller_x && !selected().empty())
            menu();
        else
            activate_item(p.focus, key == controller_x);
    }
}
void controller_menu(uint32_t key) {
    using namespace pxa::input;
    if (choices.empty())
        return;
    if (key == controller_a || (key == controller_x && choices[choice_focus].first == Action::go_bookmark)) {
        activate_choice(choice_focus, key == controller_x);
        return;
    }
    int columns = screen == Screen::menu ? menu_columns() : 1;
    if (key == controller_up || key == controller_down)
        choice_focus = std::clamp(choice_focus + (key == controller_down ? columns : -columns),
                                  0, int(choices.size()) - 1);
    else if (columns == 2 && key == controller_left && choice_focus % 2)
        --choice_focus;
    else if (columns == 2 && key == controller_right && choice_focus % 2 == 0 &&
             choice_focus + 1 < int(choices.size()))
        ++choice_focus;
    if (screen == Screen::menu)
        reveal_choice();
    refresh();
}
void controller_action(uint32_t key) {
    using namespace pxa::input;
    if (key == controller_b) {
        (void)ctx->window().request_back();
        return;
    }
    if (busy || exit_requested)
        return;
    switch (screen) {
    case Screen::list:
        controller_list(key);
        break;
    case Screen::menu:
    case Screen::drawer:
        controller_menu(key);
        break;
    case Screen::confirm:
    case Screen::discard:
    case Screen::save_confirm:
        if (key == controller_left || key == controller_right) {
            choice_focus = key == controller_right;
            refresh();
        } else if (key == controller_a) {
            if (screen == Screen::confirm)
                confirm(choice_focus == 1);
            else
                tap_document(choice_focus ? 3 * w / 4 : w / 4, h / 2);
        }
        break;
    case Screen::results:
        if (!hits.empty()) {
            if (result_focus < 0)
                result_focus = std::min(int(result_page) * result_rows(), int(hits.size()) - 1);
            if (key == controller_a) {
                open_result(result_focus);
                break;
            }
            int delta = key == controller_up ? -1 : key == controller_down ? 1
                        : key == controller_l || key == controller_left ? -result_rows()
                        : key == controller_r || key == controller_right ? result_rows() : 0;
            result_focus = std::clamp(result_focus + delta, 0, int(hits.size()) - 1);
            result_page = result_focus / result_rows();
            refresh();
        }
        break;
    case Screen::preview:
        if (key == controller_up || key == controller_down)
            scroll_preview(key == controller_up ? -1 : 1);
        else if (key == controller_left || key == controller_right || key == controller_l || key == controller_r)
            scroll_preview((key == controller_left || key == controller_l ? -1 : 1) * preview_rows());
        else if (key == controller_y && !showing_info)
            run(preview(preview_side, preview_index, true));
        else if (key == controller_x && preview_can_edit())
            run(start_document(preview_side, preview_index));
        break;
    case Screen::edit:
        if (key == controller_a)
            (void)editor.show_keyboard();
        else if (key == controller_start)
            submit();
        break;
    case Screen::document:
        if (key == controller_a)
            (void)document_ime.show_keyboard();
        else if (key == controller_start)
            tap_document(w - 1, 0);
        else if (key == controller_l || key == controller_r)
            tap_document(key == controller_l ? 0 : w - 1, h - 1);
        else if (key == controller_down)
            tap_document(w / 2, h - 1);
        else if (key == controller_x || key == controller_y)
            run(history_window(key == controller_y));
        else if (key == controller_select && !doc.hex) {
            capture_edit();
            hide_document_input();
            action(Action::find_text);
        }
        break;
    case Screen::share_choice:
        if (key == controller_up || key == controller_down) {
            choice_focus = key == controller_down;
            refresh();
        } else if (key == controller_a)
            start_share(choice_focus);
        break;
    case Screen::transfer:
        if (key == controller_x || key == controller_y)
            tap(key == controller_x ? w - 60 : w - 20, 0, false);
        break;
    }
}
void on_controller(Context &, const pxa::input::ControllerState &state) {
    using namespace pxa::input;
    if (!controller.update(state))
        return;
    if (repeat_key && !controller.down(repeat_key))
        repeat_key = 0;
    if (!visible || capture.active())
        return;
    const uint32_t keys[] = {controller_b, controller_a, controller_x, controller_y, controller_start,
                             controller_select, controller_l, controller_r, controller_left, controller_right,
                             controller_up, controller_down};
    for (auto key : keys) {
        if (!controller.pressed(key))
            continue;
        const bool first = !key_navigation;
        key_navigation = true;
        repeat_key = 0;
        if (first) {
            refresh();
            if (screen == Screen::menu)
                reveal_choice();
        }
        controller_action(key);
        if (!busy && (screen == Screen::list || screen == Screen::preview || screen == Screen::results) &&
            (key == controller_up || key == controller_down)) {
            repeat_key = key;
            repeat_at = now() + 330;
            set_ticking(true);
        }
        break;
    }
}
