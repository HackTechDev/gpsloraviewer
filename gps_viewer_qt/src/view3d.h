// view3d.h — Fenêtre de visualisation 3D des traces GPS (Est / Nord /
// Altitude), fond OSM au sol, courbes de niveau en relief et animation.
// Rendu QPainter en projection orthographique (rotation à la souris,
// zoom à la molette, caméra bloquée au-dessus du plan horizontal).
// Équivalent de view_3d.py.
#pragma once

#include "elevation.h"
#include "mapwidget.h"

#include <QDialog>
#include <QImage>
#include <QTimer>
#include <QVector3D>

class QAction;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class TileLoader;
class View3DWindow;

class Canvas3D : public QWidget {
    Q_OBJECT
public:
    explicit Canvas3D(View3DWindow *win);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

private:
    View3DWindow *m_win;
    QPointF m_dragStart;
    double m_azim0 = 0, m_elev0 = 0;
    bool m_dragging = false;
};

class View3DWindow : public QDialog {
    Q_OBJECT
public:
    View3DWindow(const QVector<GpsPtr> &gpsList, QWidget *parent = nullptr);
    ~View3DWindow() override;
    void refresh(const QVector<GpsPtr> &gpsList);
    void cancelFetch();

protected:
    void closeEvent(QCloseEvent *) override;

private:
    friend class Canvas3D;
    enum class Mode { Flat, Altitude, Speed };

    struct Trace {
        QVector<double> xs, ys, zs, vals;   // relatifs au centroïde ; vals = coloration
        QColor color;
        QString name;
    };

    void rebuild();                         // recalcule la scène (≈ _draw)
    void startTileFetch();
    void onTileReady(const QString &src, int z, int x, int y);
    void onTileFailed(const QString &src, int z, int x, int y, const QString &msg);
    void composeMap();
    void applyResolution();
    void launchSrtmFetch();
    void onSrtmReady(const ElevGrid &g, int reqId);
    void buildContours();
    void refreshStatsLabel();
    QWidget *buildPlayBar();
    void animToggle(bool checked);
    void animReset();
    void animTick();
    void animSeek(int value);
    QString fmtAnimInfo(int index) const;

    // Projection
    QVector3D norm(double x, double y, double z) const;   // → cube [-1,1]
    QPointF project(double x, double y, double z) const;
    QVector3D viewDir() const;

    QVector<GpsPtr> m_gpsList;
    Mode m_mode = Mode::Flat;
    bool m_showMap = true;
    bool m_showContours = false;
    int m_resPx = 64;

    // Scène
    QVector<Trace> m_traces;
    double m_xRef = 0, m_yRef = 0, m_zFloor = 0;
    double m_xmin = 0, m_xmax = 1, m_ymin = 0, m_ymax = 1, m_zmin = 0, m_zmax = 1;
    double m_vmin = 0, m_vmax = 1;
    double m_azim = -60, m_elev = 25, m_zoom = 1;
    int m_canvasW = 1, m_canvasH = 1;

    // Fond OSM
    TileLoader *m_tiles;
    int m_tileZ = 0;
    int m_tx0 = 0, m_tx1 = 0, m_ty0 = 0, m_ty1 = 0;
    QSet<TileId> m_tilePending;
    QImage m_rawMap;                         // mosaïque pleine résolution
    QImage m_map;                            // réduite à m_resPx
    QRectF m_mapExt;                         // emprise (m, relative au centroïde)

    // Courbes 3D
    ElevationFetcher *m_elevFetch;
    int m_drawId = 0;
    std::optional<ElevGrid> m_srtm;
    struct Contour3D { QVector<Segment> segs; double level; bool major; };
    QVector<Contour3D> m_contours;

    // Animation
    int m_animIndex = 0, m_animSpeed = 1, m_animMax = 0;
    bool m_animPlaying = false, m_scrubWasPlaying = false;
    QTimer m_animTimer;

    // Widgets
    Canvas3D *m_canvas;
    QComboBox *m_combo, *m_resCombo;
    QAction *m_actMap, *m_actContours;
    QPushButton *m_animBtn;
    QLabel *m_animLbl, *m_statsLbl;
    QSlider *m_scrubber;
};
