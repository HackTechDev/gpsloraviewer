// lorathread.cpp — voir lorathread.h
#include "lorathread.h"
#include "loracommon.h"

#include <QFile>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

static speed_t baudConstant(int baud)
{
    switch (baud) {
    case 9600:   return B9600;
    case 19200:  return B19200;
    case 38400:  return B38400;
    case 57600:  return B57600;
    case 115200: return B115200;
    case 230400: return B230400;
    default:     return B115200;
    }
}

LoraThread::LoraThread(const QString &port, int baud, const QString &outputPath, QObject *parent)
    : QThread(parent), m_port(port), m_baud(baud),
      m_outputPath(outputPath.isEmpty() ? lora::defaultOutputPath() : outputPath)
{
    qRegisterMetaType<GpsPoint>("GpsPoint");
}

LoraThread::~LoraThread()
{
    stop();
    wait();
}

void LoraThread::run()
{
    m_running = true;

    auto fail = [this](int err, const QString &what) {
        if (!m_running)
            return;
        // Même forme de message que pyserial : « [Errno 13] … »
        QString msg = QStringLiteral("[Errno %1] %2 %3: %4")
                          .arg(err).arg(what, m_port, QString::fromLocal8Bit(std::strerror(err)));
        const QString hint = lora::serialErrorHint(err, m_port);
        if (!hint.isEmpty())
            msg += "\n\n" + hint;
        emit errorOccurred(msg);
    };

    const int fd = ::open(m_port.toLocal8Bit().constData(), O_RDONLY | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        fail(errno, QStringLiteral("could not open port"));
        m_running = false;
        return;
    }
    // Port brut (pas d'écho ni de traitement de ligne), 8N1, sans contrôle de flux
    termios tio{};
    if (::tcgetattr(fd, &tio) != 0) {
        fail(errno, QStringLiteral("could not configure port"));
        ::close(fd);
        m_running = false;
        return;
    }
    ::cfmakeraw(&tio);
    tio.c_cflag |= (CLOCAL | CREAD);
    tio.c_cflag &= ~CRTSCTS;
    tio.c_cc[VMIN]  = 0;
    tio.c_cc[VTIME] = 0;
    ::cfsetispeed(&tio, baudConstant(m_baud));
    ::cfsetospeed(&tio, baudConstant(m_baud));
    ::tcsetattr(fd, TCSANOW, &tio);
    ::tcflush(fd, TCIFLUSH);

    QFile out(m_outputPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit errorOccurred(QStringLiteral("Impossible de créer %1 :\n%2")
                               .arg(m_outputPath, out.errorString()));
        ::close(fd);
        m_running = false;
        return;
    }

    QByteArray buffer;
    char chunk[512];
    while (m_running) {
        pollfd pfd{fd, POLLIN, 0};
        const int r = ::poll(&pfd, 1, 200);      // 200 ms : arrêt réactif
        if (r < 0) {
            if (errno == EINTR) continue;
            fail(errno, QStringLiteral("read failed on"));
            break;
        }
        if (r == 0)
            continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fail(EIO, QStringLiteral("device disconnected:"));
            break;
        }
        const ssize_t n = ::read(fd, chunk, sizeof chunk);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            fail(errno, QStringLiteral("read failed on"));
            break;
        }
        if (n == 0) {
            // poll signale des données mais read renvoie 0 : périphérique retiré
            fail(EIO, QStringLiteral("device disconnected:"));
            break;
        }
        buffer.append(chunk, int(n));
        int nl;
        while ((nl = buffer.indexOf('\n')) >= 0) {
            const QByteArray raw = buffer.left(nl);
            buffer.remove(0, nl + 1);
            // utf-8 : les messages '#' du firmware contiennent des accents
            const QString line = QString::fromUtf8(raw).trimmed();
            if (!line.isEmpty())
                handleLine(line, out);
        }
        if (buffer.size() > 4096)            // pas de fin de ligne : bruit
            buffer.clear();
    }
    ::close(fd);
    m_running = false;
}

void LoraThread::handleLine(const QString &line, QFile &out)
{
    const bool valid = !line.startsWith('$') || nmea::verifyChecksum(line);
    emit lineReceived(line, valid);

    // Trames NMEA au checksum valide sauvegardées (rejette le bruit radio)
    if (line.startsWith('$') && valid) {
        out.write((line + "\r\n").toUtf8());
        out.flush();
    }

    std::optional<GpsPoint> pt;
    if (line.startsWith("$GPGGA") || line.startsWith("$GNGGA"))
        pt = nmea::parseGga(line);
    else if (line.startsWith("$GPRMC") || line.startsWith("$GNRMC"))
        pt = nmea::parseRmc(line);
    if (pt)
        emit pointReceived(*pt);
}
