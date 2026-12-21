#include "audren_driver.h"

#include <os/logger.h>

AudrenAudioDriver::AudrenAudioDriver(bool surround)
{
    // audout only does stereo; audio.cpp downmixes when m_channels == 2.
    m_channels = 2;

    if (R_FAILED(audoutInitialize()))
    {
        LOG_ERROR("Failed to init audout");
        return;
    }

    m_pMemory = static_cast<int16_t*>(aligned_alloc(BUFFER_SIZE, BUFFER_SIZE * BUFFER_COUNT));

    if (!m_pMemory || R_FAILED(audoutStartAudioOut()))
    {
        LOG_ERROR("Failed to start audout");
        return;
    }

    for (size_t i = 0; i < BUFFER_COUNT; i++)
    {
        m_buffers[i].buffer = reinterpret_cast<uint8_t*>(m_pMemory) + i * BUFFER_SIZE;
        m_buffers[i].buffer_size = BUFFER_SIZE;
    }

    m_started = true;
}

AudrenAudioDriver::~AudrenAudioDriver()
{
    if (m_started)
        audoutStopAudioOut();

    audoutExit();
    free(m_pMemory);
}

void AudrenAudioDriver::Reclaim()
{
    AudioOutBuffer* pReleased = nullptr;
    u32 count = 0;

    while (R_SUCCEEDED(audoutGetReleasedAudioOutBuffer(&pReleased, &count)) && count)
    {
        m_inFlight[pReleased - m_buffers] = false;
        m_queued--;
    }
}

int AudrenAudioDriver::GetQueuedBytes()
{
    if (!m_started)
        return -1;

    Reclaim();

    return m_queued * XAUDIO_NUM_SAMPLES * m_channels * sizeof(float);
}

void AudrenAudioDriver::Put(const float* pSamples, uint32_t frameCount)
{
    if (!m_started)
        return;

    Reclaim();

    for (size_t i = 0; i < BUFFER_COUNT; i++)
    {
        if (m_inFlight[i])
            continue;

        auto* pDst = static_cast<int16_t*>(m_buffers[i].buffer);

        for (uint32_t j = 0; j < frameCount * m_channels; j++)
        {
            float s = pSamples[j] * 32767.0f;
            pDst[j] = static_cast<int16_t>(s > 32767.0f ? 32767.0f : (s < -32768.0f ? -32768.0f : s));
        }

        m_buffers[i].data_size = frameCount * m_channels * sizeof(int16_t);

        if (R_SUCCEEDED(audoutAppendAudioOutBuffer(&m_buffers[i])))
        {
            m_inFlight[i] = true;
            m_queued++;
        }

        return;
    }

    // Ring full: drop the frame.
}
