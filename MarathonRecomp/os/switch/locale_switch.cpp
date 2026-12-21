#include <os/locale.h>
#include <os/switch/libnx.h>

// shortcut: newlib has no iconv, so ShiftJIS keeps only its ASCII subset (enough for debug text and
// glyph gathering); port a CP932 table if Japanese strings must render.
std::string os::locale::ConvertToUTF8(Encoding in_encoding, const std::string& in_rStr)
{
    switch (in_encoding)
    {
        case Encoding::ShiftJIS:
        {
            std::string result{};
            for (char c : in_rStr)
            {
                if (static_cast<unsigned char>(c) < 0x80)
                    result += c;
            }
            return result;
        }
    }

    assert(false && "Unimplemented.");

    return "";
}

std::string os::locale::GetSystemLanguageCode()
{
    std::string result{};

    if (R_FAILED(setInitialize()))
        return result;

    u64 code = 0;
    SetLanguage language{};

    // The code is an 8-byte NUL-padded string, e.g. "en-US". setMakeLanguage validates it against the supported list.
    if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &language)))
        result = reinterpret_cast<const char*>(&code);

    setExit();

    return result;
}
