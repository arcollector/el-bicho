<#
Prueba los .exe de XP (out\xp) en una VM de VirtualBox con Windows XP, sin tocarla a mano.

  ./build.sh test-xp
  powershell -ExecutionPolicy Bypass -File tools\test_xp.ps1 [-Vm bicho-xp] [-NoNet]

Necesita: VirtualBox en el host, la VM con Guest Additions y un usuario con contraseña
(XP no deja entrar desde afuera a una cuenta sin contraseña). La contraseña sale de
$env:BICHO_XP_PASSWORD, o "bicho" si no está.

Qué hace: copia bicho.exe, bicho-cli.exe, gui.dll y sqlite3.dll a C:\bicho en la VM, corre
bicho-cli --version / selftest / bench / scan de la muestra / ping-llm, abre bicho.exe a 800x600 y a 1280x800,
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
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path  # la raíz del monorepo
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
foreach ($f in "bicho.exe", "bicho-cli.exe", "gui.dll", "sqlite3.dll") {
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
  (Join-Path $exeDir "bicho.exe") (Join-Path $exeDir "bicho-cli.exe") (Join-Path $exeDir "gui.dll") (Join-Path $exeDir "sqlite3.dll") | Out-Null
Guest-Run "mkdir C:\bicho\lang" 20000 | Out-Null
Vbm guestcontrol $Vm @auth copyto --target-directory "C:\bicho\lang\" `
  (Join-Path $exeDir "lang\es.json") (Join-Path $exeDir "lang\en.json") | Out-Null
$r = Guest-Run "dir /b C:\bicho\*.exe C:\bicho\*.dll" 20000
if (($r.Out -contains "bicho.exe") -and ($r.Out -contains "bicho-cli.exe") -and ($r.Out -contains "gui.dll") -and ($r.Out -contains "sqlite3.dll")) {
  Ok "copiados a C:\bicho"
}
else { Fail "copiar los .exe y la .dll" $r.Out; exit 1 }

# --- bicho-cli ------------------------------------------------------------------------

$r = Guest-Run "C:\bicho\bicho-cli.exe --version"
if ($r.Code -eq 0 -and ($r.Out -join "`n") -match '^bicho ') { Ok "bicho-cli --version: $($r.Out[0])" }
else { Fail "bicho-cli --version (código $($r.Code); 0xC0000139 = falta una función en XP)" $r.Out }

$r = Guest-Run "C:\bicho\bicho-cli.exe selftest"
if ($r.Code -eq 0 -and $r.Out[-1] -eq "ok") { Ok "selftest" } else { Fail "selftest" $r.Out }

$r = Guest-Run "C:\bicho\bicho-cli.exe bench"
if ($r.Code -eq 0) { Ok "bench"; $r.Out | ForEach-Object { Write-Host "      $_" } } else { Fail "bench" $r.Out }

# Escáner: colección de muestra, primera pasada (lee todo) y segunda (no lee nada).
Guest-Run "rmdir /s /q C:\bicho\muestra & del C:\bicho\muestra.db* 2>nul" 30000 | Out-Null
# Un Winamp abierto de una corrida anterior deja los .flac de la muestra en uso.
Guest-Run "taskkill /IM winamp.exe /F >nul 2>&1" 20000 | Out-Null
$r = Guest-Run "C:\bicho\bicho-cli.exe gen-sample C:\bicho\muestra"
if ($r.Code -eq 0) { Ok "gen-sample" } else { Fail "gen-sample" $r.Out }
$r = Guest-Run "C:\bicho\bicho-cli.exe scan --db C:\bicho\muestra.db C:\bicho\muestra"
if ($r.Code -eq 0 -and ($r.Out -join "`n") -match '6 read') { Ok "scan: $($r.Out[-1])" } else { Fail "scan" $r.Out }
$r = Guest-Run "C:\bicho\bicho-cli.exe scan --db C:\bicho\muestra.db C:\bicho\muestra"
if ($r.Code -eq 0 -and ($r.Out -join "`n") -match '6 unchanged') { Ok "scan incremental: $($r.Out[-1])" }
else { Fail "scan incremental" $r.Out }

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

# Escanear desde la ventana: bicho.ini portable al lado del .exe con la carpeta de muestra,
# bicho.exe --escanear y un Enter por el teclado de la VM.
# El escaneo lee [library] roots (la carpeta que se elige en ajustes); [general] folder es de antes del rediseño.
Guest-Run "del C:\bicho\bicho.ini C:\bicho\bicho.db* 2>nul & (echo [library]& echo roots = C:\bicho\muestra)> C:\bicho\bicho.ini" 30000 | Out-Null
Guest-Kill
# Directo y no por Vbm: al llamar a una función, PowerShell se come el "--".
& $vbm guestcontrol $Vm @auth start --exe "C:\bicho\bicho.exe" -- --escanear 2>&1 | Out-Null
# El Enter va a la ventana que tenga el foco: solo se manda cuando bicho.exe ya está abierto.
$up = $false
for ($i = 0; $i -lt 15 -and -not $up; $i++) {
  Start-Sleep -Seconds 2
  $up = ((Guest-Run "tasklist /FI `"IMAGENAME eq bicho.exe`" /NH" 30000).Out -join "`n") -match 'bicho\.exe'
}
if ($up) {
  Start-Sleep -Seconds 3
  Vbm controlvm $Vm keyboardputscancode 1c 9c | Out-Null  # Enter
  Start-Sleep -Seconds 4
}
$png = Shot "bicho_escaneo"
$r = Guest-Run "C:\bicho\bicho-cli.exe stats --db C:\bicho\bicho.db" 30000
if ($r.Code -eq 0 -and ($r.Out -join "`n") -match '^6 albums') { Ok "escaneo desde la ventana: $png" }
else { Fail "escaneo desde la ventana ($png)" $r.Out }
$r = Guest-Run "type C:\bicho\bicho.ini" 30000
if (($r.Out -join "`n") -match 'roots = C:\\bicho\\muestra') { Ok "raíz guardada en bicho.ini" } else { Fail "raíz en bicho.ini" $r.Out }
Guest-Kill

# Reproducir con Winamp (fase 4). Winamp tiene que estar instalado y abierto una vez a mano
# (el asistente de la primera vez se come la lista).
$winamp = "C:\Program Files\Winamp\winamp.exe"
$r = Guest-Run "if exist `"$winamp`" (echo si) else (echo no)" 20000
if (($r.Out -join "") -ne "si") {
  Write-Host "--    Winamp (no está instalado en la VM: salteado)"
} else {
  Guest-Run "taskkill /IM winamp.exe /F >nul 2>&1" 20000 | Out-Null
  # Abrir Winamp (el asistente de la primera vez hay que haberlo pasado a mano alguna vez).
  & $vbm guestcontrol $Vm @auth start --exe $winamp 2>&1 | Out-Null
  Start-Sleep -Seconds 6
  # Desde la consola: buscar, mandar a Winamp y preguntarle qué suena.
  $r = Guest-Run "C:\bicho\bicho-cli.exe play --db C:\bicho\bicho.db --player winamp nasum shift"
  if ($r.Code -eq 0) { Ok "play desde la consola: $($r.Out[0])" } else { Fail "play desde la consola" $r.Out }
  Start-Sleep -Seconds 6
  $r = Guest-Run "C:\bicho\bicho-cli.exe now --player winamp" 30000
  if (($r.Out -join "`n") -match 'Shift \(2004\)') { Ok "Winamp dice que suena Nasum" } else { Fail "qué suena en Winamp" $r.Out }
  Guest-Run "C:\bicho\bicho-cli.exe control stop --player winamp" 20000 | Out-Null

  # Desde la ventana: escribir el pedido en el chat y Enter.
  & $vbm guestcontrol $Vm @auth start --exe "C:\bicho\bicho.exe" 2>&1 | Out-Null
  $up = $false
  for ($i = 0; $i -lt 15 -and -not $up; $i++) {
    Start-Sleep -Seconds 2
    $up = ((Guest-Run "tasklist /FI `"IMAGENAME eq bicho.exe`" /NH" 30000).Out -join "`n") -match 'bicho\.exe'
  }
  if ($up) {
    Start-Sleep -Seconds 3
    Vbm controlvm $Vm keyboardputstring "screams of windows son terror rises" | Out-Null
    Vbm controlvm $Vm keyboardputscancode 1c 9c | Out-Null
    Start-Sleep -Seconds 6
    $png = Shot "bicho_play"
    $r = Guest-Run "C:\bicho\bicho-cli.exe now --player winamp" 30000
    if (($r.Out -join "`n") -match 'terror_rises\.flac') { Ok "play desde la ventana: $png" } else { Fail "play desde la ventana ($png)" $r.Out }
    Guest-Run "C:\bicho\bicho-cli.exe control pause --player winamp" 20000 | Out-Null
    Start-Sleep -Seconds 2
    $r = Guest-Run "C:\bicho\bicho-cli.exe now --player winamp" 30000
    if (($r.Out -join "`n") -match 'Winamp: paused') { Ok "pausa" } else { Fail "pausa" $r.Out }
  } else {
    Fail "bicho.exe no abrió para probar play"
  }
  Guest-Kill
  Guest-Run "C:\bicho\bicho-cli.exe control stop --player winamp" 20000 | Out-Null
}

# El cerebro (fase 5) con el Ollama del host: desde la VM (NAT de VirtualBox) el host es 10.0.2.2.
$ollama = if ($env:BICHO_XP_OLLAMA) { $env:BICHO_XP_OLLAMA } else { "http://10.0.2.2:11434" }
# Con herramientas hace falta un modelo mediano: el 4B dice "te lo pongo" y no lo pone.
$model = if ($env:BICHO_OLLAMA_MODEL) { $env:BICHO_OLLAMA_MODEL } else { "qwen3.5-9b-hauhau:latest" }
$r = Guest-Run "C:\bicho\bicho-cli.exe models --host $ollama" 60000
if ($r.Code -ne 0) {
  Write-Host "--    cerebro (no llego a Ollama en ${ollama}: salteado)"
} else {
  Ok "Ollama desde la VM: $(($r.Out | Where-Object { $_ -match '^\*' }) -join '')"
  # Sin acentos: keyboardputstring solo manda ASCII.
  $pedidos = @(
    @("Quiero metalcore para romper las paredes, dame los mejores temas de As I Lay Dying", 'As I Lay Dying'),
    @("Hoy esta lloviendo, dame temas tristes", '^  01 '),
    @("Poneme Terror Rises de los Screams of Windows Son", 'Terror Rises'),
    @("dame grindcore", '^  01 ')
  )
  foreach ($p in $pedidos) {
    $r = Guest-Run "C:\bicho\bicho-cli.exe ask --db C:\bicho\bicho.db --host $ollama --model $model $($p[0])" 300000
    $txt = $r.Out -join "`n"
    if ($r.Code -eq 0 -and $txt -match "(?m)$($p[1])" -and $txt -notmatch 'no LLM' -and $r.Out[-1] -match '\+play|mode play') {
      Ok "pedir: $($p[0]) $($r.Out[-1])"
    } else { Fail "pedir: $($p[0])" $r.Out }
  }
  # Fase 6: "de donde son estos?" con Terror Rises sonando. La banda es inventada: el dato solo puede
  # salir del .nfo de la muestra ("grabado en Rosario ... Cordoba").
  $r = Guest-Run "C:\bicho\bicho-cli.exe ask --db C:\bicho\bicho.db --host $ollama --model $model --playing `"Terror Rises`" de donde son estos?" 300000
  $txt = $r.Out -join "`n"
  if ($r.Code -eq 0 -and $txt -match '(?i)rosario|c.rdoba') { Ok "de donde son (usa el .nfo): $($r.Out[0])" }
  else { Fail "de donde son (usa el .nfo)" $r.Out }

  # En la ventana: los 4 pedidos por el teclado, y quedan en un chat guardado.
  # El ini entero de nuevo: agregar otra sección [llm] al final no sirve (vale la primera).
  Guest-Kill
  Guest-Run ("(echo [general]& echo folder = C:\bicho\muestra& echo [player]& echo use = winamp& " +
    "echo winamp = $winamp& echo [ollama]& echo url = $ollama& echo [llm]& echo model = ollama:$model& " +
    "echo [library]& echo roots = C:\bicho\muestra)> C:\bicho\bicho.ini") 30000 | Out-Null
  # La ventana sigue en el último chat (el de la prueba de play): se cuenta desde ahí.
  $n = 0
  $r = Guest-Run "C:\bicho\bicho-cli.exe chats --db C:\bicho\bicho.db" 30000
  if ($r.Code -eq 0 -and $r.Out.Count -gt 0 -and $r.Out[0] -match ' (\d+) messages') { $n = [int]$Matches[1] }
  # BICHO_LOG: el paso a paso del cerebro, para ver qué hizo el LLM si algo falla.
  Guest-Run "del C:\bicho\cerebro.log >nul 2>&1" 20000 | Out-Null
  & $vbm guestcontrol $Vm @auth start --putenv "BICHO_LOG=C:\bicho\cerebro.log" --exe "C:\bicho\bicho.exe" 2>&1 | Out-Null
  $up = $false
  for ($i = 0; $i -lt 15 -and -not $up; $i++) {
    Start-Sleep -Seconds 2
    $up = ((Guest-Run "tasklist /FI `"IMAGENAME eq bicho.exe`" /NH" 30000).Out -join "`n") -match 'bicho\.exe'
  }
  if (-not $up) {
    Fail "bicho.exe no abrió para probar el cerebro"
  } else {
    Start-Sleep -Seconds 3
    foreach ($p in $pedidos) {
      Vbm controlvm $Vm keyboardputstring $p[0] | Out-Null
      Vbm controlvm $Vm keyboardputscancode 1c 9c | Out-Null
      $n += 3  # pedido, respuesta y lista
      $done = $false
      for ($i = 0; $i -lt 100 -and -not $done; $i++) {
        Start-Sleep -Seconds 3
        $r = Guest-Run "C:\bicho\bicho-cli.exe chats --db C:\bicho\bicho.db" 30000
        $done = ($r.Out -join "`n") -match " $n messages"
      }
      if ($done) { Ok "ventana: $($p[0])" } else {
        Fail "ventana: $($p[0]) (esperaba $n mensajes)" $r.Out
        (Guest-Run "type C:\bicho\cerebro.log" 20000).Out | ForEach-Object { Write-Host "      $_" }
      }
    }
    # Fase 7: mientras tanto la ventana etiquetó las bandas sola (el LLM; sin volcado de Discogs en la VM).
    $left = -1
    for ($i = 0; $i -lt 100 -and $left -ne 0; $i++) {
      $b = Guest-Run "C:\bicho\bicho-cli.exe bands --db C:\bicho\bicho.db" 30000
      $left = @($b.Out | Where-Object { $_ -match '^\?' }).Count
      if ($left -ne 0) { Start-Sleep -Seconds 3 }
    }
    if ($left -eq 0 -and (($b.Out -join "`n") -match 'Nasum .*Sweden')) { Ok "bandas etiquetadas"; $b.Out | ForEach-Object { Write-Host "      $_" } }
    else { Fail "bandas etiquetadas" $b.Out }
    $png = Shot "bicho_cerebro"
    $r = Guest-Run "C:\bicho\bicho-cli.exe chats -v --db C:\bicho\bicho.db" 30000
    $txt = $r.Out -join "`n"
    if ($txt -match 'Quiero metalcore' -and $txt -notmatch '(No encontr\S+ nada parecido|I found nothing like)' -and $txt -match '\{ollama \S+ ') { Ok "chat guardado: $png"; $r.Out | ForEach-Object { Write-Host "      $_" } }
    else { Fail "chat guardado ($png)" $r.Out }
  }
  Guest-Kill
  Guest-Run "taskkill /IM winamp.exe /F >nul 2>&1" 20000 | Out-Null
}

Write-Host ""
if ($script:fails) { Write-Host "$($script:fails) fallas" -ForegroundColor Red; exit 1 }
Write-Host "todo ok"
exit 0
