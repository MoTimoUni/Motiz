// Englische Oberfläche: Jeder Text im Programm hat eine Übersetzung, und keine ist übrig.
#include "helpers.h"

#include "core/Language.h"

#include <QDirIterator>
#include <QRegularExpression>
#include <QSet>

class TestLanguage : public QObject {
    Q_OBJECT
    static QString read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).remove('\r') : QString();
    }
    // Aufeinanderfolgende Zeichenketten im Quelltext zusammensetzen
    static QString joined(const QString &literals)
    {
        static const QRegularExpression one("\"((?:[^\"\\\\]|\\\\.)*)\"");
        QString s;
        for (auto it = one.globalMatch(literals); it.hasNext();)
            s += it.next().captured(1);
        return s;
    }
    static QVector<QPair<QString, QString>> table()
    {
        static const QRegularExpression entry("^T\\((\"(?:[^\"\\\\]|\\\\.)*\"),\\s*(\"(?:[^\"\\\\]|\\\\.)*\")\\)$", QRegularExpression::MultilineOption);
        QVector<QPair<QString, QString>> l;
        for (auto it = entry.globalMatch(read(NB_SOURCE "/src/core/English.inc")); it.hasNext();) {
            const auto m = it.next();
            l << qMakePair(joined(m.captured(1)), joined(m.captured(2)));
        }
        return l;
    }
    static QString sources()
    {
        QString all;
        for (QDirIterator it(NB_SOURCE "/src", {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();)
            all += read(it.next()) + '\n';
        return all;
    }
private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("MotizTest");
        QCoreApplication::setApplicationName("Sprache" + QString::number(QCoreApplication::applicationPid()));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
    }
    void cleanup()
    {
        QSettings().clear();
        lang::use(false);
    }
    void everyTextIsTranslated()
    {
        const auto t = table();
        QCOMPARE(t.size(), read(NB_SOURCE "/src/core/English.inc").count(QRegularExpression("^T\\(", QRegularExpression::MultilineOption)));
        QSet<QString> known;
        for (const auto &[de, en] : t) {
            QVERIFY2(!known.contains(de), qPrintable("doppelt: " + de));
            QVERIFY2(!en.isEmpty(), qPrintable(de));
            known << de;
        }
        static const QString lit = "((?:\"(?:[^\"\\\\]|\\\\.)*\"\\s*)+)";
        const QRegularExpression used("(?:\\btr|\\blang::t)\\(\\s*" + lit);
        const QString src = sources();
        QStringList missing;
        int n = 0;
        for (auto it = used.globalMatch(src); it.hasNext(); ++n)
            if (const QString s = joined(it.next().captured(1)); !known.contains(s) && !missing.contains(s))
                missing << s;
        QVERIFY(n > 400);
        QVERIFY2(missing.isEmpty(), qPrintable("ohne Übersetzung:\n" + missing.join('\n')));
        QStringList unused;
        for (const auto &[de, en] : t)
            if (!src.contains('"' + de.section('|', -1) + '"'))
                unused << de;
        QVERIFY2(unused.isEmpty(), qPrintable("nicht mehr benutzt:\n" + unused.join('\n')));
    }
    void placeholdersMatch()
    {
        static const QRegularExpression ph("%[0-9n]");
        for (const auto &[de, en] : table())
            for (const QString &one : de.contains("%n") ? en.split('|') : QStringList{en})
                for (const char *p : {"%1", "%2", "%3"})
                    QVERIFY2(de.count(p) == one.count(p), qPrintable(de + " / " + one));
    }
    void namesAreTranslated()
    {
        QCOMPARE(penKindName(PenKind::Fountain), QString("Füller"));
        lang::use(true);
        QVERIFY(lang::english());
        QCOMPARE(penKindName(PenKind::Fountain), QString("Fountain pen"));
        QCOMPARE(shapeKindName(ShapeKind::Axes), QString("Axes"));
        QCOMPARE(lineDashName(LineDash::DashDot), QString("Dash-dot"));
        QCOMPARE(Template::name(Template::Grid), QString("Grid"));
        QCOMPARE(QCoreApplication::translate("MainWindow", "Zurück"), QString("Undo"));
        QCOMPARE(QCoreApplication::translate("StartPage", "Zurück"), QString("Back"));
        QCOMPARE(QCoreApplication::translate("Sidebar", "%n Treffer", nullptr, 1), QString("1 match"));
        QCOMPARE(QCoreApplication::translate("Sidebar", "%n Treffer", nullptr, 4), QString("4 matches"));
        QCOMPARE(QLocale().toString(1.5, 'f', 1), QString("1.5"));
        lang::use(false);
        QCOMPARE(QCoreApplication::translate("MainWindow", "Zurück"), QString("Zurück"));
        QCOMPARE(QLocale().toString(1.5, 'f', 1), QString("1,5"));
        QCOMPARE(lang::time(QTime(20, 5)), QString("20:05"));
    }
    void choice()
    {
        lang::choose("en");
        lang::start();
        QVERIFY(lang::english());
        lang::choose("de");
        lang::start();
        QVERIFY(!lang::english());
        // Neu installiert: wie das System, und dabei bleibt es
        QSettings().clear();
        lang::start();
        QCOMPARE(lang::chosen(), QString());
        const bool en = lang::english();
        QSettings().setValue("version", "0.5.0");
        lang::start();
        QCOMPARE(lang::chosen(), QString());
        QCOMPARE(lang::english(), en);
        // Von früher gewohnt: bleibt deutsch, auch wenn das System etwas anderes spricht
        QSettings().clear();
        QSettings().setValue("version", "0.4.2");
        lang::start();
        QVERIFY(!lang::english());
    }

private:
    QTemporaryDir m_dir;
};
QTEST_MAIN(TestLanguage)
#include "test_language.moc"
