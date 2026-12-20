param(
 [string]$Version='0.3.0',
 [string]$BuildDirectory='out/build/release',
 [string]$VendorDirectory='',
 [string]$OutputDirectory='dist'
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
function Absolute([string]$path){if([IO.Path]::IsPathRooted($path)){return [IO.Path]::GetFullPath($path)};return [IO.Path]::GetFullPath((Join-Path $root $path))}
$build=Absolute $BuildDirectory
$vendor=if($VendorDirectory){Absolute $VendorDirectory}else{Join-Path $build '_deps/dxc-src'}
$output=Absolute $OutputDirectory
if($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+(?:-[A-Za-z0-9.-]+)?$'){throw 'Invalid version'}
$name='ReBNout-1-v'+$Version+'-win64'
$stage=Join-Path $output $name
$zip=Join-Path $output ($name+'.zip')
if((Test-Path -LiteralPath $stage)-or(Test-Path -LiteralPath $zip)){throw 'Destination already exists; choose a fresh version/output directory.'}
function Require([string]$path) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw ('Missing release input: '+$path) }
    $item = Get-Item -LiteralPath $path -Force
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw ('Linked release input: '+$path) }
    for ($parent = $item.Directory; $null -ne $parent; $parent = $parent.Parent) {
        if ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw ('Linked input directory: '+$parent.Name) }
    }
}
foreach($file in @('Burnout2.exe','dxcompiler.dll','dxil.dll','compiler\clang.exe','compiler\lld-link.exe','compiler\xbe_recomp.exe','compiler\Burnout2.lib','compiler\LLVM-LICENSE.txt')){Require (Join-Path $build $file)}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
Require $vswhere
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(-not $vs){throw 'Visual Studio C++ runtime redistributables not found'}
$crt=Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT') -Directory | Where-Object {Test-Path -LiteralPath (Join-Path $_.FullName 'vcruntime140.dll')} | Sort-Object FullName | Select-Object -Last 1
if(-not $crt){throw 'Visual C++ x64 CRT directory not found'}
New-Item -ItemType Directory -Path $stage,(Join-Path $stage 'compiler'),(Join-Path $stage 'assets'),(Join-Path $stage 'licenses') -Force | Out-Null
foreach($file in @('Burnout2.exe','dxcompiler.dll','dxil.dll')){Copy-Item -LiteralPath (Join-Path $build $file) -Destination (Join-Path $stage $file)}
# Deliberate allowlist. Burnout2.dll and compiler/work are game-derived and never copied.
foreach($file in @('clang.exe','lld-link.exe','xbe_recomp.exe','Burnout2.lib','LLVM-LICENSE.txt')){Copy-Item -LiteralPath (Join-Path $build ('compiler\'+$file)) -Destination (Join-Path $stage ('compiler\'+$file))}
# Copy only the compiler inputs used on first launch, even in a reused build folder.
$compilerInputs = @('config\game.toml','include\cpu\x86_context.h','include\cpu\x86_ops.h')
$compilerInputs += foreach ($header in 'cmath','cstdint','cstring','limits','type_traits') { 'include\freestanding\'+$header }
$compilerInputs += foreach ($xdk in '4831','5344','5659','5849') { 'xdk\'+$xdk+'\layout.toml' }
foreach ($inputFile in $compilerInputs) {
    $source = Join-Path $build ('compiler\'+$inputFile)
    $target = Join-Path $stage ('compiler\'+$inputFile)
    Require $source
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
    Copy-Item -LiteralPath $source -Destination $target
}
foreach($file in @('msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll')){Require (Join-Path $crt.FullName $file);Copy-Item -LiteralPath (Join-Path $crt.FullName $file) -Destination $stage;Copy-Item -LiteralPath (Join-Path $crt.FullName $file) -Destination (Join-Path $stage 'compiler')}
foreach($file in @('LICENSE-LLVM.txt','LICENSE-MIT.txt','LICENSE-MS.txt')){Require (Join-Path $vendor $file);Copy-Item -LiteralPath (Join-Path $vendor $file) -Destination (Join-Path $stage ('licenses\DXC-'+$file))}
foreach($file in @('README.md','NOTICE.md','LICENSE','sdk\LICENSE','sdk\THIRD_PARTY.txt','release\settings.toml','docs\BUILD.md')){Require (Join-Path $root $file)}
foreach($file in @('README.md','NOTICE.md')){Copy-Item -LiteralPath (Join-Path $root $file) -Destination $stage}
New-Item -ItemType Directory -Path (Join-Path $stage 'docs') | Out-Null
foreach ($doc in Get-ChildItem -LiteralPath (Join-Path $root 'docs') -File -Filter '*.md') {
    Require $doc.FullName
    Copy-Item -LiteralPath $doc.FullName -Destination (Join-Path $stage 'docs')
}
Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination (Join-Path $stage 'LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $root 'sdk\LICENSE') -Destination (Join-Path $stage 'licenses\XboxXBERecomp-MIT.txt')
Copy-Item -LiteralPath (Join-Path $root 'sdk\THIRD_PARTY.txt') -Destination $stage
Copy-Item -LiteralPath (Join-Path $root 'release\settings.toml') -Destination $stage
'Coloca aqui a tua copia europeia do jogo em formato XISO (.iso) ou default.xbe com todas as pastas do disco. O jogo nao esta incluido.' | Set-Content -LiteralPath (Join-Path $stage 'assets\LEIA-ME.txt') -Encoding UTF8
[ordered]@{project='ReBNout 1';version=$Version;platform='Windows x64';game_included=$false;game_code_included=$false;game_dll_generated_on_first_run=$true;fps_limit=60;frame_interpolation=$false;renderer='d3d12';visual_style='remaster';original_style_available=$true} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $stage 'release-info.json') -Encoding UTF8
python (Join-Path $PSScriptRoot 'verify-distribution.py') $stage --kind release
if($LASTEXITCODE -ne 0){throw 'Release audit failed'}
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -CompressionLevel Optimal
python (Join-Path $PSScriptRoot 'verify-distribution.py') $zip --kind release
if($LASTEXITCODE -ne 0){throw 'ZIP audit failed'}
$hash=(Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
($hash+'  '+[IO.Path]::GetFileName($zip)) | Set-Content -LiteralPath (Join-Path $output 'SHA256SUMS.txt') -Encoding ASCII
[pscustomobject]@{Stage=$stage;Zip=$zip;SHA256=$hash;Bytes=(Get-Item -LiteralPath $zip).Length} | Format-List