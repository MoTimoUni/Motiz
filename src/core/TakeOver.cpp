#include "TakeOver.h"

#include "Platform.h"
#include "Sync.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

bool takeOver(const QString &before)
{
    QSettings now;
    now.setFallbacksEnabled(false);
    if (!now.allKeys().isEmpty())
        return false;
    QSettings old(QSettings::defaultFormat(), QSettings::UserScope, before, before);
    old.setFallbacksEnabled(false);
    const QString notes = sys::home() + '/' + before;
    if (old.allKeys().isEmpty() && !QFileInfo(notes).isDir())
        return false;

    const QString own = '/' + QCoreApplication::organizationName() + '/' + QCoreApplication::applicationName();
    const auto former = [&](QStandardPaths::StandardLocation l) { return QStandardPaths::writableLocation(l).replace(own, '/' + before + '/' + before); };
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), oldData = former(QStandardPaths::AppDataLocation);
    if (data != oldData && QFileInfo(oldData).isDir() && !QFileInfo::exists(data)) {
        QDir().mkpath(QFileInfo(data).path());
        for (int i = 0; i < 20 && !QDir().rename(oldData, data); ++i) // ein Virenscanner schaut noch hinein
            QThread::msleep(100);
    }
    if (const QString cache = former(QStandardPaths::CacheLocation); cache != QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        QDir(cache).removeRecursively(); // nur Vorschaubilder und alte Updates

    // Die Einstellungen zuletzt: Bricht vorher etwas ab, geht es beim nächsten Start weiter
    const QStringList keys = old.allKeys();
    for (const QString &k : keys)
        now.setValue(k, old.value(k));
    // Was bisher ohne Angabe galt, trug den alten Namen
    if (!now.contains("library") && QFileInfo(notes).isDir())
        now.setValue("library", notes);
    if (now.contains("sync/remote"))
        now.setValue("sync/remote", SyncConfig::remoteFor(now.value("sync/remote").toString().section(u':', 1), before));
    if (const QString f = now.value("sync/folder").toString(); !f.isEmpty())
        now.setValue("sync/folder", SyncConfig::folderFor(f, findPCloudDrive(), before));
    now.sync();
    return true;
}
