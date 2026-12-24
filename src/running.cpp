// SPDX-License-Identifier: GPL-3.0-or-later
#include "running.h"

#include <algorithm>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
std::string low(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; });
    return text;
}
std::string target(const std::string &link)
{
    char text[4096];
    const ssize_t got = readlink(link.c_str(), text, sizeof text);
    return got > 0 ? std::string(text, size_t(got)) : std::string();
}
// Folders whose program has another name
const std::multimap<std::string, std::string> &aliases()
{
    static const std::multimap<std::string, std::string> all{{"mozilla", "firefox"}, {"mozilla", "firefox-bin"}, {"mozilla", "firefox-esr"}, {"google-chrome", "chrome"}, {"google-chrome-beta", "chrome"}, {"google-chrome-unstable", "chrome"}, {"bravesoftware", "brave"}, {"microsoft-edge", "msedge"}, {"vivaldi", "vivaldi-bin"}, {"opera", "opera"}, {"zen", "zen-bin"},
        {"jetbrains", "idea"}, {"jetbrains", "clion"}, {"jetbrains", "pycharm"}, {"jetbrains", "webstorm"}, {"jetbrains", "goland"}, {"jetbrains", "phpstorm"}, {"jetbrains", "rider"}, {"jetbrains", "datagrip"}, {"google", "studio"}, {"thunderbird", "thunderbird-bin"}, {"spotify", "spotify"}, {"plasmashell", "plasmashell"}, {"plasma", "plasmashell"},
        {"vscode-cpptools", "code"}, {"typescript", "node"}, {"yarn", "node"}, {"pnpm", "node"}, {"go-build", "go"}, {"golangci-lint", "golangci-lint"}, {"pypoetry", "poetry"}, {"nvidia", "nvidia-settings"}, {"epiphany", "epiphany"}};
    return all;
}
}

std::string Running::of(const std::string &name) const
{
    if (const auto it = used.find(name); it != used.end())
        return it->second;
    const std::string small = low(name);
    if (programs.contains(small))
        return small;
    for (auto [it, end] = aliases().equal_range(small); it != end; ++it)
        if (programs.contains(it->second))
            return it->second;
    return {};
}

Running running(const std::string &folder, const std::string &proc)
{
    Running out;
    const std::string inside = folder + '/';
    const std::unique_ptr<DIR, int (*)(DIR *)> all(opendir(proc.c_str()), closedir);
    if (!all)
        return out;
    while (const dirent *e = readdir(all.get())) {
        const std::string id = e->d_name, at = proc + '/' + id;
        struct stat s;
        if (id.find_first_not_of("0123456789") != std::string::npos || id == std::to_string(getpid()) || stat(at.c_str(), &s) != 0 || s.st_uid != geteuid())
            continue;
        std::string name;
        std::getline(std::ifstream(at + "/comm"), name);
        const std::string binary = target(at + "/exe");
        for (const std::string &one : {name, binary.substr(binary.rfind('/') + 1)})
            if (!one.empty())
                out.programs.insert(low(one));
        const auto uses = [&](const std::string &path) {
            if (path.starts_with(inside)) {
                const std::string rest = path.substr(inside.size());
                std::string first = rest.substr(0, rest.find('/'));
                if (first.ends_with(" (deleted)"))
                    first.resize(first.size() - 10);
                out.used.emplace(first, name);
            }
        };
        uses(target(at + "/cwd"));
        uses(binary);
        if (const std::unique_ptr<DIR, int (*)(DIR *)> open(opendir((at + "/fd").c_str()), closedir); open)
            while (const dirent *fd = readdir(open.get()))
                if (fd->d_name[0] != '.')
                    uses(target(at + "/fd/" + fd->d_name));
        std::ifstream maps(at + "/maps");
        for (std::string line; std::getline(maps, line);)
            if (const size_t from = line.find(inside); from != std::string::npos)
                uses(line.substr(from));
    }
    return out;
}
