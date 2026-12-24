#include "Language.h"

#include <QCoreApplication>
#include <QHash>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTime>
#include <QTranslator>

namespace lang {
namespace {
struct Entry {
    const char *german, *english;
};
constexpr Entry kEnglish[] = {
#define T(german, english) {german, english},
#include "English.inc"
#undef T
};

class English : public QTranslator {
public:
    explicit English(QObject *parent) : QTranslator(parent)
    {
        for (const Entry &e : kEnglish)
            m_texts.insert(e.german, QString::fromUtf8(e.english));
    }
    bool isEmpty() const override { return false; }
    QString translate(const char *context, const char *text, const char *, int n) const override
    {
        auto it = m_texts.constFind(QByteArray(context) + '|' + text);
        if (it == m_texts.constEnd())
            it = m_texts.constFind(QByteArray::fromRawData(text, qsizetype(qstrlen(text))));
        if (it == m_texts.constEnd())
            return {};
        // Einzahl|Mehrzahl
        const qsizetype bar = n >= 0 ? it->indexOf('|') : -1;
        return bar < 0 ? *it : n == 1 ? it->left(bar) : it->mid(bar + 1);
    }

private:
    QHash<QByteArray, QString> m_texts;
};
English *g_english = nullptr;

bool systemGerman() { return QLocale(QLocale::system().uiLanguages().value(0)).language() == QLocale::German; }
} // namespace

QString chosen() { return QSettings().value("language").toString(); }
void choose(const QString &language) { QSettings().setValue("language", language); }
bool english() { return g_english; }

void start()
{
    QSettings s;
    if (!s.contains("language")) // bis 0.4 gab es nur Deutsch: Wer es so kennt, behält es
        s.setValue("language", s.contains("version") && !systemGerman() ? "de" : "");
    const QString c = chosen();
    use(c.isEmpty() ? !systemGerman() : c == "en");
}

void use(bool en)
{
    static QTranslator *qt = nullptr; // Texte von Qt selbst, etwa in Kontextmenüs. Englisch sind sie von Haus aus.
    delete g_english; // meldet sich dabei selbst ab
    delete qt;
    g_english = nullptr;
    qt = nullptr;
    // Kommazahlen und Tagesnamen passend zur Oberfläche
    if (en) {
        g_english = new English(qApp);
        QCoreApplication::installTranslator(g_english);
        const QLocale sys = QLocale::system();
        QLocale::setDefault(sys.language() == QLocale::English ? sys : QLocale(QLocale::English, QLocale::UnitedStates));
        return;
    }
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    qt = new QTranslator(qApp);
    const QString words = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (qt->load(QLocale(QLocale::German), "qtbase", "_", words) || qt->load(QLocale(QLocale::German), "qt", "_", words))
        QCoreApplication::installTranslator(qt);
}

QString t(const char *german, const char *context) { return QCoreApplication::translate(context, german); }

QString time(const QTime &t)
{
    if (!g_english)
        return t.toString("HH:mm");
    return QLocale().toString(t, QLocale::ShortFormat).replace(QChar(0x202F), QChar(0xA0)); // schmales Leerzeichen fehlt in der Schrift
}
}
