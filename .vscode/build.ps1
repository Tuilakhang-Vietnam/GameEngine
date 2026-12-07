$ErrorActionPreference = 'Stop'

$workspaceRoot = Split-Path -Parent $PSScriptRoot
$compiler = Join-Path $env:USERPROFILE 'mingw64\bin\g++.exe'
$resourceCompiler = Join-Path $env:USERPROFILE 'mingw64\bin\windres.exe'
$outputDirectory = Join-Path $workspaceRoot 'build'
$objectDirectory = Join-Path $outputDirectory 'obj'
$outputFile = Join-Path $outputDirectory 'GameEngine.exe'

if (-not (Test-Path -LiteralPath $compiler -PathType Leaf)) {
    throw "g++ was not found at '$compiler'. Install MinGW-w64 or update compilerPath in .vscode\c_cpp_properties.json."
}
if (-not (Test-Path -LiteralPath $resourceCompiler -PathType Leaf)) {
    throw "windres was not found at '$resourceCompiler'. Install MinGW-w64 or update the build script."
}

$sources = @(
    Get-ChildItem -LiteralPath $workspaceRoot -Filter '*.cpp' -File -Recurse |
        Where-Object { $_.FullName -notmatch '[\\/](\.git|\.vscode|build|bin)[\\/]' } |
        Sort-Object -Property FullName
)

if ($sources.Count -eq 0) {
    throw "No .cpp files were found under '$workspaceRoot'. Add at least one source file before building."
}

New-Item -ItemType Directory -Path $outputDirectory -Force | Out-Null
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null

$generatedDirectory = Join-Path $outputDirectory 'generated'
New-Item -ItemType Directory -Path $generatedDirectory -Force | Out-Null
$manifestFile = Join-Path $generatedDirectory 'EmbeddedAssetsManifest.h'
$resourceFile = Join-Path $generatedDirectory 'EmbeddedAssets.rc'
$resourceObject = Join-Path $objectDirectory 'EmbeddedAssets.res.o'

function Write-GeneratedFile([string]$path, [string[]]$lines) {
    $content = ($lines -join "`r`n") + "`r`n"
    if ((Test-Path -LiteralPath $path -PathType Leaf) -and
        [System.IO.File]::ReadAllText($path) -ceq $content) {
        return
    }
    [System.IO.File]::WriteAllText($path, $content)
}

$embeddedFiles = @(
    Get-ChildItem -LiteralPath (Join-Path $workspaceRoot 'assets') -File -Recurse
    Get-ChildItem -LiteralPath (Join-Path $workspaceRoot 'src\lua') -File -Recurse
) | Sort-Object -Property FullName

$manifestLines = @(
    '#pragma once'
    ''
    'namespace ge'
    '{'
    'struct EmbeddedAsset'
    '{'
    '    int resourceId;'
    '    const char *path;'
    '};'
    ''
    'inline constexpr EmbeddedAsset embeddedAssets[] ='
    '{'
)
$resourceLines = @()
$resourceId = 1000
foreach ($file in $embeddedFiles) {
    $relativePath = $file.FullName.Substring($workspaceRoot.Length).TrimStart('\', '/') -replace '\\', '/'
    $resourcePath = $file.FullName -replace '\\', '/'
    $manifestLines += "    { $resourceId, `"$relativePath`" },"
    $resourceLines += "$resourceId RCDATA `"$resourcePath`""
    $resourceId++
}
$manifestLines += @('};', '}')
Write-GeneratedFile $manifestFile $manifestLines
Write-GeneratedFile $resourceFile $resourceLines

if (-not (Test-Path -LiteralPath $resourceObject -PathType Leaf) -or
    (Get-Item -LiteralPath $resourceFile).LastWriteTimeUtc -gt
        (Get-Item -LiteralPath $resourceObject).LastWriteTimeUtc) {
    Write-Host 'Embedding assets and Luau scripts'
    & $resourceCompiler '--input' $resourceFile '--output' $resourceObject '--output-format' 'coff'
    if ($LASTEXITCODE -ne 0) {
        throw "windres failed with exit code $LASTEXITCODE."
    }
}

function Test-HeadersChanged([string]$objectFile) {
    $dependencyFile = [System.IO.Path]::ChangeExtension($objectFile, '.d')
    if (-not (Test-Path -LiteralPath $dependencyFile -PathType Leaf)) { return $true }
    $objectTime = (Get-Item -LiteralPath $objectFile).LastWriteTimeUtc
    $content = (Get-Content -LiteralPath $dependencyFile -Raw) -replace '\\\r?\n', ' '
    $paths = $content.Substring($content.IndexOf(': ') + 2) -split '(?<!\\)\s+' |
        Where-Object { $_ } |
        ForEach-Object { $_ -replace '\\ ', ' ' }
    foreach ($path in $paths) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $true }
        if ((Get-Item -LiteralPath $path).LastWriteTimeUtc -gt $objectTime) { return $true }
    }
    return $false
}

$objectFiles = New-Object 'System.Collections.Generic.List[string]'
$changedSources = New-Object 'System.Collections.Generic.List[object]'

foreach ($source in $sources) {
    $relativePath = $source.FullName.Substring($workspaceRoot.Length).TrimStart('\', '/')
    $relativeObjectPath = [System.IO.Path]::ChangeExtension($relativePath, '.o')
    $objectFile = Join-Path $objectDirectory $relativeObjectPath
    [void]$objectFiles.Add($objectFile)

    $objectDirectoryForSource = Split-Path -Parent $objectFile
    New-Item -ItemType Directory -Path $objectDirectoryForSource -Force | Out-Null

    $needsBuild = -not (Test-Path -LiteralPath $objectFile -PathType Leaf) -or
        $source.LastWriteTimeUtc -gt (Get-Item -LiteralPath $objectFile).LastWriteTimeUtc -or
        (Test-HeadersChanged $objectFile)

    if ($needsBuild) {
        [void]$changedSources.Add([pscustomobject]@{
            Source = $source.FullName
            Object = $objectFile
        })
    }
}

$expectedObjectFiles = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)
foreach ($objectFile in $objectFiles) {
    [void]$expectedObjectFiles.Add($objectFile)
}
[void]$expectedObjectFiles.Add($resourceObject)

Get-ChildItem -LiteralPath $objectDirectory -Filter '*.o' -File -Recurse |
    Where-Object { -not $expectedObjectFiles.Contains($_.FullName) } |
    ForEach-Object {
        Remove-Item -LiteralPath $_.FullName -Force
        $staleDependency = [System.IO.Path]::ChangeExtension($_.FullName, '.d')
        if (Test-Path -LiteralPath $staleDependency -PathType Leaf) {
            Remove-Item -LiteralPath $staleDependency -Force
        }
    }

$arguments = @(
    '-std=c++17'
    '-O2'
    '-DNDEBUG'
    '-Wall'
    '-Wextra'
    '-mwindows'
    "-I$workspaceRoot"
    "-I$(Join-Path $workspaceRoot 'include')"
    "-I$generatedDirectory"
)

foreach ($changedSource in $changedSources) {
    $relativeSource = $changedSource.Source.Substring($workspaceRoot.Length).TrimStart('\', '/')
    Write-Host "Compiling $relativeSource"
    $compileArguments = $arguments + @(
        '-MMD'
        '-c'
        $changedSource.Source
        '-o'
        $changedSource.Object
    )
    & $compiler @compileArguments
    if ($LASTEXITCODE -ne 0) {
        throw "g++ failed to compile '$($changedSource.Source)' with exit code $LASTEXITCODE."
    }
}

$needsLink = -not (Test-Path -LiteralPath $outputFile -PathType Leaf) -or
    $changedSources.Count -gt 0 -or
    (Get-Item -LiteralPath $resourceObject).LastWriteTimeUtc -gt
        (Get-Item -LiteralPath $outputFile).LastWriteTimeUtc

if (-not $needsLink) {
    $newestObjectTime = (
        $objectFiles |
            ForEach-Object { if (Test-Path -LiteralPath $_ -PathType Leaf) { (Get-Item -LiteralPath $_).LastWriteTimeUtc } } |
            Measure-Object -Maximum
    ).Maximum

    $needsLink = $newestObjectTime -gt (Get-Item -LiteralPath $outputFile).LastWriteTimeUtc
}

if (-not $needsLink) {
    Write-Host "Build is up to date: $outputFile"
    return
}

$linkArguments = $arguments + @(
    @($objectFiles | ForEach-Object { $_ })
    $resourceObject
    '-L'
    (Join-Path $workspaceRoot 'lib')
    '-o'
    $outputFile
    '-lraylib'
    '-lopengl32'
    '-lgdi32'
    '-lwinmm'
    '-static'
    '-static-libgcc'
    '-static-libstdc++'
)

Write-Host "Linking $($objectFiles.Count) object file(s) -> $outputFile"
& $compiler @linkArguments
if ($LASTEXITCODE -ne 0) {
    throw "g++ failed with exit code $LASTEXITCODE."
}
