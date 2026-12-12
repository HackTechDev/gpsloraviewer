// chartwidget.cpp — voir chartwidget.h
#include "chartwidget.h"
#include "gpsdata.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
// Graduations « rondes » (1, 2, 2,5, 5 × 10^n) couvrant [lo, hi]
QVector<double> niceTicks(double lo, double hi, int target = 6)
{
    QVector<double> out;
    if (!(hi > lo))
        return out;
    const double raw = (hi - lo) / target;
    const double mag = std::pow(10, std::floor(std::log10(raw)));
    double step = 10 * mag;
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (m * mag >= raw) { step = m * mag; break; }
    for (double v = std::ceil(lo / step) * step; v <= hi + step * 1e-9; v += step)
        out.append(std::abs(v) < step * 1e-9 ? 0.0 : v);
    return out;
}

QString tickLabel(double v, double span)
{
    if (span >= 10 || std::abs(v - std::round(v)) < 1e-9)
        return QString::number(v, 'f', 0);
    return QString::number(v, 'g', 4);
}
} // namespace

ChartWidget::ChartWidget(const QString &title, const QColor &color, QWidget *parent)
    : QWidget(parent), m_title(title), m_color(color)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(200, 120);
}

void ChartWidget::clear()
{
    m_plots.clear();
    m_dist.clear();
    m_elapsed.clear();
    m_timeStrs.clear();
    m_info.clear();
    m_ylabel.clear();
    m_cursor = -1;
    m_empty = true;
    update();
}

void ChartWidget::load(const QVector<double> &distances, const QVector<std::optional<double>> &data,
                       const QString &ylabel, const QString &info,
                       const QVector<std::optional<double>> &elapsed, const QStringList &timeStrs)
{
    m_plots.clear();
    m_dist = distances;
    m_totalDist = distances.isEmpty() ? 0 : distances.last();
    m_elapsed = elapsed;
    m_timeStrs = timeStrs;
    m_ylabel = ylabel;
    m_info = info;
    m_cursor = -1;
    m_empty = false;

    Plot pl{{}, {}, QString(), m_color, 0.16};
    for (int i = 0; i < distances.size() && i < data.size(); ++i)
        if (data[i]) { pl.xs.append(distances[i]); pl.ys.append(*data[i]); }
    if (!pl.xs.isEmpty()) {
        const auto [mn, mx] = std::minmax_element(pl.ys.begin(), pl.ys.end());
        const double pad = std::max(0.5, (*mx - *mn) * 0.18);
        m_ymin = *mn - pad;
        m_ymax = *mx + pad;
        m_xmin = pl.xs.first();
        m_xmax = pl.xs.last();
        if (m_xmax <= m_xmin) m_xmax = m_xmin + 1;
        m_plots.append(pl);
    } else {
        m_xmin = 0; m_xmax = 1; m_ymin = 0; m_ymax = 1;
    }
    update();
}

void ChartWidget::loadMulti(const QVector<Series> &series, const QString &ylabel)
{
    m_plots.clear();
    m_dist.clear();
    m_elapsed.clear();
    m_timeStrs.clear();
    m_info.clear();
    m_ylabel = ylabel;
    m_cursor = -1;
    m_empty = false;
    double vmin = 1e300, vmax = -1e300, dmax = 0;
    for (int k = 0; k < series.size(); ++k) {
        const Series &s = series[k];
        Plot pl{{}, {}, s.label, s.color, 0.10, k};
        for (int i = 0; i < s.distances.size() && i < s.data.size(); ++i)
            if (s.data[i]) { pl.xs.append(s.distances[i]); pl.ys.append(*s.data[i]); }
        if (pl.xs.isEmpty())
            continue;
        dmax = std::max(dmax, pl.xs.last());
        for (double v : pl.ys) { vmin = std::min(vmin, v); vmax = std::max(vmax, v); }
        m_plots.append(pl);
    }
    if (vmin <= vmax) {
        const double pad = std::max(0.5, (vmax - vmin) * 0.18);
        m_ymin = vmin - pad;
        m_ymax = vmax + pad;
    }
    m_xmin = 0;
    m_xmax = dmax > 0 ? dmax : 1;
    update();
}

void ChartWidget::updateCursor(int index)
{
    if (m_dist.isEmpty())
        return;
    m_cursor = (index >= 0 && index < m_dist.size()) ? index : -1;
    update();
}

void ChartWidget::setShowCursorInfo(bool v)
{
    m_showCursorInfo = v;
    update();
}

void ChartWidget::setHiddenSeries(const QSet<int> &hidden)
{
    m_hiddenSeries = hidden;
    update();
}

int ChartWidget::legendSeriesAt(const QPointF &pos) const
{
    for (const auto &row : m_legendRows)
        if (row.rect.contains(pos))
            return row.series;
    return -1;
}

QRectF ChartWidget::plotRect() const
{
    return QRectF(62, 28, std::max(10, width() - 62 - 14), std::max(10, height() - 28 - 40));
}

QPointF ChartWidget::toPx(double x, double y) const
{
    const QRectF r = plotRect();
    return {r.left() + (x - m_xmin) / (m_xmax - m_xmin) * r.width(),
            r.bottom() - (y - m_ymin) / (m_ymax - m_ymin) * r.height()};
}

int ChartWidget::nearestIndex(double x) const
{
    if (m_dist.isEmpty())
        return -1;
    const auto it = std::lower_bound(m_dist.begin(), m_dist.end(), x);
    if (it == m_dist.end())
        return m_dist.size() - 1;
    const int i = int(it - m_dist.begin());
    if (i > 0 && std::abs(m_dist[i - 1] - x) <= std::abs(m_dist[i] - x))
        return i - 1;
    return i;
}

void ChartWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    m_legendRows.clear();
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor("#f7f8fa"));
    const QRectF r = plotRect();

    // ── Axes ─────────────────────────────────────────────────────────
    p.fillRect(r, Qt::white);
    QFont fTitle = font();
    fTitle.setPointSizeF(10.5);
    fTitle.setWeight(QFont::DemiBold);
    p.setFont(fTitle);
    p.setPen(QColor("#444"));
    p.drawText(QRectF(r.left(), 2, r.width(), 24), Qt::AlignCenter, m_title);

    QFont fTick = font();
    fTick.setPointSizeF(8.5);
    p.setFont(fTick);
    const QFontMetricsF fm(fTick);

    if (!m_empty) {
        p.setPen(QPen(QColor("#eeeeee"), 0.8));
        const QVector<double> xt = niceTicks(m_xmin, m_xmax, 7), yt = niceTicks(m_ymin, m_ymax, 5);
        for (double x : xt) {
            const double px = toPx(x, 0).x();
            p.setPen(QPen(QColor("#eeeeee"), 0.8));
            p.drawLine(QPointF(px, r.top()), QPointF(px, r.bottom()));
            p.setPen(QColor("#888"));
            const QString t = tickLabel(x, m_xmax - m_xmin);
            p.drawText(QPointF(px - fm.horizontalAdvance(t) / 2, r.bottom() + fm.ascent() + 3), t);
        }
        for (double y : yt) {
            const double py = toPx(0, y).y();
            p.setPen(QPen(QColor("#eeeeee"), 0.8));
            p.drawLine(QPointF(r.left(), py), QPointF(r.right(), py));
            p.setPen(QColor("#888"));
            const QString t = tickLabel(y, m_ymax - m_ymin);
            p.drawText(QPointF(r.left() - fm.horizontalAdvance(t) - 4, py + fm.ascent() / 2 - 1), t);
        }
    }
    p.setPen(QPen(QColor("#e0e0e0"), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);

    p.setPen(QColor("#888"));
    p.drawText(QRectF(r.left(), r.bottom() + fm.lineSpacing() + 2, r.width(), fm.lineSpacing() + 2),
               Qt::AlignCenter, QStringLiteral("Distance (m)"));
    if (!m_ylabel.isEmpty()) {
        p.save();
        p.translate(12, r.center().y());
        p.rotate(-90);
        p.drawText(QRectF(-r.height() / 2, -8, r.height(), 16), Qt::AlignCenter, m_ylabel);
        p.restore();
    }

    if (m_empty) {
        QFont f = font();
        f.setPointSize(20);
        p.setFont(f);
        p.setPen(QColor("#cccccc"));
        p.drawText(r, Qt::AlignCenter, QStringLiteral("—"));
        return;
    }

    // ── Courbes ──────────────────────────────────────────────────────
    p.save();
    p.setClipRect(r);
    for (const auto &pl : m_plots) {
        QPolygonF line;
        for (int i = 0; i < pl.xs.size(); ++i)
            line.append(toPx(pl.xs[i], pl.ys[i]));
        // Remplissage jusqu'à y = 0, comme fill_between de matplotlib
        const double y0 = std::clamp(toPx(0, 0).y(), r.top() - 1, r.bottom() + 1);
        QPolygonF fill = line;
        fill.append(QPointF(line.last().x(), y0));
        fill.append(QPointF(line.first().x(), y0));
        QColor fc = pl.color;
        fc.setAlphaF(float(pl.fillAlpha));
        p.setPen(Qt::NoPen);
        p.setBrush(fc);
        p.drawPolygon(fill);
        p.setPen(QPen(pl.color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(line);
    }
    p.restore();

    QFont fSmall = font();
    fSmall.setPointSizeF(8.5);
    p.setFont(fSmall);
    const QFontMetricsF fms(fSmall);

    // ── Légende (multi-traces) ───────────────────────────────────────
    QVector<const Plot *> labelled;
    for (const auto &pl : m_plots)
        if (!pl.label.isEmpty()) labelled.append(&pl);
    if (!labelled.isEmpty()) {
        double w = 0;
        for (auto *pl : labelled) w = std::max(w, fms.horizontalAdvance(pl->label));
        const double lh = fms.lineSpacing() + 2;
        QRectF box(r.right() - w - 40, r.top() + 6, w + 34, lh * labelled.size() + 6);
        p.setPen(QPen(QColor("#dddddd"), 1));
        p.setBrush(QColor(255, 255, 255, 217));
        p.drawRoundedRect(box, 3, 3);
        double y = box.top() + 3 + lh / 2;
        for (auto *pl : labelled) {
            const bool hidden = m_hiddenSeries.contains(pl->series);
            m_legendRows.append({QRectF(box.left(), y - lh / 2, box.width(), lh), pl->series});
            QColor lc = pl->color;
            if (hidden) lc.setAlphaF(0.35f);
            p.setPen(QPen(lc, 1.8));
            p.drawLine(QPointF(box.left() + 6, y), QPointF(box.left() + 24, y));
            p.setPen(QColor(hidden ? "#aaa" : "#333"));
            p.drawText(QPointF(box.left() + 28, y + fms.ascent() / 2 - 1), pl->label);
            y += lh;
        }
    }

    // ── Info D+ / D− ─────────────────────────────────────────────────
    if (!m_info.isEmpty()) {
        const double w = fms.horizontalAdvance(m_info) + 12;
        const QRectF box(r.right() - w - 6, r.top() + 6, w, fms.lineSpacing() + 8);
        p.setPen(QPen(QColor("#cccccc"), 1));
        p.setBrush(QColor(240, 244, 248, 224));
        p.drawRoundedRect(box, 4, 4);
        p.setPen(QColor("#555"));
        p.drawText(box, Qt::AlignCenter, m_info);
    }

    // ── Curseur ──────────────────────────────────────────────────────
    if (m_cursor >= 0 && m_cursor < m_dist.size()) {
        const double x = m_dist[m_cursor];
        const double px = toPx(x, 0).x();
        p.setPen(QPen(QColor("#e74c3c"), 1.6, Qt::DashLine));
        p.drawLine(QPointF(px, r.top()), QPointF(px, r.bottom()));
        if (m_showCursorInfo) {
            QStringList lines{QStringLiteral("↑ %1   ↓ %2").arg(nmea::fmtDist(x), nmea::fmtDist(m_totalDist - x))};
            if (m_cursor < m_elapsed.size() && m_elapsed[m_cursor])
                lines << QStringLiteral("Δ ") + nmea::fmtElapsed(*m_elapsed[m_cursor]);
            if (m_cursor < m_timeStrs.size() && !m_timeStrs[m_cursor].isEmpty())
                lines << QStringLiteral("◷ ") + m_timeStrs[m_cursor];
            double w = 0;
            for (const auto &l : lines) w = std::max(w, fms.horizontalAdvance(l));
            const double h = fms.lineSpacing() * lines.size() + 8;
            const bool left = m_cursor < m_dist.size() * 0.6;
            QRectF box(left ? px : px - w - 10, r.top() + r.height() * 0.03, w + 10, h);
            p.setPen(QPen(QColor("#e0c070"), 1));
            p.setBrush(QColor(255, 248, 232, 235));
            p.drawRoundedRect(box, 4, 4);
            p.setPen(QColor("#444"));
            double y = box.top() + 4 + fms.ascent();
            for (const auto &l : lines) {
                p.drawText(QPointF(box.left() + 5, y), l);
                y += fms.lineSpacing();
            }
        }
    }
}

void ChartWidget::mouseMoveEvent(QMouseEvent *ev)
{
    setCursor(legendSeriesAt(ev->position()) >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    const QRectF r = plotRect();
    const bool inside = r.contains(ev->position());
    if (!inside) {
        if (m_inAxes) {
            m_inAxes = false;
            emit hovered(-1);
        }
        return;
    }
    m_inAxes = true;
    if (m_dist.isEmpty() || m_empty)
        return;
    const double x = m_xmin + (ev->position().x() - r.left()) / r.width() * (m_xmax - m_xmin);
    emit hovered(nearestIndex(x));
}

void ChartWidget::mousePressEvent(QMouseEvent *ev)
{
    const int series = legendSeriesAt(ev->position());
    if (ev->button() == Qt::LeftButton && series >= 0) {
        emit legendClicked(series);
        return;
    }
    const QRectF r = plotRect();
    if (ev->button() != Qt::LeftButton || !r.contains(ev->position()) || m_dist.isEmpty())
        return;
    const double x = m_xmin + (ev->position().x() - r.left()) / r.width() * (m_xmax - m_xmin);
    emit clicked(nearestIndex(x));
}

void ChartWidget::mouseDoubleClickEvent(QMouseEvent *ev)
{
    mousePressEvent(ev);                       // clics rapprochés : chacun compte
}

void ChartWidget::leaveEvent(QEvent *)
{
    m_inAxes = false;
    emit hovered(-1);
}
