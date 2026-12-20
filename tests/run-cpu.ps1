# Windows x64, LLVM Clang, Visual Studio C++ tools, Windows SDK and Python 3.
# From a clean checkout: powershell -NoProfile -File tests\run-cpu.ps1
param(
    [ValidateSet('All', 'Native', 'Queue', 'Hud')][string]$Test = 'All',
    [string]$Compiler = '',
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$BuildDirectory = (Join-Path $ProjectRoot 'out\cpu-tests'),
    [string]$HudSource = (Join-Path $PSScriptRoot 'hud.cpp'),
    [string]$QueueSource = (Join-Path $PSScriptRoot 'packet-queue.cpp')
)
$ErrorActionPreference = 'Stop'
if (!$Compiler) {
    $Compiler = Join-Path $env:ProgramFiles 'LLVM\bin\clang++.exe'
    if (!(Test-Path -LiteralPath $Compiler)) { $Compiler = 'clang++.exe' }
}
$Compiler = (Get-Command $Compiler -CommandType Application).Source
$runtime = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'sdk\runtime')).Path
$gpu = Join-Path $runtime 'gpu'
$build = (New-Item -ItemType Directory -Force -Path $BuildDirectory).FullName
$flags = @('-std=gnu++20','-march=x86-64-v2','-O2','-fno-strict-aliasing',
    '-ffunction-sections','-fdata-sections','-DNOMINMAX','-D_CRT_SECURE_NO_WARNINGS',
    '-DUNICODE','-D_UNICODE',
    '-DBO2_NATIVE_RENDERER=1','-DBO2_LOCAL_STAGES=1',"-I$runtime")

function Invoke-CpuTest([string]$Name, [string[]]$Inputs) {
    $exe = Join-Path $build "$Name.exe"
    & $Compiler @flags @Inputs '-Wl,/opt:ref' -o $exe
    if ($LASTEXITCODE) { throw "$Name failed to build ($LASTEXITCODE)" }
    & $exe
    if ($LASTEXITCODE) { throw "$Name failed ($LASTEXITCODE)" }
}

if ($Test -in 'All','Hud') { $HudSource = (Resolve-Path -LiteralPath $HudSource).Path }
if ($Test -in 'All','Queue') { $QueueSource = (Resolve-Path -LiteralPath $QueueSource).Path }
$oldTemp, $oldTmp = $env:TEMP, $env:TMP
Push-Location -LiteralPath $build
try {
    $env:TEMP = $env:TMP = $build
    if ($Test -ne 'Hud') {
        # Build the material include next to an unchanged copy of shaders.cpp.
        # Neither the source tree nor an existing generated include is used for output.
        New-Item -ItemType Directory -Force -Path 'burnout' | Out-Null
        foreach ($file in 'embed.py','Vehicle.hlsl','Surface.hlsl','Composite.hlsl') {
            Copy-Item -LiteralPath "$gpu\burnout\$file" -Destination 'burnout' -Force
        }
        Copy-Item -LiteralPath "$gpu\shaders.cpp" -Destination 'shaders.cpp' -Force
        & python.exe -B 'burnout\embed.py'
        if ($LASTEXITCODE) { throw "Material generation failed ($LASTEXITCODE)" }

        $shared = @('-ld3d12','-ldxgi','-luser32')
        foreach ($unit in "$gpu\backend_common.cpp","$gpu\vertex.cpp","$gpu\texture.cpp",'shaders.cpp') {
            $obj = [IO.Path]::GetFileNameWithoutExtension($unit) + '.o'
            & $Compiler @flags -c $unit -o $obj
            if ($LASTEXITCODE) { throw "Failed to compile $unit ($LASTEXITCODE)" }
            $shared += $obj
        }
        if ($Test -in 'All','Native') {
            Invoke-CpuTest 'native-draw' ($shared + "$PSScriptRoot\native-draw.cpp")
        }
        if ($Test -in 'All','Queue') {
            Invoke-CpuTest 'packet-queue' ($shared + @($QueueSource, "$gpu\render_thread.cpp", "$runtime\kernel\memory.cpp"))
        }
    }
    if ($Test -in 'All','Hud') {
        Invoke-CpuTest 'hud' @($HudSource, "$gpu\burnout\remaster\Hud.cpp", '-ld2d1', '-lole32', '-lwindowscodecs')
    }
} finally {
    $env:TEMP, $env:TMP = $oldTemp, $oldTmp
    Pop-Location
}
