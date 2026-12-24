// SPDX-License-Identifier: GPL-3.0-or-later
// A place of our own to make files in and to delete them from. Nothing in these tests works anywhere else: every tree
// proves first that it is the folder that was made here, and the program ends if it isn't.
#pragma once

#include "held.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTest>
#include <QUuid>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <map>
#include <sys/stat.h>
#include <unistd.h>

class Tree
{
public:
    Tree()
    {
        std::string name = (QDir(QDir::tempPath()).canonicalPath() + QStringLiteral("/vitro-cleaner-test-XXXXXX")).toStdString();
        if (!mkdtemp(name.data()))
            qFatal("no folder for the test");
        m_path = name;
        m_secret = QUuid::createUuid().toByteArray();
        write("made-by-this-test", m_secret);
        check();
    }
    ~Tree()
    {
        check();
        std::error_code error;
        for (const auto &one : std::filesystem::recursive_directory_iterator(m_path, std::filesystem::directory_options::skip_permission_denied, error)) // follows no link
            if (one.is_directory(error) && !one.is_symlink(error))
                std::filesystem::permissions(one.path(), std::filesystem::perms::owner_all, std::filesystem::perm_options::add, error);
        std::filesystem::remove_all(m_path, error); // removes links, not where they lead
    }
    Tree(const Tree &) = delete;

    void check() const // or nothing goes on
    {
        const std::string start = QDir(QDir::tempPath()).canonicalPath().toStdString() + "/vitro-cleaner-test-";
        const char *home = getenv("HOME");
        QFile mark(QString::fromStdString(m_path + "/made-by-this-test"));
        if (!m_path.starts_with(start) || (home && std::string(home).starts_with(m_path)) || !mark.open(QIODevice::ReadOnly) || mark.readAll() != m_secret)
            qFatal("this isn't the folder of the test");
    }
    const std::string &path() const { return m_path; }
    std::string at(const std::string &name) const { return m_path + '/' + name; }
    Held::Fd fd(const std::string &name = {}) const
    {
        check();
        return Held::Fd(open((name.empty() ? m_path : at(name)).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    }
    void folder(const std::string &name) const { std::filesystem::create_directories(at(name)); }
    void write(const std::string &name, const QByteArray &text = "x") const
    {
        std::filesystem::create_directories(std::filesystem::path(at(name)).parent_path());
        const int fd = open(at(name).c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0 || ::write(fd, text.constData(), size_t(text.size())) != text.size())
            qFatal("can't write %s", name.c_str());
        close(fd);
    }
    bool has(const std::string &name) const
    {
        struct stat s;
        return lstat(at(name).c_str(), &s) == 0;
    }
    // Everything below a folder: the path, the number of the file and its length
    std::map<std::string, std::string> all(const std::string &name) const
    {
        std::map<std::string, std::string> out;
        std::error_code error;
        for (const auto &one : std::filesystem::recursive_directory_iterator(at(name), std::filesystem::directory_options::skip_permission_denied, error)) {
            struct stat s;
            if (lstat(one.path().c_str(), &s) == 0)
                out[one.path().string().substr(at(name).size())] = std::to_string(s.st_ino) + ' ' + std::to_string(S_ISDIR(s.st_mode) ? 0 : s.st_size);
        }
        return out;
    }
    qint64 du(const std::string &name = {}) const // what du says, in bytes
    {
        QProcess process;
        process.start(QStringLiteral("du"), {QStringLiteral("-sxB1"), QFile::decodeName((name.empty() ? m_path : at(name)).c_str())});
        process.waitForFinished(60000);
        return process.readAllStandardOutput().split('\t').value(0).toLongLong();
    }

private:
    std::string m_path;
    QByteArray m_secret;
};
