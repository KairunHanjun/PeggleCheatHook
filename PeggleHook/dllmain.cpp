#define _CRT_SECURE_NO_WARNINGS
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include "MinHook.h"

// Verified function offsets from Ghidra (popcapgame1.exe)
const uintptr_t OFFSET_SEXYSTRING_ASSIGN = 0x0CEA0; // SexyString::assign(const char*, size_t)
const uintptr_t OFFSET_LOGIC_UPDATE      = 0x66F10; // Main gameplay tick (ECX = LogicMgr*)
const uintptr_t OFFSET_ADD_FLOATING_TEXT = 0x69EB0; // LogicMgr::AddFloatingText
const uintptr_t OFFSET_ACTIVATE_POWERUP  = 0x6EDF0; // LogicMgr::ActivatePowerup
const uintptr_t OFFSET_PEGHIT            = 0x6F480; // LogicMgr::PegHit
const uintptr_t OFFSET_PEGINFO_FLASH     = 0x76690; // PegInfo visual pulse/refresh

// Verified LogicMgr struct offsets
const uintptr_t LOGICMGR_PLAYER_IDX      = 0x128;
const uintptr_t LOGICMGR_BALLS_BASE      = 0x254;
const uintptr_t LOGICMGR_PLAYER_STRIDE   = 0x6C;
const uintptr_t LOGICMGR_PEG_LIST        = 0x344;
const uintptr_t LOGICMGR_ORANGE_COUNT    = 0x360;

// Verified Peg & PegInfo struct offsets
const uintptr_t PEG_ACTIVE_FLAG          = 0x25;
const uintptr_t PEG_INFO_PTR             = 0xD0;
const uintptr_t PEGINFO_COLOR            = 0x10;
const uintptr_t PEGINFO_IS_HIT           = 0x14;
const uintptr_t BALL_IS_SPOOKY           = 0x160;
const uintptr_t BALL_IS_FIREBALL         = 0x161;

const int MAX_MULTIBALL_PER_SHOT         = 14;

// PopCap MSVC 2005 Release std::string layout (28 bytes / 0x1C)
struct SexyString {
    uint32_t proxy;
    char     buf[16];
    uint32_t size;
    uint32_t capacity;
};

// __thiscall emulated via __fastcall (ECX = this, EDX = dummy)
typedef void      (__fastcall *SexyStringAssign_t)(SexyString* pStr, void* edx, const char* text, size_t len);
typedef void      (__fastcall *LogicUpdate_t)(void* pLogicMgr, void* edx);
typedef uintptr_t (__fastcall *AddFloatingText_t)(void* pLogicMgr, void* edx, SexyString* pStr, float x, float y, int param4);
typedef void      (__fastcall *ActivatePowerup_t)(void* pLogicMgr, void* edx, void* pBall, void* pPeg, int powerupId, int showBanner);
typedef void      (__fastcall *PegHit_t)(void* pLogicMgr, void* edx, void* pBall, void* pPeg, int param4);
typedef void      (__fastcall *PegInfoFlash_t)(void* pPegInfo, void* edx, int duration);

HMODULE            g_hModule          = nullptr;
SexyStringAssign_t fnSexyStringAssign = nullptr;
LogicUpdate_t      oLogicUpdate       = nullptr;
AddFloatingText_t  fnAddFloatingText  = nullptr;
ActivatePowerup_t  fnActivatePowerup  = nullptr;
PegHit_t           oPegHit            = nullptr;
PegInfoFlash_t     fnPegInfoFlash     = nullptr;

// Trainer state
volatile bool  g_MasterEnabled        = true;
volatile int   g_PowerupMode          = 1;
volatile int   g_PendingAction        = 0;
volatile bool  g_AnnouncePowerup      = false;
volatile DWORD g_LastLogicTick        = 0;

DWORD          g_LastHitTick          = 0;
int            g_SpawnsThisShot       = 0;

struct PowerPreset {
    const char* menuName;
    const char* bannerText; // Must stay <= 15 chars for inline SSO buffer
    int         id;
};

const PowerPreset kPowerPresets[] = {
    { "Character Default (Normal)",       "Default Power",  0  },
    { "Chaos Combo (Multi+Spooky+Fire)", "Chaos Combo!",  -1  },
    { "Multiball",                        "Multiball!",     3  },
    { "Fireball",                         "Fireball!",      12 },
    { "SpookyBall",                       "SpookyBall!",    6  },
    { "SpaceBlast",                       "SpaceBlast!",    5  },
    { "ZenShot",                          "ZenShot!",       7  },
    { "SuperGuide",                       "SuperGuide!",    1  },
    { "Flippers",                         "Flippers!",      2  },
    { "Pyramid",                          "Pyramid!",       4  },
    { "FlowerPower",                      "FlowerPower!",   9  },
    { "TimeBomb",                         "TimeBomb!",      11 }
};
const int kNumPresets = sizeof(kPowerPresets) / sizeof(kPowerPresets[0]);

void UpdateWindowTitle() {
    HWND hwnd = FindWindowA(nullptr, "Peggle Deluxe 1.01");
    if (!hwnd) hwnd = GetForegroundWindow();
    if (hwnd) {
        char title[128];
        sprintf(title, "Peggle Deluxe 1.01 | [F1] %s | [F5] %s",
                g_MasterEnabled ? "ON" : "OFF",
                kPowerPresets[g_PowerupMode].bannerText);
        SetWindowTextA(hwnd, title);
    }
}

void PrintMenu() {
    system("cls");
    printf("====================================================\n");
    printf("       PEGGLE DELUXE v1.01 - LIVE TRAINER UI        \n");
    printf("====================================================\n");
    printf(" [F1]  Trainer Master Switch : %s\n", g_MasterEnabled ? "ON" : "OFF");
    printf(" [F2]  Turn Non-Orange Pegs  : GREEN (Powerup)\n");
    printf(" [F3]  Turn Non-Orange Pegs  : PURPLE (Bonus)\n");
    printf(" [F4]  Orange Pegs Mode      : Leave Only 1 ORANGE\n");
    printf(" [F5]  Active Powerup Mode   : %s\n", kPowerPresets[g_PowerupMode].menuName);
    printf(" [F6]  Ball-O-Tron Shots     : +10 Balls\n");
    printf(" [END] Unload Trainer & Close Console\n");
    printf("====================================================\n");
}

void ShowInGameBanner(void* pLogicMgr, const char* text, float x, float y) {
    SexyString str;
    memset(&str, 0, sizeof(str));
    str.capacity = 15; // Keeps string inside inline buf[16]

    fnSexyStringAssign(&str, nullptr, text, strlen(text));
    uintptr_t pTextObj = fnAddFloatingText(pLogicMgr, nullptr, &str, x, y, -1);
    if (pTextObj) {
        *reinterpret_cast<uint32_t*>(pTextObj + 0x60) = 0x88FF88; // Bright green text
        *reinterpret_cast<uint32_t*>(pTextObj + 0x6C) = 0x000000; // Black shadow
        *reinterpret_cast<float*>(pTextObj + 0x8C)    = -0.5f;    // Float upward
        *reinterpret_cast<uint32_t*>(pTextObj + 0x78) = 10;       // Font style
        *reinterpret_cast<uint32_t*>(pTextObj + 0x68) = 120;      // Display duration (frames)
    }
}

void ConvertNonOrangePegs(uintptr_t logicAddr, int targetColor) {
    uintptr_t head = *reinterpret_cast<uintptr_t*>(logicAddr + LOGICMGR_PEG_LIST);
    if (!head) return;

    uintptr_t node = *reinterpret_cast<uintptr_t*>(head);
    while (node && node != head) {
        uintptr_t pPeg = *reinterpret_cast<uintptr_t*>(node + 0x08);
        if (pPeg && *reinterpret_cast<BYTE*>(pPeg + PEG_ACTIVE_FLAG) != 0) {
            uintptr_t pPegInfo = *reinterpret_cast<uintptr_t*>(pPeg + PEG_INFO_PTR);
            if (pPegInfo && *reinterpret_cast<BYTE*>(pPegInfo + PEGINFO_IS_HIT) == 0) {
                int* pColor = reinterpret_cast<int*>(pPegInfo + PEGINFO_COLOR);
                if (*pColor != 2) {
                    *pColor = targetColor;
                    fnPegInfoFlash(reinterpret_cast<void*>(pPegInfo), nullptr, 1);
                }
            }
        }
        node = *reinterpret_cast<uintptr_t*>(node);
    }
}

void ReduceOrangeToOne(uintptr_t logicAddr) {
    uintptr_t head = *reinterpret_cast<uintptr_t*>(logicAddr + LOGICMGR_PEG_LIST);
    if (!head) return;

    bool keptFirstOrange = false;
    uintptr_t node = *reinterpret_cast<uintptr_t*>(head);
    while (node && node != head) {
        uintptr_t pPeg = *reinterpret_cast<uintptr_t*>(node + 0x08);
        if (pPeg && *reinterpret_cast<BYTE*>(pPeg + PEG_ACTIVE_FLAG) != 0) {
            uintptr_t pPegInfo = *reinterpret_cast<uintptr_t*>(pPeg + PEG_INFO_PTR);
            if (pPegInfo && *reinterpret_cast<BYTE*>(pPegInfo + PEGINFO_IS_HIT) == 0) {
                int* pColor = reinterpret_cast<int*>(pPegInfo + PEGINFO_COLOR);
                if (*pColor == 2) {
                    if (!keptFirstOrange) {
                        keptFirstOrange = true;
                    } else {
                        *pColor = 1;
                        fnPegInfoFlash(reinterpret_cast<void*>(pPegInfo), nullptr, 1);
                    }
                }
            }
        }
        node = *reinterpret_cast<uintptr_t*>(node);
    }

    if (keptFirstOrange) {
        *reinterpret_cast<int*>(logicAddr + LOGICMGR_ORANGE_COUNT) = 1;
    }
}

void AddBalls(uintptr_t logicAddr, int amount) {
    int playerIdx = *reinterpret_cast<int*>(logicAddr + LOGICMGR_PLAYER_IDX);
    if (playerIdx < 0 || playerIdx > 1) playerIdx = 0;

    int* pBalls = reinterpret_cast<int*>(logicAddr + LOGICMGR_BALLS_BASE + playerIdx * LOGICMGR_PLAYER_STRIDE);
    *pBalls += amount;
}

void __fastcall hkLogicUpdate(void* pLogicMgr, void* edx) {
    oLogicUpdate(pLogicMgr, edx);

    if (!pLogicMgr) return;
    g_LastLogicTick = GetTickCount();

    if (g_AnnouncePowerup) {
        g_AnnouncePowerup = false;
        ShowInGameBanner(pLogicMgr, kPowerPresets[g_PowerupMode].bannerText, 400.0f, 135.0f);
    }

    int action = g_PendingAction;
    if (action != 0) {
        g_PendingAction = 0;
        uintptr_t logicAddr = reinterpret_cast<uintptr_t>(pLogicMgr);

        if (action == 1) ConvertNonOrangePegs(logicAddr, 4);
        if (action == 2) ConvertNonOrangePegs(logicAddr, 3);
        if (action == 3) ReduceOrangeToOne(logicAddr);
        if (action == 4) AddBalls(logicAddr, 10);
    }
}

void __fastcall hkPegHit(void* pLogicMgr, void* edx, void* pBall, void* pPeg, int param4) {
    oPegHit(pLogicMgr, edx, pBall, pPeg, param4);

    if (!g_MasterEnabled || g_PowerupMode == 0 || !pLogicMgr || !pBall || !pPeg) return;

    DWORD now = GetTickCount();
    if (now - g_LastHitTick > 1500) {
        g_SpawnsThisShot = 0;
    }
    g_LastHitTick = now;

    uintptr_t pegAddr  = reinterpret_cast<uintptr_t>(pPeg);
    uintptr_t pPegInfo = *reinterpret_cast<uintptr_t*>(pegAddr + PEG_INFO_PTR);
    if (!pPegInfo) return;

    if (*reinterpret_cast<int*>(pPegInfo + PEGINFO_COLOR) == 4) return;

    uintptr_t logicAddr = reinterpret_cast<uintptr_t>(pLogicMgr);
    *reinterpret_cast<BYTE*>(logicAddr + 0x101) = 1;
    *reinterpret_cast<BYTE*>(logicAddr + 0x1C)  = 1;

    int presetId = kPowerPresets[g_PowerupMode].id;
    uintptr_t ballAddr = reinterpret_cast<uintptr_t>(pBall);

    if (presetId == -1) {
        if (g_SpawnsThisShot < MAX_MULTIBALL_PER_SHOT) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, 3, (g_SpawnsThisShot == 0) ? 1 : 0);
            g_SpawnsThisShot++;
        }
        BYTE* pSpooky = reinterpret_cast<BYTE*>(ballAddr + BALL_IS_SPOOKY);
        if (*pSpooky == 0) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, 6, 0);
            *pSpooky = 1;
        }
        BYTE* pFire = reinterpret_cast<BYTE*>(ballAddr + BALL_IS_FIREBALL);
        if (*pFire == 0) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, 12, 0);
            *pFire = 1;
        }
    } else if (presetId == 3) {
        if (g_SpawnsThisShot < MAX_MULTIBALL_PER_SHOT) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, 3, (g_SpawnsThisShot == 0) ? 1 : 0);
            g_SpawnsThisShot++;
        }
    } else if (presetId == 6) {
        BYTE* pSpooky = reinterpret_cast<BYTE*>(ballAddr + BALL_IS_SPOOKY);
        if (*pSpooky == 0) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, 6, 1);
            *pSpooky = 1;
        }
    } else if (presetId == 12) {
        BYTE* pFire = reinterpret_cast<BYTE*>(ballAddr + BALL_IS_FIREBALL);
        if (*pFire == 0) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, 12, 1);
            *pFire = 1;
        }
    } else {
        if (g_SpawnsThisShot == 0) {
            fnActivatePowerup(pLogicMgr, nullptr, pBall, pPeg, presetId, 1);
            g_SpawnsThisShot = 1;
        }
    }
}

DWORD WINAPI InitThread(LPVOID) {
    AllocConsole();
    freopen("CONOUT$", "w", stdout);
    SetConsoleTitleA("Peggle Deluxe v1.01 Trainer");

    uintptr_t base     = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    fnSexyStringAssign = reinterpret_cast<SexyStringAssign_t>(base + OFFSET_SEXYSTRING_ASSIGN);
    fnAddFloatingText  = reinterpret_cast<AddFloatingText_t>(base + OFFSET_ADD_FLOATING_TEXT);
    fnActivatePowerup  = reinterpret_cast<ActivatePowerup_t>(base + OFFSET_ACTIVATE_POWERUP);
    fnPegInfoFlash     = reinterpret_cast<PegInfoFlash_t>(base + OFFSET_PEGINFO_FLASH);

    void* pLogicTarget  = reinterpret_cast<void*>(base + OFFSET_LOGIC_UPDATE);
    void* pPegHitTarget = reinterpret_cast<void*>(base + OFFSET_PEGHIT);

    if (MH_Initialize() == MH_OK) {
        MH_CreateHook(pLogicTarget, &hkLogicUpdate, reinterpret_cast<LPVOID*>(&oLogicUpdate));
        MH_CreateHook(pPegHitTarget, &hkPegHit, reinterpret_cast<LPVOID*>(&oPegHit));
        MH_EnableHook(MH_ALL_HOOKS);
        MessageBeep(MB_OK);
    }

    PrintMenu();
    UpdateWindowTitle();

    while (true) {
        bool inStage = (GetTickCount() - g_LastLogicTick) < 500;

        if (GetAsyncKeyState(VK_F1) & 1) {
            g_MasterEnabled = !g_MasterEnabled;
            MessageBeep(g_MasterEnabled ? MB_OK : MB_ICONHAND);
            PrintMenu();
            UpdateWindowTitle();
        }
        if ((GetAsyncKeyState(VK_F2) & 1) && inStage) {
            g_PendingAction = 1;
            MessageBeep(MB_ICONASTERISK);
            printf("[>] Converted all non-orange pegs to GREEN!\n");
        }
        if ((GetAsyncKeyState(VK_F3) & 1) && inStage) {
            g_PendingAction = 2;
            MessageBeep(MB_ICONASTERISK);
            printf("[>] Converted all non-orange pegs to PURPLE!\n");
        }
        if ((GetAsyncKeyState(VK_F4) & 1) && inStage) {
            g_PendingAction = 3;
            MessageBeep(MB_ICONASTERISK);
            printf("[>] Reduced board to 1 ORANGE peg!\n");
        }
        if (GetAsyncKeyState(VK_F5) & 1) {
            g_PowerupMode = (g_PowerupMode + 1) % kNumPresets;
            if (inStage) g_AnnouncePowerup = true;
            MessageBeep(MB_OK);
            PrintMenu();
            UpdateWindowTitle();
        }
        if ((GetAsyncKeyState(VK_F6) & 1) && inStage) {
            g_PendingAction = 4;
            MessageBeep(MB_ICONASTERISK);
            printf("[>] Added +10 balls to Ball-O-Tron!\n");
        }
        if (GetAsyncKeyState(VK_END) & 1) {
            MH_DisableHook(MH_ALL_HOOKS);
            MH_Uninitialize();
            Sleep(100);
            fclose(stdout);
            FreeConsole();
            FreeLibraryAndExitThread(g_hModule, 0);
        }
        Sleep(50);
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
        CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    }
    return TRUE;
}