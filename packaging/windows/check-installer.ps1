<#
  Checks a BorbaDraw .msi before it ships: the folder it was built from holds what the program
  loads before its first window (the Qt libraries, the Qt platform plugin and the Visual C++
  runtime), and the installer puts every file of that folder beside borbadraw.exe. Run by
  `make installer-windows`; Windows PowerShell 5.1 or later.

  -Installer  the .msi to check
  -App        the folder the .msi was built from (dist\BorbaDraw)
#>
param(
    [Parameter(Mandatory = $true)] [string] $Installer,
    [Parameter(Mandatory = $true)] [string] $App
)

$ErrorActionPreference = 'Stop'

# Without any of these Windows refuses to start borbadraw.exe, or Qt finds no way to draw a window.
$required = @(
    'borbadraw.exe',
    'Qt6Core.dll',
    'Qt6Gui.dll',
    'Qt6Widgets.dll',
    'Qt6Svg.dll',
    'Qt6Network.dll',
    'platforms\qwindows.dll',
    'vcruntime140.dll',
    'vcruntime140_1.dll',
    'msvcp140.dll'
)

# The files under a folder, as paths relative to it, lower case and sorted.
function Get-RelativeFiles([string] $root) {
    $prefix = $root.TrimEnd('\').Length + 1
    Get-ChildItem -LiteralPath $root -Recurse -File |
        ForEach-Object { $_.FullName.Substring($prefix).ToLowerInvariant() } |
        Sort-Object
}

$appRoot = (Resolve-Path -LiteralPath $App).Path
$installerPath = (Resolve-Path -LiteralPath $Installer).Path

$lacking = @($required | Where-Object { -not (Test-Path -LiteralPath (Join-Path $appRoot $_)) })
if ($lacking.Count -gt 0) {
    Write-Error "$App lacks: $($lacking -join ', ')"
}

# An administrative install lays the installer's files out in a folder without installing them.
$image = Join-Path ([IO.Path]::GetTempPath()) ('borbadraw-msi-' + [guid]::NewGuid())
try {
    $arguments = @('/a', "`"$installerPath`"", '/qn', "TARGETDIR=`"$image`"")
    $layout = Start-Process -FilePath msiexec.exe -ArgumentList $arguments -Wait -PassThru
    if ($layout.ExitCode -ne 0) {
        Write-Error "msiexec /a $Installer exited with $($layout.ExitCode)"
    }

    $program = Get-ChildItem -LiteralPath $image -Recurse -File -Filter 'borbadraw.exe' |
        Select-Object -First 1
    if ($null -eq $program) {
        Write-Error "$Installer installs no borbadraw.exe"
    }

    $expected = @(Get-RelativeFiles $appRoot)
    $installed = @(Get-RelativeFiles $program.DirectoryName)
    $missing = @($expected | Where-Object { $installed -notcontains $_ })
    if ($missing.Count -gt 0) {
        Write-Error "$Installer does not install: $($missing -join ', ')"
    }

    Write-Output "$Installer installs all $($expected.Count) files of $App"
}
finally {
    Remove-Item -LiteralPath $image -Recurse -Force -ErrorAction SilentlyContinue
}
