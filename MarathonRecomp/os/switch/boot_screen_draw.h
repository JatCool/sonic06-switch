#pragma once

// Draws the boot screen: the still picture made by switch/boot_screen/compose.js over the moving arrows of the menus.
// Has no console code, so a frame can be looked at on a PC.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

class BootScreenPicture
{
public:
    static constexpr int W = 1280, H = 720, TEXT_W = 640, TEXT_H = 40, TEXT_Y = 573;
    static constexpr size_t DATA_SIZE = W * H * 4 + 2 * TEXT_W * TEXT_H;

    BootScreenPicture(const uint8_t* data, bool isUkrainian) : m_still(W * H), m_open(W * H)
    {
        const uint8_t* text = data + W * H * 4 + (isUkrainian ? TEXT_W * TEXT_H : 0);

        for (int y = 0; y < H; y++)
        {
            for (int x = 0; x < W; x++, data += 4)
            {
                const uint32_t blue[] = { 0, uint32_t(100 - 48 * y / H), uint32_t(250 - 80 * y / H) };
                uint32_t colour[3];
                for (int i = 0; i < 3; i++)
                    colour[i] = (data[i] * data[3] + blue[i] * (255 - data[3])) / 255;

                const int textX = x - (W - TEXT_W) / 2, textY = y - TEXT_Y;
                if (textX >= 0 && textX < TEXT_W && textY >= 0 && textY < TEXT_H)
                {
                    const uint8_t alpha = text[textY * TEXT_W + textX];
                    for (auto& value : colour)
                        value += (255 - value) * alpha / 255;
                    if (alpha)
                        m_textLeft = std::min(m_textLeft, x);
                }

                m_still[y * W + x] = 0xFF000000u | colour[2] << 16 | colour[1] << 8 | colour[0];
                m_open[y * W + x] = 255 - data[3];
            }
        }
    }

    void Draw(uint32_t* pixels, int stride, float time) const
    {
        for (int y = 0; y < H; y++)
            memcpy(pixels + y * stride, &m_still[y * W], W * sizeof(uint32_t));

        // The background arrows of the menus: big ones point left, small ones right, brighter towards their side.
        const auto wave = [&](float phase) { return 0.55f + 0.45f * std::sin(time * 2.5f - phase); };
        const auto shift = 12 * std::sin(time * 0.6f);

        for (int i = 0; i < 8; i++)
        {
            const float left = -90 + i * 230 - shift;
            Arrow(pixels, stride, left, 123, 400, 434, true, 0xFFFFFF, (45 - 40 * std::clamp(left / W, 0.0f, 1.0f)) / 255 * wave(-i * 0.7f), true);
        }

        for (int i = 0; i < 10; i++)
        {
            const float left = W - 100 - i * 150 + shift;
            Arrow(pixels, stride, left, 232, 200, 217, false, 0xFFFFFF, (5 + 40 * std::clamp(left / W, 0.0f, 1.0f)) / 255 * wave(-i * 0.7f), true);
        }

        // The cursor of the menus, running, next to the text.
        for (int i = 0; i < 3; i++)
        {
            const float alpha = 0.25f + 0.75f * std::max(0.0f, std::sin(time * 6 - i * 0.9f));
            Arrow(pixels, stride, float(m_textLeft - 62 + i * 14), TEXT_Y + 10, 20, 24, false, 0xFFD84A, alpha, false);
        }
    }

private:
    std::vector<uint32_t> m_still;
    std::vector<uint8_t> m_open; // how much of the background shows through the still picture
    int m_textLeft = W;

    // The shape of images/common/arrow.dds. Colour is 0xBBGGRR.
    void Arrow(uint32_t* pixels, int stride, float left, int top, int width, int height, bool isFlipped, uint32_t colour, float alpha, bool isBehind) const
    {
        const float bar = width * 0.46f;

        for (int y = 0; y < height; y++)
        {
            const float slope = (width - bar) * (1 - std::fabs((y + 0.5f) * 2 / height - 1));
            const float x0 = left + (isFlipped ? width - bar - slope : slope), x1 = x0 + bar;
            const int begin = std::max(0, int(std::floor(x0))), end = std::min(W, int(std::ceil(x1)));

            for (int x = begin; x < end; x++)
            {
                const float edge = std::min(x + 1.0f, x1) - std::max(float(x), x0);
                const int amount = int(alpha * edge * (isBehind ? m_open[(top + y) * W + x] : 255) * 257);
                uint32_t& pixel = pixels[(top + y) * stride + x];
                uint32_t result = 0xFF000000u;

                for (int shift = 0; shift < 24; shift += 8)
                {
                    const int old = pixel >> shift & 0xFF;
                    result |= uint32_t(old + ((int(colour >> shift & 0xFF) - old) * amount >> 16)) << shift;
                }

                pixel = result;
            }
        }
    }
};
