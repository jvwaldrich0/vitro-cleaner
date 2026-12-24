// SPDX-License-Identifier: GPL-3.0-or-later
// The part of Vitro Cleaner that runs as root, started by polkit (pkexec) for one task. It takes the name of an action and
// two numbers, never a path or a command:
//   vitro-cleaner-engine packages <1, 2 or 3 versions that stay> <digest> [logs <7, 14, 30 or 90 days> <digest>]
// It makes the list again, and deletes nothing when it isn't the one that was shown.
#include "stale.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
bool number(const char *text, uint64_t &out)
{
    if (!*text || strlen(text) > 20 || strspn(text, "0123456789") != strlen(text))
        return false;
    errno = 0;
    out = strtoull(text, nullptr, 10);
    return errno == 0;
}

// Only root may be able to change what is in there
bool safe(int folder)
{
    Held::Entry entry;
    return Held::look(folder, "", entry) && entry.folder() && entry.owner == 0 && !(entry.mode & 022);
}

// The window closes its end to stop this
bool stopped()
{
    pollfd in{STDIN_FILENO, 0, 0};
    return poll(&in, 1, 0) > 0 && (in.revents & (POLLHUP | POLLERR | POLLNVAL));
}

void say(const char *what, const char *action, int64_t a, int64_t b) { printf("%s %s %lld %lld\n", what, action, (long long)a, (long long)b); fflush(stdout); }

int64_t space(int folder)
{
    struct statvfs s;
    return fsync(folder), syncfs(folder), fstatvfs(folder, &s) == 0 ? int64_t(s.f_bfree) * int64_t(s.f_frsize) : 0;
}

bool linked() { return errno == ELOOP || errno == ENOTDIR; }

int refuse(const char *action, const char *why)
{
    printf("refused %s %s\n", action, why);
    fflush(stdout);
    return 3;
}

int packages(int keep, uint64_t digest)
{
    using namespace StalePackages;
    const char *name = "packages";
    const Held::Fd folder(Held::absolute(Folder));
    if (folder < 0)
        return refuse(name, linked() ? "link" : "missing");
    const Held::Fd installed(Held::absolute(Installed));
    if (installed < 0)
        return refuse(name, linked() ? "link" : "missing");
    if (!safe(folder))
        return refuse(name, "unsafe");
    if (access(Lock, F_OK) == 0)
        return refuse(name, "busy"); // pacman is at work
    Plan plan;
    if (!StalePackages::plan(folder, installed, keep, plan))
        return refuse(name, "missing");
    if (plan.digest != digest)
        return refuse(name, "changed");
    const int64_t before = space(folder);
    int64_t bytes = 0, files = 0, failed = 0;
    for (const Stale &one : plan.go) {
        if (stopped())
            break;
        Held::Entry entry;
        if (access(Lock, F_OK) == 0 || !Held::look(folder, one.name, entry) || !entry.regular() || unlinkat(folder, one.name.c_str(), 0) != 0) {
            ++failed;
            continue;
        }
        ++files;
        bytes += entry.links < 2 ? entry.bytes : 0;
        if (files % 50 == 0)
            say("progress", name, files, int64_t(plan.go.size()));
    }
    say("removed", name, files, bytes);
    say("rest", name, int64_t(plan.go.size()) - files - failed, failed);
    say("freed", name, space(folder) - before, 0);
    return 0;
}

int logs(int days, uint64_t digest)
{
    using namespace StaleLogs;
    const char *name = "logs";
    const std::string id = machine();
    const Held::Fd folder(id.empty() ? -1 : Held::absolute(Folder + id));
    if (folder < 0)
        return refuse(name, !id.empty() && linked() ? "link" : "missing");
    if (!safe(folder))
        return refuse(name, "unsafe");
    Plan plan;
    if (!StaleLogs::plan(folder, days, time(nullptr), plan))
        return refuse(name, "missing");
    if (plan.digest != digest)
        return refuse(name, "changed");
    const int64_t before = space(folder);
    // systemd does it: it knows what is in use
    const std::string span = "--vacuum-time=" + std::to_string(days) + "days", where = "--directory=" + (Folder + id);
    const char *const arguments[] = {"/usr/bin/journalctl", "--quiet", where.c_str(), span.c_str(), nullptr}, *const environment[] = {"LC_ALL=C", "PATH=/usr/bin", nullptr};
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&files, STDERR_FILENO, STDOUT_FILENO);
    pid_t child = 0;
    int status = 0;
    if (posix_spawn(&child, arguments[0], &files, nullptr, const_cast<char *const *>(arguments), const_cast<char *const *>(environment)) != 0)
        return refuse(name, "missing");
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) { }
    int64_t bytes = 0, gone = 0;
    for (const Stale &one : plan.go) {
        Held::Entry entry;
        if (!Held::look(folder, one.name, entry) && errno == ENOENT) {
            ++gone;
            bytes += one.bytes;
        }
    }
    say("removed", name, gone, bytes);
    say("rest", name, 0, int64_t(plan.go.size()) - gone);
    say("freed", name, space(folder) - before, 0);
    return status == 0 ? 0 : 4;
}
}

int main(int argc, char *argv[])
{
    clearenv();
    umask(077);
    signal(SIGPIPE, SIG_IGN);
    if (geteuid() != 0 || getuid() != 0) {
        fputs("vitro-cleaner-engine is started by Vitro Cleaner, through polkit.\n", stderr);
        return 1;
    }
    if (chdir("/") != 0)
        return 1;
    struct Task { bool packages; int choice; uint64_t digest; } tasks[2];
    const int count = (argc - 1) / 3;
    bool fine = count >= 1 && count <= 2 && argc == 1 + 3 * count;
    for (int i = 0; fine && i < count; ++i) {
        const char *const *three = argv + 1 + 3 * i;
        uint64_t choice = 0;
        tasks[i].packages = strcmp(three[0], "packages") == 0;
        fine = (tasks[i].packages || strcmp(three[0], "logs") == 0) && number(three[1], choice) && number(three[2], tasks[i].digest) && choice < 1000;
        bool known = false;
        for (const int one : StalePackages::Choices)
            known |= tasks[i].packages && uint64_t(one) == choice;
        for (const int one : StaleLogs::Choices)
            known |= !tasks[i].packages && uint64_t(one) == choice;
        fine = fine && known;
        tasks[i].choice = int(choice);
    }
    if (!fine || (count == 2 && tasks[0].packages == tasks[1].packages)) {
        fputs("usage: vitro-cleaner-engine packages 1|2|3 DIGEST | logs 7|14|30|90 DIGEST\n", stderr);
        return 2;
    }
    int worst = 0;
    for (int i = 0; i < count; ++i) {
        if (stopped())
            break;
        const int code = tasks[i].packages ? packages(tasks[i].choice, tasks[i].digest) : logs(tasks[i].choice, tasks[i].digest);
        worst = std::max(worst, code);
    }
    return worst;
}
