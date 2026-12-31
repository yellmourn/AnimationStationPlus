#include "Zip.h"

#include <QtEndian>

#include <array>

namespace Asp::Zip {
namespace {
quint32 crc32(const QByteArray& d)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (char ch : d)
        c = table[(c ^ uchar(ch)) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
void u16(QByteArray& o, quint32 v)
{
    o.append(char(v & 0xff));
    o.append(char((v >> 8) & 0xff));
}
void u32(QByteArray& o, quint32 v)
{
    u16(o, v & 0xffff);
    u16(o, v >> 16);
}
quint32 r16(const QByteArray& d, qint64 at) { return qFromLittleEndian<quint16>(d.constData() + at); }
quint32 r32(const QByteArray& d, qint64 at) { return qFromLittleEndian<quint32>(d.constData() + at); }
} // namespace

QByteArray pack(const Entries& entries)
{
    QByteArray o, dir;
    for (const auto& e : entries) {
        const QByteArray name = e.first.toUtf8();
        QByteArray h; // the part both headers share
        u16(h, 20);
        u16(h, 0x0800); // names in UTF-8
        u16(h, 0);      // stored
        u16(h, 0);
        u16(h, 0x21);   // 1980-01-01: the same project gives the same file
        u32(h, crc32(e.second));
        u32(h, quint32(e.second.size()));
        u32(h, quint32(e.second.size()));
        u16(h, quint32(name.size()));
        u16(h, 0);
        const quint32 at = quint32(o.size());
        o += "PK\x03\x04";
        o += h + name + e.second;
        dir += "PK\x01\x02";
        u16(dir, 20);
        dir += h;
        u16(dir, 0);
        u16(dir, 0);
        u16(dir, 0);
        u32(dir, 0);
        u32(dir, at);
        dir += name;
    }
    const quint32 start = quint32(o.size());
    o += dir;
    o += "PK\x05\x06";
    u32(o, 0);
    u16(o, quint32(entries.size()));
    u16(o, quint32(entries.size()));
    u32(o, quint32(dir.size()));
    u32(o, start);
    u16(o, 0);
    return o;
}

bool unpack(const QByteArray& z, Entries* entries, QString* error)
{
    auto bad = [&](const char* why) {
        if (error)
            *error = QString::fromUtf8(why);
        return false;
    };
    const qint64 end = z.lastIndexOf("PK\x05\x06");
    if (end < 0 || end + 22 > z.size())
        return bad("The file is damaged or incomplete.");
    qint64 at = r32(z, end + 16);
    for (int n = int(r16(z, end + 10)); n > 0; --n) {
        if (at + 46 > z.size() || r32(z, at) != 0x02014b50)
            return bad("The file is damaged.");
        const quint32 crc = r32(z, at + 16), size = r32(z, at + 24), nameLen = r16(z, at + 28);
        const qint64 local = r32(z, at + 42);
        if (r16(z, at + 10) != 0)
            return bad("The file was packed again by another program.");
        if (at + 46 + nameLen > z.size() || local + 30 > z.size())
            return bad("The file is damaged.");
        const QString name = QString::fromUtf8(z.mid(at + 46, nameLen));
        const qint64 data = local + 30 + r16(z, local + 26) + r16(z, local + 28);
        if (data + size > z.size())
            return bad("The file is incomplete.");
        const QByteArray bytes = z.mid(data, size);
        if (crc32(bytes) != crc)
            return bad("Part of the file is damaged.");
        entries->append({name, bytes});
        at += 46 + nameLen + r16(z, at + 30) + r16(z, at + 32);
    }
    return true;
}
} // namespace Asp::Zip
