#ifndef UILOG_H
#define UILOG_H

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QString>

// Appends a timestamped line to bbmusic-ui.log in the app's data folder, so the UI's side (QML
// errors, the link's state) can be read after the app is gone. Never logs the engine's token.
// The file is opened once: an open on the main thread took up to 4.4 s on a busy phone
// (debug/users/VX, 2026-12-03). A write that took over 100 ms still says so.
inline void uiLog(const QString &text)
{
    static QFile file(QDir::homePath() + "/bbmusic-ui.log");
    if (!file.isOpen() && !file.open(QIODevice::WriteOnly | QIODevice::Append))
        return;
    QElapsedTimer took;
    took.start();
    const QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz ");
    file.write((stamp + text + "\n").toUtf8());
    file.flush();
    const qint64 ms = took.elapsed();
    if (ms > 100)
        file.write((stamp + QString("[log write %1 ms]\n").arg(ms)).toUtf8());
}

#endif
