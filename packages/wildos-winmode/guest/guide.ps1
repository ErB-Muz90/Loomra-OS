# Loomra OS Windows mode: "Loomra OS guide" on the Windows desktop.
#
# The full Windows desktop (Settings, Windows mode, Troubleshooting) is
# where people end up when something needs Windows itself, and nothing
# there said how Windows mode works: its shortcuts, Report a problem, what
# to try when a program won't open (issue 290). The shortcut opens the help
# centre's Windows mode quick guide in Windows' own language. It opens in
# Edge because Edge comes up in front, on that desktop; a page in Loomra OS's
# browser would open behind it. A live page rather than a file here, so it
# keeps up with Windows mode. Offline, Edge says it can't reach the page.
#
# On the Public desktop, because the account's own Desktop is the shared
# Loomra OS folder: a shortcut there would land on the Loomra OS desktop too.
# Made once: deleted, it stays deleted, and a newer version of this script
# only refreshes one that is still there.
#
# Edge's first-run pages (sign in, import, personalise) are skipped, so the
# guide, or any link opened in Windows, goes straight to the page.
#
# Run by the host in every Windows mode set up by Loomra OS. Your own Windows
# (Windows mode on the Windows already on the PC) is left as it is.

$ErrorActionPreference = 'Stop'

$version = '1'
$state = 'C:\ProgramData\WildOS'
$marker = "$state\guide-shortcut"

$edge = 'HKLM:\SOFTWARE\Policies\Microsoft\Edge'
if (-not (Test-Path $edge)) { New-Item -Path $edge -Force | Out-Null }
New-ItemProperty -Path $edge -Name HideFirstRunExperience -Value 1 -PropertyType DWord -Force | Out-Null

# The help centre's languages, by folder; English is at the top level.
$byCulture = @{ 'pt-BR' = 'pt-br'; 'zh-CN' = 'zh-cn'; 'zh-SG' = 'zh-cn'; 'zh-TW' = 'zh-tw'; 'zh-HK' = 'zh-tw'; 'zh-MO' = 'zh-tw' }
$byLanguage = 'de', 'fr', 'es', 'it', 'pt', 'nl', 'pl', 'cs', 'sv', 'ro', 'hu', 'el', 'uk', 'ru', 'tr', 'ja', 'ko', 'id', 'vi', 'hi', 'ar'
$ui = [Globalization.CultureInfo]::InstalledUICulture
$folder = $byCulture[$ui.Name]
if (-not $folder -and $byLanguage -contains $ui.TwoLetterISOLanguageName) { $folder = $ui.TwoLetterISOLanguageName }
$url = 'https://help.wildos.io/' + $(if ($folder) { "$folder/" } else { '' }) + 'windows-mode/guide/'

$desktop = [Environment]::GetFolderPath('CommonDesktopDirectory')
$link = Join-Path $desktop 'Loomra OS guide.url'
if ((Test-Path $marker) -and -not (Test-Path $link)) {
    'guide removed by its owner, left so'
    return
}
New-Item -ItemType Directory -Force -Path $state | Out-Null
$shell32 = "$env:SystemRoot\System32\shell32.dll"
Set-Content -Encoding ASCII -Path $link -Value @(
    '[InternetShortcut]'
    "URL=$url"
    "IconFile=$shell32"
    'IconIndex=23'
)
Set-Content -Encoding ASCII -Path $marker -Value $version
"guide on the desktop: $url"
