# Probe wie beim Benutzer: installieren, mit einer PDF starten, Bild machen, schließen, im Betrieb aktualisieren, entfernen.
# Aufruf: probe.ps1 -Setup <Setup.exe> -Bild <Ausgabe.png> [-Alt <Setup von Notizblatt bis 0.4>]
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Bild, [string]$Alt)
$ErrorActionPreference = 'Stop'
$app = "$env:LOCALAPPDATA\Programs\Motiz"
# Nur Windows selbst im Suchpfad: Fehlt dem Paket eine Datei, fällt es hier auf
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
function Pruefe([bool]$ok, [string]$was) { if (-not $ok) { throw "FEHLER: $was" }; Write-Host "ok   $was" }

$frueher = "$env:LOCALAPPDATA\Programs\Notizblatt"; $menue = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs"
if ($Alt) {
    # Umstieg: Das alte Notizblatt läuft noch, wenn Motiz es ablöst
    $p = Start-Process $Alt -ArgumentList '/S' -Wait -PassThru
    Pruefe ($p.ExitCode -eq 0 -and (Test-Path "$frueher\notizblatt.exe")) 'altes Notizblatt installiert'
    $a = Start-Process "$frueher\notizblatt.exe" -PassThru
    Start-Sleep 6
    $u = Start-Process $Setup -ArgumentList '/S', '/START' -PassThru
    Start-Sleep 12
    $u.Refresh()
    Pruefe (-not $u.HasExited -and (Test-Path "$frueher\notizblatt.exe")) 'Motiz wartet, solange Notizblatt offen ist'
    [void]$a.CloseMainWindow()
    Pruefe ($a.WaitForExit(10000)) 'Notizblatt schließt'
    Pruefe ($u.WaitForExit(60000) -and $u.ExitCode -eq 0) 'Umstieg ohne Fehler'
    Pruefe (-not (Test-Path $frueher) -and -not (Test-Path "$menue\Notizblatt.lnk")) 'altes Programm ist weg'
    Pruefe (-not (Test-Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Notizblatt')) 'steht nicht mehr unter den Apps'
    Start-Sleep 6
    $n = @(Get-Process motiz -ErrorAction SilentlyContinue)
    Pruefe ($n.Count -eq 1 -and $n[0].MainWindowTitle -ne '') 'Motiz startet von selbst'
    Pruefe ((Get-ItemProperty 'HKCU:\Software\Motiz\Motiz').library -like '*Notizblatt') 'Notizordner übernommen'
    [void]$n[0].CloseMainWindow()
    Pruefe ($n[0].WaitForExit(10000)) 'schließt wieder'
}

$p = Start-Process $Setup -ArgumentList '/S' -Wait -PassThru
Pruefe ($p.ExitCode -eq 0 -and (Test-Path "$app\motiz.exe")) 'installiert'
Pruefe (Test-Path "$menue\Motiz.lnk") 'Eintrag im Startmenü'
$angaben = (Get-Item "$app\motiz.exe").VersionInfo
Pruefe ($angaben.CompanyName -eq 'MoTimo' -and $angaben.LegalCopyright -like '*AGPL-3.0*') "Hersteller und Lizenz: $($angaben.CompanyName), $($angaben.LegalCopyright)"
Pruefe ((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Motiz').Publisher -eq 'MoTimo') 'Hersteller steht bei den installierten Apps'
Pruefe ((Test-Path "$app\LIZENZEN.txt") -and (Test-Path "$app\Lizenzen\AGPL-3.0.txt")) 'Lizenztexte liegen bei'
$r = Start-Process "$app\rclone.exe" -ArgumentList 'version' -Wait -PassThru -NoNewWindow
Pruefe ($r.ExitCode -eq 0) 'rclone startet'
Pruefe (Test-Path "$app\tls\*.dll") 'kann verschlüsselt nach neuen Versionen fragen'

# Kleine PDF mit Umlaut im Namen
$pdf = Join-Path $env:TEMP 'Übung 1.pdf'
$teile = '<</Type/Catalog/Pages 2 0 R>>', '<</Type/Pages/Count 1/Kids[3 0 R]>>', '<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R/Resources<</Font<</F1 5 0 R>>>>>>',
         "<</Length 49>>stream`nBT /F1 24 Tf 60 760 Td (Hallo aus Windows) Tj ET `nendstream", '<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>'
$t = "%PDF-1.5`n"; $n = 1; foreach ($o in $teile) { $t += "$n 0 obj`n$o`nendobj`n"; $n++ }
[IO.File]::WriteAllText($pdf, $t + "trailer<</Size 6/Root 1 0 R>>`n%%EOF`n", [Text.Encoding]::ASCII)

$a = Start-Process "$app\motiz.exe" -ArgumentList "`"$pdf`"" -PassThru
Start-Sleep 8
$a.Refresh()
Pruefe (-not $a.HasExited) 'läuft nach 8 Sekunden'
Pruefe ($a.MainWindowTitle -ne '') "Fenster: $($a.MainWindowTitle)"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$s = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$b = New-Object System.Drawing.Bitmap $s.Width, $s.Height
$g = [System.Drawing.Graphics]::FromImage($b)
try { $g.CopyFromScreen($s.Location, [System.Drawing.Point]::Empty, $s.Size); $b.Save($Bild) }
catch { Write-Host 'kein Bild, ist der Bildschirm gesperrt?' }
# Zweiter Start: gibt an das offene Fenster ab und endet
$z = Start-Process "$app\motiz.exe" -PassThru
Pruefe ($z.WaitForExit(8000)) 'zweiter Start landet im offenen Fenster'
[void]$a.CloseMainWindow()
Pruefe ($a.WaitForExit(10000)) 'schließt sauber'
Pruefe ($a.ExitCode -eq 0) 'ohne Fehler beendet'

# Update, während das Programm offen ist: wartet auf das Schließen, tauscht aus, startet neu
$a = Start-Process "$app\motiz.exe" -PassThru
Start-Sleep 5
Set-Content "$app\alt.txt" 'von der alten Fassung'
$u = Start-Process $Setup -ArgumentList '/S', '/START' -PassThru
Start-Sleep 15
$u.Refresh()
Pruefe (-not $u.HasExited) 'Update wartet, solange Motiz offen ist'
Pruefe (Test-Path "$app\alt.txt") 'bis dahin bleibt die alte Fassung ganz'
[void]$a.CloseMainWindow()
Pruefe ($a.WaitForExit(10000)) 'schließt für das Update'
Pruefe ($u.WaitForExit(60000)) 'Update wird fertig'
Pruefe ($u.ExitCode -eq 0) 'Update ohne Fehler'
Pruefe (-not (Test-Path "$app\alt.txt")) 'alte Fassung ersetzt'
Pruefe (-not (Test-Path "$app.alt") -and -not (Test-Path "$app.neu")) 'keine Reste'
Start-Sleep 5
$n = @(Get-Process motiz -ErrorAction SilentlyContinue)
Pruefe ($n.Count -eq 1 -and $n[0].MainWindowTitle -ne '') 'startet nach dem Update von selbst'
[void]$n[0].CloseMainWindow()
Pruefe ($n[0].WaitForExit(10000)) 'schließt wieder'

$e = Start-Process "$app\Entfernen.exe" -ArgumentList '/S' -PassThru -Wait
for ($i = 0; $i -lt 20 -and (Test-Path "$app\motiz.exe"); $i++) { Start-Sleep 1 }
Pruefe (-not (Test-Path "$app\motiz.exe")) 'wieder entfernt'
Pruefe (-not (Test-Path "$env:LOCALAPPDATA\Motiz\Motiz\cache")) 'gemerkte Texte und Vorschaubilder sind weg'
Pruefe (Test-Path $pdf) 'die PDF ist noch da'
