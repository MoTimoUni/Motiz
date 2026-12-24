#pragma once
// Bis 0.4 hieß das Programm Notizblatt. Beim ersten Start unter neuem Namen Einstellungen, ungesicherte Änderungen und
// den Stand des Abgleichs übernehmen. Der Notizordner bleibt, wo er ist.

#include <QString>

inline const QString kFormerName = QStringLiteral("Notizblatt");
bool takeOver(const QString &before = kFormerName);
