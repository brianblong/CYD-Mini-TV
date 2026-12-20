# Historical, credential-free migration helper for the pre-home-target private
# firmware snapshot. Exact replacements make this a one-time migration, not a
# general setup command. Back up the target tree and review before running it.
param(
    [Parameter(Mandatory = $true)]
    [string]$ProjectRoot
)

$ErrorActionPreference = 'Stop'
$firmware = Join-Path $ProjectRoot 'firmware'

function Replace-Exact {
    param([string]$Path, [string]$Old, [string]$New)
    $text = [IO.File]::ReadAllText($Path)
    if (-not $text.Contains($Old)) {
        throw "Expected text was not found in $Path"
    }
    [IO.File]::WriteAllText($Path, $text.Replace($Old, $New), [Text.UTF8Encoding]::new($false))
}

$deviceConfig = @'
#pragma once
#include "tv_settings.h"

// One source tree builds two devices. The selected PlatformIO environment
// supplies MINI_TV_DEVICE_HOME for the home television.
#if defined(MINI_TV_DEVICE_HOME)
static constexpr char kDeviceUser[] = "tv-local";
static constexpr char kDeviceHostname[] = "mini-tv-home";
static constexpr char kDeviceMarker[] = "MINITVDEVICE:tv-local";
static constexpr const char* devicePassword = TV_LOCAL_SERVER_PASSWORD;
static constexpr const char* firstWifiSsid = WIFI_SSID;
static constexpr const char* firstWifiPassword = WIFI_PASSWORD;
static constexpr const char* firstWifiLabel = "home";
static constexpr const char* secondWifiSsid = "";
static constexpr const char* secondWifiPassword = "";
static constexpr const char* secondWifiLabel = "unused";
#else
static constexpr char kDeviceUser[] = "tv-remote";
static constexpr char kDeviceHostname[] = "mini-tv-remote";
static constexpr char kDeviceMarker[] = "MINITVDEVICE:tv-remote";
static constexpr const char* devicePassword = TV_SERVER_PASSWORD;
static constexpr const char* firstWifiSsid = REMOTE_WIFI_SSID;
static constexpr const char* firstWifiPassword = REMOTE_WIFI_PASSWORD;
static constexpr const char* firstWifiLabel = "destination";
static constexpr const char* secondWifiSsid = WIFI_SSID;
static constexpr const char* secondWifiPassword = WIFI_PASSWORD;
static constexpr const char* secondWifiLabel = "home/test";
#endif
'@
[IO.File]::WriteAllText((Join-Path $firmware 'include\device_config.h'), $deviceConfig + "`n", [Text.UTF8Encoding]::new($false))

$platformioPath = Join-Path $firmware 'platformio.ini'
$platformio = [IO.File]::ReadAllText($platformioPath)
if (-not $platformio.Contains('[env:cyd_st7789_home]')) {
    $platformio += @'


; Home TV build: home Wi-Fi and the separate tv-local server account.
[env:cyd_st7789_home]
extends = env:cyd_st7789
build_flags =
    ${env:cyd_st7789.build_flags}
    -D MINI_TV_DEVICE_HOME=1

; Compile-only home check using blank example credentials. Do not flash this environment.
[env:cyd_st7789_home_check]
extends = env:cyd_st7789_home
build_flags =
    ${env:cyd_st7789_home.build_flags}
    -D MINI_TV_USE_EXAMPLE_SETTINGS=1
'@
    [IO.File]::WriteAllText($platformioPath, $platformio + "`n", [Text.UTF8Encoding]::new($false))
}

$httpPath = Join-Path $firmware 'include\secure_http.h'
Replace-Exact $httpPath '#include "tv_settings.h"' '#include "device_config.h"'
Replace-Exact $httpPath 'http.setAuthorization(TV_SERVER_USER, TV_SERVER_PASSWORD);' 'http.setAuthorization(kDeviceUser, devicePassword);'

$mainPath = Join-Path $firmware 'src\main.cpp'
Replace-Exact $mainPath '#include "tv_settings.h"' '#include "device_config.h"'
$oldMarker = @'
constexpr char userCharacter(size_t i) { return i < sizeof(TV_SERVER_USER) ? TV_SERVER_USER[i] : '\0'; }
const char kDeviceMarker[] = {'M','I','N','I','T','V','D','E','V','I','C','E',':',
  userCharacter(0), userCharacter(1), userCharacter(2), userCharacter(3), userCharacter(4),
  userCharacter(5), userCharacter(6), userCharacter(7), userCharacter(8), '\0'};
'@
Replace-Exact $mainPath $oldMarker ''
$oldNetworks = @'
const WifiNetwork networks[] = {
    {REMOTE_WIFI_SSID, REMOTE_WIFI_PASSWORD, "destination"},
    {WIFI_SSID, WIFI_PASSWORD, "home/test"},
};
'@
$newNetworks = @'
const WifiNetwork networks[] = {
    {firstWifiSsid, firstWifiPassword, firstWifiLabel},
    {secondWifiSsid, secondWifiPassword, secondWifiLabel},
};
'@
Replace-Exact $mainPath $oldNetworks $newNetworks
Replace-Exact $mainPath "if (WIFI_SSID[0] == '\0' && REMOTE_WIFI_SSID[0] == '\0')" "if (firstWifiSsid[0] == '\0' && secondWifiSsid[0] == '\0')"
Replace-Exact $mainPath 'WiFi.setHostname("mini-tv-remote");' 'WiFi.setHostname(kDeviceHostname);'
Replace-Exact $mainPath "networkIndex = REMOTE_WIFI_SSID[0] != '\0' ? 0 : 1;" "networkIndex = firstWifiSsid[0] != '\0' ? 0 : 1;"

$otaPath = Join-Path $firmware 'src\ota.cpp'
Replace-Exact $otaPath 'fields[1] != TV_SERVER_USER' 'fields[1] != kDeviceUser'

$examplePath = Join-Path $firmware 'include\secrets.example.h'
$example = [IO.File]::ReadAllText($examplePath)
if (-not $example.Contains('TV_LOCAL_SERVER_PASSWORD')) {
    $replacement = @'
constexpr char TV_SERVER_PASSWORD[] = "";
constexpr char TV_LOCAL_SERVER_PASSWORD[] = "";
'@
    $example = $example.Replace('constexpr char TV_SERVER_PASSWORD[] = "";', $replacement)
    [IO.File]::WriteAllText($examplePath, $example, [Text.UTF8Encoding]::new($false))
}

Write-Output 'Private firmware now has separate home and remote build targets.'
