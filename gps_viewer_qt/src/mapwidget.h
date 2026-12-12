// mapwidget.h — Widget carte (rendu QPainter) : fond de tuiles XYZ, traces
// GPS (unie / dégradé altitude / vitesse), curseur synchronisé, grille,
// miniature, courbes de niveau, mesure de distance, annotations photo et
// note, barre de lecture et trace temps réel LoRa Live.
// Équivalent de map_canvas.py + map_tools.py + map_live.py.
#pragma once

#include "elevation.h"
#include "gpsdata.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QRectF>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include <memory>
#include <optional>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class TileLoader;

using GpsPtr = std::shared_ptr<GpsData>;

struct PhotoEntry {
    double xM = 0, yM = 0, lat = 0, lon = 0;
    QString origPath, thumbPath, titre, description;
    std::optional<double> angle;     // indicateur de direction (degrés, sens trigo depuis l'est)
    QImage thumb;                    // miniature chargée
};

struct NoteEntry {
    double xM = 0, yM = 0, lat = 0, lon = 0;
    QString titre, description;
};

class MapWidget : public QWidget {
    Q_OBJECT
public:
    enum class TrackMode { Flat, Altitude, Speed };

    explicit MapWidget(QWidget *parent = nullptr);
    ~MapWidget() override;

    // ── Traces ───────────────────────────────────────────────────────
    void load(const GpsPtr &gps);                 // première trace : réinitialise
    void addTrack(const GpsPtr &gps);             // trace supplémentaire
    void reset();
    void resetView();
    void gotoLatLon(double lat, double lon, int zoom);
    void centerOnPhotos();
    void setTrackFilter(const GpsPtr &gps);       // nullptr = toutes visibles
    void toggleTrackVisible(const GpsPtr &gps);   // clic sur le nom dans une légende
    bool isTrackHidden(const GpsPtr &gps) const { return m_hiddenTracks.contains(gps); }
    bool hasTrackFilter() const { return m_filterIdx != -1; }
    void setCursorTrack(const GpsPtr &gps) { m_gps = gps; }
    void updateCursor(int index);                 // -1 = masqué
    void centerOnPoint(int index);
    void setTrackMode(TrackMode mode);
    bool hasView() const { return m_hasView; }

    // ── Paramètres ───────────────────────────────────────────────────
    void setShowCursorInfo(bool v);
    void setTrackLinewidth(double w);
    void setMapAlpha(double a);
    void setPhotoMarkerSize(double zoom, int cross);
    void setCursorDotSize(int size);
    void setAutopanMargin(int px) { m_autopanMarginPx = px; }
    void setTileSource(const QString &urlTemplate, const QMap<QByteArray, QByteArray> &headers,
                       int maxZoom);

    // ── Outils ───────────────────────────────────────────────────────
    void toggleGrid(bool v);
    void setPlayBarEnabled(bool on);              // barre « Suivre » affichée / cachée
    void toggleOverview(bool v);
    void toggleContours(bool v);
    void setMeasureMode(bool active);
    void setPhotoMode(bool active);
    void setNoteMode(bool active);

    // ── Annotations ──────────────────────────────────────────────────
    QVector<PhotoEntry> &photos() { return m_photos; }
    QVector<NoteEntry> &notes() { return m_notes; }
    void loadPhotoData(const QVector<PhotoEntry> &entries);
    void addPhotoAnnotation(double xM, double yM, double lat, double lon,
                            const QString &orig, const QString &thumb);
    void reloadPhotoAnnotations();                // relit les miniatures
    void removePhoto(int index);
    void loadNoteData(const QVector<NoteEntry> &entries);
    void addNoteAnnotation(double xM, double yM, double lat, double lon,
                           const QString &titre, const QString &description);
    void deleteNote(int index);
    void updateNote(int index, const QString &titre, const QString &description);

    // ── LoRa Live ────────────────────────────────────────────────────
    void startLiveTrack(const QColor &color = QColor("#e67e22"));
    void appendLivePoint(double xM, double yM, std::optional<double> speedKmh, const QString &timeStr);
    void setLiveFollow(bool on);
    void stopLiveTrack();

    void shutdown();

signals:
    void tileLoading(bool started);
    void measureUpdated(const QString &msg);
    void measureModeCancelled();
    void photoRequested(double xM, double yM);
    void photoModeChanged(bool on);
    void photoClicked(int index);
    void photoEyeChanged(int index);
    void noteRequested(double xM, double yM);
    void noteModeChanged(bool on);
    void noteClicked(int index);
    void playbackIndexChanged(int index);
    void liveFollowChanged(bool on);
    void trackVisibilityChanged();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    // Vue : centre (m Web Mercator) + résolution (m / pixel)
    QPointF toScreen(double x, double y) const;
    QPointF toScreen(const QPointF &w) const { return toScreen(w.x(), w.y()); }
    QPointF toWorld(const QPointF &p) const;
    QRectF viewBounds() const;                    // (xmin, ymin, w, h) en m
    void fitBounds(double xmin, double xmax, double ymin, double ymax);
    void setCenter(double x, double y);
    void viewChanged();                           // zoom / pan utilisateur

    void clearTransientState();
    QRectF tracksBounds(const GpsPtr &gps, double marginFrac, double minMargin) const;

    // Tuiles
    int  computeZoom() const;
    void requestTiles();
    void reloadTiles();
    void onTileReady(const QString &src, int z, int x, int y);
    void onTileFailed(const QString &src, int z, int x, int y, const QString &msg);
    void checkMosaicDone();
    void onTileTimeout();
    void tilesFailed(const QString &msg);

    // Courbes de niveau
    void requestContours();
    void clearContours();
    void onContoursReady(const ElevGrid &grid, int reqId);

    // Dessin
    void drawTiles(QPainter &p);
    void drawContours(QPainter &p);
    void drawTracks(QPainter &p);
    void drawGrid(QPainter &p);
    void drawMeasure(QPainter &p);
    void drawPhotos(QPainter &p);
    void drawEye(QPainter &p, const PhotoEntry &e);
    void drawNotes(QPainter &p);
    void drawCursor(QPainter &p);
    void drawLive(QPainter &p);
    void drawLegend(QPainter &p);
    bool isTrackDrawn(int i) const;               // filtre + masquage par la légende
    int legendTrackAt(const QPointF &pos) const;  // -1 = hors d'un nom de trace
    void updateHoverCursor(const QPointF &pos);
    void drawColorbar(QPainter &p);
    void drawOverview(QPainter &p);
    void drawStatusText(QPainter &p);
    const QVector<int> &simplified(int trackIdx);
    QVector<double> modeValues(const GpsData &g) const;

    // Outils
    void measCommitPending();
    void measFinalize();
    void measAddPoint(const QPointF &w);
    static double measDistM(const QPointF &a, const QPointF &b);
    int findPhotoAt(const QPointF &pos, bool checkThumbnail) const;
    int findNoteAt(const QPointF &pos) const;
    void handleEyeKey(int key);

    // Lecture
    QWidget *buildPlayBar();
    void playbackShow(const GpsPtr &gps);
    void playbackToggle(bool checked);
    void playbackReset();
    void playbackTick();
    void autopanToCursor();
    void layoutPlayBar();

    // Live
    void liveFrame();
    void liveUpdateHeading();
    void liveKeepInView(double x, double y);
    void liveCenterOn(double x, double y);
    void liveUserPanned();
    QPointF livePos() const;

    // ── État ─────────────────────────────────────────────────────────
    bool m_hasView = false;
    double m_cx = 0, m_cy = 0, m_mpp = 1;
    QRectF m_defaultBounds;                       // vue « Recentrer »
    std::optional<QRectF> m_fitBounds;            // vue demandée (réajustée au redimensionnement)

    QVector<GpsPtr> m_tracks;
    GpsPtr m_gps;                                 // trace du curseur
    int m_filterIdx = -1;
    QSet<GpsPtr> m_hiddenTracks;                  // masquées par clic dans la légende
    struct LegendRow { QRectF rect; int track; };
    QVector<LegendRow> m_legendRows;              // zones cliquables (dernier rendu)
    bool m_legendHover = false;
    TrackMode m_trackMode = TrackMode::Flat;
    QHash<const GpsData *, QPair<double, QVector<int>>> m_simplCache;
    int m_cursorIndex = -1;
    bool m_showCursorInfo = true;
    std::optional<QPointF> m_gotoMarker;

    double m_trackLinewidth = 2.5;
    double m_mapAlpha = 1.0;
    double m_photoZoom = 0.8;
    int m_photoCross = 16;
    int m_cursorDotSize = 12;
    int m_autopanMarginPx = 0;

    // Tuiles
    TileLoader *m_tiles;
    int m_mosaicZ = -1;
    QSet<TileId> m_missing;
    QHash<TileId, QString> m_tileErrors;
    bool m_loading = false;
    QString m_tileError;
    QTimer m_tileTimer, m_panTileTimer, m_tileWatchdog;

    // Grille / miniature
    bool m_gridVisible = false;
    bool m_ovVisible = false;

    // Courbes de niveau
    bool m_contoursEnabled = false;
    ElevationFetcher *m_elev;
    int m_contourReq = 0;
    QTimer m_contourTimer;
    struct ContourLine { QVector<Segment> segs; bool major; int level; };
    QVector<ContourLine> m_contours;

    // Mesure
    bool m_measureMode = false;
    QVector<QPointF> m_measPts;
    QVector<QPointF> m_measDots;
    struct MeasSeg { QPointF a, b; QString label; };
    QVector<MeasSeg> m_measSegs;
    std::optional<QPointF> m_measRubber;
    std::optional<QPointF> m_measPending;
    QTimer m_measTimer;

    // Photos / notes
    bool m_photoMode = false;
    bool m_noteMode = false;
    QVector<PhotoEntry> m_photos;
    mutable QVector<QRectF> m_photoThumbRects;
    int m_hoveredPhoto = -1;
    QVector<NoteEntry> m_notes;

    // Pan
    std::optional<QPointF> m_panStart;
    QPointF m_panCenter;

    // Lecture
    QWidget *m_playBar;
    bool m_playBarEnabled = true;                 // choix du menu Affichage
    QPushButton *m_playBtn;
    QLabel *m_playLbl;
    QComboBox *m_playSpeedCombo;
    QSlider *m_scrubber;
    QTimer m_playTimer;
    int m_playIndex = 0;
    int m_playSpeed = 1;
    bool m_playing = false;
    bool m_scrubWasPlaying = false;

    // Live
    bool m_liveActive = false;
    bool m_liveFollow = true;
    QColor m_liveColor{"#e67e22"};
    QVector<QPointF> m_livePts;
    std::optional<double> m_liveHeading;          // degrés depuis l'est (sens trigo)
    QString m_liveLabel;
    std::optional<QPointF> m_liveShown;           // position affichée du marqueur
    struct Glide { QPointF from, to; } m_glide{};
    bool m_gliding = false;
    QElapsedTimer m_glideClock;
    QTimer m_liveTimer;
};
