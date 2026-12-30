#pragma once

#if defined(MINI_TV_USE_EXAMPLE_SETTINGS)
#include "secrets.example.h"
#elif __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

#if defined(MINI_TV_HOME_TV)
// Home Wi-Fi only and the tv-local account. The private secrets.h holds that account's
// password. Without it, this build stops here.
#define TV_SERVER_USER "tv-local"
#define TV_SERVER_PASSWORD TV_LOCAL_SERVER_PASSWORD
#define REMOTE_WIFI_SSID ""
#define REMOTE_WIFI_PASSWORD ""
#endif

#if defined(MINI_TV_UI_TEST)
// Written by tools/test_portal.py and ignored by Git: a throwaway address, password and
// certificate, so tests never touch the live website.
#include "test_portal.h"
#undef TV_SERVER_PASSWORD
#define TV_SERVER_PASSWORD TEST_PORTAL_PASSWORD
#define TV_SERVER_HOST TEST_PORTAL_HOST
#define TV_SERVER_PORT TEST_PORTAL_PORT
#else
#define TV_SERVER_PORT 443
#endif
