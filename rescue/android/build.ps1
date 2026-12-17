# Builds out/ws3-rescue.apk: the rescue page (rescue/site, as built by tools/build.js) inside an Android app, with navigator.hid
# provided by web/android-hid.js over Android's USB host API. No Gradle: aapt2 -> javac -> d8 -> zip -> zipalign -> apksigner.
# Needs the Android SDK (build-tools 36.0.0, platform android-36) and a JDK (JAVA_HOME).
# The APK carries VIFLY's stock image and this firmware (out/firmware.js, written by tools/build.js; the web page's site/firmware.js
# has the stock image only): it goes to the user's own phone only, never into git or a public place.
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$site = Join-Path $here '..\site' | Resolve-Path
$fwbin = Join-Path $here '..\..\build\fw.bin'
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { "$env:LOCALAPPDATA\Android\Sdk" }
$bt = "$sdk\build-tools\36.0.0"
$jar = "$sdk\platforms\android-36\android.jar"
$jdk = "$env:JAVA_HOME\bin"
$out = "$here\out"
$tmp = "$out\tmp"
function Assert-Ok([string]$step) { if ($LASTEXITCODE) { throw "$step failed ($LASTEXITCODE)" } }

# the page must carry the current firmware build: rebuild the site (node tools/build.js) when this fails
$appfw = "$out\firmware.js"
$fwjs = Get-Content -Raw $appfw
$want = (Get-FileHash -Algorithm SHA256 $fwbin).Hash.ToLower()
if ($fwjs -notmatch [regex]::Escape($want)) { throw "android/out/firmware.js does not carry build/fw.bin (SHA-256 $want): run node tools/build.js first" }

Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$tmp\classes", "$tmp\dex", "$tmp\assets", "$tmp\res\mipmap-xxxhdpi" | Out-Null

# assets: the site minus what only the web host needs, plus the HID bridge loaded before the page's scripts; flat, because
# aapt2 on Windows stores names in asset subfolders with a backslash, which Android does not find
Get-ChildItem $site -File | Where-Object { $_.Name -notin @('sw.js', '_headers', 'robots.txt') } | Copy-Item -Destination "$tmp\assets"
Copy-Item $appfw "$tmp\assets\firmware.js" -Force                       # both images, in place of the site's stock-only one
Copy-Item "$here\web\android-hid.js" "$tmp\assets"
$html = [IO.File]::ReadAllText("$tmp\assets\index.html")
$tag = '<script src="stc-core.js"></script>'
if (-not $html.Contains($tag)) { throw "index.html: $tag not found" }
$html = $html.Replace($tag, "<script src=""android-hid.js""></script>`n$tag")
[IO.File]::WriteAllText("$tmp\assets\index.html", $html, (New-Object Text.UTF8Encoding $false))
Copy-Item "$site\icon-192.png" "$tmp\res\mipmap-xxxhdpi\ic_launcher.png"

& "$bt\aapt2.exe" compile --dir "$tmp\res" -o "$tmp\res.zip"
Assert-Ok 'aapt2 compile'
$code = [int](Get-Date -Format 'yyMMddHH')
& "$bt\aapt2.exe" link -o "$tmp\base.apk" --manifest "$here\AndroidManifest.xml" -I $jar -A "$tmp\assets" "$tmp\res.zip" `
    --min-sdk-version 26 --target-sdk-version 36 --version-code $code --version-name "1.0.$code"
Assert-Ok 'aapt2 link'
$src = @(Get-ChildItem -Recurse "$here\src" -Filter *.java | ForEach-Object FullName)
& "$jdk\javac.exe" -encoding UTF-8 -source 11 -target 11 '-Xlint:-options' -classpath $jar -d "$tmp\classes" $src
Assert-Ok 'javac'
$cls = @(Get-ChildItem -Recurse "$tmp\classes" -Filter *.class | ForEach-Object FullName)
& "$bt\d8.bat" --release --min-api 26 --lib $jar --output "$tmp\dex" $cls
Assert-Ok 'd8'

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open("$tmp\base.apk", 'Update')
[void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, "$tmp\dex\classes.dex", 'classes.dex')
$zip.Dispose()

& "$bt\zipalign.exe" -p -f 4 "$tmp\base.apk" "$tmp\aligned.apk"
Assert-Ok 'zipalign'

# one key for every build, so a new APK installs over the old one (not a secret: the app is sideloaded to one phone)
$ks = "$here\ws3-rescue.keystore"
if (-not (Test-Path $ks)) {
    & "$jdk\keytool.exe" -genkeypair -keystore $ks -storepass android -keypass android -alias ws3 `
        -keyalg RSA -keysize 2048 -validity 10000 -dname 'CN=WS3 Rescue'
    Assert-Ok 'keytool'
}
& "$bt\apksigner.bat" sign --ks $ks --ks-pass pass:android --key-pass pass:android --out "$out\ws3-rescue.apk" "$tmp\aligned.apk"
Assert-Ok 'apksigner sign'
& "$bt\apksigner.bat" verify "$out\ws3-rescue.apk"
Assert-Ok 'apksigner verify'
Remove-Item -Recurse -Force $tmp
Get-Item "$out\ws3-rescue.apk" | Select-Object Name, Length, LastWriteTime
