// dialogs.h — CoordDialog, PhotoViewDialog, ParcoursPropDialog,
// SettingsDialog, NoteDialog, LoraConnectDialog. Équivalent de dialogs.py.
#pragma once

#include "appconfig.h"

#include <QDialog>
#include <QImage>
#include <functional>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QNetworkAccessManager;
class QNetworkReply;
class QPushButton;
class QSlider;
class QSpinBox;
class QTextEdit;

// ── Navigation par coordonnées / recherche de lieu (Nominatim) ───────
class CoordDialog : public QDialog {
    Q_OBJECT
public:
    explicit CoordDialog(QWidget *parent = nullptr);
    ~CoordDialog() override;
    double lat() const;
    double lon() const;
    int zoom() const;

protected:
    void keyPressEvent(QKeyEvent *) override;

private:
    void doSearch();
    void onSearchFinished(QNetworkReply *reply);
    void onResultSelected(QListWidgetItem *item);
    void parsePaste(const QString &text);
    void setSearchStatus(const QString &text);

    QLineEdit *m_search;
    QPushButton *m_btnSearch;
    QListWidget *m_results;
    QLabel *m_searchStatus;
    QLineEdit *m_paste;
    QDoubleSpinBox *m_lat, *m_lon;
    QSpinBox *m_zoom;
    QNetworkAccessManager *m_nam;
    QNetworkReply *m_reply = nullptr;
};

int zoomFromBbox(const QList<double> &bbox);   // [lat_min, lat_max, lon_min, lon_max]

// ── Visionneuse photo plein format ───────────────────────────────────
class PhotoViewDialog : public QDialog {
    Q_OBJECT
public:
    PhotoViewDialog(const QString &imagePath, double lat, double lon,
                    const QString &titre, const QString &description,
                    const QString &thumbPath, QWidget *parent = nullptr);
    bool deletionRequested() const { return m_deletion; }
    bool rotationApplied() const { return m_rotation % 360 != 0; }
    QString titre() const;
    QString description() const;

public slots:
    void accept() override;

private:
    void updateImage();
    void onDelete();

    QString m_path, m_thumbPath;
    QImage m_orig;
    int m_rotation = 0;              // degrés horaires cumulés
    bool m_deletion = false;
    int m_maxW, m_maxH;
    QLabel *m_imgLabel;
    QLineEdit *m_titre;
    QTextEdit *m_desc;
};

// ── Propriétés du parcours ───────────────────────────────────────────
class ParcoursPropDialog : public QDialog {
    Q_OBJECT
public:
    ParcoursPropDialog(const QString &titre, const QString &description, QWidget *parent = nullptr);
    QString titre() const;
    QString description() const;

private:
    QLineEdit *m_titre;
    QTextEdit *m_desc;
};

// ── Préférences (application immédiate) ──────────────────────────────
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const cfg::Settings &s, std::function<void(const cfg::Settings &)> onChanged,
                   QWidget *parent = nullptr);

private:
    void emitChange();
    cfg::Settings m_s;
    std::function<void(const cfg::Settings &)> m_onChanged;
    QLabel *m_lblAlpha;
};

// ── Note (création / édition) ────────────────────────────────────────
class NoteDialog : public QDialog {
    Q_OBJECT
public:
    NoteDialog(QWidget *parent = nullptr, const QString &titre = QString(),
               const QString &description = QString(), bool editMode = false);
    QString titre() const;
    QString description() const;
    bool deleted() const { return m_deleted; }

private:
    QLineEdit *m_titre;
    QTextEdit *m_desc;
    bool m_deleted = false;
};

// ── Connexion au récepteur LoRa ──────────────────────────────────────
class LoraConnectDialog : public QDialog {
    Q_OBJECT
public:
    explicit LoraConnectDialog(QWidget *parent = nullptr);
    QString port() const;
    int baud() const;

private:
    QComboBox *m_port, *m_baud;
    QDialogButtonBox *m_buttons;
};
