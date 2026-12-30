# Windows build of dist\osqp.dll with llvm-mingw. (build.sh is the Linux build.)
param([string]$Compiler = 'x86_64-w64-mingw32-clang')
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force dist | Out-Null

$flags = '-O2', '-ffreestanding', '-fno-stack-protector', '-mno-stack-arg-probe', '-Wall', '-Wno-misleading-indentation',
    '-Wno-empty-body', '-Wno-unused-but-set-global', '-shared', '-nostdlib', '-Wl,-e,DllMain', '-Wl,--no-insert-timestamp'
$libs = '-lkernel32', '-luser32', '-lgdi32', '-lcomdlg32', '-lshell32', '-lole32'

& $Compiler @flags src\csp_colors.c src\osqp.def -o dist\osqp.dll @libs
if ($LASTEXITCODE) { throw 'Add-on build failed' }
Get-Item dist\osqp.dll | Select-Object FullName, Length
