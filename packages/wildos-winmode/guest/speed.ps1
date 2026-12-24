# Loomra OS Windows mode: Remote Desktop settings for app windows.
#
# Windows caps every Remote Desktop session at 30 frames a second, and
# Windows mode's app windows reach the screen through one. Scrolling and
# dragging inside an app looked sticky next to Loomra OS's own windows. The
# cap only matters while something moves: a still window sends nothing.
#
# The PC's printers, microphone and camera reach Windows apps through the
# same connection when Settings allows them; Windows is told to take them,
# whatever its edition's default.
#
# The session is kept when the last app closes, so the connection and the
# next app don't wait for a new sign-in: the same policies setup.ps1 sets,
# set again here because version 2 of this script (and gpu-driver.ps1)
# recreated the policy key with New-Item -Force, which empties a registry
# key that exists, and that took setup's values out with it. Your own
# Windows (Windows mode on the Windows already on the PC) gets them this
# way too.
#
# Sessions pick this up when they start, so it reaches the open session at
# Windows' next restart.
#
# Run by the host in every Windows mode, new or set up before this existed.

$ErrorActionPreference = 'Stop'

$version = '3'
$key = 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server\WinStations'
$tsp = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows NT\Terminal Services'

# Windows reads this as about 60 frames a second (Microsoft's figure).
New-ItemProperty -Path $key -Name DWMFRAMEINTERVAL -Value 15 -PropertyType DWord -Force | Out-Null

if (-not (Test-Path $tsp)) { New-Item -Path $tsp -Force | Out-Null }
foreach ($n in 'fDisableCpm', 'fDisableAudioCapture', 'fDisableCameraRedir') {
    New-ItemProperty -Path $tsp -Name $n -Value 0 -PropertyType DWord -Force | Out-Null
}
# Five days before a disconnected RemoteApp session signs out (the longest
# the policy offers short of never), no limit on a disconnected or idle one.
New-ItemProperty -Path $tsp -Name RemoteAppLogoffTimeLimit -Value 432000000 -PropertyType DWord -Force | Out-Null
foreach ($n in 'MaxDisconnectionTime', 'MaxIdleTime') {
    New-ItemProperty -Path $tsp -Name $n -Value 0 -PropertyType DWord -Force | Out-Null
}
New-ItemProperty -Path $tsp -Name fAllowUnlistedRemotePrograms -Value 1 -PropertyType DWord -Force | Out-Null
New-ItemProperty -Path $tsp -Name fEnableWddmDriver -Value 0 -PropertyType DWord -Force | Out-Null
Set-Service -Name Spooler -StartupType Automatic -ErrorAction SilentlyContinue
Start-Service -Name Spooler -ErrorAction SilentlyContinue

# Why recent sessions ended, for the host's log: Windows' own reason codes
# (event 40 of the session manager), newest first.
$reasons = @(Get-WinEvent -FilterHashtable @{ LogName = 'Microsoft-Windows-TerminalServices-LocalSessionManager/Operational'; Id = 40 } `
    -MaxEvents 5 -ErrorAction SilentlyContinue | ForEach-Object { $_.Properties[1].Value }) -join ','
"60 frames a second; printers, microphone and camera allowed; sessions kept; recent disconnect reasons: $reasons"
