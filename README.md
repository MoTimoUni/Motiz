# Notizblatt

Mit dem Stift in PDFs schreiben und Notizen anlegen, unter Linux, nach dem Vorbild von Drawboard PDF.
Alles wird direkt als normale PDF gespeichert. Deine Striche sind Standard-Anmerkungen und in jedem PDF-Programm sichtbar.

## Installieren (Kubuntu 26.04)

```bash
sudo apt install ./notizblatt_0.2.0_amd64.deb
```

Danach steht „Notizblatt“ im Startmenü. Im Dateimanager öffnest du eine PDF mit Rechtsklick → Öffnen mit → Notizblatt.
Das Paket passt zu Ubuntu und Kubuntu **26.04**. Für andere Versionen neu bauen, siehe unten.

**Unter Windows ausprobieren:** Im Startmenü „Notizblatt (Ubuntu)“ öffnen. Das läuft über WSL und nur mit der Maus.
Deine Windows-Dateien findest du dort unter `/mnt/c`.

## Surface Pro 8 einrichten

Die ganze Anleitung mit Bild und Abhakliste steht in `surface/Anleitung.html`. Kurz:

1. In Windows Platz schaffen, BitLocker-Schlüssel notieren, Secure Boot ausschalten.
2. Kubuntu 26.04 vom Stick in den freien Bereich installieren. Windows bleibt daneben erhalten.
3. `bash einrichten.sh` aus dem Ordner `Surface-Dateien` auf dem Stick starten. Das installiert ohne Internet den Kernel von
   [linux-surface](https://github.com/linux-surface/linux-surface/wiki/Surface-Pro-8) (ohne ihn gehen Stift und Touch nicht) und Notizblatt.

Die Kameras laufen unter Linux nur eingeschränkt, die Gesichtserkennung gar nicht.

## Bedienung

Alles geht mit Stift und Finger, Maus und Tastatur brauchst du nicht.

| Womit | Was passiert |
|---|---|
| Stift | schreibt; das Radiererende und die Stifttaste radieren (Taste ist umstellbar) |
| Ein Finger | scrollt |
| Zwei Finger | zoomen und verschieben |
| Zwei Finger tippen | rückgängig (drei Finger: wiederholen) |
| Doppeltipp | vergrößern oder zurück auf Seitenbreite |
| Lange drücken | weitere Aktionen, auf Papier, Dateien, Tabs und Seiten; auf Knöpfen erscheint der Name |
| Handballen | wird ignoriert, solange der Stift in der Nähe ist |

- **Neue Notiz:** auf der Startseite das Papier antippen. „Anpassen“ stellt Linienabstand, Farbe und Größe ein.
- **Stifte:** antippen wählt aus, nochmal antippen öffnet Farbe, Stärke, Deckkraft und Stiftart: Kugelschreiber, Füller, Kalligrafie, Pinsel, Bleistift, Textmarker. Halten und ziehen sortiert sie um, „+“ legt weitere an.
- **Werkzeugleiste:** am Griff an einen anderen Rand ziehen. Links oder rechts bleibt mehr Höhe für das Papier.
- **Schnellkreis:** antippen klappt ihn auf und zu, ziehen verschiebt ihn. Innen liegen Aktionen, außen deine Stifte, ganz außen die Strichstärke. Lange auf ein inneres Feld drücken belegt es neu.
- **Einfügen** (blauer Knopf in der Leiste): neue Seite, Notizplatz, Tabelle, Bild, PDF-Seiten, Ausschnitt.
- **Notizplatz:** verbreitert die Seite, das Skript bleibt gleich groß. Das geht für eine Seite oder für alle.
- **Verschieben:** „Auswahl“ wählen, umkreisen oder antippen, dann ziehen. Das geht auch auf eine andere Seite.
- **Saubere Formen:** Form zeichnen und den Stift am Ende kurz stillhalten.
- **PDF-Ausschnitt:** Rahmen um eine Abbildung ziehen und überall einfügen.
- **Tabellen:** mit dem Textwerkzeug in eine Zelle tippen. Ist die Tabelle ausgewählt, verschieben die Griffe am Rand die Linien.
- **Seiten sortieren:** in der Seitenleiste oder der Übersicht eine Seite halten und an ihren Platz ziehen.
- **Nur Papier** (Knopf mit den vier Ecken): blendet alle Leisten aus. Der Knopf oben rechts holt sie zurück.
- **Flatten:** Menü rechts oben. „Geflattete PDF speichern“ lässt deine bearbeitbare Datei unberührt.

**Bildschirmtastatur:** Sie erscheint, sobald du ein Textfeld mit Stift oder Finger antippst, und kann auch griechische Buchstaben und Formelzeichen.
Öffnet sich gleichzeitig die Tastatur von KDE, schalte eine von beiden aus: in Notizblatt unter Einstellungen → Schreiben,
in KDE unter Systemeinstellungen → Virtuelle Tastatur.

Mit angesteckter Tastatur gehen auch diese Tasten: `P` Stift, `E` Radierer, `L` Auswahl, `H` Schieben, `F` Formen, `T` Text, `M` Marker, `A` Ausschnitt,
`1`–`9` Stifte, `Strg+Z`/`Strg+Y`, `Strg+F` suchen, `Strg+N` neue Notiz, `F11` Vollbild.

## Speichern

- Gespeichert wird automatisch, wenige Sekunden nach dem letzten Strich.
- Vor der ersten Änderung an einer fremden PDF landet das Original im Unterordner `Originale`.
- Eigene Notizen liegen in `~/Notizblatt` (in den Einstellungen änderbar).
- Klappt das Speichern nicht, zeigt das Programm das an und legt eine Sicherung ab.

## pCloud

Einstellungen → „Ablage“. Es gibt zwei Wege:

- **Über pCloud Drive:** pCloud-Programm für Linux installieren und anmelden (startet es nicht, hilft meist `sudo apt install libfuse2t64`). Notizblatt gleicht den Notizordner mit `pCloudDrive/Notizblatt` ab, und du öffnest PDFs direkt aus pCloud.
- **Direkt anmelden:** `sudo apt install rclone`, dann „Bei pCloud anmelden“. Dein Browser öffnet sich, Notizblatt sieht dein Passwort nicht.

Änderst du eine Datei an zwei Geräten gleichzeitig, bleiben beide Fassungen erhalten. Gelöschtes landet im Ordner `Papierkorb`.

## Selbst bauen

```bash
sudo bash tools/setup-ubuntu.sh   # einmalig: Pakete
bash tools/build.sh               # bauen, Ergebnis in ~/notizblatt/build
bash tools/test-all.sh            # alle Tests
(cd ~/notizblatt/build && cpack -G DEB)
```

Härtetest mit eigenen PDFs (die Originale werden nur gelesen): `NB_FILES=/pfad/zu/skripten ~/notizblatt/build/test_files`

## Aufbau

- `src/model`: Striche, Formen, Tabellen und Seiten; jedes Objekt beschreibt sein Aussehen einmal für Bildschirm und PDF
- `src/pdf`: PDFs lesen, zeichnen und schreiben (MuPDF)
- `src/core`: Dokument mit Undo und automatischem Speichern, Werkzeuge, Abgleich
- `src/ui`: Oberfläche (Qt 6)

## Lizenzhinweis

Notizblatt nutzt MuPDF (AGPL). Für dich selbst ist das egal. Gibst du das Programm weiter, musst du auch den Quelltext mitgeben.
Die Symbole stammen von Lucide (ISC), die Schrift ist Inter (OFL). Details stehen in `packaging/copyright`.
