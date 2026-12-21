#pragma once

#include <apu/audio.h>
#include <os/switch/libnx.h>

// Uses libnx audout (48 kHz, stereo s16): a fixed ring of one-frame buffers.
class AudrenAudioDriver : public AudioDriver
{
public:
    explicit AudrenAudioDriver(bool surround);
    ~AudrenAudioDriver() override;

    int GetQueuedBytes() override;
    void Put(const float* pSamples, uint32_t frameCount) override;

private:
    static constexpr size_t BUFFER_COUNT = 12; // > MAX_LATENCY + 1 in audio.cpp
    static constexpr size_t BUFFER_SIZE = 0x1000; // audout requires 0x1000 alignment

    void Reclaim();

    AudioOutBuffer m_buffers[BUFFER_COUNT]{};
    bool m_inFlight[BUFFER_COUNT]{};
    int16_t* m_pMemory{};
    int m_queued{};
    bool m_started{};
};
