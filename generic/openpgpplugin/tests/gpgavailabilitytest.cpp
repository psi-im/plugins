// SPDX-License-Identifier: GPL-2.0-or-later
#include "gpgprocess.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

using OpenPgpPluginNamespace::GpgProcess;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() != 2)
        return 1;
    const bool expected = app.arguments().at(1) == QStringLiteral("success");
    QTemporaryDir dir;
    if (!dir.isValid())
        return 2;
    const QString counter = dir.filePath(QStringLiteral("count"));
    QFile script(dir.filePath(QStringLiteral("gpg")));
    if (!script.open(QIODevice::WriteOnly))
        return 3;
    script.write("#!/bin/sh\nprintf 'probe\\n' >> \"$PSI_GPG_TEST_COUNTER\"\n");
    script.write(expected ? "echo 'gpg test'; exit 0\n" : "exit 7\n");
    script.close();
    if (!script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
        return 4;
    qputenv("PATH", QFile::encodeName(dir.path()));
    qputenv("PSI_GPG_TEST_COUNTER", QFile::encodeName(counter));
    for (int i = 0; i < 135; ++i)
        if (GpgProcess::available() != expected)
            return 5;
    QFile count(counter);
    if (!count.open(QIODevice::ReadOnly) || count.readAll() != "probe\n")
        return 6;
    count.close();
    QString message;
    GpgProcess gpg;
    if (gpg.info(message) != expected)
        return 7;
    if (!count.open(QIODevice::ReadOnly) || count.readAll() != "probe\nprobe\n")
        return 8;
    return 0;
}
