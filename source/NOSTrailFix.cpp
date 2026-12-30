#include <windows.h>
#include <string>
#include <filesystem>
#include "MemoryTools.h"
#include "NOSTrailfix.h"

namespace {
    struct Config {
        int NosTrail = 1;
        float NOSTrailLength = 0.0f;
        float NOSTrailPositionScalar = 0.0f;
        int NOSFlareTrailPauseFix = 0;
        int NOSTrailFixForHighFPS = 1;
        float NOSTrailFadeOut = 40.0f;
        int NOSTrailCount = 8;
        float NOSFlareBrightness = 0.5f;

        bool operator!=(const Config& other) const {
            return NosTrail != other.NosTrail ||
                NOSTrailLength != other.NOSTrailLength ||
                NOSTrailPositionScalar != other.NOSTrailPositionScalar ||
                NOSFlareTrailPauseFix != other.NOSFlareTrailPauseFix ||
                NOSTrailFixForHighFPS != other.NOSTrailFixForHighFPS ||
                NOSTrailFadeOut != other.NOSTrailFadeOut ||
                NOSTrailCount != other.NOSTrailCount ||
                NOSFlareBrightness != other.NOSFlareBrightness;
        }

        static std::string ResolveIniPath() {
            char exePath[MAX_PATH] = { 0 };
            GetModuleFileNameA(NULL, exePath, MAX_PATH);
            std::filesystem::path gamePath = std::filesystem::path(exePath).parent_path();
            std::filesystem::path iniPath = gamePath / "scripts" / "NFSMW_NOSTrailFix.ini";
            if (!std::filesystem::exists(iniPath)) {
                iniPath = gamePath / "NFSMW_NOSTrailFix.ini";
            }
            return iniPath.string();
        }

        void Load(const std::string& iniStr) {

            NosTrail = GetPrivateProfileIntA("NOSTRAIL", "NOSTrail", -1, iniStr.c_str());
            if (NosTrail == -1) NosTrail = GetPrivateProfileIntA("NOS TRAIL", "NOSTrail", 1, iniStr.c_str());

            char buf[64] = { 0 };
            GetPrivateProfileStringA("NOSTRAIL", "NOSTrailLength", "", buf, sizeof(buf), iniStr.c_str());
            if (!buf[0]) GetPrivateProfileStringA("NOS TRAIL", "NOSTrailLength", "0", buf, sizeof(buf), iniStr.c_str());
            NOSTrailLength = static_cast<float>(atof(buf));
            if (NOSTrailLength < 0.0f) NOSTrailLength = 0.0f;

            buf[0] = 0;
            GetPrivateProfileStringA("NOSTRAIL", "NOSTrailPositionScalar", "", buf, sizeof(buf), iniStr.c_str());
            if (!buf[0]) GetPrivateProfileStringA("NOS TRAIL", "NOSTrailPositionScalar", "0.0", buf, sizeof(buf), iniStr.c_str());
            NOSTrailPositionScalar = static_cast<float>(atof(buf));
            if (NOSTrailPositionScalar < 0.0f) NOSTrailPositionScalar = 0.0f;

            NOSFlareTrailPauseFix = GetPrivateProfileIntA("NOSTRAIL", "NOSFlareTrailPauseFix", -1, iniStr.c_str());
            if (NOSFlareTrailPauseFix == -1) NOSFlareTrailPauseFix = GetPrivateProfileIntA("NOS TRAIL", "NOSFlareTrailPauseFix", 0, iniStr.c_str());

            NOSTrailFixForHighFPS = GetPrivateProfileIntA("NOSTRAIL", "NOSTrailFixForHighFPS", -1, iniStr.c_str());
            if (NOSTrailFixForHighFPS == -1) NOSTrailFixForHighFPS = GetPrivateProfileIntA("NOS TRAIL", "NOSTrailFixForHighFPS", 1, iniStr.c_str());

            buf[0] = 0;
            GetPrivateProfileStringA("NOSTRAIL", "NOSTrailFadeOut", "", buf, sizeof(buf), iniStr.c_str());
            if (!buf[0]) GetPrivateProfileStringA("NOS TRAIL", "NOSTrailFadeOut", "40", buf, sizeof(buf), iniStr.c_str());
            NOSTrailFadeOut = static_cast<float>(atof(buf));
            if (NOSTrailFadeOut < 0.0f) NOSTrailFadeOut = 0.0f;
            if (NOSTrailFadeOut > 80.0f) NOSTrailFadeOut = 80.0f;

            NOSTrailCount = GetPrivateProfileIntA("NOSTRAIL", "NOSTrailCount", -1, iniStr.c_str());
            if (NOSTrailCount == -1) NOSTrailCount = GetPrivateProfileIntA("NOS TRAIL", "NOSTrailCount", 8, iniStr.c_str());
            if (NOSTrailCount < 0) NOSTrailCount = 0;
            if (NOSTrailCount > 64) NOSTrailCount = 64;

            buf[0] = 0;
            GetPrivateProfileStringA("NOSTRAIL", "NOSFlareBrightness", "", buf, sizeof(buf), iniStr.c_str());
            if (!buf[0]) GetPrivateProfileStringA("NOS TRAIL", "NOSFlareBrightness", "0.5", buf, sizeof(buf), iniStr.c_str());
            NOSFlareBrightness = static_cast<float>(atof(buf));
            if (NOSFlareBrightness < 0.0f) NOSFlareBrightness = 0.0f;
            if (NOSFlareBrightness > 1.0f) NOSFlareBrightness = 1.0f;
        }
    };

    inline int GetDesktopRefreshRate() {
        DEVMODEA dm = { 0 };
        dm.dmSize = sizeof(DEVMODEA);
        if (EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &dm)) {
            if (dm.dmDisplayFrequency > 0) {
                return static_cast<int>(dm.dmDisplayFrequency);
            }
        }
        return 60;
    }

    inline Config g_ActiveConfig;
    inline std::string g_IniPath;
    inline FILETIME g_LastWriteTime = {};
    inline DWORD g_LastFileSizeLow = 0;
    inline float g_ActiveHz = 60.0f;
    inline HANDLE g_StopEvent = NULL;
    inline HANDLE g_WatcherThread = NULL;

    inline bool GetIniFileStamp(const std::string& path, FILETIME& outWriteTime, DWORD& outSizeLow) {
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad)) {
            return false;
        }
        outWriteTime = fad.ftLastWriteTime;
        outSizeLow = fad.nFileSizeLow;
        return true;
    }

    DWORD WINAPI IniWatcherThread(LPVOID) {
        while (WaitForSingleObject(g_StopEvent, 300) == WAIT_TIMEOUT) {
            FILETIME writeTime = {};
            DWORD sizeLow = 0;
            if (!GetIniFileStamp(g_IniPath, writeTime, sizeLow)) {
                continue;
            }

            if (CompareFileTime(&writeTime, &g_LastWriteTime) == 0 && sizeLow == g_LastFileSizeLow) {
                continue;
            }

            // Wait briefly in case editor is mid-save
            Sleep(50);
            GetIniFileStamp(g_IniPath, writeTime, sizeLow);
            g_LastWriteTime = writeTime;
            g_LastFileSizeLow = sizeLow;

            Config newCfg;
            newCfg.Load(g_IniPath);
            if (newCfg != g_ActiveConfig) {
                g_ActiveConfig = newCfg;
                NOSTrailFix::ApplyConfig(
                    g_ActiveConfig.NosTrail != 0,
                    g_ActiveConfig.NOSTrailLength,
                    g_ActiveConfig.NOSTrailPositionScalar,
                    g_ActiveConfig.NOSFlareTrailPauseFix != 0,
                    g_ActiveConfig.NOSTrailFixForHighFPS != 0,
                    g_ActiveHz,
                    g_ActiveConfig.NOSTrailFadeOut,
                    g_ActiveConfig.NOSTrailCount,
                    g_ActiveConfig.NOSFlareBrightness
                );
            }
        }
        return 0;
    }

    void InitMod() {
        g_IniPath = Config::ResolveIniPath();
        GetIniFileStamp(g_IniPath, g_LastWriteTime, g_LastFileSizeLow);
        g_ActiveConfig.Load(g_IniPath);

        g_ActiveHz = static_cast<float>(GetDesktopRefreshRate());

        NOSTrailFix::Init(
            g_ActiveConfig.NosTrail != 0,
            g_ActiveConfig.NOSTrailLength,
            g_ActiveConfig.NOSTrailPositionScalar,
            g_ActiveConfig.NOSFlareTrailPauseFix != 0,
            g_ActiveConfig.NOSTrailFixForHighFPS != 0,
            g_ActiveHz,
            g_ActiveConfig.NOSTrailFadeOut,
            g_ActiveConfig.NOSTrailCount,
            g_ActiveConfig.NOSFlareBrightness
        );

        g_StopEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (g_StopEvent) {
            g_WatcherThread = CreateThread(NULL, 0, IniWatcherThread, NULL, 0, NULL);
        }
    }

    void ShutdownMod() {
        if (g_StopEvent) {
            SetEvent(g_StopEvent);
        }
        if (g_WatcherThread) {
            WaitForSingleObject(g_WatcherThread, 1000);
            CloseHandle(g_WatcherThread);
            g_WatcherThread = NULL;
        }
        if (g_StopEvent) {
            CloseHandle(g_StopEvent);
            g_StopEvent = NULL;
        }
    }
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);

        char moduleName[MAX_PATH] = { 0 };
        GetModuleFileNameA(NULL, moduleName, MAX_PATH);
        if (strstr(moduleName, "speed.exe") || strstr(moduleName, "SPEED.EXE")) {
            InitMod();
        }
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        ShutdownMod();
    }
    return TRUE;
}
