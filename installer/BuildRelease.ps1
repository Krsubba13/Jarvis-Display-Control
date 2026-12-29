#requires -Version 5.1
# Релиз x64. Компиляторы нужны только на сборочном компьютере.
[CmdletBinding()]
param(
    [string]$IsccPath,
    [ValidatePattern('^[0-9A-Fa-f]{40}$')][string]$CertificateThumbprint,
    [uri]$TimestampUrl,
    [switch]$SelfSignedPreview
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if ($SelfSignedPreview) {
    if (!$CertificateThumbprint) {throw 'Specify a preview signing certificate'}
    . "$PSScriptRoot\VerifyPreview.ps1"
}
$root=Split-Path -Parent $PSScriptRoot
$work=Join-Path $PSScriptRoot 'work'
$dist=Join-Path $root 'dist'
$version=(Get-Content -LiteralPath (Join-Path $PSScriptRoot 'version.txt') -Raw).Trim()
if ($version -notmatch '^(0|[1-9]\d{0,4})\.(0|[1-9]\d{0,4})\.(0|[1-9]\d{0,4})$' -or
    ($version.Split('.') | Where-Object {[int]$_ -gt 65535})) { throw 'Нужна версия X.Y.Z с компонентами 0–65535' }
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) {throw 'Не найдены компиляторы Visual C++ x64'}
if (!$IsccPath) {
    $paths=@("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
        (Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Inno Setup 6\ISCC.exe'))
    $IsccPath=$paths | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
}
if (!$IsccPath -or !(Test-Path -LiteralPath $IsccPath)) {throw 'Укажите путь к ISCC.exe параметром -IsccPath'}
if ($CertificateThumbprint -and (!$TimestampUrl -or !$TimestampUrl.IsAbsoluteUri -or
    $TimestampUrl.AbsoluteUri -notmatch '^https?://[A-Za-z0-9._:/-]+$')) {throw 'Укажите URL сервера меток времени RFC 3161'}
foreach ($folder in $work,$dist) { [void][IO.Directory]::CreateDirectory($folder) }
if (!(Test-Path -LiteralPath (Join-Path $PSScriptRoot 'Jarvis.ico'))) { & "$PSScriptRoot\MakeIcon.ps1" }

# Один источник версии питает ресурсы PE, мастер установки и запись удаления.
$apps=@{JarvisDisplayControl='Jarvis Display Control';LGWebOSGateway='Jarvis LG webOS Gateway'}
foreach ($app in $apps.Keys) {
    $dir=Join-Path $work $app
    [void][IO.Directory]::CreateDirectory($dir)
    $headers=@(
        ('#define FILE_NUMBERS '+$version.Replace('.',',')+',0'),
        ('#define RELEASE_TEXT "'+$version+'"'),
        ('#define APP_TITLE "'+$apps[$app]+'"'),
        ('#define APP_FILENAME "'+$app+'.exe"')
    )
    Set-Content -LiteralPath "$dir\release.h" -Value $headers -Encoding ascii
}
& "$PSScriptRoot\CompileRelease.cmd" $vs
if ($LASTEXITCODE) {throw "Ошибка сборки MSVC $LASTEXITCODE"}
$arguments=@('/Qp',"/DReleaseVersion=$version","/O$work")
if ($CertificateThumbprint) {
    # Закрытый ключ остаётся в личном хранилище сертификатов Windows.
    $tool=Get-Content "$work\signtool-path.txt" -First 1
    if (!$tool) {throw 'SignTool не найден'}
    $sign=@('sign','/sha1',$CertificateThumbprint,'/fd','SHA256','/tr',$TimestampUrl.AbsoluteUri,'/td','SHA256')
    $arguments+='/DEnableSigning'
    $arguments+=('/SJarvisSign=$q'+$tool+'$q '+($sign -join ' ')+' $f')
}
foreach ($app in $apps.Keys) {
    $binary=Join-Path $work "$app.exe"
    if ((Get-Item $binary).VersionInfo.ProductVersion -ne $version) {throw "Неверная версия $app"}
    if (Select-String -Path "$work\$app.imports" -Pattern '(?i)\b(VCRUNTIME|MSVCP|CONCRT|VCOMP)\d+.*\.dll' -Quiet) {
        throw "Обнаружена динамическая зависимость Visual C++ в $app"
    }
    if ($CertificateThumbprint) {
        & $tool @sign $binary
        if ($LASTEXITCODE) {throw "SignTool failed: $app"}
        if ($SelfSignedPreview) {Test-JarvisPreviewSignature $binary $CertificateThumbprint}
        elseif ((Get-AuthenticodeSignature $binary).Status -ne 'Valid') {throw "Ошибка подписи $app"}
    }
}
$arguments+=Join-Path $PSScriptRoot 'JarvisDisplayControl.iss'
& $IsccPath @arguments
if ($LASTEXITCODE) {throw "Ошибка Inno Setup $LASTEXITCODE"}
$name='JarvisDisplayControl_Setup.exe'
$setup=Join-Path $work $name
if ($SelfSignedPreview) {Test-JarvisPreviewSignature $setup $CertificateThumbprint}
elseif ($CertificateThumbprint -and (Get-AuthenticodeSignature $setup).Status -ne 'Valid') {throw 'Неверная подпись установщика'}
# Публикуем только прошедший сборку файл. Хеш вычисляется после подписи.
Copy-Item -LiteralPath $setup -Destination $dist -Force
$artifact=Get-Item (Join-Path $dist $name)
$hash=(Get-FileHash -LiteralPath $artifact.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath ($artifact.FullName+'.sha256') -Value "$hash  $name" -Encoding ascii
[pscustomobject]@{Version=$version;Path=$artifact.FullName;Bytes=$artifact.Length;SHA256=$hash}

# Для GitHub Release готовим отдельную пару файлов. Сохраняем прежние имена
# для локальной установки и существующих сценариев сопровождения.
$releaseName="JarvisDisplayControl_Setup_v$($version)_x64.exe"
Copy-Item -LiteralPath $artifact.FullName -Destination (Join-Path $dist $releaseName) -Force
Set-Content -LiteralPath (Join-Path $dist 'SHA256SUMS.txt') -Value "$hash  $releaseName" -Encoding ascii
