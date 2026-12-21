/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SKINEXPORT_H
#define SKINEXPORT_H
#include <QByteArray>
#include <QString>

namespace SkinExport {
// Publish a new, self-contained package directory. Existing directories
// are never overwritten. No source files are changed.
bool exportSkin(const QString &source, const QByteArray &previewPng, const QString &parentDirectory,
                QString &exportedDirectory, QString &error);
}
#endif
