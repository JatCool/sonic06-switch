#pragma once

#include <atomic>
#include <utility>

#ifdef __SWITCH__
#include <condition_variable>
#include <cstdint>
#include <mutex>

// Works on std::atomic and std::atomic_ref alike (anything with load()).
// libstdc++ has no futex on Switch (newlib) and its fallback for std::atomic::wait/notify is suspected of losing
// wakeups (random hangs, none of them in a GPU wait). This replacement checks the value under a mutex, so a notify
// can't be missed. Each wait site is also counted, so the GPU watchdog can report what everyone is waiting on.
namespace atomic_wait
{
    struct Site
    {
        const char* name;
        std::atomic<int> waiting{ 0 };
        Site* next = nullptr;

        explicit Site(const char* name) : name(name)
        {
            next = Head().load();
            while (!Head().compare_exchange_weak(next, this)) {}
        }

        static std::atomic<Site*>& Head()
        {
            static std::atomic<Site*> head{ nullptr };
            return head;
        }
    };

    struct Bucket
    {
        std::mutex mutex;
        std::condition_variable cv;
        std::atomic<int> waiters{ 0 };
    };

    inline Bucket& GetBucket(const void* address)
    {
        // Waiters that share a bucket wake and block each other on every notify (64 buckets: the city's workers spent
        // a good part of each frame on the mutexes), so spread the addresses widely.
        static Bucket buckets[1024];
        return buckets[(reinterpret_cast<uintptr_t>(address) * 0x9E3779B97F4A7C15ull) >> 54];
    }

    template <typename T>
    void Wait(T& value, decltype(std::declval<T&>().load()) old, Site& site, const void* key)
    {
        if (value.load() != old)
            return;

        site.waiting++;
        auto& bucket = GetBucket(key);
        // Pairs with the fence in Notify: either it sees this waiter, or the check below sees its new value.
        bucket.waiters++;
        std::atomic_thread_fence(std::memory_order_seq_cst);
        std::unique_lock lock(bucket.mutex);
        bucket.cv.wait(lock, [&] { return value.load() != old; });
        bucket.waiters--;
        site.waiting--;
    }

    template <typename T>
    void Notify(T& value, const void* key)
    {
        auto& bucket = GetBucket(key);
        // Guest locks are released constantly and almost never contended: skip the mutex and the notify system call.
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (bucket.waiters.load() == 0)
            return;

        // Taking the mutex orders this after a waiter's value check: it is either past the check or already waiting.
        { std::lock_guard lock(bucket.mutex); }
        // All, not one: a bucket is shared by several atomics.
        bucket.cv.notify_all();
    }
}

// _AT: key = address of the object an atomic_ref refers to (the bucket must not depend on the ref itself).
#define ATOMIC_WAIT_AT(value, old, key) do { static atomic_wait::Site s_site(__FILE__ ":" ATOMIC_WAIT_STR(__LINE__)); atomic_wait::Wait(value, old, s_site, key); } while (0)
#define ATOMIC_WAIT(value, old) ATOMIC_WAIT_AT(value, old, &(value))
#define ATOMIC_WAIT_STR2(x) #x
#define ATOMIC_WAIT_STR(x) ATOMIC_WAIT_STR2(x)
#define ATOMIC_NOTIFY_AT(value, key) atomic_wait::Notify(value, key)
#define ATOMIC_NOTIFY_ONE(value) atomic_wait::Notify(value, &(value))
#define ATOMIC_NOTIFY_ALL(value) atomic_wait::Notify(value, &(value))
#else
#define ATOMIC_WAIT(value, old) (value).wait(old)
#define ATOMIC_WAIT_AT(value, old, key) (value).wait(old)
#define ATOMIC_NOTIFY_AT(value, key) (value).notify_one()
#define ATOMIC_NOTIFY_ONE(value) (value).notify_one()
#define ATOMIC_NOTIFY_ALL(value) (value).notify_all()
#endif
