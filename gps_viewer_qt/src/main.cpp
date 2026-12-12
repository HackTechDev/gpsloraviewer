// main.cpp — Point d'entrée de GPS Viewer (version C++ / Qt).
// Usage : gps_viewer_qt [parcours.json | trace.txt]
#include "mainwindow.h"

#include <QApplication>
#include <QFileInfo>
#include <QPainter>
#include <QSplashScreen>

namespace {

QSplashScreen *buildSplash()
{
    const int W = 480, H = 300, LOGO_W = 96, LOGO_H = 96;
    QPixmap pix(W, H);
    pix.fill(QColor("#1a2535"));
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);

    const int logoX = (W - LOGO_W) / 2, logoY = 28;
    const QString logoPath = QStringLiteral(GPSV_SOURCE_DIR "/../gps_viewer/logo.png");
    if (QFileInfo::exists(logoPath)) {
        const QPixmap logo = QPixmap(logoPath).scaled(LOGO_W, LOGO_H, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        p.drawPixmap(logoX + (LOGO_W - logo.width()) / 2, logoY + (LOGO_H - logo.height()) / 2, logo);
    } else {
        // Emplacement réservé : rectangle pointillé avec le nom attendu
        p.setPen(QPen(QColor("#3d5a80"), 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(logoX, logoY, LOGO_W, LOGO_H, 10, 10);
        p.setFont(QFont("Arial", 8));
        p.drawText(QRect(logoX, logoY, LOGO_W, LOGO_H), Qt::AlignCenter, "logo.png");
    }
    p.setPen(QColor("#e8edf3"));
    p.setFont(QFont("Arial", 24, QFont::Bold));
    p.drawText(QRect(0, logoY + LOGO_H + 16, W, 38), Qt::AlignHCenter | Qt::AlignVCenter, "GPS Viewer");
    p.setPen(QColor("#7a9cbf"));
    p.setFont(QFont("Arial", 10));
    p.drawText(QRect(0, logoY + LOGO_H + 54, W, 24), Qt::AlignHCenter | Qt::AlignVCenter,
               QStringLiteral("Visualisation de traces GPS NMEA"));
    const int sepY = H - 36;
    p.setPen(QPen(QColor("#2c3e55"), 1));
    p.drawLine(40, sepY, W - 40, sepY);
    p.setPen(QColor("#3d5a80"));
    p.setFont(QFont("Arial", 8));
    p.drawText(QRect(0, sepY + 4, W, 24), Qt::AlignHCenter | Qt::AlignVCenter,
               QStringLiteral("© OpenStreetMap contributors  •  Qt %1 · C++").arg(qVersion()));
    p.end();

    auto *splash = new QSplashScreen(pix, Qt::WindowStaysOnTopHint);
    splash->showMessage(QStringLiteral("Chargement…"), Qt::AlignBottom | Qt::AlignHCenter, QColor("#7a9cbf"));
    return splash;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("GPS Viewer"));
    app.setStyle(QStringLiteral("Fusion"));

    QPalette pal = app.palette();
    pal.setColor(QPalette::Window, QColor("#f5f5f5"));
    pal.setColor(QPalette::WindowText, QColor("#222222"));
    pal.setColor(QPalette::Base, QColor("#ffffff"));
    pal.setColor(QPalette::AlternateBase, QColor("#f0f0f0"));
    app.setPalette(pal);

    QSplashScreen *splash = buildSplash();
    splash->show();
    app.processEvents();

    // Un fichier passé en argument remplace la reprise de la dernière session
    const QStringList args = app.arguments();
    MainWindow win(args.size() <= 1);
    win.show();
    splash->finish(&win);
    splash->deleteLater();

    if (args.size() > 1) {
        const QString path = args.at(1);
        if (path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            win.applyTrackJson(path);
        else
            win.loadGps(path);
    }
    return app.exec();
}
