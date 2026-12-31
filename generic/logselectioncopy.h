/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "optionaccessinghost.h"
#include <QApplication>
#include <QClipboard>
#include <QTextDocumentFragment>
#include <QTextEdit>

inline void enableLogSelectionCopy(QTextEdit *editor, OptionAccessingHost *options)
{
    QObject::connect(editor, &QTextEdit::selectionChanged, editor, [editor, options] {
        if (!editor->hasFocus() || !editor->textCursor().hasSelection() || !options
            || !options->getGlobalOption(QStringLiteral("options.ui.automatically-copy-selected-text")).toBool())
            return;
        QApplication::clipboard()->setText(editor->textCursor().selection().toPlainText());
    });
}
