// RenderCommandBatch against one-by-one enqueue: same commands in the same order, from two producers, and the time per command.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <iterator>
#include <thread>
#include <vector>
#include <blockingconcurrentqueue.h>
#include "render_command.h" // the real one; video.h next to this file stands in for the engine's

moodycamel::BlockingConcurrentQueue<RenderCommand, RenderQueueTraits> g_renderQueue;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static constexpr uint32_t N = 6000000;
static void Consume(uint32_t total, uint32_t* next)
{
    RenderCommand commands[32];
    for (uint32_t seen = 0; seen < total;)
    {
        size_t count = g_renderQueue.wait_dequeue_bulk(commands, std::size(commands));
        for (size_t i = 0; i < count; i++, seen++)
        {
            // index = producer, texture = sequence number; every 97th command is a direct one with a larger payload.
            uint32_t producer, value;
            if (auto* set = std::get_if<RenderCommands::SetTexture>(&commands[i])) { producer = set->index; value = uint32_t(uintptr_t(set->texture)); }
            else { auto& v = std::get<RenderCommands::Clear>(commands[i]); producer = v.flags; value = v.stencil; CHECK(v.color[3] == 4.0f && v.z == 5.0f); }
            CHECK(producer < 2 && value == next[producer]);
            next[producer]++;
        }
    }
    CHECK(g_renderQueue.size_approx() == 0);
}

static double Produce(uint32_t producer, bool batched)
{
    static RenderCommandBatch batches[2];
    auto& batch = batches[producer];
    auto start = std::chrono::steady_clock::now();
    for (uint32_t i = 0; i < N; i++)
    {
        if (i % 97 == 0) // like a texture upload: hand over what is gathered, then go straight to the queue
        {
            batch.submit();
            g_renderQueue.enqueue(RenderCommands::Clear { producer, { 1, 2, 3, 4 }, 5.0f, i });
        }
        else
        {
            RenderCommands::SetTexture command { producer, reinterpret_cast<GuestTexture*>(uintptr_t(i)) };
            if (batched) batch.enqueue(command); else g_renderQueue.enqueue(command);
        }
    }
    batch.submit();
    batch.submit(); // empty: must do nothing
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / N;
}

int main()
{
    for (bool batched : { false, true, false, true })
    {
        uint32_t next[2] {};
        std::thread consumer(Consume, N, next);
        double ns = Produce(0, batched);
        consumer.join();
        CHECK(next[0] == N);
        printf("%s: %.1f ns per command\n", batched ? "batched   " : "one by one", ns);
    }
    uint32_t next[2] {};
    std::thread consumer(Consume, 2 * N, next), other([] { Produce(1, false); });
    Produce(0, true);
    other.join();
    consumer.join();
    CHECK(next[0] == N && next[1] == N);
    puts("ok");
}
