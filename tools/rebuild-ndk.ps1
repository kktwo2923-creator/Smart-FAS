# Run from the P11 source root. No module by default. -Package requires approved P11 metadata.
param([Parameter(Mandatory=$true)][string]$Sdk,[Parameter(Mandatory=$true)][string]$Jdk,[Parameter(Mandatory=$true)][string]$Output,[switch]$Package)
$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'
$ndk="$Sdk/ndk/27.2.12479018"; $pre="$ndk/toolchains/llvm/prebuilt/windows-x86_64"; $bin="$pre/bin"
$android="$Sdk/platforms/android-36/android.jar"; $d8="$Sdk/build-tools/35.0.0/lib/d8.jar"
$root=(Get-Location).Path; $w=[IO.Path]::GetFullPath($Output)
if((Test-Path $w) -or $w.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Choose a new absolute path outside the source tree'}
New-Item -ItemType Directory -Path $w|Out-Null
foreach($n in 'stubs','classes','dex'){New-Item -ItemType Directory -Path "$w/$n"|Out-Null}
function RequireSuccess([string]$name){if($LASTEXITCODE -ne 0){throw "Failure in $name"}}
$cfg=@('--target=aarch64-linux-android30','-O3','-DNDEBUG','-fvisibility=hidden','-ffunction-sections','-fdata-sections','-fstack-protector-strong','-D_FORTIFY_SOURCE=2','-fno-ident','-Wall','-Wextra',"-ffile-prefix-map=$root=.")
$objs=@()
foreach($f in @('native/probe/sfas_probe.c','native/probe/sfas_queue.c','native/frames/sfas_frames.c','native/frames/sfas_identity.c','native/tuner/sfas_tuner.cpp','native/app/main.cpp')){
 $o="$w/"+[IO.Path]::GetFileNameWithoutExtension($f)+'.o';$tool="$bin/clang.exe";$std='-std=gnu11'
 if($f.EndsWith('.cpp')){$tool="$bin/clang++.exe";$std='-std=c++17'}
 & $tool @cfg $std -c $f -o $o;RequireSuccess $f;$objs+=$o
}
$flags=@('--target=aarch64-linux-android30','-static','-Wl,--gc-sections','-Wl,--build-id=sha1','-Wl,-z,max-page-size=16384','-Wl,-z,noexecstack')
& "$bin/clang++.exe" @flags @objs -o "$w/daemon"; RequireSuccess 'link'
& "$bin/llvm-strip.exe" --strip-all "$w/daemon" -o "$w/smartfas";RequireSuccess 'strip'
& "$Jdk/bin/javac.exe" -encoding UTF-8 --release 8 -Xlint:all -Werror -cp $android -d "$w/stubs" notify/compile-only/android/app/ITransientNotificationCallback.java;RequireSuccess 'stub'
& "$Jdk/bin/javac.exe" -encoding UTF-8 --release 8 -Xlint:all -Werror -cp "$android;$w/stubs" -d "$w/classes" notify/src/smartfas/notify/RootToast.java;RequireSuccess 'toast'
& "$Jdk/bin/jar.exe" cf "$w/input.jar" -C "$w/classes" smartfas/notify;RequireSuccess 'jar'
& "$Jdk/bin/jar.exe" cf "$w/compile-stubs.jar" -C "$w/stubs" android/app;RequireSuccess 'stub jar'
& "$Jdk/bin/java.exe" '-Xmx384m' "-Djava.io.tmpdir=$w" -cp $d8 com.android.tools.r8.D8 --release --min-api 30 --lib $android --classpath "$w/compile-stubs.jar" --output "$w/dex" "$w/input.jar";RequireSuccess 'D8'
Get-FileHash "$w/smartfas","$w/dex/classes.dex" | ForEach-Object { "$($_.Hash) $($_.Path)" }
if($Package){
  & "$pre/python3/python.exe" -I tools/package.py --binary "$w/smartfas" --dex "$w/dex/classes.dex" --out "$w/pkg";RequireSuccess 'pack'
}
