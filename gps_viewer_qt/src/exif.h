// exif.h — Lecture minimale des métadonnées EXIF d'un JPEG (date de prise,
// modèle d'appareil, focale), sans bibliothèque externe.
#pragma once

#include <QString>

struct ExifInfo {
    QString date, model, focal;
    bool isEmpty() const { return date.isEmpty() && model.isEmpty() && focal.isEmpty(); }
};

ExifInfo readExif(const QString &imagePath);
