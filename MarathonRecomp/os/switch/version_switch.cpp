#include <os/version.h>
#include <os/switch/libnx.h>

os::version::OSVersion os::version::GetOSVersion()
{
    u32 version = hosversionGet();

    return { HOSVER_MAJOR(version), HOSVER_MINOR(version), HOSVER_MICRO(version) };
}
