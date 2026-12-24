// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <map>
#include <set>
#include <string>

// Which of the things in a folder are used now, and by what program.
struct Running {
    std::map<std::string, std::string> used; // name in the folder: a program that has something of it open
    std::set<std::string> programs; // of this person, in small letters
    // The program that uses this, or that it belongs to by its name; "" when it isn't running
    std::string of(const std::string &name) const;
};
Running running(const std::string &folder, const std::string &proc = "/proc");
