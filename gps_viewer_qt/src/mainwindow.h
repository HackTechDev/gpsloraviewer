// mainwindow.h — Fenêtre principale de GPS Viewer.
// Équivalent de gps_viewer.py (MainWindow) + app_menus.py + app_annotations.py.
#pragma once

#include "appconfig.h"
#include "mapwidget.h"

#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

class ChartWidget;
class LoraMonitorWindow;
class LoraThread;
class QAction;
class QComboBox;
class QLabel;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QSplitter;
class QToolBar;
class QToolButton;
class StatsPanel;
class View3DWindow;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // restoreSession : recharge les traces affichées à la dernière fermeture
    explicit MainWindow(bool restoreSession = true);
    ~MainWindow() override;

    void loadGps(const QString &filepath);            // ajoute une trace NMEA
    void applyTrackJson(const QString &path);          // ouvre un parcours JSON

protected:
    void showEvent(QShowEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;

private:
    // Construction
    void buildUi();
    void buildToolbar();
    void buildMenus();
    QWidget *buildLoraLogPanel();
    void refreshRecentMenu();

    // Fichiers / parcours
    void openDialog();
    void newParcours();
    void openTrackJson();
    void trackSave();
    void trackSaveAs();
    void editParcoursProps();
    void saveTrackJson();
    void loadTrackJson(const QStringList &sessionGps = {});
    QStringList loadGpsFiles(const QStringList &files);   // retourne les introuvables
    void restoreLastSession();
    void saveSession(const QString &liveFile);
    QString resolveMediaPath(const QString &p) const;
    void updateTrackTitle();
    void resetTrackCombo();

    // Graphiques / curseur
    void onHover(int index);
    void showChartsFor(const GpsPtr &gps);
    void refreshTrackCombo(int selectIndex);
    void onChartTrackChanged(int index);
    void showAllTracksCharts();
    void onLegendClicked(int index);
    void syncChartLegends();
    void togglePlayBar();

    // Outils
    void open3dView();
    void selectTiles(const QString &key);
    void selectTrackMode(MapWidget::TrackMode mode);
    void setFullscreen(bool on);
    void gotoCoords();
    void cacheInfo();
    void cacheClear();
    void onPrefs();
    void applySettingsToMap();
    void about();

    // Annotations
    void onPhotoRequested(double xM, double yM);
    void onPhotoClicked(int index);
    void deletePhoto(int index);
    void onPhotoModeToggled(bool active);
    void onNoteModeToggled(bool active);
    void onNoteRequested(double xM, double yM);
    void onNoteClicked(int index);
    bool savePhoto(const QString &src, QString &origOut, QString &thumbOut, QString &err);

    // LoRa
    void onLoraToggled(bool checked);
    void startLora();
    void stopLora(bool askLoad = true);
    void onLoraPoint(const GpsPoint &pt);
    void onLoraError(const QString &msg);
    void updateLoraCharts();
    LoraMonitorWindow *showLoraMonitor();

    // ── État ─────────────────────────────────────────────────────────
    QVector<GpsPtr> m_gpsList;
    GpsPtr m_gps;
    QPointer<View3DWindow> m_view3d;
    bool m_firstShow = true;
    QString m_parcoursTitre, m_parcoursDescription;
    QString m_currentTrackPath;
    cfg::Settings m_settings;

    LoraThread *m_loraThread = nullptr;
    QVector<GpsPoint> m_loraRawPoints;
    QString m_loraOutputPath;
    LoraMonitorWindow *m_loraMonitor = nullptr;
    QTimer m_loraChartTimer;

    struct FsSaved { bool maximized = false; QHash<QWidget *, bool> widgets; } m_fsSaved;

    // ── Widgets ──────────────────────────────────────────────────────
    MapWidget *m_map = nullptr;
    ChartWidget *m_chartAlt, *m_chartSpd;
    StatsPanel *m_stats;
    QSplitter *m_chartsSplit, *m_vsplit;
    QWidget *m_loraLogPanel;
    QPlainTextEdit *m_loraLog;
    QLabel *m_loraLogCountLbl;
    QProgressBar *m_tileProgress;
    QToolBar *m_tb;
    QToolButton *m_btnTiles, *m_btnColor;
    QAction *m_actMeas, *m_actPhoto, *m_actNote, *m_actLora, *m_actFollow, *m_actFollowMenu;
    bool m_playBarShown = true;
    QStringList m_missingGps;                     // traces introuvables au chargement
    QAction *m_trackSelAction, *m_trackSelSep;
    QAction *m_actCursorInfo, *m_actFullscreen, *m_actPlayBar;
    QLabel *m_lblLoraStatus, *m_lblTb;
    QComboBox *m_trackCombo;
    QMenu *m_recentMenu;
};
