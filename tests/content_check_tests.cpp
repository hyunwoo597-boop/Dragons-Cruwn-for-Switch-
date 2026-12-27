// SPDX-License-Identifier: GPL-2.0-or-later
// The thread that compares texture memory: answers are right, short jobs overtake long ones, abandoned ones are skipped.
#include "video_core/renderer_opengl/gl_content_check.h"
#include <cstdio>
#include <vector>
using OpenGL::ContentChecker;
static std::atomic<int> ran{};
static std::atomic<bool> hold{};
static bool Sum(const ContentChecker::Job& job, u64& hash) {
    while (hold.load()) std::this_thread::yield();
    ++ran;
    if (!job.data) return false;
    hash = 1;
    for (u64 i = 0; i < job.size; ++i) hash = hash * 31 + job.data[i];
    return true;
}
static void Wait(const auto& job) { while (!job->done.load(std::memory_order_acquire)) std::this_thread::yield(); }
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    std::vector<u8> data(100000);
    for (size_t i = 0; i < data.size(); ++i) data[i] = u8(i * 7);
    ContentChecker checker{&Sum, nullptr};
    for (int i = 0; i < 2000; ++i) {
        const u64 size = 1 + (i * 37) % 5000;
        const auto job = checker.Submit(data.data() + i, size, i % 3 == 0);
        Wait(job);
        u64 want = 1;
        for (u64 k = 0; k < size; ++k) want = want * 31 + data[i + k];
        CHECK(job->readable && job->hash == want);
    }
    const auto gone = checker.Submit(nullptr, 8, false);
    Wait(gone);
    CHECK(!gone->readable);
    hold = true;
    ran = 0;
    const auto first = checker.Submit(data.data(), 10, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(20)); // it is being worked on
    const auto slow = checker.Submit(data.data(), data.size(), true);
    for (int i = 0; i < 100; ++i) checker.Submit(data.data(), 10, i % 2 == 0); // nobody keeps these
    const auto quick = checker.Submit(data.data(), 10, false);
    hold = false;
    Wait(quick);
    Wait(slow);
    CHECK(first->done && ran == 3);
    checker.Submit(data.data(), data.size(), true); // still queued when the checker goes away
    std::printf("ok\n");
}
