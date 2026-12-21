#include <os/process.h>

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
    // No process spawning on Switch (chain-loading would need envSetNextLoad).
    return false;
}

void os::process::CheckConsole()
{
    g_consoleVisible = false;
}

void os::process::ShowConsole()
{
}
