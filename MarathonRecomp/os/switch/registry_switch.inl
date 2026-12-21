#include <os/registry.h>

// TODO: persist to a file under sdmc:/switch/MarathonRecomp/
inline bool os::registry::Init()
{
    return false;
}

template<typename T>
bool os::registry::ReadValue(const std::string_view& name, T& data)
{
    return false;
}

template<typename T>
bool os::registry::WriteValue(const std::string_view& name, const T& data)
{
    return false;
}
