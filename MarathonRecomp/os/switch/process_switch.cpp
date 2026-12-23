#include <os/process.h>
#include "libnx.h"

// Everything lives next to the NRO's data directory on the SD card.
static const std::filesystem::path g_root = "sdmc:/switch/MarathonRecomp/";

std::filesystem::path os::process::GetExecutablePath()
{
    // shortcut: fixed path instead of argv[0] (hbmenu passes the real one), so the NRO must live here.
    return g_root / "MarathonRecomp.nro";
}

std::filesystem::path os::process::GetExecutableRoot()
{
    return g_root;
}

std::filesystem::path os::process::GetWorkingDirectory()
{
    char cwd[PATH_MAX] = {};

    if (getcwd(cwd, sizeof(cwd)) != nullptr)
        return std::filesystem::path(std::u8string_view((const char8_t*)(cwd)));

    return std::filesystem::path();
}

bool os::process::SetWorkingDirectory(const std::filesystem::path& path)
{
    return chdir(path.c_str()) == 0;
}

bool os::process::StartProcess(const std::filesystem::path& path, const std::vector<std::string>& args, std::filesystem::path work)
{
    // No process spawning on Switch. Chain-loading through hbloader is no way out either, see __libnx_exit.
    return false;
}

// Replaces libnx's weak function, which every exit ends in. That one returns to hbloader, which unmaps our code while the
// game's threads are still running it: a crash each time. Ending the whole process takes the threads with it.
extern "C" void __appExit(void);
extern "C" void NX_NORETURN __nx_exit(Result rc, LoaderReturnFn retaddr);

extern "C" void NX_NORETURN __libnx_exit(int rc)
{
    // In applet mode (from the album) the process is not ours to end; only the start error screen gets that far.
    if (appletGetAppletType() != AppletType_Application)
    {
        __appExit();
        __nx_exit(0, envGetExitFuncPtr());
    }

    // ISelfController::Exit, back to the HOME menu.
    if (R_SUCCEEDED(serviceDispatch(appletGetServiceSession_SelfController(), 0)))
    {
        while (true)
            svcSleepThread(1000000000);
    }

    svcExitProcess();
    __builtin_unreachable();
}

void os::process::CheckConsole()
{
    g_consoleVisible = false;
}

void os::process::ShowConsole()
{
}
