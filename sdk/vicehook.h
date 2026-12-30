// The few functions of ViceHook (https://github.com/0x000NULL/vicehook, MIT, Copyright (c) 2026 Ethan Aldrich) this mod uses.
#pragma once
#include <windows.h>

#include <cstdint>

#define VH_API extern "C" __declspec(dllimport)
VH_API void scriptRegister(HMODULE module, void (*main)());
VH_API void scriptUnregister(HMODULE module);
VH_API void scriptWait(DWORD ms);
VH_API void showNotification(const char* utf8);
VH_API void logLine(const char* utf8);
// ViceHook 0.25.0: the game's read of STOREDSIZE bytes at OFFSET of the file STORE gets the SIZE bytes at BYTES instead.
VH_API int textureSwapAdd(const char* store, uint64_t offset, uint32_t storedSize, uint32_t size, const void* bytes);
VH_API BOOL textureSwapRemove(int id);
VH_API int textureSwapReads(int id);         // how many times the game has read it, -1 when it's gone
VH_API void* getGameBase();                  // the game as it is in memory
VH_API int rpfModInfo(char* out, int cap);   // four lines of text; the second is "game folder: <path>"
