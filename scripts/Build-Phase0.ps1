#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ToolRoot,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [ValidateSet('Debug','Release','RelWithDebInfo')][string]$Configuration='Release',
    [switch]$AddressSanitizer
)
$ErrorActionPreference='Stop'
$repo=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
$root=(Get-Item -LiteralPath $ToolRoot).FullName
$build=[IO.Directory]::CreateDirectory($BuildDirectory).FullName
$llvm=Join-Path $root 'llvm/llvm-mingw-20250826-ucrt-x86_64/bin'
$cmake=Join-Path $root 'cmake/cmake-3.31.8-windows-x86_64/bin/cmake.exe'
$ctest=Join-Path (Split-Path $cmake) 'ctest.exe'
$ninja=Join-Path $root 'ninja/ninja.exe'
$json=Join-Path $root 'json/json-3.12.0'
$vpl=Join-Path $root 'vpl/libvpl-c45b5d786bf7cdabbe49ff1bab78693ad78feb78'
$cxx=Join-Path $llvm 'clang++.exe'
$envBefore=$env:Path
try {
    $env:Path=$llvm+';'+$env:Path
    $flags=if($AddressSanitizer){'-fsanitize=address -fno-omit-frame-pointer'}else{''}
    $cc=Join-Path $llvm 'clang.exe'
    $argsForBuild=@('-S',$repo,'-B',$build,'-G','Ninja','-DCMAKE_EXPORT_COMPILE_COMMANDS=ON',"-DCMAKE_MAKE_PROGRAM=$ninja","-DCMAKE_CXX_COMPILER=$cxx","-DCMAKE_C_COMPILER=$cc",
        "-DCMAKE_BUILD_TYPE=$Configuration","-DCMAKE_CXX_FLAGS=$flags",'-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG','-DCMAKE_CXX_FLAGS_DEBUG=-O0 -g',
        '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -g -DNDEBUG',"-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=$json","-DFETCHCONTENT_SOURCE_DIR_VPL_HEADERS=$vpl")
    & $cmake @argsForBuild
    if($LASTEXITCODE){throw 'CMake configuration failed.'}
    & $cmake --build $build --parallel 4
    if($LASTEXITCODE){throw 'Native build failed.'}
    & $ctest --test-dir $build --output-on-failure
    if($LASTEXITCODE){throw 'CTest failed.'}
    $record=[ordered]@{configuration=$Configuration; asan=$AddressSanitizer.IsPresent; compiler=(& $cxx --version | Select-Object -First 1);
        cmake=(& $cmake --version | Select-Object -First 1); ninja=(& $ninja --version); toolLockSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'native-build-lock.json')).Hash;
        sdk='mingw-w64 headers shipped in pinned LLVM-MinGW archive'; probeSha256=(Get-FileHash -LiteralPath (Join-Path $build 'decode_probe.exe')).Hash;
        vplProbeSha256=(Get-FileHash -LiteralPath (Join-Path $build 'vpl_probe.exe')).Hash;
        mfProbeSha256=(Get-FileHash -LiteralPath (Join-Path $build 'mf_probe.exe')).Hash;
        mfReaderProbeSha256=(Get-FileHash -LiteralPath (Join-Path $build 'mf_reader_probe.exe')).Hash}
    [IO.File]::WriteAllText((Join-Path $build 'build-info.json'),($record | ConvertTo-Json),[Text.UTF8Encoding]::new($false))
} finally { $env:Path=$envBefore }
