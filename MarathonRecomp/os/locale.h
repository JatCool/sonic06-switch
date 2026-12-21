#pragma once

#include <string>

namespace os::locale
{
    enum class Encoding
    {
        ShiftJIS
    };

    std::string ConvertToUTF8(Encoding in_encoding, const std::string& in_rStr);

#ifdef __SWITCH__
    // System language code such as "en-US" or "ja", empty on failure.
    std::string GetSystemLanguageCode();
#endif
}
