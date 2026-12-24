// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>

namespace Text
{
// The name of a file was chosen by anybody, and is only bytes. Line ends, control characters and marks that turn the
// direction of the text become visible signs, and so do bytes that aren't text
QString name(const QByteArray &bytes);
QString size(qint64 bytes); // "1.2 GB", with the digits of the person's language
QString disk(const QByteArray &path); // "Computer" for /, or the last part of its path
}
