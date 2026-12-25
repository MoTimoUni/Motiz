# Motiz

**Write on PDFs with your pen and take notes, on Windows and Linux.** Everything is saved as a perfectly normal PDF. The app is available in English and German;
this page is in German. Motiz is free software under the [AGPL](LICENSE). [Privacy policy](PRIVACY.md)

---

Mit dem Stift in PDFs schreiben und Notizen anlegen, unter Linux und Windows, nach dem Vorbild von Drawboard PDF.
Bis Version 0.4 hieß das Programm Notizblatt. Alles wird direkt als normale PDF gespeichert. Deine Striche sind Standard-Anmerkungen und in jedem PDF-Programm sichtbar.

## Installieren (Kubuntu 26.04)

```bash
sudo apt install ./motiz_1.2.0_amd64.deb
```

Danach steht „Motiz“ im Startmenü. Im Dateimanager öffnest du eine PDF mit Rechtsklick → Öffnen mit → Motiz.
Das Paket passt zu Ubuntu und Kubuntu **26.04**. Für andere Versionen neu bauen, siehe unten.

## Installieren (Windows 10 und 11, 64 Bit)

Das neueste `Motiz-…-Setup.exe` starten. Administratorrechte braucht es nicht, rclone und die Schriften sind dabei.
Weil das Programm nicht signiert ist, warnt Windows beim ersten Mal: „Weitere Informationen“ → „Trotzdem ausführen“.
In „Öffnen mit“ steht Motiz danach für PDFs bereit, dein Standardprogramm bleibt, wie es ist.
Beim Entfernen über die Windows-Einstellungen bleiben deine Notizen im Ordner `Motiz` liegen.

Gebaut wird die Datei auf dem eigenen PC mit [MSYS2](https://www.msys2.org): im Startmenü „MSYS2 UCRT64“ öffnen, in diesen Ordner wechseln,
`bash tools/windows.sh` (baut, testet und legt das Setup nach `paket/`). Die nötigen Pakete stehen in `.github/workflows/windows.yml`;
dort lässt sich der Bau bei Bedarf auch von Hand auf einem frischen Windows starten (GitHub → Actions → Windows → Run workflow).
`packaging/windows/probe.ps1` prüft ein fertiges Setup: installieren, benutzen, im Betrieb aktualisieren, entfernen.
`bash tools/windows.sh store` macht aus demselben Programmordner das Paket für den Microsoft Store (MSIX, braucht das Windows SDK).

## Im Browser

Motiz läuft auch ohne Installieren im Browser: [motiz.piepwatch.de/webversion](https://motiz.piepwatch.de/webversion). Das ist noch eine Testversion, ohne Abgleich mit pCloud. Selbst bauen: [tools/web](tools/web/README.md).

## Surface Pro 8 einrichten

Die ganze Anleitung mit Bild und Abhakliste steht in `surface/Anleitung.html`. Kurz:

1. In Windows Platz schaffen, BitLocker-Schlüssel notieren, Secure Boot ausschalten.
2. Kubuntu 26.04 vom Stick in den freien Bereich installieren. Windows bleibt daneben erhalten.
3. `bash einrichten.sh` aus dem Ordner `Surface-Dateien` auf dem Stick starten. Das installiert ohne Internet den Kernel von
   [linux-surface](https://github.com/linux-surface/linux-surface/wiki/Surface-Pro-8) (ohne ihn gehen Stift und Touch nicht) und Motiz.

Die Kameras laufen unter Linux nur eingeschränkt, die Gesichtserkennung gar nicht.

## Bedienung

Alles geht mit Stift und Finger, Maus und Tastatur brauchst du nicht.

| Womit | Was passiert |
|---|---|
| Stift | schreibt; das Radiererende und die Stifttaste radieren (Taste ist umstellbar) |
| Ein Finger | verschiebt das Papier (auf „Zwei Fingern“ umstellbar, dann stört der Handballen nie) |
| Zwei Finger | zoomen und verschieben |
| Beim Schieben (Hand) oder mit dem Formwerkzeug etwas antippen | wählt Form, Text, Tabelle oder Bild aus; dann verschieben oder an den Griffen vergrößern. Ohne Antippen rollt das Papier oder es entsteht eine neue Form |
| Doppelklick oder zweimal tippen auf eine Form oder einen Text | Text ändern |
| Zwei Finger tippen | rückgängig (drei Finger: wiederholen) |
| Doppeltipp | vergrößern oder zurück auf Seitenbreite |
| Lange drücken | weitere Aktionen, auf Papier, Dateien, Tabs und Seiten; auf Knöpfen erscheint der Name |
| Handballen | wird ignoriert, solange der Stift in der Nähe ist; hat er das Papier kurz vorher verrutscht, springt es zurück |

- **Neue Notiz:** auf der Startseite das Papier antippen. „Anpassen“ stellt Linienabstand, Farbe und Größe ein.
- **Infinity:** eine Fläche ohne Seiten und ohne Rand, auf der Startseite neben den Papieren. Zwei Finger oder das Mausrad zoomen so weit hinein und hinaus, wie du willst; der Stift bleibt dabei auf dem Bildschirm immer gleich dick. So passt in den Punkt auf dem i noch eine ganze Zeichnung. Unten neben der Vergrößerung: „Alles zeigen“ und mit nochmal Tippen zurück. Ein Tipp auf die Vergrößerung merkt sich Stellen und bringt dich wieder hin. Auch das ist eine PDF: Andere Programme zeigen darin den Überblick.
- **Papier ändern:** Lange auf das Papier drücken (oder Rechtsklick), „Papier“: Muster, Abstand und Farbe lassen sich auch nachträglich wechseln, für eine Seite oder alle.
- **Eigene Farben:** Der bunte Punkt öffnet die Farbpalette, beim Papier wie bei Stiften und Text. Die Pipette darin nimmt eine Farbe vom Bildschirm, auch aus anderen Programmen (in Firefox und Safari nur aus Motiz).
- **Stifte:** antippen wählt aus, nochmal antippen öffnet Farbe, Stärke, Deckkraft und Stiftart: Kugelschreiber, Füller, Kalligrafie, Pinsel, Bleistift, Textmarker. Halten und ziehen sortiert sie um, „+“ legt weitere an.
- **Werkzeugleiste:** am Griff an einen anderen Rand ziehen. Links oder rechts bleibt mehr Höhe für das Papier.
- **Schnellkreis:** antippen klappt ihn auf und zu, ziehen verschiebt ihn. Innen liegen Aktionen, außen deine Stifte, ganz außen die Strichstärke. Lange auf ein inneres Feld drücken belegt es neu.
- **Einfügen** (blauer Knopf in der Leiste): neue Seite, Notizplatz, Tabelle, Bild, PDF-Seiten, Ausschnitt.
- **Datei aussuchen:** Links stehen die üblichen Orte. „Explorer“ rechts oben (unter Linux „Dateimanager“) öffnet stattdessen das gewohnte Fenster des Systems, auch beim Speichern und bei Ordnern.
- **Dateien hineinziehen:** Bilder landen dort, wo du sie loslässt, mehrere nebeneinander. Bei einer PDF fragt Motiz, ob es sie öffnen, ihre Seiten einfügen oder sie als Bild auf die Seite legen soll. Kopieren im Dateimanager und Strg+V geht genauso.
- **PDF-Seiten:** Nach der Dateiauswahl tippst du die Seiten an, die du brauchst, oder schreibst „1-3, 8“.
- **Folien mit Platz zum Mitschreiben:** Beim Einfügen von PDF-Seiten unten „2, 3 oder 4 pro Blatt“ wählen. Zwei Folien stehen groß untereinander mit Zeilen darunter, drei oder vier links mit Platz daneben. Das Papier ist das deiner Notiz.
- **Seitenbreite:** macht ein ausgewähltes Bild oder einen PDF-Ausschnitt so breit wie die Seite.
- **Zuschneiden:** Bild oder PDF-Ausschnitt antippen, „Zuschneiden“, dann die Ränder ziehen. Der Rest wird nur ausgeblendet: „Ganzes Bild“ holt ihn zurück, und er bleibt in der gespeicherten PDF enthalten.
- **Notizplatz:** verbreitert die Seite, das Skript bleibt gleich groß. Das geht für eine Seite oder für alle. Mit „Selbst ziehen“ bekommt die Seite einen Griff: ziehen, bis der Platz reicht, am Fensterrand einfach festhalten, dann „Fertig“.
- **Zahlen eintippen:** Eine Zahl antippen, etwa bei „Eigene Größe“, Anzahl oder Stärke, und die neue schreiben. Das geht mit der Tastatur und mit der auf dem Bildschirm.
- **Seite löschen:** lange auf das Papier drücken (oder Rechtsklick), „Seite löschen“. Oder in der Seitenleiste unten „Löschen“. „Rückgängig“ holt sie zurück.
- **Dateien als Liste:** Der Knopf neben „Neuer Ordner“ wechselt zwischen Kacheln und Liste, auch in der Dateiauswahl.
- **Verschieben:** „Auswahl“ wählen, umkreisen oder antippen, dann ziehen. Das geht auch auf eine andere Seite.
- **Saubere Formen:** Form zeichnen und den Stift am Ende kurz stillhalten.
- **In Formen schreiben:** Form zeichnen und auf der Tastatur lostippen. Oder doppelt auf die Form klicken, oder mit dem Textwerkzeug hineintippen. An den Griffen einer frisch gezeichneten Form änderst du gleich ihre Größe, daneben gezogen entsteht die nächste. Der Text sitzt mittig und wandert mit. Reicht der Platz nicht, wird die Schrift kleiner; ziehst du die Form größer, wächst sie wieder bis zur eingestellten Größe.
- **Schrift:** Text, Tabelle oder beschriftete Form antippen, dann „Kleiner“ und „Größer“. „Schrift“ in der Mitte öffnet Regler, Schriftart, Fett, Kursiv, Ausrichtung und Textfarbe. Die Leiste ist auch beim Tippen da (`Strg+B` fett, `Strg+I` kursiv). Passt die größere Schrift nicht mehr in die Form, wächst die Form mit, höchstens bis zur Blattbreite.
- **Hilfslinien:** Formen, Texte und Bilder rasten beim Schieben und Größerziehen an Rand und Mitte der Seite und an anderen Kästen ein. Mit gedrückter Alt-Taste nicht; ganz abschalten: Einstellungen → Schreiben. Die Pfeiltasten schieben eine Auswahl fein, mit Umschalt weiter.
- **Ohne Stift:** Einstellungen → Schreiben → „Mit dem Finger zeichnen“. Formen, Marker und Ausschnitt gehen auch so mit dem Finger, solange kein Stift benutzt wurde.
- **PDF-Ausschnitt:** Rahmen um eine Abbildung ziehen und überall einfügen.
- **Tabellen:** mit dem Textwerkzeug in eine Zelle tippen. Die Zeile wächst mit ihrem Text. Ist die Tabelle ausgewählt, verschieben die Griffe am Rand die Linien.
- **Seiten sortieren:** in der Seitenleiste oder der Übersicht eine Seite halten und an ihren Platz ziehen.
- **Leiste links:** « und » oben neben dem Haus klappen sie ein und aus. Auf der Startseite bleiben eingeklappt die Symbole stehen.
- **Vollbild:** blendet Kopfzeile und Seitenleiste aus, die Werkzeuge bleiben. Der Knopf in der Ecke holt alles zurück.
- **Fenster:** Die Knöpfe rechts oben legen es ab, verkleinern oder schließen es. An der Kopfzeile lässt es sich ziehen. Wer lieber den Rahmen von KDE hat: Einstellungen → Aussehen.
- **Inhalt:** Beginnt eine Datei mit einer gedruckten PDF, zeigt die Seitenleiste unter „Inhalt“ ihr Verzeichnis. Hat die PDF keins, baut Motiz es aus den Überschriften oder Folientiteln. Antippen springt hin, der Pfeil klappt auf und zu. Bei reinen Notizen und eingescannten Seiten gibt es keins.
- **Lesezeichen:** „Seite merken“ steht in der Seitenleiste unter „Inhalt“ und im Feld hinter der Seitenzahl. Über „⋯“ bekommt ein Lesezeichen einen Namen. Es wandert mit der Seite mit und steht in der PDF, andere Programme zeigen es im Verzeichnis.
- **Suchen:** `Strg+F` oder die Lupe sucht im Dokument. „In allen Dateien suchen“ auf der Startseite durchsucht Namen, gedruckten Text, getippten Text und Tabellen aller Notizen und der zuletzt geöffneten Dateien, aber keine Handschrift. Antippen öffnet genau diese Stelle. Beim ersten Mal liest Motiz alle PDFs einmal durch, danach geht es sofort. In pCloud durchsucht es den Ordner, der gerade offen ist.
- **Flatten:** Menü rechts oben. „Geflattete PDF speichern“ lässt deine bearbeitbare Datei unberührt.

**Bildschirmtastatur:** Sie erscheint, sobald du ein Textfeld mit Stift oder Finger antippst, und kann auch griechische Buchstaben und Formelzeichen.
Öffnet sich gleichzeitig die Tastatur von KDE, schalte eine von beiden aus: in Motiz unter Einstellungen → Schreiben,
in KDE unter Systemeinstellungen → Virtuelle Tastatur.

Mit angesteckter Tastatur gehen auch diese Tasten (nicht direkt nach dem Zeichnen einer Form, dann schreiben sie hinein): `P` Stift, `E` Radierer, `L` Auswahl, `H` Schieben, `F` Formen, `T` Text, `M` Marker, `A` Ausschnitt,
`1`–`9` Stifte, `Strg+Z`/`Strg+Y`, `Strg+F` suchen, `Strg+N` neue Notiz, `F11` Vollbild.

## Sprache

Die Oberfläche gibt es auf Deutsch und Englisch. Sie richtet sich nach dem System: Einstellungen → Aussehen → „Sprache“.
Neue Texte kommen in `src/core/English.inc`, `test_language` meldet fehlende.

## Speichern

- Gespeichert wird automatisch in die geöffnete PDF selbst, wenige Sekunden nach dem letzten Strich und sofort beim Wechsel in ein anderes Programm (auch Text in einem noch offenen Feld).
- Vor der ersten Änderung an einer fremden PDF landet das Original im Unterordner `Originale`.
- Bei der ersten neuen Notiz fragt Motiz, wohin deine Notizen sollen: auf dieses Gerät (`~/Motiz`), zusätzlich in deine pCloud oder in einen anderen Ordner. Ändern geht unter Einstellungen → Ablage. Hast du auf der Startseite gerade einen Unterordner offen, landet die neue Notiz dort.
- Klappt das Speichern nicht, zeigt das Programm das an und legt eine Sicherung ab.

## Neue Versionen

Motiz sieht einmal am Tag auf apps.piepwatch.de nach, lädt eine neue Version im Hintergrund und sagt Bescheid.

- **Windows:** Sie wird beim nächsten Schließen eingespielt, oder sofort mit „Jetzt neu starten“. Deinstallieren ist nie nötig, auch eine von Hand geladene Setup-Datei ersetzt die alte Version.
- **Linux:** „Jetzt installieren“ fragt nach deinem Passwort und startet danach neu.

Wer noch Notizblatt (bis 0.4) hat, bekommt Motiz auf demselben Weg: Es ersetzt das alte Programm und übernimmt die Einstellungen.
Der Notizordner und der Ordner in pCloud behalten dabei ihren alten Namen. Meldest du ein weiteres Gerät direkt bei pCloud an,
trag dort `Applications/Notizblatt` ein, damit beide denselben Ordner benutzen.

Notizen, Einstellungen und offene Dateien bleiben. Von Hand nachsehen oder abschalten: Einstellungen → Hilfe → „Neue Versionen“.

## pCloud

Einstellungen → „Ablage“. Es gibt zwei Wege:

- **Über pCloud Drive:** pCloud-Programm für Linux installieren und anmelden (startet es nicht, hilft meist `sudo apt install libfuse2t64`). Motiz gleicht den Notizordner mit `pCloudDrive/Applications/Motiz` ab, und du öffnest PDFs direkt aus pCloud.
- **Direkt anmelden:** `sudo apt install rclone`, dann „Bei pCloud anmelden“. Dein Browser öffnet sich, Motiz sieht dein Passwort nicht. Die Einstellungen kannst du dabei schließen.

Ohne eigene Angabe liegen die Notizen in pCloud unter `Applications/Motiz`.

Änderst du eine Datei an zwei Geräten gleichzeitig, bleiben beide Fassungen erhalten. Gelöschtes landet im Ordner `Papierkorb`.

Stimmt etwas nicht, wird die Wolke oben rot. Antippen zeigt, was los ist und was du tun kannst:

- **Viele Dateien fehlen auf einer Seite**, etwa weil du in pCloud aufgeräumt hast: auch hier löschen, wiederherstellen oder so lassen. Bis du entscheidest, wird nichts gelöscht, alles andere gleicht weiter ab.
- **Der pCloud-Ordner ist weg oder umbenannt:** alle Notizen wieder hochladen oder einen anderen Ordner wählen.
- **Eine Datei klemmt:** auslassen, bis sich etwas daran ändert.

## Selbst bauen

```bash
sudo bash tools/setup-ubuntu.sh   # einmalig: Pakete
bash tools/build.sh               # bauen, Ergebnis in ~/notizblatt/build
bash tools/test-all.sh            # alle Tests
bash tools/package.sh             # Installationspaket nach paket/
```

`tests/test_ui_crawl.cpp` tippt jeden Knopf an und schickt zufällige Eingaben. Mehr Zufallsläufe: `NB_MONKEYS=50 bash tools/test.sh test_ui_crawl:monkey`
Bei wenig Speicher baut `build.sh` von selbst mit weniger Prozessen; fest einstellen mit `NB_JOBS=2`.

Härtetest mit eigenen PDFs (die Originale werden nur gelesen): `NB_FILES=/pfad/zu/skripten ~/notizblatt/build/test_files`

## Aufbau

- `src/model`: Striche, Formen, Tabellen und Seiten; jedes Objekt beschreibt sein Aussehen einmal für Bildschirm und PDF
- `src/pdf`: PDFs lesen, zeichnen und schreiben (MuPDF)
- `src/core`: Dokument mit Undo und automatischem Speichern, Werkzeuge, Abgleich
- `src/ui`: Oberfläche (Qt 6)
- `tools/store`: Bilder und Logos für den Microsoft Store, die Texte dazu liegen in `packaging/store`

## Lizenz

Motiz ist freie Software unter der [GNU AGPL](LICENSE), Version 3 oder neuer. Du darfst es benutzen, ändern, weitergeben und auch verkaufen.
Gibst du es weiter, auch verändert, gehört der Quelltext unter derselben Lizenz dazu.

Für das Lesen und Schreiben der PDFs nutzt Motiz MuPDF (AGPL), für die Oberfläche Qt 6 (LGPL). Die Symbole stammen von Lucide (ISC), die Schrift ist Inter (OFL).
Details stehen in `packaging/copyright`, das Windows-Paket bringt alle Lizenztexte im Ordner `Lizenzen` mit. Was Motiz mit Daten macht: [PRIVACY.md](PRIVACY.md)
