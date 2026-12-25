#include "Platform.h"

#include "Language.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cstdio>
#endif

QString sys::home() { return qEnvironmentVariable("NB_HOME", QDir::homePath()); }
bool sys::apart() { return qEnvironmentVariableIsSet("NB_HOME"); }

QString sys::folder(QStandardPaths::StandardLocation l)
{
    // Windows nimmt diese Ordner aus der Registrierung: Ein Testlauf schriebe sonst in die echten
    if (!apart())
        return QStandardPaths::writableLocation(l);
    return l == QStandardPaths::HomeLocation ? home() : home() + "/" + QStandardPaths::displayName(l);
}

bool sys::replaceFile(const QString &from, const QString &to)
{
#ifdef Q_OS_WIN
    // rename() ersetzt unter Windows nichts und kennt keine Umlaute
    const auto w = [](const QString &p) { return QDir::toNativeSeparators(p).toStdWString(); };
    return MoveFileExW(w(from).c_str(), w(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    return std::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
#endif
}

bool sys::under(const QString &path, const QString &dir)
{
#ifdef Q_OS_WIN
    constexpr auto cs = Qt::CaseInsensitive;
#else
    constexpr auto cs = Qt::CaseSensitive;
#endif
    return !dir.isEmpty() && path.startsWith(dir.endsWith(u'/') ? dir : dir + u'/', cs);
}

QString sys::safeName(const QString &typed)
{
    QString n = typed.trimmed();
    n.replace(u'/', u'-');
#ifdef Q_OS_WIN
    for (QChar &c : n)
        if (c < u' ' || QStringView(u"<>:\"\\|?*").contains(c))
            c = u'-';
    while (n.endsWith(u'.') || n.endsWith(u' '))
        n.chop(1);
#endif
    return n;
}

QString sys::rclone()
{
    if (const QString p = qEnvironmentVariable("NB_RCLONE"); !p.isEmpty())
        return p;
#ifdef Q_OS_WIN
    if (const QString p = QCoreApplication::applicationDirPath() + "/rclone.exe"; QFile::exists(p))
        return p;
#endif
    return QStringLiteral("rclone");
}

QString sys::rcloneMissing()
{
#ifdef Q_OS_WIN
    return lang::t("rclone fehlt. Bitte Motiz neu installieren.");
#else
    return lang::t("rclone fehlt. Installieren mit: sudo apt install rclone");
#endif
}

void sys::loadFonts()
{
    static const bool once = [] {
#ifdef Q_OS_WASM
        const QDir d("/fonts");
#else
        const QDir d(QCoreApplication::applicationDirPath() + "/fonts");
#endif
        for (const QString &f : d.entryList({"*.ttf", "*.otf"}, QDir::Files))
            QFontDatabase::addApplicationFont(d.filePath(f));
        return true;
    }();
    Q_UNUSED(once)
}
