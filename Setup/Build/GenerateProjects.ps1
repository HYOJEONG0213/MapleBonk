#requires -Version 5.1
$ErrorActionPreference = 'Stop'
$engineRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$solution = Join-Path $engineRoot 'Kurisu.slnx'
$temporaryDrive = $null

# The Autodesk FBX SDK license does not allow redistributing the SDK itself,
# so its import libraries and DLLs are not in the repository. Copy them from
# a local SDK install, and offer to download Autodesk's installer if none.
$FbxSdkVersion = '2020.3.11'
$FbxSdkInstallerUrl = 'https://damassets.autodesk.net/content/dam/autodesk/www/files/fbx2020311_fbxsdk_vs2022_win.exe'
$FbxSdkDownloadPage = 'https://aps.autodesk.com/developer/overview/fbx-sdk'
$FbxSdkFiles = @(
    'include\fbxsdk.h',
    'lib\x64\debug\libfbxsdk.lib',
    'lib\x64\debug\libfbxsdk.dll',
    'lib\x64\release\libfbxsdk.lib',
    'lib\x64\release\libfbxsdk.dll'
)

function Test-FbxSdkFiles([string]$Root) {
    foreach ($file in $FbxSdkFiles) {
        if (-not (Test-Path -LiteralPath (Join-Path $Root $file) -PathType Leaf)) {
            return $false
        }
    }
    return $true
}

function Find-FbxSdkInstall {
    $candidates = @()
    if ($env:FBX_SDK_ROOT) { $candidates += $env:FBX_SDK_ROOT }
    foreach ($programFiles in @($env:ProgramFiles, ${env:ProgramW6432}) | Select-Object -Unique) {
        if ($programFiles) {
            $candidates += Join-Path $programFiles "Autodesk\FBX\FBX SDK\$FbxSdkVersion"
        }
    }
    foreach ($candidate in $candidates) {
        if (Test-FbxSdkFiles $candidate) { return $candidate }
    }
    return $null
}

function Install-FbxSdk {
    Write-Host ''
    Write-Host "Autodesk FBX SDK $FbxSdkVersion (VS2022) is not installed."
    Write-Host 'The editor FBX importer needs it, and its license does not allow'
    Write-Host 'shipping it in this repository.'
    Write-Host "Installer: $FbxSdkInstallerUrl"
    if (-not [Environment]::UserInteractive) {
        throw "Install FBX SDK $FbxSdkVersion from $FbxSdkDownloadPage and run SlnGenerator again."
    }
    $answer = Read-Host 'Download and run the official Autodesk installer now? (Y/N)'
    if ($answer -notmatch '^[Yy]') {
        throw "Install FBX SDK $FbxSdkVersion from $FbxSdkDownloadPage and run SlnGenerator again."
    }

    $installer = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetFileName($FbxSdkInstallerUrl))
    Write-Host 'Downloading (about 115 MB)...'
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $previousProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    try {
        Invoke-WebRequest -Uri $FbxSdkInstallerUrl -OutFile $installer -UseBasicParsing
    }
    finally {
        $ProgressPreference = $previousProgress
    }

    $signature = Get-AuthenticodeSignature -LiteralPath $installer
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'Autodesk') {
        Remove-Item -LiteralPath $installer -Force
        throw "The downloaded FBX SDK installer is not validly signed by Autodesk ($($signature.Status))."
    }

    Write-Host 'Running the Autodesk installer. Review the license and finish the setup.'
    Write-Host "Keep the default install folder (Program Files\Autodesk\FBX\FBX SDK\$FbxSdkVersion)."
    try {
        $process = Start-Process -FilePath $installer -Wait -PassThru
        if ($process.ExitCode -ne 0) {
            throw "The FBX SDK installer exited with code $($process.ExitCode)."
        }
    }
    finally {
        Remove-Item -LiteralPath $installer -Force -ErrorAction SilentlyContinue
    }
}

function Initialize-FbxSdk {
    $fbxRoot = Join-Path $engineRoot 'Source\ThirdParty\FBX'
    if (Test-FbxSdkFiles $fbxRoot) { return }

    $sdkRoot = Find-FbxSdkInstall
    if (-not $sdkRoot) {
        Install-FbxSdk
        $sdkRoot = Find-FbxSdkInstall
        if (-not $sdkRoot) {
            throw "FBX SDK $FbxSdkVersion was not found after installing. Install it to the default folder or set FBX_SDK_ROOT."
        }
    }

    Write-Host "Copying FBX SDK files from $sdkRoot"
    foreach ($file in $FbxSdkFiles) {
        $target = Join-Path $fbxRoot $file
        if (Test-Path -LiteralPath $target -PathType Leaf) { continue }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath (Join-Path $sdkRoot $file) -Destination $target
    }
    # The repository keeps the headers; restore the whole folder only if it is missing.
    $includeRoot = Join-Path $fbxRoot 'include'
    if (-not (Test-Path -LiteralPath (Join-Path $includeRoot 'fbxsdk') -PathType Container)) {
        Copy-Item -Path (Join-Path $sdkRoot 'include\*') -Destination $includeRoot -Recurse -Force
    }
}

try {
    Initialize-FbxSdk

    # Generate through an ASCII drive alias, then keep generated paths relative.
    $temporaryDrive = 90..68 |
        ForEach-Object { '{0}:' -f [char]$_ } |
        Where-Object {
            [IO.Directory]::GetLogicalDrives() -notcontains "$_\"
        } |
        Select-Object -First 1

    if (-not $temporaryDrive) {
        throw 'No free drive letter is available.'
    }

    & subst.exe $temporaryDrive $engineRoot
    if ($LASTEXITCODE -ne 0) {
        $temporaryDrive = $null
        throw 'Could not create the temporary project path.'
    }

    Push-Location -LiteralPath "$temporaryDrive\"
    try {
        $premake = "$temporaryDrive\Setup\Build\premake5.exe"
        & $premake --file=Setup/Build/premake5.lua vs2026

        if ($LASTEXITCODE -ne 0) {
            throw "Premake failed: $LASTEXITCODE"
        }
    }
    finally {
        Pop-Location
    }

    $projectDirectory = Join-Path $engineRoot 'Build\Projects'
    $encoding = [Text.UTF8Encoding]::new($false)

    Get-ChildItem -LiteralPath $projectDirectory `
        -Filter '*.vcxproj*' -File | ForEach-Object {
        $content = [IO.File]::ReadAllText($_.FullName)
        $content = $content.Replace(
            "$temporaryDrive\", '$(ProjectDir)..\..\')
        $content = $content.Replace(
            "$temporaryDrive/", '$(ProjectDir)../../')
        # Premake also emits the drive root without a trailing separator.
        $content = $content.Replace($temporaryDrive, '$(ProjectDir)..\..')
        if ($content.Contains($temporaryDrive)) {
            throw "Temporary drive reference remains in $($_.Name)."
        }
        [IO.File]::WriteAllText(
            $_.FullName, $content, $encoding)
    }

    if (-not (Test-Path -LiteralPath $solution -PathType Leaf)) {
        throw "Solution was not generated: $solution"
    }

    # Solution paths are relative to the repository, not to ProjectDir.
    $solutionContent = [IO.File]::ReadAllText($solution)
    $solutionContent = $solutionContent.Replace("$temporaryDrive\", '')
    $solutionContent = $solutionContent.Replace("$temporaryDrive/", '')
    [IO.File]::WriteAllText($solution, $solutionContent, $encoding)

    [xml]$solutionDocument = $solutionContent
    $projectReferences = $solutionDocument.SelectNodes(
        '//Project/@Path | //BuildDependency/@Project')
    foreach ($projectReference in $projectReferences) {
        $projectPath = Join-Path $engineRoot $projectReference.Value
        if (-not (Test-Path -LiteralPath $projectPath -PathType Leaf)) {
            throw "Solution references a missing project: $projectPath"
        }
    }
    Write-Host "Solution: $solution"
    Write-Host 'Open the root Kurisu.slnx in Visual Studio. Project files are under Build\Projects.'
    exit 0
}
catch {
    [Console]::Error.WriteLine("Project generation failed: $($_.Exception.Message)")
    exit 1
}
finally {
    if ($temporaryDrive) { & subst.exe $temporaryDrive /D }
}
