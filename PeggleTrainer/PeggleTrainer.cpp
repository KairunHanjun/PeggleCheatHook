#include <Windows.h>
#include <TlHelp32.h>
#include <cstdio>
#include <cstring>
#include <cwchar>

DWORD FindProcessId(const wchar_t* targetExe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    DWORD pid = 0;

    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, targetExe) == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

int main() {
    SetConsoleTitleA("Peggle Deluxe v1.01 Launcher");

    char dllPath[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, dllPath, MAX_PATH);
    char* lastSlash = strrchr(dllPath, '\\');
    if (lastSlash) *(lastSlash + 1) = '\0';
    strcat_s(dllPath, "PeggleHook.dll");

    if (GetFileAttributesA(dllPath) == INVALID_FILE_ATTRIBUTES) {
        printf("[!] Missing PeggleHook.dll next to PeggleTrainer.exe!\n");
        system("pause");
        return 1;
    }

    printf("[*] Waiting for Peggle Deluxe (popcapgame1.exe)...\n");
    DWORD pid = 0;
    while ((pid = FindProcessId(L"popcapgame1.exe")) == 0) {
        Sleep(250);
    }

    HANDLE hProc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE, pid
    );
    if (!hProc) {
        printf("[!] Failed to open process (try running as Administrator).\n");
        system("pause");
        return 1;
    }

    size_t pathLen = strlen(dllPath) + 1;
    void* remoteMem = VirtualAllocEx(hProc, nullptr, pathLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    WriteProcessMemory(hProc, remoteMem, dllPath, pathLen, nullptr);

    HMODULE hKernel32 = GetModuleHandleA("kernel32.dll");
    LPTHREAD_START_ROUTINE pLoadLib = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(hKernel32, "LoadLibraryA")
    );

    HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, pLoadLib, remoteMem, 0, nullptr);
    if (hThread) {
        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);
        printf("[+] Injected PeggleHook.dll into PID %lu!\n", pid);
    } else {
        printf("[!] Remote thread injection failed.\n");
    }

    VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hProc);
    Sleep(800);
    return 0;
}