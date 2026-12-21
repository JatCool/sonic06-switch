#include <os/logger.h>
#include <os/process.h>

static FILE* g_logFile{};

// kernel/memory.cpp: prints to the boot text console, if it is still up.
extern "C" void SwitchBootConsolePrint(const char* line);

void os::logger::Init()
{
    auto root = os::process::GetExecutableRoot();

    std::error_code ec;
    std::filesystem::create_directories(root, ec);

    g_logFile = fopen((root / "log.txt").string().c_str(), "w");
    // newlib's 1 KB default means an SD write every few lines; SwitchFlushLog writes it out instead.
    if (g_logFile)
        setvbuf(g_logFile, nullptr, _IOFBF, 0x10000);

    // Without nxlink stderr goes nowhere; keep backend diagnostics (deko3d, SDL) next to the log, flushed per line.
    if (freopen((root / "stderr.txt").string().c_str(), "w", stderr))
        setvbuf(stderr, nullptr, _IOLBF, 1024); // unbuffered fprintf from several threads at once wrote garbage (newlib)
}

void os::logger::Log(const std::string_view str, ELogType type, const char* func)
{
    // "Loading file", stubs...: thousands of lines while streaming a city, from the main thread.
    if (type == ELogType::Utility)
        return;

    auto line = func ? fmt::format("[{}] {}", func, str) : std::string(str);

    SwitchBootConsolePrint(line.c_str());

    if (g_logFile)
        fmt::println(g_logFile, "{}", line);
}

// Called once a second by the GPU watchdog: a flush per line stalled the calling thread on the SD card.
void SwitchFlushLog()
{
    if (g_logFile)
        fflush(g_logFile);
}
