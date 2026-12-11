// chartwidget.h — Graphique profil (altitude ou vitesse) en fonction de la
// distance, avec curseur synchronisé. Équivalent de chart_canvas.py.
#pragma once

#include <QColor>
#include <QStringList>
#include <QVector>
#include <QWidget>
#include <optional>

class ChartWidget : public QWidget {
    Q_OBJECT
public:
    struct Series {
        QVector<double> distances;
        QVector<std::optional<double>> data;
        QString label;
        QColor color;
    };

    ChartWidget(const QString &title, const QColor &color, QWidget *parent = nullptr);

    void load(const QVector<double> &distances, const QVector<std::optional<double>> &data,
              const QString &ylabel, const QString &info = QString(),
              const QVector<std::optional<double>> &elapsed = {},
              const QStringList &timeStrs = {});
    void loadMulti(const QVector<Series> &series, const QString &ylabel);
    void clear();
    void updateCursor(int index);              // -1 = masqué
    void setShowCursorInfo(bool v);

signals:
    void hovered(int index);                   // -1 en sortie du graphique
    void clicked(int index);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    QRectF plotRect() const;
    QPointF toPx(double x, double y) const;
    int nearestIndex(double x) const;

    QString m_title;
    QColor m_color;
    QString m_ylabel;
    QString m_info;
    bool m_empty = true;

    struct Plot { QVector<double> xs, ys; QString label; QColor color; double fillAlpha; };
    QVector<Plot> m_plots;
    double m_xmin = 0, m_xmax = 1, m_ymin = 0, m_ymax = 1;

    QVector<double> m_dist;                    // distances (curseur), vide en multi-traces
    double m_totalDist = 0;
    QVector<std::optional<double>> m_elapsed;
    QStringList m_timeStrs;
    int m_cursor = -1;
    bool m_showCursorInfo = true;
    bool m_inAxes = false;
};
