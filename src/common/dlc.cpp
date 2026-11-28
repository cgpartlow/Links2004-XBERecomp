// Downloadable courses from the assets folder.
//
// On the console the Xbox Live courses were installed to E:\TDATA\4d53005d\$c\<offering id>\, one folder each with
// its ContentMeta.xbx and the course's files, and the game finds them there through T:\$C (XFindFirstContent,
// 0x25AD42). This looks through the assets folder for such folders, wherever they sit in it (a content installer
// disc keeps them in content\$c, a copy off a console in TDATA\4d53005d\$c), and puts any that are missing or
// changed in the hard disk's $c folder before the game boots. A folder counts when its name is a 16 digit offering id
// and it holds a ContentMeta.xbx of this title ("XCSF" at 0x14, the title id at 0x24). Each file is hard linked when
// assets and the exe are on one drive, so nothing is stored twice, else copied; a file already there with the same
// size is left alone, and nothing is ever deleted. The per-console signature in ContentMeta.xbx is not needed here
// (AcceptDownloadedContent, src/game/hooks.cpp).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <string>

#include "app/app.h"
#include "core/log.h"

namespace links {

namespace {

namespace fs = std::filesystem;

constexpr uint32_t kTitleId = 0x4D53005D;  // Links 2004
constexpr uint32_t kMagic = 0x46534358;    // "XCSF"
constexpr int kMaxDepth = 6;               // how deep in assets to look

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return s;
}

// assets beside the exe or in any folder above it (the build output), as the runtime finds the game
fs::path FindAssets() {
    fs::path dir = app::ExeDir();
    std::error_code ec;
    for (int i = 0; i < 6; i++) {
        if (fs::is_directory(dir / "assets", ec)) return dir / "assets";
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return {};
}

// the hard disk's E folder, as main.cpp places it: hdd beside the exe, hdd2 and on for a second copy (--instance)
fs::path ContentFolder() {
    std::wstring hdd = app::Instance() > 1 ? L"hdd" + std::to_wstring(app::Instance()) : L"hdd";
    return app::ExeDir() / hdd / L"E" / L"TDATA" / L"4d53005d" / L"$c";
}

bool IsOfferingName(const std::wstring& name) {
    return name.size() == 16 && std::all_of(name.begin(), name.end(), [](wchar_t c) { return std::iswxdigit(c); });
}

// this folder's ContentMeta.xbx, when it is one of this title's
fs::path ContentMeta(const fs::path& dir) {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (Lower(e.path().filename().wstring()) != L"contentmeta.xbx") continue;
        std::ifstream f(e.path(), std::ios::binary);
        uint8_t head[0x28];
        if (!f.read(reinterpret_cast<char*>(head), sizeof(head))) return {};
        uint32_t magic, title;
        std::memcpy(&magic, head + 0x14, 4);
        std::memcpy(&title, head + 0x24, 4);
        return magic == kMagic && title == kTitleId ? e.path() : fs::path();
    }
    return {};
}

// the course's name from its CourseInfo.lua (CourseName = L"..."), for the log
std::string CourseName(const fs::path& dir) {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (Lower(e.path().filename().wstring()) != L"courseinfo.lua") continue;
        std::ifstream f(e.path(), std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(f)), {});
        size_t key = text.find("CourseName");
        size_t open = key == std::string::npos ? key : text.find('"', key);
        size_t close = open == std::string::npos ? open : text.find('"', open + 1);
        if (close != std::string::npos) return text.substr(open + 1, close - open - 1);
    }
    return {};
}

struct Tally {
    uint32_t present = 0, linked = 0, copied = 0, failed = 0;
    uint64_t copied_bytes = 0;
};

// from's files into to, sub folders too
void Place(const fs::path& from, const fs::path& to, Tally& tally) {
    std::error_code ec;
    fs::create_directories(to, ec);
    for (auto& e : fs::directory_iterator(from, ec)) {
        std::error_code fe;
        fs::path dst = to / e.path().filename();
        if (e.is_directory(fe)) {
            Place(e.path(), dst, tally);
            continue;
        }
        if (!e.is_regular_file(fe)) continue;
        uintmax_t size = e.file_size(fe);
        if (fe) {
            tally.failed++;
            continue;
        }
        if (fs::is_regular_file(dst, fe) && fs::file_size(dst, fe) == size && !fe) {
            tally.present++;
            continue;
        }
        fe.clear();
        fs::remove(dst, fe);
        fe.clear();
        fs::create_hard_link(e.path(), dst, fe);
        if (!fe) {
            tally.linked++;
            continue;
        }
        fe.clear();
        if (fs::copy_file(e.path(), dst, fs::copy_options::overwrite_existing, fe) && !fe) {
            tally.copied++;
            tally.copied_bytes += size;
            continue;
        }
        tally.failed++;
        LOGW("content: %s could not be copied to %s: %s", Narrow(e.path().wstring()).c_str(),
             Narrow(dst.wstring()).c_str(), fe.message().c_str());
    }
}

}  // namespace

void InstallDownloadedContent() {
    fs::path assets = FindAssets();
    if (assets.empty()) return;
    fs::path dest = ContentFolder();
    std::error_code ec;
    fs::path dest_full = fs::weakly_canonical(dest, ec);
    auto start = std::chrono::steady_clock::now();
    uint32_t found = 0;

    auto it = fs::recursive_directory_iterator(assets, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code de;
        if (!it->is_directory(de)) continue;
        if (it.depth() >= kMaxDepth) it.disable_recursion_pending();
        // the hard disk's own content folder, should assets hold the exe's folder
        if (!dest_full.empty() && fs::weakly_canonical(it->path(), de) == dest_full) {
            it.disable_recursion_pending();
            continue;
        }
        std::wstring name = it->path().filename().wstring();
        if (!IsOfferingName(name) || ContentMeta(it->path()).empty()) continue;
        it.disable_recursion_pending();
        found++;

        Tally tally;
        Place(it->path(), dest / Lower(name), tally);
        std::string course = CourseName(it->path());
        if (!course.empty()) course = " (" + course + ")";
        std::string failed = tally.failed ? ", " + std::to_string(tally.failed) + " failed" : "";
        if (!tally.linked && !tally.copied && !tally.failed)
            LOGR("content: %s%s in place, %u files", Narrow(name).c_str(), course.c_str(), tally.present);
        else
            LOGR("content: %s%s from %s: %u files linked, %u copied (%.1f MB), %u already there%s", Narrow(name).c_str(),
                 course.c_str(), Narrow(it->path().wstring()).c_str(), tally.linked, tally.copied,
                 double(tally.copied_bytes) / (1 << 20), tally.present, failed.c_str());
    }
    if (found) {
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        LOGR("content: %u downloadable course%s from %s, %.0f ms", found, found == 1 ? "" : "s",
             Narrow(assets.wstring()).c_str(), ms);
    }
}

}  // namespace links
