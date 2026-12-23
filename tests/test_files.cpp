// Härtetest mit echten PDFs: NB_FILES=/ordner test_files
// Öffnen, verbreitern, beschreiben, speichern, wieder lesen, flatten – und alles mit dem Original vergleichen.
#include "helpers.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QProcess>

class TestFiles : public QObject {
    Q_OBJECT
    // Seite mit einem unabhängigen Programm (Poppler) rendern
    static QImage poppler(const QString &file, int page, int dpi)
    {
        QTemporaryDir d;
        QProcess::execute("pdftoppm", {"-png", "-r", QString::number(dpi), "-f", QString::number(page + 1), "-l", QString::number(page + 1), "-cropbox", "-singlefile", file, d.path() + "/s"});
        return QImage(d.path() + "/s.png").convertToFormat(QImage::Format_RGB32);
    }
private slots:
    void realFiles_data()
    {
        QTest::addColumn<QString>("path");
        QDirIterator it(qEnvironmentVariable("NB_FILES", "/nirgends"), {"*.pdf", "*.PDF"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            QTest::newRow(qPrintable(QFileInfo(p).fileName().replace(' ', '_'))) << p;
        }
    }
    void realFiles()
    {
        if (!qEnvironmentVariableIsSet("NB_FILES"))
            QSKIP("NB_FILES nicht gesetzt");
        QFETCH(QString, path);
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QElapsedTimer t;
        t.start();
        QString err;
        const auto src = PdfSource::open(bytes, {}, nullptr, &err);
        QVERIFY2(src, qPrintable(err));
        const double tOpen = t.nsecsElapsed() / 1e6;
        DocState st = PdfSource::stateFor(src);
        const int n = st.pages.size();
        const QVector<int> look = n > 2 ? QVector<int>{0, n / 2, n - 1} : n > 1 ? QVector<int>{0, 1} : QVector<int>{0};
        t.start();
        for (int i : look)
            paintPage(*st.pages[i], 2);
        const double tDraw = t.nsecsElapsed() / 1e6 / look.size();
        for (int i = 0; i < n; ++i) {
            PageState p = *st.pages[i];
            p.ext.r = p.size.width() * 0.5;
            p.ext.tpl.kind = Template::Lined;
            p.items << makeStroke(PenKind::Ballpoint, {p.size.width() + 10, 60}, Qt::blue, 1.4)
                    << makeStroke(PenKind::Highlighter, {30, 60}, QColor(255, 224, 59), 12, 0.5);
            st.pages[i] = std::make_shared<const PageState>(p);
        }
        t.start();
        const QByteArray out = writePdf(st, {}, &err);
        const double tWrite = t.nsecsElapsed() / 1e6;
        QVERIFY2(!out.isEmpty(), qPrintable(err));
        QTemporaryDir d;
        const QString of = d.path() + "/neu.pdf";
        QFile o(of);
        QVERIFY(o.open(QIODevice::WriteOnly));
        o.write(out);
        o.close();
        // Strukturprüfung: nicht schlechter als das Original
        QProcess q0, q1;
        q0.start("qpdf", {"--check", path});
        q0.waitForFinished();
        q1.start("qpdf", {"--check", of});
        q1.waitForFinished();
        QVERIFY2(q1.exitCode() <= q0.exitCode(), q1.readAllStandardError() + q1.readAllStandardOutput());
        const auto back = PdfSource::open(out);
        QVERIFY(back);
        QCOMPARE(back->pageCount(), n);
        double worst = 0, worstPop = 0;
        for (int i : look) {
            const DocState b = PdfSource::stateFor(back);
            QCOMPARE(b.pages[i]->items.size(), 2);
            worst = std::max(worst, imageDiff(paintPage(*st.pages[i], 1), paintPage(*b.pages[i], 1)));
            // Skriptteil muss für ein fremdes Programm genauso aussehen wie vorher
            const QImage a = poppler(path, i, 72), c = poppler(of, i, 72);
            QVERIFY(!a.isNull() && !c.isNull());
            QVERIFY2(std::abs(c.height() - a.height()) <= 1 && std::abs(c.width() - a.width() * 1.5) <= 2,
                     qPrintable(QStringLiteral("%1x%2 -> %3x%4").arg(a.width()).arg(a.height()).arg(c.width()).arg(c.height())));
            if (a.width() < 250) // Miniseite: die Testmarkierung überdeckt alles
                continue;
            const QRect low(0, a.height() / 3, a.width(), a.height() / 2); // unterhalb der Testmarkierung
            worstPop = std::max(worstPop, imageDiff(a.copy(low), c.copy(low)));
        }
        WriteOptions fo;
        fo.flattenAll = true;
        const auto flat = PdfSource::open(writePdf(st, fo));
        QVERIFY(flat);
        QCOMPARE(flat->info(0).items.size(), 0);
        const double fd = imageDiff(paintPage(*st.pages[0], 1), paintPage(*PdfSource::stateFor(flat).pages[0], 1));
        qInfo("%s: %d Seiten, %.1f -> %.1f MB, öffnen %.0f ms, Seite zeichnen %.0f ms, speichern %.0f ms; Abweichung %.2f, Poppler %.2f, flach %.2f",
              QTest::currentDataTag(), n, bytes.size() / 1e6, out.size() / 1e6, tOpen, tDraw, tWrite, worst, worstPop, fd);
        QVERIFY(worst < 1.2);
        QVERIFY(worstPop < 2.5);
        QVERIFY(fd < 1.5);
    }
};
QTEST_MAIN(TestFiles)
#include "test_files.moc"
