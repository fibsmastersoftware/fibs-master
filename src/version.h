#pragma once

// The program's name and version, in one place.
#define FIBSMASTER_VERSION "1.0"
#define kAppTitle L"FIBS Master v1.0"
constexpr const wchar_t* kDataFolder = L"FIBSMaster";  // in %APPDATA%

// What we tell FIBS we are when logging in; every player sees it in the player list. It is the same for everyone.
// (FIBS takes any name of up to 20 characters without spaces.)
constexpr const char* kPersonClient = "FIBSMaster_V1";
