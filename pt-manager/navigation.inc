// SPDX-License-Identifier: MIT
int drawer_width() const { return std::min(300, w * 4 / 5); }
int drawer_row() const { return std::min(52, (h - 60) / int(choices.size())); }
int drawer_top(size_t i) const {
    return choices[i].first == Action::exit_app ? h - drawer_row() : 60 + int(i) * drawer_row();
}
void draw_drawer(Commands &c) {
    int width = drawer_width();
    c.rect(x0, y0, w, h, 0x00000065);
    c.rect(x0, y0, width, h, paper);
    c.rect(x0, y0, width, 60, bar);
    label(c, x0 + 16, y0 + 3, width - 26, 33, white, "PT管理器", 2);
    label(c, x0 + 16, y0 + 33, width - 26, 22, 0xd8d8d8ff, active ? "右窗格" : "左窗格", 0);
    for (size_t i = 0; i < choices.size(); ++i) {
        int top = y0 + drawer_top(i);
        if (choices[i].first == Action::exit_app)
            c.rect(x0, top, width, 1, edge);
        icon(c, action_icon(choices[i].first), x0 + 25, top + drawer_row() / 2, teal);
        label(c, x0 + 49, top, width - 54, drawer_row(), ink, choices[i].second);
    }
}
std::unique_ptr<FileTransfer> transfer;
unsigned transfer_revision = 0;
bool want_awake = true, awake_requested = false;
void sync_transfer_awake() {
    const bool enable = visible && transfer && transfer->serving() && want_awake;
    if (enable != awake_requested && ctx->window().keep_screen_on(enable))
        awake_requested = enable;
}
void draw_transfer() {
    auto &c = frame_commands[0];
    c.rect(x0, y0, w, 44, bar);
    icon(c, Icon::back, x0 + 21, y0 + 22, white);
    const auto direction = transfer->active_file();
    label(c, x0 + 44, y0, w - (direction == FileTransfer::Direction::idle ? 90 : 136), 44, white, "局域网传输", 2);
    if (transfer->serving()) {
        icon(c, Icon::sun, x0 + w - 22, y0 + 22, awake_requested ? white : 0xbbbbbbff);
        if (!awake_requested)
            c.line(x0 + w - 32, y0 + 32, x0 + w - 12, y0 + 12, white, 2);
    }
    if (direction != FileTransfer::Direction::idle) {
        icon(c, Icon::stop, x0 + w - 66, y0 + 22, white);
        label(c, x0 + 10, y0 + 46, w - 20, h - 48, ink,
              direction == FileTransfer::Direction::upload ? "正在接收文件" : "正在发送文件", 2, 1);
        return;
    }
    if (transfer->code.empty()) {
        label(c, x0 + 12, y0 + 46, w - 24, h - 48, dim, transfer->message, 1, 1);
        return;
    }
    int modules = qrcodegen_getSize(transfer->qr.data()) + 8;
    int scale = std::clamp(std::min(w, h - 127) / modules, 1, 6);
    int side = modules * scale;
    int top = y0 + 44 + std::max(0, (h - 127 - side) / 2);
    size_t batch = 1;
    transfer->draw_qr(x0 + (w - side) / 2, top, scale, env.display().get().density_q16,
                      [&](int x, int y, int rw, int rh, bool light) {
        if (frame_commands[batch].bytes_used() + 40 > 4000 && batch + 1 < frame_commands.size())
            ++batch;
        frame_commands[batch].rect(x, y, rw, rh, light ? white : 0x000000ff);
    });
    label(c, x0 + 3, y0 + h - 83, w - 6, 17, dim, "确保两台设备在同一局域网下", 0, 1);
    label(c, x0 + 3, y0 + h - 66, w - 6, 17, dim, "扫码或在浏览器输入下方地址", 0, 1);
    label(c, x0 + 3, y0 + h - 49, w - 6, 24, ink, transfer->address, 1, 1);
    label(c, x0 + 3, y0 + h - 25, w - 6, 25, teal, "配对码 " + transfer->code, 1, 1);
}
Task<void> adopt_received(int side, std::array<std::byte, 16> grant) {
    if (auto r = co_await get_permission(); !r)
        co_return r;
    co_return co_await visit(side, Location{grant, {}});
}
void close_transfer() {
    std::array<std::byte, 16> grant;
    std::memcpy(grant.data(), transfer->destination().data(), grant.size());
    bool saved = transfer->saved, private_share = transfer->manages_private();
    bool changed = transfer->changes;
    transfer.reset();
    sync_transfer_awake();
    screen = Screen::list;
    if (saved && !private_share)
        run(adopt_received(active, grant));
    else if (private_share && changed)
        run(refresh_shared_panes());
    refresh();
}

Task<void> refresh_shared_panes() {
    for (int side = 0; side < 2; ++side) {
        if (panes[side].root || panes[side].archive)
            continue;
        auto result = co_await scan(side);
        if (!result && result.error() == Error::not_found)
            result = co_await local(side);
        if (!result)
            co_return result;
    }
    co_return Result<void>{};
}
