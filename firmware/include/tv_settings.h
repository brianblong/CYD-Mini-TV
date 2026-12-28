#pragma once

#if defined(MINI_TV_USE_EXAMPLE_SETTINGS)
#include "secrets.example.h"
#elif __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

#if defined(MINI_TV_TOUCH_SOAK)
// The one-hour check always runs as the Home TV: home Wi-Fi only and the tv-local account.
// The private secrets.h holds that account's password. Without it, this build stops here.
#define TV_SERVER_USER "tv-local"
#define TV_SERVER_PASSWORD TV_LOCAL_SERVER_PASSWORD
#define REMOTE_WIFI_SSID ""
#define REMOTE_WIFI_PASSWORD ""
#endif
