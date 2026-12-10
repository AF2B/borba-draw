<#
  Checks a BorbaDraw .msi before it ships: the folder it was built from holds what the program
  loads before its first window (the Qt libraries, the Qt platform plugin and the Visual C++
  runtime), the installer puts every file of that folder beside borbadraw.exe, and its tables
  hold what an update started from BorbaDraw relies on. Run by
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

# The first column of each row a query of the installer's database returns. The Windows
# Installer automation interface is late bound: its members are reached through InvokeMember.
function Get-InstallerRows([string] $path, [string] $query) {
    $msi = New-Object -ComObject WindowsInstaller.Installer
    $database = $msi.GetType().InvokeMember('OpenDatabase', 'InvokeMethod', $null, $msi, @($path, 0))
    $view = $database.GetType().InvokeMember('OpenView', 'InvokeMethod', $null, $database, @($query))
    $view.GetType().InvokeMember('Execute', 'InvokeMethod', $null, $view, $null) | Out-Null
    $rows = @()
    while ($true) {
        $record = $view.GetType().InvokeMember('Fetch', 'InvokeMethod', $null, $view, $null)
        if ($null -eq $record) { break }
        $rows += $record.GetType().InvokeMember('StringData', 'GetProperty', $null, $record, @(1))
    }
    $view.GetType().InvokeMember('Close', 'InvokeMethod', $null, $view, $null) | Out-Null
    return ,$rows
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

    # An update started from BorbaDraw: the installer does not open BorbaDraw itself (it would
    # start out of sight), goes to the folder BorbaDraw runs from, and remembers it.
    $relaunch = Get-InstallerRows $installerPath "SELECT Action FROM InstallExecuteSequence WHERE Action = 'LaunchBorbaDraw'"
    if ($relaunch.Count -gt 0) {
        Write-Error "$Installer opens BorbaDraw from the installation itself"
    }
    $secure = (Get-InstallerRows $installerPath "SELECT Value FROM Property WHERE Property = 'SecureCustomProperties'") -join ';'
    foreach ($property in @('INSTALLFOLDER', 'LAUNCHAFTERINSTALL')) {
        if (($secure -split ';') -notcontains $property) {
            Write-Error "$Installer does not take $property from BorbaDraw"
        }
    }
    $remembered = Get-InstallerRows $installerPath "SELECT Property FROM AppSearch WHERE Property = 'INSTALLFOLDER'"
    if ($remembered.Count -eq 0) {
        Write-Error "$Installer does not remember its folder"
    }
    Write-Output "$Installer updates in place and leaves opening BorbaDraw again to BorbaDraw"
}
finally {
    Remove-Item -LiteralPath $image -Recurse -Force -ErrorAction SilentlyContinue
}
