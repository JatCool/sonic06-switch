#pragma once

#include <Marathon.inl>

namespace Sonicteam::SoX::Audio
{
    // Guest layout is one big-endian u32 (bank << 16 | sound). No union with an anonymous struct:
    // GCC rejects be<> (it has constructors) inside one.
    struct Sound
    {
        be<uint16_t> SoundBankID;
        be<uint16_t> SoundID;

        explicit Sound(const uint32_t in_id)
            : SoundBankID(in_id >> 16), SoundID(in_id & 0xFFFF) {}

        Sound(const uint16_t in_soundBankId, const uint16_t in_soundId)
            : SoundBankID(in_soundBankId), SoundID(in_soundId) {}

        uint32_t ID() const
        {
            return (uint32_t(SoundBankID) << 16) | SoundID;
        }
    };

    MARATHON_ASSERT_OFFSETOF(Sound, SoundBankID, 0x00);
    MARATHON_ASSERT_OFFSETOF(Sound, SoundID, 0x02);
    MARATHON_ASSERT_SIZEOF(Sound, 0x04);
}
