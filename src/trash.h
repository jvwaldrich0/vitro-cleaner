// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "places.h"

#include <optional>

// A trash folder as the freedesktop.org specification has it, that of Plasma and GNOME.
class Trash
{
public:
    struct Thing {
        std::string name; // in the trash
        std::string from; // where it was, "" when nobody wrote it down
        int64_t when = 0; // seconds
    };
    static std::optional<Trash> home(const Places::Home &home, Places::Why &why, bool create);
    // The one for what is in this folder: the person's own, or the one at the top of another file system. errno
    static std::optional<Trash> beside(const Places::Home &home, int folder, const std::string &path);

    std::vector<Thing> list() const;
    int files() const { return m_files; }
    uint64_t dev() const { return m_dev; }
    void forget(const std::string &name); // the note about something that is gone

    // Moves it here, if it is still the file with this number. Gives its name in the trash, or "" and errno (ESTALE: it's another one)
    std::string put(int folder, const std::string &name, uint64_t ino, const std::string &path);
    // And back, never over something else. 0 or errno
    int back(const std::string &name, int folder, const std::string &to);

    static std::string encode(const std::string &path);
    static std::string decode(const std::string &text);

private:
    static std::optional<Trash> open(Held::Fd top, const std::string &above, bool create);
    Held::Fd m_files, m_info;
    std::string m_above; // the paths in the notes start here: "" when they are whole
    uint64_t m_dev = 0;
};
