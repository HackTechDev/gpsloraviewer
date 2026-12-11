// statspanel.h — Panneau de statistiques GPS. Équivalent de stats_panel.py.
#pragma once

#include <QFrame>
#include <QMap>

class QLabel;
class GpsData;

class StatsPanel : public QFrame {
    Q_OBJECT
public:
    explicit StatsPanel(QWidget *parent = nullptr);
    void clear();
    void refresh(const GpsData &gps);
    void updateCursor(const GpsData &gps, int index);

private:
    void set(const QString &key, const QString &val);
    QMap<QString, QLabel *> m_vals;
    QLabel *m_hover;
};
