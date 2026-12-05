// SPDX-License-Identifier: MIT
#pragma once
#include "../common/transfer/transfer.hpp"
#include "archive.hpp"
#include "lan_page.hpp"
#include <charconv>

namespace files {
class FileTransfer final : public media::Transfer {
public:
  explicit FileTransfer(std::string base)
      : Transfer(valid_zip_path, "", !base.empty()), base_(std::move(base)) {}
  ~FileTransfer() override { discard_partial(); }
  bool manages_private() const { return private_share; }
  enum class Direction { idle, upload, download };
  Direction active_file() const {
    if (!peer || !file)
      return Direction::idle;
    if (phase == Phase::receive && remaining)
      return Direction::upload;
    if (phase == Phase::download || (phase == Phase::send && after_send == Phase::download))
      return Direction::download;
    return Direction::idle;
  }
  void cancel_file() {
    if (active_file() == Direction::idle)
      return;
    drop_peer();
    message = "已取消传输";
    ++revision;
  }
  unsigned changes = 0;

private:
  enum class Op { list, stat, read, write, parent, mutation, publish };
  Op op_{};
  std::string base_, target_, leaf_;
  uint64_t size_ = 0;
  static constexpr char staging[] = "lan-incoming.tmp";
  bool partial_ = false;

  void discard_partial() {
    if (partial_) {
      if (file) {
        pxa_fs_close(file);
        file = 0;
      }
      pxa_fs_request_path(PXA_FS_REMOVE, detached_token(), staging,
                          sizeof(staging) - 1);
      partial_ = false;
    }
  }
  void peer_closed() override { discard_partial(); }
  std::string_view web_page() const override { return manager_page; }
  void append_entry(const pxa_fs_directory_result_t &entry) override {
    std::string_view name(reinterpret_cast<const char *>(entry.name),
                          entry.name_size);
    if (!valid_zip_path(name))
      return;
    output += entry.kind == PXA_FS_KIND_DIRECTORY ? "D\t" : "F\t";
    output += std::to_string(entry.size) + "\t" + encode_name(name) + "\n";
  }
  // Decode one component at a time. An encoded slash cannot become another path
  // component.
  static bool relative(std::string_view url, std::string &out) {
    out.clear();
    while (!url.empty()) {
      auto slash = url.find('/');
      auto leaf = decode_name(url.substr(0, slash));
      if (leaf.empty() || !valid_zip_path(leaf))
        return false;
      if (!out.empty())
        out += '/';
      out += leaf;
      if (out.size() > PXA_FS_MAX_PATH)
        return false;
      if (slash == url.npos)
        break;
      url.remove_prefix(slash + 1);
      if (url.empty())
        return false;
    }
    return true;
  }
  void admission(int err) {
    if (!err)
      return;
    pending = 0;
    respond(400, "text/plain");
  }
  void open_path(Op op, const std::string &path, unsigned flags) {
    op_ = op;
    auto token = request(Work::custom);
    admission(private_share
                  ? pxa_fs_request_open(token, path.data(), path.size(), flags)
                  : pxa_fs_request_open_at(token, root, path.data(),
                                           path.size(), flags));
  }
  int rename_file(std::string_view source, std::string_view dest) {
    uint8_t packet[PXA_FS_MAX_RENAME_PACKET];
    uint32_t n = 0;
    if (!pxa_fs_build_rename(packet, sizeof(packet), request(Work::custom),
                             source.data(), source.size(), dest.data(),
                             dest.size(), &n))
      return -1;
    return pxa_control_packet(packet, n);
  }
  bool serve_files(std::string_view method, std::string_view url,
                   std::string_view length) override {
    if (method == "GET" && url == "/mode") {
      respond(200, "text/plain", private_share ? "manage" : "device");
      return true;
    }
    size_t slash = url.find('/', 1);
    if (slash == url.npos) {
      respond(404, "text/plain");
      return true;
    }
    const auto verb = url.substr(0, slash);
    auto args = url.substr(slash + 1);
    size_t sep = args.find('?');
    std::string path;
    if (!relative(args.substr(0, sep), path) ||
        (path.empty() && verb != "/list") ||
        (sep != args.npos && verb != "/move")) {
      respond(400, "text/plain");
      return true;
    }
    target_ = base_;
    if (!path.empty())
      target_ += (private_share ? "/" : "") + path;
    if (target_.size() > PXA_FS_MAX_PATH) {
      respond(400, "text/plain");
      return true;
    }
    if (verb == "/list" && method == "GET") {
      if (!private_share && path.empty())
        admission(pxa_fs_request_open_grant(request(Work::list_root),
                                            fs_permission, grant.data()));
      else
        open_path(Op::list, target_, PXA_FS_OPEN_READ | PXA_FS_OPEN_DIRECTORY);
    } else if (verb == "/file" && method == "GET") {
      if (private_share) {
        op_ = Op::stat;
        admission(pxa_fs_request_path(PXA_FS_STAT, request(Work::custom),
                                      target_.data(), target_.size()));
      } else
        open_path(Op::read, target_, PXA_FS_OPEN_READ);
    } else if (verb == "/file" && method == "PUT") {
      auto number = std::from_chars(length.data(),
                                    length.data() + length.size(), expected);
      if (length.empty() || number.ec != std::errc{} ||
          number.ptr != length.data() + length.size()) {
        respond(411, "text/plain");
        return true;
      }
      remaining = expected;
      if (private_share) {
        discard_partial();
        partial_ = true;
        open_path(Op::write, staging,
                  PXA_FS_OPEN_WRITE | PXA_FS_OPEN_CREATE |
                      PXA_FS_OPEN_TRUNCATE);
      } else if (auto pos = path.rfind('/'); pos != path.npos) {
        leaf_ = path.substr(pos + 1);
        open_path(Op::parent, path.substr(0, pos),
                  PXA_FS_OPEN_READ | PXA_FS_OPEN_DIRECTORY);
      } else
        open_path(Op::write, path, PXA_FS_OPEN_STAGED);
    } else if (!private_share) {
      respond(403, "text/plain");
    } else if ((method == "POST" && verb == "/mkdir") ||
               (method == "DELETE" && verb == "/file")) {
      op_ = Op::mutation;
      auto code = verb == "/mkdir" ? PXA_FS_MAKE_DIRECTORY : PXA_FS_REMOVE;
      admission(pxa_fs_request_path(code, request(Work::custom), target_.data(),
                                    target_.size()));
    } else if (method == "POST" && verb == "/move" && sep != args.npos) {
      std::string dest;
      if (!relative(args.substr(sep + 1), dest) || dest.empty()) {
        respond(400, "text/plain");
      } else {
        op_ = Op::mutation;
        admission(rename_file(target_, base_ + "/" + dest));
      }
    } else
      respond(405, "text/plain");
    return true;
  }
  bool custom_result(const pxa_event_t &e) override {
    if (op_ == Op::stat) {
      pxa_fs_stat_result_t info{};
      if (!pxa_fs_parse_stat(&e, e.token, &info))
        return false;
      if (info.kind != PXA_FS_KIND_REGULAR) {
        respond(404, "text/plain");
        return true;
      }
      size_ = info.size;
      open_path(Op::read, target_, PXA_FS_OPEN_READ);
      return true;
    }
    if (op_ == Op::mutation || op_ == Op::publish) {
      ++changes;
      if (op_ == Op::publish) {
        partial_ = false;
        uploaded(0);
      } else
        respond(200, "text/plain");
      return true;
    }
    uint64_t handle;
    if (private_share) {
      pxa_fs_open_result_t f{};
      if (!pxa_fs_parse_open(&e, e.token, &f))
        return false;
      handle = f.handle;
    } else {
      pxa_fs_at_result_t f{};
      if (!pxa_fs_parse_open_at(&e, e.token, &f))
        return false;
      handle = f.handle;
      size_ = f.size;
    }
    if (op_ == Op::list)
      opened_directory(handle);
    else if (op_ == Op::parent) {
      cursor = handle;
      op_ = Op::write;
      admission(pxa_fs_request_open_at(request(Work::custom), cursor,
                                       leaf_.data(), leaf_.size(),
                                       PXA_FS_OPEN_STAGED));
    } else
      opened_file(handle, size_, op_ == Op::write);
    return true;
  }
  bool finish_upload() override {
    if (!private_share)
      return false;
    int err = pxa_fs_close(file);
    file = 0;
    if (err) {
      uploaded(err);
      return true;
    }
    op_ = Op::publish;
    admission(rename_file(staging, target_));
    return true;
  }
};
} // namespace files
