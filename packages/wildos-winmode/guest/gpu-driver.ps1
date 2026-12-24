# Loomra OS Windows mode: a graphics device for Windows gets its driver, and
# Remote Desktop draws app windows with it.
#
# Windows starts the device on its basic display driver, which can't run it
# (error 10). Windows Update has the maker's driver, but on a 5 Dec test its
# own install reported failure while leaving the package in its download
# folder; installing that package with pnputil worked. So both are tried.
#
# Remote Desktop draws in software unless told to use the hardware, and
# sends windows as full-colour video (AVC444) only when told to prefer it.
# Both reach new sessions, so Windows restarts afterwards.
#
# Run by the host when Windows first holds a graphics device, and again for
# a different one.

$ErrorActionPreference = 'Continue'
$ProgressPreference = 'SilentlyContinue'

$version = '1'
$tsp = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows NT\Terminal Services'
# Created only when missing: New-Item -Force empties a key that exists.
if (-not (Test-Path $tsp)) { New-Item -Path $tsp -Force | Out-Null }
foreach ($n in 'bEnumerateHWBeforeSW', 'AVC444ModePreferred', 'AVCHardwareEncodePreferred') {
    New-ItemProperty -Path $tsp -Name $n -Value 1 -PropertyType DWord -Force | Out-Null
}

function Get-Cards {
    Get-PnpDevice -Class Display -PresentOnly -ErrorAction SilentlyContinue |
        Where-Object { $_.InstanceId -like 'PCI\*' -and $_.InstanceId -notlike 'PCI\VEN_1AF4*' }
}
function Test-Ready {
    $cards = @(Get-Cards)
    $cards.Count -gt 0 -and -not ($cards | Where-Object { $_.Status -ne 'OK' -or $_.FriendlyName -like '*Basic Display*' })
}

if (Test-Ready) { 'already'; exit 0 }

try {
    $session = New-Object -ComObject Microsoft.Update.Session
    $searcher = $session.CreateUpdateSearcher()
    $searcher.ServerSelection = 2
    $found = $searcher.Search("IsInstalled=0 and Type='Driver'")
    $want = New-Object -ComObject Microsoft.Update.UpdateColl
    foreach ($u in $found.Updates) {
        if ($u.Title -match 'Intel|NVIDIA|AMD|Advanced Micro' -and $u.Title -match 'Display|Graphics') { [void]$want.Add($u) }
    }
    if ($want.Count -gt 0) {
        $dl = $session.CreateUpdateDownloader(); $dl.Updates = $want; [void]$dl.Download()
        $in = $session.CreateUpdateInstaller(); $in.Updates = $want; [void]$in.Install()
    }
} catch {
    "Windows Update: $($_.Exception.Message)"
}

if (-not (Test-Ready)) {
    foreach ($card in Get-Cards) {
        if ($card.InstanceId -notmatch '(VEN_[0-9A-F]{4}&DEV_[0-9A-F]{4})') { continue }
        $id = $matches[1]
        Get-ChildItem "$env:windir\SoftwareDistribution\Download" -Recurse -Filter *.inf -ErrorAction SilentlyContinue |
            Where-Object { Select-String -Path $_.FullName -Pattern $id -Quiet -SimpleMatch } |
            ForEach-Object { pnputil /add-driver $_.FullName /install | Out-Null }
    }
    pnputil /scan-devices | Out-Null
    Start-Sleep 10
}

if (Test-Ready) { 'installed' } else { 'no driver' }
