// SPDX-License-Identifier: GPL-3.0-or-later
#include "text.h"

#include <QCoreApplication>
#include <QLocale>

using namespace Qt::StringLiterals;

QString Text::name(const QByteArray &bytes)
{
    const QString text = QString::fromUtf8(bytes); // what isn't UTF-8 becomes U+FFFD
    QString out;
    out.reserve(text.size());
    for (const QChar one : text) {
        const char16_t c = one.unicode();
        if (c < 0x20)
            out += QChar(0x2400 + c); // ␊
        else if (c == 0x7f)
            out += QChar(0x2421);
        else if ((c >= 0x80 && c < 0xa0) || c == 0xad || c == 0x61c || c == 0x180e || c == 0x200b || c == 0x200e || c == 0x200f || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xfff0 && c < 0xfffc))
            out += u"<U+%1>"_s.arg(uint(c), 4, 16, QChar(u'0')).toUpper();
        else
            out += one;
    }
    return out;
}

QString Text::size(qint64 bytes)
{
    double part = double(bytes);
    while (part >= 1000)
        part /= 1000;
    return QLocale().formattedDataSize(bytes, bytes < 1000 || part >= 10 ? 0 : 1, QLocale::DataSizeSIFormat);
}

QString Text::disk(const QByteArray &path)
{
    return path == "/" ? QCoreApplication::translate("Text", "Computer") : name(path.sliced(path.lastIndexOf('/') + 1));
}
