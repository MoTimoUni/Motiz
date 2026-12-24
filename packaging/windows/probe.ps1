# Probe wie beim Benutzer: installieren, mit einer PDF starten, Bild machen, schließen, entfernen.
# Aufruf: probe.ps1 -Setup <Setup.exe> -Bild <Ausgabe.png>
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Bild)
$ErrorActionPreference = 'Stop'
$app = "$env:LOCALAPPDATA\Programs\Notizblatt"
# Nur Windows selbst im Suchpfad: Fehlt dem Paket eine Datei, fällt es hier auf
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
function Pruefe([bool]$ok, [string]$was) { if (-not $ok) { throw "FEHLER: $was" }; Write-Host "ok   $was" }

$p = Start-Process $Setup -ArgumentList '/S' -Wait -PassThru
Pruefe ($p.ExitCode -eq 0 -and (Test-Path "$app\notizblatt.exe")) 'installiert'
Pruefe (Test-Path "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Notizblatt.lnk") 'Eintrag im Startmenü'
$r = Start-Process "$app\rclone.exe" -ArgumentList 'version' -Wait -PassThru -NoNewWindow
Pruefe ($r.ExitCode -eq 0) 'rclone startet'

# Kleine PDF mit Umlaut im Namen
$pdf = Join-Path $env:TEMP 'Übung 1.pdf'
$teile = '<</Type/Catalog/Pages 2 0 R>>', '<</Type/Pages/Count 1/Kids[3 0 R]>>', '<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R/Resources<</Font<</F1 5 0 R>>>>>>',
         "<</Length 49>>stream`nBT /F1 24 Tf 60 760 Td (Hallo aus Windows) Tj ET `nendstream", '<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>'
$t = "%PDF-1.5`n"; $n = 1; foreach ($o in $teile) { $t += "$n 0 obj`n$o`nendobj`n"; $n++ }
[IO.File]::WriteAllText($pdf, $t + "trailer<</Size 6/Root 1 0 R>>`n%%EOF`n", [Text.Encoding]::ASCII)

$a = Start-Process "$app\notizblatt.exe" -ArgumentList "`"$pdf`"" -PassThru
Start-Sleep 8
$a.Refresh()
Pruefe (-not $a.HasExited) 'läuft nach 8 Sekunden'
Pruefe ($a.MainWindowTitle -ne '') "Fenster: $($a.MainWindowTitle)"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$s = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$b = New-Object System.Drawing.Bitmap $s.Width, $s.Height
$g = [System.Drawing.Graphics]::FromImage($b)
$g.CopyFromScreen($s.Location, [System.Drawing.Point]::Empty, $s.Size)
$b.Save($Bild)
# Zweiter Start: gibt an das offene Fenster ab und endet
$z = Start-Process "$app\notizblatt.exe" -PassThru
Pruefe ($z.WaitForExit(8000)) 'zweiter Start landet im offenen Fenster'
[void]$a.CloseMainWindow()
Pruefe ($a.WaitForExit(10000)) 'schließt sauber'
Pruefe ($a.ExitCode -eq 0) 'ohne Fehler beendet'

$e = Start-Process "$app\Entfernen.exe" -ArgumentList '/S' -PassThru -Wait
for ($i = 0; $i -lt 20 -and (Test-Path "$app\notizblatt.exe"); $i++) { Start-Sleep 1 }
Pruefe (-not (Test-Path "$app\notizblatt.exe")) 'wieder entfernt'
Pruefe (Test-Path $pdf) 'die PDF ist noch da'
