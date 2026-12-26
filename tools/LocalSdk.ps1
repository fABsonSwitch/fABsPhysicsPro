# Dot-source in a VS x64 developer shell. Uses preinstalled xmake packages read-only.
param([Parameter(Mandatory)][string]$ToolRoot, [Parameter(Mandatory)][ValidateSet("client","server")]$Side)
$ToolRoot = (Resolve-Path $ToolRoot).Path
$pkg = "$ToolRoot/xg/.xmake/packages"
$work = [IO.Path]::GetFullPath("$PSScriptRoot/../build")
$env:FPP_LOCAL_SDK = "$work/sdk"
$env:XMAKE_GLOBALDIR = "$work/global"
$env:XMAKE_PKG_CACHEDIR = "$work/cache"
New-Item -ItemType Directory -Path $env:FPP_LOCAL_SDK -Force | Out-Null
$rules = (Get-Item "$pkg/l/levibuildscript/0.6.1/*/rules").FullName
Copy-Item "$rules/linkrule.lua" "$env:FPP_LOCAL_SDK/linkrule.lua" -Force
# Use the same rule directly, stripping the package prefix on its self-reference.
(Get-Content "$rules/modpacker.lua" -Raw).Replace("@levibuildscript/modpacker", "modpacker") |
    Set-Content "$env:FPP_LOCAL_SDK/modpacker.lua" -Encoding ascii
$runtime = if ($Side -eq "client") { "v26.60.5-client.22" } else { "v26.60.6-server.21" }
$runtimeBin = (Get-Item "$pkg/b/bedrockdata/$runtime/*/bin/bedrock_runtime_data").DirectoryName
$prelink = (Get-Item "$pkg/p/prelink/v0.8.8/*/bin/prelink.exe").DirectoryName
$env:PATH = "$runtimeBin;$prelink;$ToolRoot/llvm/bin;$ToolRoot/xmake/xmake;$env:PATH"
$ll = (Get-ChildItem "$pkg/l/levilamina/26.60.14/*/manifest.txt" |
    Where-Object { (Get-Content $_ -Raw).Contains('target_type = "' + $Side + '"') }).DirectoryName
if (!$ll -or !$runtimeBin -or !$prelink) { throw "Missing cached SDK for $Side" }
$pc = Get-Content "$ll/lib/pkgconfig/levilamina.pc" -Raw
$lua = foreach ($token in ($pc -split '\s+')) {
    if ($token -notmatch '^-(I|L|l|D)(.+)$') { continue }
    $arg = $Matches[2].Replace('${includedir}', "$ll/include").Replace('${libdir}', "$ll/lib") -replace '^.*?/packages/', "$pkg/"
    $fn = switch -CaseSensitive ($Matches[1]) {
        "I" { "add_sysincludedirs" }
        "L" { "add_linkdirs" }
        "l" { "add_links" }
        "D" { "add_defines" }
    }
    "$fn([[$arg]])"
}
@('target("fABsPhysicsPro")') + $lua | Set-Content "$env:FPP_LOCAL_SDK/$Side.lua" -Encoding utf8
