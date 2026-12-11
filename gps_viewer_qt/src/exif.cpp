// exif.cpp — voir exif.h
#include "exif.h"

#include <QFile>
#include <cmath>

namespace {

struct Tiff {
    QByteArray d;
    bool le = true;
    bool ok(qsizetype off, qsizetype n) const { return off >= 0 && off + n <= d.size(); }
    quint16 u16(qsizetype o) const
    {
        const auto *p = reinterpret_cast<const uchar *>(d.constData() + o);
        return le ? quint16(p[0] | p[1] << 8) : quint16(p[0] << 8 | p[1]);
    }
    quint32 u32(qsizetype o) const
    {
        const auto *p = reinterpret_cast<const uchar *>(d.constData() + o);
        return le ? quint32(p[0] | p[1] << 8 | p[2] << 16 | quint32(p[3]) << 24)
                  : quint32(quint32(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]);
    }
};

// Parcourt un IFD ; renvoie l'offset de l'IFD EXIF s'il y en a un
quint32 readIfd(const Tiff &t, quint32 off, ExifInfo &out)
{
    quint32 exifIfd = 0;
    if (!t.ok(off, 2))
        return 0;
    const int n = t.u16(off);
    for (int i = 0; i < n; ++i) {
        const qsizetype e = off + 2 + i * 12;
        if (!t.ok(e, 12))
            break;
        const quint16 tag = t.u16(e), type = t.u16(e + 2);
        const quint32 count = t.u32(e + 4);
        const qsizetype valOff = count > 4 && type == 2 ? qsizetype(t.u32(e + 8)) : e + 8;
        auto ascii = [&]() {
            if (type != 2 || !t.ok(valOff, count))
                return QString();
            return QString::fromLatin1(t.d.mid(valOff, count)).remove(QChar('\0')).trimmed();
        };
        switch (tag) {
        case 0x0110: out.model = ascii(); break;                          // Model
        case 0x0132: if (out.date.isEmpty()) out.date = ascii(); break;   // DateTime
        case 0x9003: out.date = ascii(); break;                           // DateTimeOriginal
        case 0x8769: exifIfd = t.u32(e + 8); break;                       // pointeur EXIF IFD
        case 0x920A: {                                                    // FocalLength
            const qsizetype ro = t.u32(e + 8);
            if (type == 5 && t.ok(ro, 8) && t.u32(ro + 4))
                out.focal = QString::number(std::round(double(t.u32(ro)) / t.u32(ro + 4))) + " mm";
            break;
        }
        default: break;
        }
    }
    return exifIfd;
}

} // namespace

ExifInfo readExif(const QString &path)
{
    ExifInfo out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QByteArray data = f.read(256 * 1024);       // EXIF en tête de fichier
    if (data.size() < 4 || uchar(data[0]) != 0xFF || uchar(data[1]) != 0xD8)
        return out;                                   // pas un JPEG
    qsizetype pos = 2;
    while (pos + 4 <= data.size()) {
        if (uchar(data[pos]) != 0xFF)
            break;
        const uchar marker = uchar(data[pos + 1]);
        const int len = (uchar(data[pos + 2]) << 8) | uchar(data[pos + 3]);
        if (marker == 0xDA || len < 2)
            break;                                    // début de l'image
        if (marker == 0xE1 && data.mid(pos + 4, 6) == QByteArray("Exif\0\0", 6)) {
            Tiff t;
            t.d = data.mid(pos + 10, len - 8);
            if (t.d.size() < 8)
                break;
            t.le = t.d.startsWith("II");
            const quint32 exifIfd = readIfd(t, t.u32(4), out);
            if (exifIfd)
                readIfd(t, exifIfd, out);
            break;
        }
        pos += 2 + len;
    }
    return out;
}
