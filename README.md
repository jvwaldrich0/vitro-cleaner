<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Vitro Cleaner

**What takes the room on your disk, and what of it can go. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="The folders of a home folder as colored rings, and next to them the same as a list with sizes, in dark glass" width="860">
<img src="docs/light.webp" alt="The caches of the programs with their sizes and what it means to lose each, two of them chosen, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The computer in the pictures is invented.

- **Rings to walk through**, and the same as a list, the biggest first. Two million files are read in under a second once the disk has them at hand.
- **The same numbers as `du`**: files with several names count once, links aren't followed, other disks aren't mixed in.
- **What can't be read is said**, and never counts as nothing.
- **Open anything in the file manager**, or move it to the trash after a question. Undo brings it back.
- **[Clean up](#clean-up)** caches, the trash, old packages and old logs. You see each thing, its size and what it means to lose it. Nothing is chosen beforehand.
- **[Told when a disk fills up](#when-a-disk-fills-up)**, once.
- **Any width**: a narrow window has everything too.

## Clean up

Nothing is ever cleaned by itself, at a certain time, or with a single click. You choose, you see all of it once more with the total, and only the button starts it, not `Enter`.

| | What | Where it goes |
|---|---|---|
| **Caches** | Each folder in `~/.cache`, with what you lose. Those that Vitro Cleaner doesn't know have a warning. Those of a program that is running stay. | To the trash. You can put them back. |
| **Trash** | What you choose of it, or all | Deleted for good |
| **Old packages** | Of each package that pacman keeps, all but the last 3, 2 or 1 versions, as `paccache` does. The installed version always stays. | Deleted for good |
| **Old logs** | Closed journals older than 90, 30, 14 or 7 days, by `journalctl --vacuum-time` | Deleted for good |

At the end it says how much room really came back, measured on the disk, and what stayed and why.

### What keeps it safe

- **Only these places.** `~/.cache` and `~/.local/share/Trash` have to be exactly there, yours, and real folders. With a link in their place, another disk mounted there, or `XDG_CACHE_HOME` set to somewhere else, it refuses.
- **Only what you saw.** Right before anything goes, it is compared with what was shown. What changed or came in the meantime stays, and is listed.
- **No way out.** Every file is reached from a folder that is held open. The kernel refuses links and other mounts on the way, so a folder that is swapped for a link at the wrong moment leads nowhere.
- **Root only for packages and logs.** A small separate program does that, started by polkit, with your password each time. It takes the name of the task and two numbers, never a path or a command, and makes the list again: if it isn't the one you saw, nothing goes.

The window works without that program, and says what is missing. To install it:

```sh
./install.sh --engine
```

## When a disk fills up

A small service of your user, `vitro-cleanerd`, looks at the free space every 5 minutes, and every minute when little is missing to a limit. In between it doesn't wake up, and it never reads your files.

- **One notice** when less than a tenth of the disk is free and less than 10 GB, and one more below 3% and 2 GB.
- **Not again** until there was clearly more room: one and a half times the limit.
- None for disks that can only be read, images, snaps, and USB sticks that came full.
- A click opens Vitro Cleaner at that disk. *Preferences* turns the notices off.

They are usual desktop notifications, so they need nothing else. With [Dynamic Island](https://github.com/jvwaldrich0/dynamic-island), they show there. Plasma has a notice of its own for the same: if you get two, turn off one of them (*System Settings*, *Background Services*, *Free Space Notifier*).

## How fast, how light

An invented tree of 1,000,000 files in 11,000 folders, in memory, from the start of the program until it rests, on 16 threads and without a graphics card:

| | Time | Processor | Memory at its peak |
|---|---|---|---|
| Vitro Cleaner | 0.4 to 0.5 s | 1.6 s | 210 MB |
| Filelight 26 | 0.6 to 0.7 s | 2.5 s | 400 MB |
| Disk Usage Analyzer (Baobab) | 3.1 to 4.1 s | 3.2 s | 474 MB |

- Only the reading: 0.08 s on 8 threads and 0.6 s on one, like `du`. A real home folder with 2,070,000 files, read once before: 0.6 s, with `du` 2.8 s, and the same sum.
- The memory grows with the folders and not with the files: those 2,070,000 files take 36 MB while they are read.
- The window takes 48 to 55 MB (PSS) and shows up in 0.12 to 0.2 s. At rest it uses no processor.
- The service takes 2 MB.

## Not here

A chart of boxes, the length of files instead of the room they take, removing installed programs or packages that nobody needs, unused Flatpak runtimes, duplicate files, cleaning inside of programs (browser history, databases), wiping so that nothing can be recovered, cleaning at certain times, the trash of other disks, caches in other places than `~/.cache`, packages of other systems than those with pacman, and reading disks of the network in the list of disks. Formatting and resizing disks is what [Vitro Disks](https://github.com/jvwaldrich0/vitro-disks) does.

## Install

You need Linux 5.8 or later, Qt 6.9 or later, KWindowSystem 6, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kwindowsystem
git clone https://github.com/jvwaldrich0/vitro-cleaner
cd vitro-cleaner
./install.sh
./install.sh --engine   # to clean old packages and logs too; asks for your password
```

The first installs for your user only, in `~/.local`, and starts the service. The second puts the part that runs as root in `/usr/local`, where only root may write. It doesn't become the default app for folders or anything else. `./install.sh --remove` and `./install.sh --remove-engine` take them out.

```sh
vitro-cleaner ~/Videos                  # what takes the room there
vitro-cleaner --cleanup                 # what can be cleaned
systemctl --user status vitro-cleaner   # is the service running
```

## Keyboard

| Keys | |
|---|---|
| `Ctrl+1`, `Ctrl+2`, `Ctrl+H` | Disks, clean up, your home folder |
| `Ctrl+O` | Another folder |
| Arrows, `Page Up`, `Page Down`, `Home`, `End` | Go through the list |
| `Enter`, `Backspace` | Into a folder, out of it |
| `Ctrl+E` | Open in the file manager |
| `Ctrl+C` | Copy the path |
| `Delete` | Move to the trash, after a question |
| `Ctrl+Z` | Bring it back |
| `Space` | Choose what to clean |
| `Ctrl+Enter` | See all that was chosen, and clean |
| `F5` | Read again |
| `Ctrl+,` | Preferences |
| `Escape` | Stop, close |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12, ext4. Deleting for good can't be undone, so look before you confirm.

- The tests delete only in temporary folders that they made, and end when a folder isn't theirs. They compare the sizes with `du`, the packages with `paccache` and the logs with `journalctl` on invented files. They swap folders for links as fast as they can while others are deleted, mount disks in the way, take away permissions, and stop halfway. Each protection was also taken out on purpose, to see that the tests notice. They pass in three locales, and with the address and undefined behaviour checks of the compiler.
- The part that runs as root was tried in a virtual machine, with the real polkit, passwords, systemd and libalpm.
- Tested on X11 and on Wayland (KWin), in virtual screens.
- Not tried: disks other than ext4 and tmpfs, so neither the snapshots nor the compression of btrfs; a real disk that fills up; a real graphics card; a screen reader.
- The kernel has no "delete it if it is still this one". Between the last look at a file and its deletion there are some millionths of a second in which another program of yours could put another file under the same name in the same folder. That one would go.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target tst_disk tst_trash tst_stale tst_space tst_window && ctest --test-dir build`. They show nothing, and don't touch your files.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS).
