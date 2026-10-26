<#
.SYNOPSIS
  Benchmarks the game (or any package) on a USB/wireless adb phone: FPS and frame pacing, CPU use,
  CPU clocks, memory, temperatures/throttling and battery drain. Writes samples.csv + summary.txt.

.EXAMPLE
  .\phone_benchmark.ps1 -Duration 300                       # launch the game, sample for 5 minutes
  .\phone_benchmark.ps1 -Baseline -Duration 120             # screen on, game NOT running (subtract this)
  .\phone_benchmark.ps1 -UeArgs '-demo -ExecCmds="t.MaxFPS=60"' -Label demo60

.NOTES
  Phone sysfs (GPU clock/load, battery current, thermal zones) is blocked for the adb shell user on
  the Redmi A5, so those come from dumpsys instead: battery charge counter/level/temperature,
  thermalservice temperatures (soc, gpu, skin, battery) and Android's batterystats power estimate.
  Battery drain over USB is polluted by charging: use -Wireless and unplug the cable when asked.
#>
[CmdletBinding()]
param(
  [string]$Package   = 'com.valhalastudio.puzzlemagic',
  [string]$Activity  = '',            # default: launch via the LAUNCHER intent
  [int]$Duration     = 300,           # seconds of sampling after warm-up
  [int]$Warmup       = 20,            # seconds to ignore after launch (shader compile, load)
  [double]$Interval  = 2,             # sample period; keep <= 2 s so the 127-frame SF ring doesn't wrap
  [string]$UeArgs    = '',            # extra args for UECommandLine.txt (development builds only); -benchlog is always added
  [string]$Label     = '',
  [string]$OutRoot   = (Join-Path $PSScriptRoot '..\Saved\PhoneBench'),
  [int]$Brightness   = 128,           # fixed so screen power is comparable between runs
  [switch]$Baseline,                  # don't launch the app; measures the idle screen-on floor
  [switch]$Wireless,                  # switch adb to Wi-Fi, ask you to unplug USB, measure true drain
  [switch]$Perfetto                   # also record a Perfetto trace (GPU/CPU frequency, frametimeline)
)
$ErrorActionPreference = 'Stop'

$adb = (Get-Command adb -ErrorAction SilentlyContinue).Source
if (-not $adb) { $adb = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Google.PlatformTools_Microsoft.Winget.Source_8wekyb3d8bbwe\platform-tools\adb.exe" }
$script:serial = $null
function Adb { & $adb @(if ($script:serial) { '-s', $script:serial }) @args 2>&1 }
function Sh([string]$cmd) { (Adb shell $cmd) -join "`n" }

# ---- device -------------------------------------------------------------------------------
$devs = @(& $adb devices | Select-Object -Skip 1 | Where-Object { $_ -match '\tdevice$' })
if ($devs.Count -eq 0) { throw 'No authorized adb device. Plug the phone in and accept the USB debugging prompt.' }
$script:serial = ($devs[0] -split "`t")[0]
$model = (Sh 'getprop ro.product.marketname').Trim()
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$name  = if ($Baseline) { 'baseline' } else { $Package.Split('.')[-1] }
if ($Label) { $name += "-$Label" }
$out = Join-Path $OutRoot "$stamp-$name"
New-Item -ItemType Directory -Force $out | Out-Null
$out = (Resolve-Path $out).Path
Write-Host "Device $model ($($script:serial)); output $out"

if ($Wireless) {
  $ip = ([regex]::Match((Sh 'ip route'), 'src (\d+\.\d+\.\d+\.\d+)')).Groups[1].Value
  if (-not $ip) { throw 'Phone has no Wi-Fi IP; connect it to the same Wi-Fi as the PC first.' }
  Adb tcpip 5555 | Out-Null; Start-Sleep 2
  Adb connect "${ip}:5555" | Out-Null; Start-Sleep 1
  $script:serial = "${ip}:5555"
  Write-Host "Wireless adb on $($script:serial). UNPLUG THE USB CABLE NOW (waiting up to 60 s)..."
  $t0 = Get-Date
  while (((Sh 'dumpsys battery') -match 'USB powered: true') -and ((Get-Date) - $t0).TotalSeconds -lt 60) { Start-Sleep 2 }
}

# ---- fixed test conditions ------------------------------------------------------------------
$saved = @{
  bright = (Sh 'settings get system screen_brightness').Trim()
  mode   = (Sh 'settings get system screen_brightness_mode').Trim()
  stay   = (Sh 'settings get global stay_on_while_plugged_in').Trim()
}
Sh 'settings put system screen_brightness_mode 0' | Out-Null
Sh "settings put system screen_brightness $Brightness" | Out-Null
Sh 'svc power stayon true' | Out-Null
Sh 'input keyevent KEYCODE_WAKEUP' | Out-Null
Sh 'wm dismiss-keyguard' | Out-Null

function Restore {
  Sh "settings put system screen_brightness $($saved.bright)" | Out-Null
  Sh "settings put system screen_brightness_mode $($saved.mode)" | Out-Null
  Sh 'svc power stayon false' | Out-Null
  Sh 'dumpsys battery reset' | Out-Null
}

try {
  # ---- launch -----------------------------------------------------------------------------
  Sh "am force-stop $Package" | Out-Null
  if (-not $Baseline) {
    $UeArgs = ('-benchlog ' + $UeArgs).Trim()
    $dir = "/sdcard/Android/data/$Package/files/UnrealGame/PuzzleGame5x5/PuzzleGame5x5"
    Sh "mkdir -p $dir; echo '$UeArgs' > $dir/UECommandLine.txt" | Out-Null
  }
  Sh 'input keyevent KEYCODE_HOME' | Out-Null
  Adb logcat -c | Out-Null
  Sh 'dumpsys batterystats --reset' | Out-Null
  Sh 'dumpsys gfxinfo --reset' | Out-Null   # harmless for non-HWUI apps
  if (-not $Baseline) {
    if ($Activity) { Sh "am start -n $Package/$Activity" | Out-Null }
    else           { Sh "monkey -p $Package -c android.intent.category.LAUNCHER 1" | Out-Null }
    Write-Host "Launched $Package; warming up $Warmup s..."
    Start-Sleep $Warmup
  } else { Start-Sleep 5 }

  $procName = if ($Baseline) { 'system_server' } else { $Package }
  $apppid = $null
  foreach ($try in 1..10) { $apppid = ((Sh "pidof $procName").Trim() -split '\s+')[0]; if ($apppid -match '^\d+$') { break }; $apppid = $null; Start-Sleep 1 }
  if (-not $Baseline -and -not $apppid) { throw "$Package is not running (crashed or not installed). Check: adb logcat -d | findstr FATAL" }

  # ---- layer to read frame times from -------------------------------------------------------
  function Find-Layer {
    $l = Sh 'dumpsys SurfaceFlinger --list'
    $pk = [regex]::Escape($Package)
    # UE renders into a SurfaceView: that layer is the one that presents the game's frames.
    $sv = [regex]::Matches($l, "SurfaceView\[$pk/[^\]]+\]\S*") | Select-Object -Last 1
    if ($sv) { return $sv.Value }
    # otherwise the buffer layer is the long-named one with a parent (the short-named ActivityRecord is only a container)
    $bl = [regex]::Matches($l, "\{(?:[0-9a-f]+ )?($pk/[\w\.\$]+#\d+) parentId") | Select-Object -Last 1
    if ($bl) { return $bl.Groups[1].Value }
  }
  $layer = $null
  if (-not $Baseline) { foreach ($try in 1..8) { $layer = Find-Layer; if ($layer) { break }; Start-Sleep 2 } }
  
  Write-Host "Frame layer: $layer"

  $refreshNs = 0
  $battStart = Sh 'dumpsys battery'
  $startLevel = [int]([regex]::Match($battStart, 'level: (\d+)').Groups[1].Value)
  $startCharge = [int64]([regex]::Match($battStart, 'Charge counter: (\d+)').Groups[1].Value)
  $startTime = Get-Date

  if ($Perfetto) {
    $cfg = @'
buffers { size_kb: 65536 fill_policy: RING_BUFFER }
data_sources { config { name: "linux.ftrace" ftrace_config {
  ftrace_events: "power/cpu_frequency" ftrace_events: "power/gpu_frequency" ftrace_events: "sched/sched_switch" } } }
data_sources { config { name: "android.surfaceflinger.frametimeline" } }
duration_ms: %DUR%
'@ -replace '%DUR%', (($Duration + 5) * 1000)
    $cfg | Out-File "$out\perfetto.cfg" -Encoding ascii
    Adb push "$out\perfetto.cfg" /data/local/tmp/pb.cfg | Out-Null
    Sh 'nohup sh -c "perfetto --txt -c /data/local/tmp/pb.cfg -o /data/local/tmp/pb.trace" >/dev/null 2>&1 &' | Out-Null
  }

  # ---- sampling ---------------------------------------------------------------------------
  $rows = New-Object System.Collections.Generic.List[object]
  $seen = New-Object 'System.Collections.Generic.HashSet[long]'
  $frameTimes = New-Object System.Collections.Generic.List[double]   # ms between presents
  $lastPresent = 0L
  $i = 0; $prev = $null; $temps = @{}
  Write-Host "Sampling $Duration s every $Interval s..."
  while (((Get-Date) - $startTime).TotalSeconds -lt $Duration) {
    $tick = Get-Date
    $t = [math]::Round(($tick - $startTime).TotalSeconds, 1)

    # frames: SurfaceFlinger keeps the last 127 presents
    $fps = $null; $newFrames = 0
    if ($layer) {
      $lat = (Adb shell "dumpsys SurfaceFlinger --latency '$layer'")
      if ($lat.Count -gt 1) {
        if (-not $refreshNs) { $refreshNs = [long]($lat[0] -as [string]).Trim() }
        foreach ($ln in $lat | Select-Object -Skip 1) {
          $p = ([string]$ln).Trim() -split '\s+'
          if ($p.Count -ge 3 -and $p[1] -match '^\d+$') {
            $pt = [long]$p[1]
            if ($pt -gt 0 -and $pt -lt 9000000000000000000 -and $seen.Add($pt)) {
              if ($lastPresent -gt 0 -and $pt -gt $lastPresent) { $frameTimes.Add(($pt - $lastPresent) / 1e6); }
              if ($pt -gt $lastPresent) { $lastPresent = $pt }
              $newFrames++
            }
          }
        }
        $fps = [math]::Round($newFrames / $Interval, 1)
      }
    }

    # CPU use from /proc tick deltas (percent of ONE core; 800 = all eight busy) + RSS
    $cpu = $null; $rssMb = $null; $sysBusy = $null
    $stat = Sh "cat /proc/stat; cat /proc/$apppid/stat 2>/dev/null; echo @@; grep VmRSS /proc/$apppid/status 2>/dev/null"
    $nowT = Get-Date
    $cl = [regex]::Match($stat, '(?m)^cpu\s+(\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)')
    if ($cl.Success) {
      $v = 1..7 | ForEach-Object { [int64]$cl.Groups[$_].Value }
      $sysTotal = ($v | Measure-Object -Sum).Sum; $sysIdle = $v[3] + $v[4]
    }
    $pm2 = [regex]::Match($stat, '(?m)^' + $apppid + ' \(.*\) \S (?:\S+ ){10}(\d+) (\d+)')
    if ($pm2.Success) { $appTicks = [int64]$pm2.Groups[1].Value + [int64]$pm2.Groups[2].Value }
    $rm = [regex]::Match($stat, 'VmRSS:\s+(\d+) kB'); if ($rm.Success) { $rssMb = [math]::Round([int]$rm.Groups[1].Value / 1024, 0) }
    if ($prev -and $cl.Success) {
      $dt = ($nowT - $prev.t).TotalSeconds
      if ($pm2.Success -and $dt -gt 0) { $cpu = [math]::Round(($appTicks - $prev.app) / 100 / $dt * 100, 1) }
      $dTot = $sysTotal - $prev.tot
      if ($dTot -gt 0) { $sysBusy = [math]::Round(800 * (1 - ($sysIdle - $prev.idle) / $dTot), 0) }
    }
    if ($cl.Success) { $prev = @{ t = $nowT; app = $appTicks; tot = $sysTotal; idle = $sysIdle } }

    # CPU clocks: little cluster = cpu0-5, big = cpu6-7 on the UMS9230
    $f = (Sh 'cat /sys/devices/system/cpu/cpu[0-7]/cpufreq/scaling_cur_freq') -split '\s+' | Where-Object { $_ }
    $little = if ($f.Count -ge 6) { [int](($f[0..5] | Measure-Object -Average).Average / 1000) } else { $null }
    $big    = if ($f.Count -ge 8) { [int](($f[6..7] | Measure-Object -Average).Average / 1000) } else { $null }

    # battery + temperatures every 2nd sample
    $batt = $null
    if ($i % 2 -eq 0) {
      $b = Sh 'dumpsys battery'
      $batt = [pscustomobject]@{
        level  = [int]([regex]::Match($b, 'level: (\d+)').Groups[1].Value)
        charge = [int64]([regex]::Match($b, 'Charge counter: (\d+)').Groups[1].Value)
        tempC  = [int]([regex]::Match($b, 'temperature: (\d+)').Groups[1].Value) / 10
      }
      $th = Sh 'dumpsys thermalservice'
      $cur = $th.Substring([math]::Max(0, $th.IndexOf('Current temperatures from HAL')))
      foreach ($mm in [regex]::Matches($cur, 'mValue=([\d\.]+), mType=\d+, mName=([\w\-]+)')) { $temps[$mm.Groups[2].Value] = [double]$mm.Groups[1].Value }
      $status = [regex]::Match($th, 'Thermal Status: (\d+)').Groups[1].Value
    }

    # PSS (accurate memory) every 5th sample; it is slow
    $pss = $null
    if ($apppid -and $i % 5 -eq 0) {
      $mi = Sh "dumpsys meminfo $apppid"
      $pm = [regex]::Match($mi, 'TOTAL PSS:\s+(\d+)')
      if (-not $pm.Success) { $pm = [regex]::Match($mi, '(?m)^\s*TOTAL\s+(\d+)') }
      if ($pm.Success) { $pss = [math]::Round([int]$pm.Groups[1].Value / 1024, 0) }
    }

    $rows.Add([pscustomobject]@{
      t = $t; fps = $fps; app_cpu_pct = $cpu; sys_cpu_busy_pct = $sysBusy; rss_mb = $rssMb; pss_mb = $pss
      little_mhz = $little; big_mhz = $big
      batt_level = $batt.level; batt_charge_uah = $batt.charge; batt_temp_c = $batt.tempC
      soc_c = $temps['soc-thmzone']; gpu_c = $temps['gpu-thmzone']; skin_c = $temps['skin-thmzone']; pa_c = $temps['pa-thmzone']
    })
    $i++
    if ($i % 10 -eq 0) { Write-Host ("  t={0,5}s fps={1} cpu={2}% big={3}MHz soc={4}C" -f $t, $fps, $cpu, $big, $temps['soc-thmzone']) }
    $sleep = $Interval - ((Get-Date) - $tick).TotalSeconds
    if ($sleep -gt 0) { Start-Sleep -Milliseconds ([int]($sleep * 1000)) }
  }

  # ---- end-of-run collection ------------------------------------------------------------------
  $battEnd = Sh 'dumpsys battery'
  $endLevel = [int]([regex]::Match($battEnd, 'level: (\d+)').Groups[1].Value)
  $endCharge = [int64]([regex]::Match($battEnd, 'Charge counter: (\d+)').Groups[1].Value)
  $usbNow = $battEnd -match 'USB powered: true'
  $stats = Sh "dumpsys batterystats $Package"
  $stats | Out-File "$out\batterystats.txt" -Encoding utf8
  if (-not $Baseline) { (Sh "dumpsys gfxinfo $Package") | Out-File "$out\gfxinfo.txt" -Encoding utf8 }
  (Sh "dumpsys meminfo $Package") | Out-File "$out\meminfo.txt" -Encoding utf8
  (Adb logcat -d -t 400) | Out-File "$out\logcat-tail.txt" -Encoding utf8
  if ($Perfetto) { Start-Sleep 5; Adb pull /data/local/tmp/pb.trace "$out\trace.perfetto" | Out-Null }
  $rows | Export-Csv "$out\samples.csv" -NoTypeInformation

  function Stat($v) { $v = @($v | Where-Object { $null -ne $_ }); if ($v.Count -eq 0) { return $null }; $s = $v | Sort-Object
    [pscustomobject]@{ avg = [math]::Round(($v | Measure-Object -Average).Average, 1); min = $s[0]; max = $s[-1]; p50 = $s[[int]($s.Count * 0.5)]; p95 = $s[[math]::Min($s.Count - 1, [int]($s.Count * 0.95))] } }
  # ---- game-reported frame stats (-benchlog -> logcat) ---------------------------------------------
  $bench = @()
  $raw = Adb logcat -d | Where-Object { $_ -match 'LogPhoneBench.*BenchFPS' }
  $raw | Out-File "$out\benchlog.txt" -Encoding utf8
  foreach ($ln in $raw) {
    $kv = @{}
    foreach ($m in [regex]::Matches($ln, '(\w+)=([\d\.]+)')) { $kv[$m.Groups[1].Value] = [double]$m.Groups[2].Value }
    if ($kv.ContainsKey('fps')) { $bench += [pscustomobject]$kv }
  }
  $ueLines = @('GAME-REPORTED (-benchlog): not available. Is this a Development build with the logger? Check benchlog.txt / logcat-tail.txt')
  if ($bench.Count) {
    $fpsS = Stat ($bench.fps); $gtS = Stat ($bench.gt_ms); $rtS = Stat ($bench.rt_ms); $gpuS2 = Stat ($bench.gpu_ms)
    $worst = ($bench.fps | Sort-Object | Select-Object -First ([math]::Max(1, [int]($bench.Count * 0.05))) | Measure-Object -Average).Average
    $ueLines = @(
      "GAME-REPORTED FRAMES ($($bench.Count) windows of 2 s)",
      "  FPS                    : avg $($fpsS.avg)  min $($fpsS.min)  max $($fpsS.max)  worst-5%-windows $([math]::Round($worst,1))",
      "  frame time             : avg $([math]::Round(($bench.avg_ms | Measure-Object -Average).Average,1)) ms   worst single frame $([math]::Round(($bench.max_ms | Measure-Object -Maximum).Maximum,1)) ms",
      "  hitches                : >33ms $(($bench.h33 | Measure-Object -Sum).Sum)   >50ms $(($bench.h50 | Measure-Object -Sum).Sum)   >100ms $(($bench.h100 | Measure-Object -Sum).Sum)",
      "  game thread ms         : avg $($gtS.avg)  p95 $($gtS.p95)  max $($gtS.max)",
      "  render thread ms       : avg $($rtS.avg)  p95 $($rtS.p95)  max $($rtS.max)",
      "  GPU ms                 : avg $($gpuS2.avg)  p95 $($gpuS2.p95)  max $($gpuS2.max)   (0 = GPU timing unsupported by the driver)"
    )
  }

  # ---- summary ----------------------------------------------------------------------------------
  $secs = ((Get-Date) - $startTime).TotalSeconds
  $ft = $frameTimes | Where-Object { $_ -gt 0 }
  $ftS = $ft | Sort-Object
  $medianFt = if ($ftS.Count) { $ftS[[int]($ftS.Count / 2)] } else { 0 }
  $p99 = if ($ftS.Count) { $ftS[[math]::Min($ftS.Count - 1, [int]($ftS.Count * 0.99))] } else { 0 }
  $worst1pct = if ($ftS.Count) { $n = [math]::Max(1, [int]($ftS.Count * 0.01)); ($ftS | Select-Object -Last $n | Measure-Object -Average).Average } else { 0 }
  $jank = if ($medianFt) { @($ft | Where-Object { $_ -gt 2 * $medianFt }).Count } else { 0 }
  $stalls = @($ft | Where-Object { $_ -gt 100 }).Count
  $avgFps = if ($ft.Count) { [math]::Round(1000 / ($ft | Measure-Object -Average).Average, 1) } else { $null }
  $low1 = if ($worst1pct) { [math]::Round(1000 / $worst1pct, 1) } else { $null }
  $uahUsed = $startCharge - $endCharge
  $est = [regex]::Match($stats, 'Capacity: (\d+), Computed drain: ([\d\.]+)')
  $uid = [regex]::Match($stats, "(?m)^\s*Uid (u0a\d+): ([\d\.]+) \((.*)\)")
  $drainCaveat = if ($usbNow) { 'USB is connected/charging: charge-counter drain is NOT reliable (use -Wireless).' } else { 'On battery (wireless adb).' }

  $cpuS = Stat ($rows.app_cpu_pct); $sysS = Stat ($rows.sys_cpu_busy_pct); $rssS = Stat ($rows.rss_mb); $pssS = Stat ($rows.pss_mb)
  $bigS = Stat ($rows.big_mhz); $litS = Stat ($rows.little_mhz); $socS = Stat ($rows.soc_c); $gpuS = Stat ($rows.gpu_c); $skinS = Stat ($rows.skin_c); $btS = Stat ($rows.batt_temp_c)
  $lines = @(
    "Phone benchmark: $name   $(Get-Date -Format s)",
    "Device: $model   package: $Package   duration: $([int]$secs)s (warm-up $Warmup s excluded)   brightness: $Brightness",
    "Display refresh period: $(if ($refreshNs) { '{0:N1} Hz ({1:N2} ms)' -f (1e9 / $refreshNs), ($refreshNs / 1e6) } else { 'n/a' })",
    "",
    $ueLines,
    "",
    "CPU (percent of one core; 800 = all 8 cores busy)",
    "  app                    : avg $($cpuS.avg)  p95 $($cpuS.p95)  max $($cpuS.max)",
    "  whole system busy      : avg $($sysS.avg)  max $($sysS.max)",
    "  clocks (MHz)           : little avg $($litS.avg) (max $($litS.max))   big avg $($bigS.avg) (max $($bigS.max))",
    "",
    "MEMORY",
    "  RSS MB                 : avg $($rssS.avg)  max $($rssS.max)",
    "  PSS MB                 : avg $($pssS.avg)  max $($pssS.max)",
    "",
    "THERMAL (C)",
    "  SoC                    : start $($rows[0].soc_c)  avg $($socS.avg)  max $($socS.max)",
    "  GPU zone               : start $($rows[0].gpu_c)  avg $($gpuS.avg)  max $($gpuS.max)",
    "  skin                   : avg $($skinS.avg)  max $($skinS.max)",
    "  battery                : start $($rows[0].batt_temp_c)  max $($btS.max)",
    "",
    "BATTERY ($drainCaveat)",
    "  level                  : $startLevel% -> $endLevel%",
    "  charge counter delta   : $uahUsed uAh over $([int]$secs)s  = $([math]::Round($uahUsed / 1000 / ($secs / 3600), 0)) mA average (positive = drained; resolution is coarse, run >= 10 min)",
    "  Android power estimate : total computed drain $($est.Groups[2].Value) mAh of $($est.Groups[1].Value) mAh capacity",
    "  app UID estimate       : $($uid.Value.Trim())",
    "",
    "Files: samples.csv, benchlog.txt, batterystats.txt, gfxinfo.txt, meminfo.txt, logcat-tail.txt"
  )
  $lines = $lines | ForEach-Object { $_ }
  $lines | Out-File "$out\summary.txt" -Encoding utf8
  $lines | ForEach-Object { Write-Host $_ }
}
finally {
  Restore
  if (-not $Baseline) { }
}
