# Build the pinned native dependencies into .deps/ (development only).
#   powershell -ExecutionPolicy Bypass -File tools\bootstrap_deps.ps1 [-Only boost|rdkit|gemmi]
# Requires: Visual Studio 2022/2026 C++ x64 tools, CMake >= 3.28, network access
# for the initial source download.  Qt is fetched by tools/bootstrap_qt.py.
param([string]$Only = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
$root = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $root '.deps'
$dl = Join-Path $deps 'downloads'
$src = Join-Path $deps 'src'
$bld = Join-Path $deps 'build'
New-Item -ItemType Directory -Force $dl, $src, $bld | Out-Null
$ProgressPreference = 'SilentlyContinue'

# name, url, sha256 (pinned; verified after download)
$pins = @(
    @('zlib-1.3.1.tar.gz', 'https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz', '9A93B2B7DFDAC77CEBA5A558A580E74667DD6FEDE4585B91EEFB60F03B72DF23'),
    @('boost-1.90.0-cmake.tar.xz', 'https://github.com/boostorg/boost/releases/download/boost-1.90.0/boost-1.90.0-cmake.tar.xz', 'ACA59F889F0F32028AD88BA6764582B63C916CE5F77B31289AD19421A96C555F'),
    @('rdkit-Release_2026_09_3.tar.gz', 'https://github.com/rdkit/rdkit/archive/refs/tags/Release_2026_09_3.tar.gz', ''),
    @('gemmi-0.7.5.tar.gz', 'https://github.com/project-gemmi/gemmi/archive/refs/tags/v0.7.5.tar.gz', '')
)
$lock = Join-Path $root 'deps.lock.json'
$locked = @{}
if (Test-Path $lock) { (Get-Content $lock -Raw | ConvertFrom-Json).archives | ForEach-Object { $locked[$_.name] = $_.sha256 } }
foreach ($p in $pins) {
    $file = Join-Path $dl $p[0]
    if (-not (Test-Path $file)) { Write-Host "GET $($p[1])"; Invoke-WebRequest -UseBasicParsing $p[1] -OutFile $file }
    $h = (Get-FileHash $file -Algorithm SHA256).Hash
    $want = if ($p[2]) { $p[2] } elseif ($locked.ContainsKey($p[0])) { $locked[$p[0]] } else { '' }
    if ($want -and $want -ne $h) { throw "SHA-256 mismatch for $($p[0]): $h != $want" }
}

function Expand-Once($archive, $dirName) {
    $target = Join-Path $src $dirName
    # Windows' bsdtar (reads .tar.xz); a GNU tar earlier on PATH (Git Bash) would read "C:" as a remote host
    if (-not (Test-Path $target)) { Push-Location $src; & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf (Join-Path $dl $archive); Pop-Location }
    if (-not (Test-Path $target)) { throw "could not extract $archive" }
    return $target
}

$common = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL', '-DCMAKE_POLICY_DEFAULT_CMP0091=NEW')

if (-not $Only -or $Only -eq 'zlib') {
    $zs = Expand-Once 'zlib-1.3.1.tar.gz' 'zlib-1.3.1'
    cmake -S $zs -B (Join-Path $bld 'zlib') @common -DZLIB_BUILD_EXAMPLES=OFF "-DCMAKE_INSTALL_PREFIX=$deps\zlib"
    if ($LASTEXITCODE) { throw 'zlib configure failed' }
    cmake --build (Join-Path $bld 'zlib') --target install
    if ($LASTEXITCODE) { throw 'zlib build failed' }
    # keep only the static library so every consumer links one zlib copy
    Remove-Item "$deps\zlib\lib\zlib.lib", "$deps\zlib\bin\zlib.dll" -ErrorAction SilentlyContinue
    Copy-Item "$deps\zlib\lib\zlibstatic.lib" "$deps\zlib\lib\zlib.lib"
}
$depsFwd = $deps -replace '\\', '/'
$zlibArgs = @("-DZLIB_ROOT=$depsFwd/zlib", "-DZLIB_INCLUDE_DIR=$depsFwd/zlib/include", "-DZLIB_LIBRARY=$depsFwd/zlib/lib/zlibstatic.lib")

if (-not $Only -or $Only -eq 'boost') {
    $bs = Expand-Once 'boost-1.90.0-cmake.tar.xz' 'boost-1.90.0'
    $libs = 'algorithm;any;assert;assign;bind;config;container;core;crc;dynamic_bitset;flyweight;format;function;functional;foreach;graph;integer;iostreams;json;lexical_cast;multi_array;multiprecision;numeric_conversion;optional;parameter;predef;program_options;property_map;property_tree;random;range;rational;ref;serialization;smart_ptr;system;tokenizer;tuple;type_traits;unordered;utility;variant2'
    cmake -S $bs -B (Join-Path $bld 'boost') @common "-DBOOST_INCLUDE_LIBRARIES=$libs" -DBOOST_IOSTREAMS_ENABLE_ZLIB=OFF -DBOOST_IOSTREAMS_ENABLE_BZIP2=OFF -DBOOST_IOSTREAMS_ENABLE_LZMA=OFF -DBOOST_IOSTREAMS_ENABLE_ZSTD=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF "-DCMAKE_INSTALL_PREFIX=$deps\boost"
    if ($LASTEXITCODE) { throw 'boost configure failed' }
    cmake --build (Join-Path $bld 'boost') --target install
    if ($LASTEXITCODE) { throw 'boost build failed' }
}

if (-not $Only -or $Only -eq 'gemmi') {
    $gs = Expand-Once 'gemmi-0.7.5.tar.gz' 'gemmi-0.7.5'
    cmake -S $gs -B (Join-Path $bld 'gemmi') @common @zlibArgs -DUSE_PYTHON=OFF -DBUILD_GEMMI_PROGRAM=OFF -DBUILD_SHARED_LIBS=OFF -DUSE_ZLIB_NG=OFF -DUSE_FORTRAN=OFF -DINSTALL_DEV_FILES=ON -DCMAKE_C_FLAGS=/std:clatest "-DCMAKE_INSTALL_PREFIX=$deps\gemmi"
    if ($LASTEXITCODE) { throw 'gemmi configure failed' }
    cmake --build (Join-Path $bld 'gemmi') --target install
    if ($LASTEXITCODE) { throw 'gemmi build failed' }
}

if (-not $Only -or $Only -eq 'rdkit') {
    $rs = Expand-Once 'rdkit-Release_2026_09_3.tar.gz' 'rdkit-Release_2026_09_3'
    $off = 'RDK_BUILD_PYTHON_WRAPPERS', 'RDK_BUILD_BOOST_PYTHON_WRAPPERS', 'RDK_BUILD_NANOBIND_WRAPPERS', 'RDK_BUILD_CPP_TESTS', 'RDK_BUILD_INCHI_SUPPORT',
        'RDK_BUILD_AVALON_SUPPORT', 'RDK_BUILD_FREETYPE_SUPPORT', 'RDK_BUILD_COORDGEN_SUPPORT', 'RDK_BUILD_MAEPARSER_SUPPORT',
        'RDK_BUILD_YAEHMOP_SUPPORT', 'RDK_BUILD_XYZ2MOL_SUPPORT', 'RDK_BUILD_FREESASA_SUPPORT', 'RDK_BUILD_CAIRO_SUPPORT', 'RDK_BUILD_QT_SUPPORT',
        'RDK_BUILD_DESCRIPTORS3D', 'RDK_BUILD_PGSQL', 'RDK_BUILD_CFFI_LIB', 'RDK_BUILD_MINIMAL_LIB', 'RDK_USE_BOOST_SERIALIZATION',
        'RDK_USE_BOOST_IOSTREAMS', 'RDK_USE_BOOST_STACKTRACE', 'RDK_BUILD_CONTRIB', 'RDK_BUILD_SWIG_WRAPPERS', 'RDK_USE_URF',
        'RDK_BUILD_FUZZ_TARGETS', 'RDK_INSTALL_INTREE', 'RDK_BUILD_RPATH_SUPPORT', 'RDK_TEST_MULTITHREADED', 'RDK_BUILD_PUBCHEMSHAPE_SUPPORT',
        'RDK_BUILD_CHEMDRAW_SUPPORT', 'RDK_BUILD_MOLINTERCHANGE_SUPPORT', 'RDK_INSTALL_DLLS_MSVC', 'RDK_BUILD_SLN_SUPPORT', 'RDK_BUILD_GZIP_SUPPORT'
    $flags = $off | ForEach-Object { "-D$_=OFF" }
    cmake -S $rs -B (Join-Path $bld 'rdkit') @common @zlibArgs @flags -DRDK_INSTALL_STATIC_LIBS=ON -DRDK_BUILD_THREADSAFE_SSS=ON -DRDK_OPTIMIZE_POPCNT=ON `
        -DBoost_USE_STATIC_LIBS=ON -DBoost_NO_SYSTEM_PATHS=ON "-DBoost_DIR=$deps\boost\lib\cmake\Boost-1.90.0" "-DCMAKE_PREFIX_PATH=$deps\boost" `
        "-DCMAKE_INSTALL_PREFIX=$deps\rdkit" -DCMAKE_CXX_STANDARD=20
    if ($LASTEXITCODE) { throw 'rdkit configure failed' }
    cmake --build (Join-Path $bld 'rdkit') --target install
    if ($LASTEXITCODE) { throw 'rdkit build failed' }
}
Write-Host 'Dependencies ready in' $deps
