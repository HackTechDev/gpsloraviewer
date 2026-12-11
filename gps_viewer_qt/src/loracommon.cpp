// loracommon.cpp — voir loracommon.h
#include "loracommon.h"
#include "appconfig.h"

#include <QDateTime>
#include <QDir>
#include <QRegularExpression>

#include <cerrno>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lora {

QStringList detectSerialPorts()
{
    QDir dev("/dev");
    QStringList out;
    for (const QString &f : dev.entryList({"ttyUSB*", "ttyACM*"}, QDir::System | QDir::Files))
        out.append("/dev/" + f);
    out.sort();
    return out;
}

QString defaultOutputPath()
{
    const QString dir = cfg::tracksGpsDir();
    QDir().mkpath(dir);
    return dir + "/LORA_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".txt";
}

std::optional<std::pair<int, int>> parseRssiLine(const QString &line)
{
    static const QRegularExpression re(R"(^#\s*\[(\d+)\]\s*RSSI:\s*(-?\d+)\s*dBm)");
    const auto m = re.match(line.trimmed());
    if (!m.hasMatch())
        return std::nullopt;
    return std::make_pair(m.captured(1).toInt(), m.captured(2).toInt());
}

QString rssiQuality(int rssi)
{
    if (rssi >= -90)
        return "bon";
    if (rssi >= -110)
        return "moyen";
    return "faible";
}

static QString portGroup(const QString &port)
{
    struct stat st;
    if (::stat(port.toLocal8Bit().constData(), &st) == 0)
        if (const group *g = ::getgrgid(st.st_gid))
            return QString::fromLocal8Bit(g->gr_name);
    return "dialout";
}

static bool userInGroupConfig(const QString &groupName)
{
    const passwd *pw = ::getpwuid(::getuid());
    if (!pw)
        return false;
    const QByteArray user(pw->pw_name);
    const gid_t primary = pw->pw_gid;
    const group *g = ::getgrnam(groupName.toLocal8Bit().constData());
    if (!g)
        return false;
    if (primary == g->gr_gid)
        return true;
    for (char **m = g->gr_mem; m && *m; ++m)
        if (user == *m)
            return true;
    return false;
}

QString serialErrorHint(int err, const QString &port, const QString &command)
{
    if (err == EACCES) {
        const QString group = portGroup(port);
        if (userInGroupConfig(group))
            return QStringLiteral(
                "Vous êtes déjà membre du groupe « %1 », mais la session "
                "actuelle ne l'a pas encore pris en compte : fermez puis "
                "rouvrez votre session (ou redémarrez).\n\n"
                "En attendant, relancez avec :\n"
                "    sg %1 -c %2").arg(group, command);
        return QStringLiteral(
            "Le port %1 n'est accessible qu'au groupe « %2 ». "
            "Ajoutez votre compte à ce groupe :\n"
            "    sudo usermod -aG %2 $USER\n"
            "puis fermez et rouvrez votre session (ou redémarrez).\n\n"
            "Pour tester sans fermer la session :\n"
            "    sg %2 -c %3").arg(port, group, command);
    }
    if (err == EBUSY)
        return QStringLiteral(
            "Le port %1 est déjà utilisé par un autre programme "
            "(moniteur série de l'IDE Arduino, lora_receiver.py, autre "
            "instance de GPS Viewer…). Fermez-le puis réessayez.").arg(port);
    if (err == ENOENT)
        return QStringLiteral(
            "Le port %1 n'existe pas : vérifiez que l'Arduino est "
            "branché (câble USB de données, pas seulement d'alimentation) "
            "et que le port choisi est le bon.").arg(port);
    return {};
}

} // namespace lora
