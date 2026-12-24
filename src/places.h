// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "held.h"

// The only two places of a person that are ever cleaned: ~/.cache and ~/.local/share/Trash, exactly there.
namespace Places
{
enum Why {
    Fine,
    OddHome, // $HOME isn't the home folder of this account, or that isn't a real folder of theirs
    OddVariable, // XDG_CACHE_HOME or XDG_DATA_HOME says that it is somewhere else, even if that is empty
    Missing, // there is none, so nothing to clean
    Link, // it, or a folder it is in, is a symbolic link or on another disk
    NotYours,
    Failed, // errno
};
struct Home {
    std::string path; // as the system has it (passwd), not as a variable says
    Held::Fd fd;
    Why why = OddHome;
};
Home own(); // of who runs this. It refuses for root
Home at(const std::string &path); // the tests make theirs
Why cache(const Home &home, Held::Fd &out);
Why trash(const Home &home, Held::Fd &out, bool create = false); // the folder with "files" and "info"
}
