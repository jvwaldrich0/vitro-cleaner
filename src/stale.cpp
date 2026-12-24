// SPDX-License-Identifier: GPL-3.0-or-later
#include "stale.h"

#include <algorithm>
#include <fcntl.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#ifdef HAVE_ALPM
#include <alpm.h>
#endif

namespace
{
bool allowed(const auto &choices, int value) { return std::find(std::begin(choices), std::end(choices), value) != std::end(choices); }

void finish(Plan &plan, std::vector<std::pair<std::string, Held::Entry>> &files, uint64_t choice)
{
    std::sort(files.begin(), files.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    plan.digest = Held::mix(choice, files.size());
    for (const auto &[name, entry] : files)
        plan.digest = Held::mix(plan.digest, Held::mark(name, entry));
    std::sort(plan.go.begin(), plan.go.end(), [](const Stale &a, const Stale &b) { return a.bytes != b.bytes ? a.bytes > b.bytes : a.name < b.name; });
}

bool hex(const std::string &text, size_t from, size_t length)
{
    return from + length <= text.size() && text.find_first_not_of("0123456789abcdef", from) >= from + length;
}
}

bool StalePackages::possible()
{
#ifdef HAVE_ALPM
    return true;
#else
    return false;
#endif
}

bool StalePackages::plan(int folder, int installed, int keep, Plan &out)
{
    out = {};
    std::vector<std::string> names;
    if (!possible() || !allowed(Choices, keep) || !Held::names(folder, names))
        return false;
#ifdef HAVE_ALPM
    struct One { std::string file, version; Held::Entry entry; };
    std::map<std::string, std::vector<One>> all; // by name and architecture
    std::map<std::string, Held::Entry> signatures;
    for (const std::string &file : names) {
        const size_t end = file.find(".pkg.tar");
        if (end == std::string::npos || end == 0)
            continue;
        Held::Entry entry;
        if (!Held::look(folder, file, entry))
            continue;
        if (!entry.regular()) {
            out.link = true;
            continue;
        }
        out.kept += entry.bytes;
        if (file.ends_with(".sig")) {
            signatures[file] = entry;
            continue;
        }
        const std::string stem = file.substr(0, end); // name-version-release-architecture
        const size_t arch = stem.rfind('-'), release = arch == 0 || arch == std::string::npos ? std::string::npos : stem.rfind('-', arch - 1),
                     version = release == 0 || release == std::string::npos ? std::string::npos : stem.rfind('-', release - 1);
        const std::string rest = file.substr(end + 8); // ".zst": a download that isn't finished has ".zst.part"
        if (version == 0 || version == std::string::npos || !(rest.empty() || (rest[0] == '.' && rest.find('.', 1) == std::string::npos)))
            continue;
        all[stem.substr(0, version) + '\n' + stem.substr(arch + 1)].push_back({file, stem.substr(version + 1, arch - version - 1), entry});
    }
    std::vector<std::pair<std::string, Held::Entry>> files;
    for (auto &[key, versions] : all) {
        std::sort(versions.begin(), versions.end(), [](const One &a, const One &b) {
            const int order = alpm_pkg_vercmp(a.version.c_str(), b.version.c_str());
            return order ? order > 0 : a.file > b.file;
        });
        for (size_t i = size_t(keep); i < versions.size(); ++i) {
            const One &one = versions[i];
            Held::Entry entry;
            if (installed < 0 || Held::look(installed, key.substr(0, key.find('\n')) + '-' + one.version, entry))
                continue; // installed, or nobody knows
            const auto add = [&](const std::string &name, const Held::Entry &entry) {
                files.emplace_back(name, entry);
                out.go.push_back({name, entry.bytes, 0});
                out.bytes += entry.bytes;
                out.kept -= entry.bytes;
            };
            add(one.file, one.entry);
            if (const auto signature = signatures.find(one.file + ".sig"); signature != signatures.end())
                add(signature->first, signature->second);
        }
    }
    finish(out, files, uint64_t(keep));
    return true;
#else
    (void)installed;
    return false;
#endif
}

std::string StaleLogs::machine()
{
    const Held::Fd fd(open("/etc/machine-id", O_RDONLY | O_CLOEXEC));
    char text[33] = {};
    const std::string id(text, fd >= 0 && read(fd, text, 32) == 32 ? 32 : 0);
    return hex(id, 0, 32) ? id : std::string();
}

bool StaleLogs::plan(int folder, int days, int64_t now, Plan &out)
{
    out = {};
    std::vector<std::string> names;
    if (!allowed(Choices, days) || !Held::names(folder, names))
        return false;
    std::vector<std::pair<std::string, Held::Entry>> files;
    for (const std::string &file : names) {
        const bool cut = file.ends_with(".journal~");
        if (!cut && !file.ends_with(".journal"))
            continue;
        struct statx s;
        Held::Entry entry;
        if (!Held::look(folder, file, entry) || statx(folder, file.c_str(), AT_SYMLINK_NOFOLLOW | AT_STATX_DONT_SYNC, STATX_BASIC_STATS | STATX_BTIME, &s) != 0)
            continue;
        if (!entry.regular()) {
            out.link = true;
            continue;
        }
        out.kept += entry.bytes;
        // system@<32 of the sequence>-<16 number>-<16 time>.journal, or system@<16 time>-<16 of chance>.journal~ of one that was cut
        const size_t at = file.rfind('@'), from = at + 1;
        const bool named = at != std::string::npos && at > 0
            && (cut ? file.size() == from + 33 + 9 && hex(file, from, 16) && file[from + 16] == '-' && hex(file, from + 17, 16)
                    : file.size() == from + 66 + 8 && hex(file, from, 32) && file[from + 32] == '-' && hex(file, from + 33, 16) && file[from + 49] == '-' && hex(file, from + 50, 16));
        if (!named)
            continue; // still written to, or none of systemd's
        int64_t when = int64_t(std::stoull(file.substr(cut ? from : from + 50, 16), nullptr, 16) / 1000000);
        // journalctl takes the earliest time that the file has
        for (const statx_timestamp &time : {s.stx_atime, s.stx_ctime, s.stx_mtime, s.stx_btime})
            if (time.tv_sec > 0)
                when = std::min(when, int64_t(time.tv_sec));
        if (when >= now - days * 86400LL)
            continue;
        files.emplace_back(file, entry);
        out.go.push_back({file, entry.bytes, when});
        out.bytes += entry.bytes;
        out.kept -= entry.bytes;
    }
    finish(out, files, uint64_t(days));
    return true;
}
