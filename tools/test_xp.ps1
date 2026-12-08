<#
Prueba los .exe de XP (out\xp) en una VM de VirtualBox con Windows XP, sin tocarla a mano.

  ./build.sh test-xp
  powershell -ExecutionPolicy Bypass -File tools\test_xp.ps1 [-Vm bicho-xp] [-NoNet]

Necesita: VirtualBox en el host, la VM con Guest Additions y un usuario con contraseña
(XP no deja entrar desde afuera a una cuenta sin contraseña). La contraseña sale de
$env:BICHO_XP_PASSWORD, o "bicho" si no está.

Qué hace: copia bicho.exe y bicho-cli.exe a C:\bicho en la VM, corre
bicho-cli --version / selftest / bench / ping-llm, abre bicho.exe a 800x600 y a 1280x800,
se fija que siga vivo y guarda capturas en out\test-xp. Sale con 1 si algo falla.
#>
param(
  [string]$Vm = "bicho-xp",
  [string]$User = "Admin",
  [string]$Password = $(if ($env:BICHO_XP_PASSWORD) { $env:BICHO_XP_PASSWORD } else { "bicho" }),
  [switch]$NoNet  # no probar ping-llm (sin internet en la VM)
)

$ErrorActionPreference = "Stop"
$vbm = Join-Path $env:ProgramFiles "Oracle\VirtualBox\VBoxManage.exe"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$exeDir = Join-Path $root "out\xp"
$outDir = Join-Path $root "out\test-xp"
$auth = @("--username", $User, "--password", $Password)
$script:fails = 0

function Ok($what) { Write-Host "ok    $what" }
function Fail($what, $detail) {
  $script:fails++
  Write-Host "FALLA $what" -ForegroundColor Red
  if ($detail) { Write-Host ($detail | Out-String).TrimEnd() }
}

# VBoxManage escribe sus avisos en stderr; no son errores de PowerShell.
function Vbm {
  $old = $ErrorActionPreference; $ErrorActionPreference = "Continue"
  $out = & $vbm @args 2>&1 | ForEach-Object { "$_" }
  $ErrorActionPreference = $old
  return $out
}

# Corre un comando en la VM con cmd /v:on y devuelve la salida y el código de salida.
function Guest-Run([string]$cmdline, [int]$timeoutMs = 180000) {
  $out = Vbm guestcontrol $Vm @auth run --exe "C:\WINDOWS\system32\cmd.exe" --timeout $timeoutMs `
    --wait-stdout --wait-stderr -- /v:on /c "$cmdline 2>&1 & echo BICHO_EXIT=!errorlevel!"
  $code = -1
  $lines = @()
  foreach ($l in $out) {
    if ($l -match '^BICHO_EXIT=(-?\d+)') { $code = [int]$Matches[1] }
    elseif ($l -notmatch '^(VBoxManage|At line|\+ |    \+ )' -and $l.Trim() -ne '') { $lines += $l }
  }
  return @{ Code = $code; Out = $lines }
}

function Guest-Kill { Guest-Run "taskkill /IM bicho.exe /F >nul" 30000 | Out-Null }

function Shot([string]$name) {
  $png = Join-Path $outDir "$name.png"
  Vbm controlvm $Vm screenshotpng $png | Out-Null
  return $png
}

# --- Preparación -------------------------------------------------------------------

if (-not (Test-Path $vbm)) { Write-Host "No encuentro VirtualBox ($vbm)"; exit 2 }
foreach ($f in "bicho.exe", "bicho-cli.exe") {
  if (-not (Test-Path (Join-Path $exeDir $f))) { Write-Host "Falta out\xp\${f}: corré ./build.sh xp"; exit 2 }
}
New-Item -ItemType Directory -Force $outDir | Out-Null

if (-not ((Vbm list runningvms) -match "^`"$([regex]::Escape($Vm))`"")) {
  Write-Host "Prendiendo la VM $Vm..."
  Vbm startvm $Vm --type headless | Out-Null
}

# Esperar a que XP esté listo para recibir comandos (arranque + Guest Additions).
$ready = $false
for ($i = 0; $i -lt 60 -and -not $ready; $i++) {
  $r = Guest-Run "ver" 20000
  if ($r.Code -eq 0) { $ready = $true } else { Start-Sleep -Seconds 5 }
}
if (-not $ready) { Write-Host "La VM no contesta (¿Guest Additions? ¿usuario y contraseña?)"; exit 2 }
Ok "VM $Vm lista"

Guest-Kill
Guest-Run "mkdir C:\bicho" 20000 | Out-Null
Vbm guestcontrol $Vm @auth copyto --target-directory "C:\bicho\" `
  (Join-Path $exeDir "bicho.exe") (Join-Path $exeDir "bicho-cli.exe") | Out-Null
$r = Guest-Run "dir /b C:\bicho\*.exe" 20000
if (($r.Out -contains "bicho.exe") -and ($r.Out -contains "bicho-cli.exe")) { Ok "copiados a C:\bicho" }
else { Fail "copiar los .exe" $r.Out; exit 1 }

# --- bicho-cli ------------------------------------------------------------------------

$r = Guest-Run "C:\bicho\bicho-cli.exe --version"
if ($r.Code -eq 0 -and ($r.Out -join "`n") -match '^bicho ') { Ok "bicho-cli --version: $($r.Out[0])" }
else { Fail "bicho-cli --version (código $($r.Code); 0xC0000139 = falta una función en XP)" $r.Out }

$r = Guest-Run "C:\bicho\bicho-cli.exe selftest"
if ($r.Code -eq 0 -and $r.Out[-1] -eq "ok") { Ok "selftest" } else { Fail "selftest" $r.Out }

$r = Guest-Run "C:\bicho\bicho-cli.exe bench"
if ($r.Code -eq 0) { Ok "bench"; $r.Out | ForEach-Object { Write-Host "      $_" } } else { Fail "bench" $r.Out }

if ($NoNet) {
  Write-Host "--    ping-llm (salteado por -NoNet)"
} else {
  $r = Guest-Run "C:\bicho\bicho-cli.exe ping-llm" 300000
  if ($r.Code -eq 0) { Ok "ping-llm"; $r.Out | ForEach-Object { Write-Host "      $_" } } else { Fail "ping-llm" $r.Out }
}

# --- bicho.exe (la ventana) -------------------------------------------------------------

foreach ($mode in @(@(800, 600), @(1280, 800))) {
  $w = $mode[0]; $h = $mode[1]
  Vbm controlvm $Vm setvideomodehint $w $h 32 | Out-Null
  Start-Sleep -Seconds 3
  Guest-Kill
  Vbm guestcontrol $Vm @auth start --exe "C:\bicho\bicho.exe" | Out-Null
  Start-Sleep -Seconds 4
  $r = Guest-Run "tasklist /FI `"IMAGENAME eq bicho.exe`" /NH" 30000
  if (($r.Out -join "`n") -match 'bicho\.exe') { Ok "bicho.exe abierto a ${w}x${h}: $(Shot "bicho_${w}x${h}")" }
  else { Fail "bicho.exe se cerró solo a ${w}x${h}" $r.Out; Shot "bicho_${w}x${h}_falla" | Out-Null }
  Guest-Kill
}

Write-Host ""
if ($script:fails) { Write-Host "$($script:fails) fallas" -ForegroundColor Red; exit 1 }
Write-Host "todo ok"
exit 0
