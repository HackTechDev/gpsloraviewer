// colormap.h — Couleurs et dégradés partagés (carte, graphiques, vue 3D).
#pragma once

#include <QColor>
#include <QVector>
#include <algorithm>

namespace colors {

inline const QVector<QColor> &trackPalette()
{
    static const QVector<QColor> p{
        QColor("#1a6fbf"), QColor("#e74c3c"), QColor("#27ae60"), QColor("#f39c12"),
        QColor("#9b59b6"), QColor("#16a085"), QColor("#e67e22"), QColor("#2c3e50")};
    return p;
}
inline QColor track(int i) { return trackPalette()[i % trackPalette().size()]; }

const QColor CURSOR("#e74c3c");
const QColor START("#2ecc71");
const QColor END("#e74c3c");
const QColor ALT("#1a6fbf");
const QColor SPD("#27ae60");
const QColor LIVE("#e67e22");

// Dégradé linéaire entre couleurs régulièrement espacées
struct Colormap {
    QVector<QColor> stops;
    QColor at(double t) const
    {
        t = std::clamp(t, 0.0, 1.0);
        const double f = t * (stops.size() - 1);
        const int i = std::min(int(f), int(stops.size()) - 2);
        const double u = f - i;
        const QColor &a = stops[i], &b = stops[i + 1];
        return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * u),
                                float(a.greenF() + (b.greenF() - a.greenF()) * u),
                                float(a.blueF() + (b.blueF() - a.blueF()) * u));
    }
};

inline const Colormap &cmapAlt()
{
    static const Colormap c{{QColor("#3949ab"), QColor("#26c6da"), QColor("#43a047"),
                             QColor("#fdd835"), QColor("#e53935")}};
    return c;
}
inline const Colormap &cmapSpd()
{
    static const Colormap c{{QColor("#27ae60"), QColor("#f39c12"), QColor("#e74c3c")}};
    return c;
}

} // namespace colors
