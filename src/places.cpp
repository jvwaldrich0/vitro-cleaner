// SPDX-License-Identifier: GPL-3.0-or-later
#include "places.h"

#include <cerrno>
#include <cstdlib>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Places;

namespace
{
Why explain(int error)
{
    return error == ENOENT ? Missing : error == ELOOP || error == ENOTDIR || error == EXDEV ? Link : Failed;
}
bool mine(int fd)
{
    Held::Entry entry;
    return Held::look(fd, "", entry) && entry.folder() && entry.owner == geteuid() && !(entry.mode & 02); // that anybody may write in: no
}
// Unset is what almost everybody has. Anything but the usual place could be a folder with other things in it
bool odd(const char *variable, const std::string &usual)
{
    const char *value = getenv(variable);
    return value && usual != value;
}
Why open(const Home &home, const std::string &path, Held::Fd &out)
{
    out = Held::Fd(Held::folder(home.fd, path));
    return out < 0 ? explain(errno) : mine(out) ? Fine : NotYours;
}
}

Home Places::at(const std::string &path)
{
    Home home;
    home.path = path;
    if (path.size() < 2 || path[0] != '/' || path.back() == '/' || path.find("//") != std::string::npos || (path + '/').find("/../") != std::string::npos || (path + '/').find("/./") != std::string::npos)
        return home;
    home.fd = Held::Fd(Held::absolute(path));
    if (home.fd >= 0 && mine(home.fd))
        home.why = Fine;
    return home;
}

Home Places::own()
{
    const uid_t me = geteuid();
    const passwd *known = me && me == getuid() ? getpwuid(me) : nullptr;
    const char *variable = getenv("HOME");
    if (!known || !known->pw_dir || !variable || std::string(variable) != known->pw_dir) {
        Home home;
        home.path = known && known->pw_dir ? known->pw_dir : "";
        return home;
    }
    return at(known->pw_dir);
}

Why Places::cache(const Home &home, Held::Fd &out)
{
    if (home.why != Fine)
        return home.why;
    if (odd("XDG_CACHE_HOME", home.path + "/.cache"))
        return OddVariable;
    return open(home, ".cache", out);
}

Why Places::trash(const Home &home, Held::Fd &out, bool create)
{
    if (home.why != Fine)
        return home.why;
    if (odd("XDG_DATA_HOME", home.path + "/.local/share"))
        return OddVariable;
    Why why = open(home, ".local/share/Trash", out);
    if (why == Missing && create) {
        const Held::Fd share(Held::folder(home.fd, ".local/share"));
        if (share < 0)
            return explain(errno);
        if (mkdirat(share, "Trash", 0700) != 0 && errno != EEXIST)
            return Failed;
        why = open(home, ".local/share/Trash", out);
    }
    return why;
}
