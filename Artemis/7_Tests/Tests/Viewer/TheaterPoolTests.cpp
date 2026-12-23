#include <gtest/gtest.h>

import DevTools.Viewer.Theater.System;
import std;

// The threads that pose the runs of the theater (TL2): every part of the work once, nobody inside a work that ended, and the errors of any thread given to the caller.

namespace
{
    using DevTools::Viewer::Theater::System::TheaterPool;
}

TEST(TheaterPoolTests, EveryIndexIsWorkedOnce)
{
    for (const std::size_t threads : { 1uz, 2uz, 4uz, 8uz })
    {
        TheaterPool pool{ threads };
        for (const std::size_t count : { 0uz, 1uz, 31uz, 32uz, 33uz, 64uz, 5000uz })
        {
            for (const std::size_t chunk : { 1uz, 7uz, 32uz, 10'000uz })
            {
                std::vector<std::atomic<int>> worked(count);
                pool.Run(count, chunk, [&](std::size_t first, std::size_t last)
                    {
                        EXPECT_LT(first, last);
                        EXPECT_LE(last - first, chunk);
                        for (std::size_t index{ first }; index < last; ++index) worked[index].fetch_add(1, std::memory_order_relaxed);
                    });
                EXPECT_TRUE(std::ranges::all_of(worked, [](const std::atomic<int>& each) { return each.load() == 1; })) << threads << " " << count << " " << chunk;
            }
        }
    }
}

TEST(TheaterPoolTests, NobodyIsInsideAWorkThatEnded)
{
    // Each work is a local of its round, gone when Run returns: a helper that wakes late may not touch it, nor take a part of the next one twice.
    TheaterPool pool{ 4 };
    for (std::size_t round{ 0 }; round < 20'000; ++round)
    {
        const std::size_t count{ 2 + (round % 9) };
        auto worked{ std::make_unique<std::array<std::atomic<std::size_t>, 16>>() };
        std::atomic<int> inside{ 0 };
        pool.Run(count, 1, [&, tag = round + 1](std::size_t first, std::size_t)
            {
                inside.fetch_add(1);
                (*worked)[first].fetch_add(tag);
                inside.fetch_sub(1);
            });
        ASSERT_EQ(inside.load(), 0) << round;
        for (std::size_t index{ 0 }; index < 16; ++index) ASSERT_EQ((*worked)[index].load(), index < count ? round + 1 : 0) << round;
    }
}

TEST(TheaterPoolTests, SeveralThreadsWork)
{
    // Every part waits for another one to be inside, so one thread alone would not finish before the limit.
    TheaterPool pool{ 4 };
    std::atomic<int> inside{ 0 };
    std::atomic<int> most{ 0 };
    pool.Run(4, 1, [&](std::size_t, std::size_t)
        {
            const int now{ inside.fetch_add(1) + 1 };
            int seen{ most.load() };
            while (seen < now && !most.compare_exchange_weak(seen, now)) {}
            const auto start{ std::chrono::steady_clock::now() };
            while (most.load() < 4 && std::chrono::steady_clock::now() - start < std::chrono::seconds{ 5 }) std::this_thread::yield();
            inside.fetch_sub(1);
        });
    EXPECT_EQ(most.load(), 4);
}

TEST(TheaterPoolTests, AnErrorReachesTheCallerAndThePoolGoesOn)
{
    TheaterPool pool{ 4 };
    for (std::size_t round{ 0 }; round < 500; ++round)
    {
        // The part that fails is another one each round, so both the caller and the helpers come to it.
        const std::size_t broken{ round % 64 };
        EXPECT_THROW(pool.Run(64, 1, [broken](std::size_t first, std::size_t)
            {
                if (first == broken) throw std::runtime_error{ "broken" };
            }), std::runtime_error);

        std::atomic<std::size_t> worked{ 0 };
        pool.Run(64, 1, [&](std::size_t, std::size_t) { worked.fetch_add(1); });
        ASSERT_EQ(worked.load(), 64u) << round;
    }

    // Every part fails: one error comes out.
    EXPECT_THROW(pool.Run(64, 1, [](std::size_t, std::size_t) { throw std::runtime_error{ "all" }; }), std::runtime_error);
}

TEST(TheaterPoolTests, ItCanGoAwayAtOnce)
{
    for (int round{ 0 }; round < 200; ++round)
    {
        TheaterPool idle{ 4 };
        TheaterPool used{ 4 };
        std::atomic<std::size_t> worked{ 0 };
        used.Run(8, 1, [&](std::size_t, std::size_t) { worked.fetch_add(1); });
        ASSERT_EQ(worked.load(), 8u);
    }
}