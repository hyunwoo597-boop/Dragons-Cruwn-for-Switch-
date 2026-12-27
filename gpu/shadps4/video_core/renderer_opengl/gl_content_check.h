// SPDX-License-Identifier: GPL-2.0-or-later
// Reads texture memory on another thread to see whether the game changed it. The Switch cannot write-protect guest
// memory, so the only way to notice is to compare content, and the render thread did that for every texture of every
// frame: a thousand cache misses each, and all 16 MiB of the glyph atlas. No GL, so it can be tested headless.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include "common/types.h"

namespace OpenGL {

class ContentChecker {
public:
    struct Job {
        const u8* data{};
        u64 size{};
        bool whole{};
        u64 hash{};               ///< valid once done and readable
        bool readable{};          ///< false: the memory went away meanwhile
        std::atomic<bool> done{}; ///< release: hash and readable are set
    };
    /// Returns false when the memory is not mapped to the end.
    using Hash = bool (*)(const Job& job, u64& hash);

    ContentChecker(Hash hash_, void (*thread_setup_)()) : hash{hash_}, thread_setup{thread_setup_} {}
    ~ContentChecker() {
        {
            std::scoped_lock lock{mutex};
            stop = true;
        }
        wake.notify_all();
        if (thread.joinable()) {
            thread.join();
        }
    }
    ContentChecker(const ContentChecker&) = delete;
    ContentChecker& operator=(const ContentChecker&) = delete;

    std::shared_ptr<Job> Submit(const u8* data, u64 size, bool whole) {
        auto job = std::make_shared<Job>();
        job->data = data;
        job->size = size;
        job->whole = whole;
        {
            std::scoped_lock lock{mutex};
            // The short ones first: they are what notices a new picture soon.
            (whole ? slow : quick).push_back(job);
            if (!thread.joinable()) {
                thread = std::thread{[this] { Run(); }};
            }
        }
        wake.notify_one();
        return job;
    }

private:
    void Run() {
        if (thread_setup) {
            thread_setup();
        }
        std::unique_lock lock{mutex};
        while (true) {
            wake.wait(lock, [this] { return stop || !quick.empty() || !slow.empty(); });
            if (stop) {
                return;
            }
            auto& queue = quick.empty() ? slow : quick;
            const std::shared_ptr<Job> job = std::move(queue.front());
            queue.pop_front();
            // The texture is gone or was looked at meanwhile: nobody waits for the answer.
            if (job.use_count() == 1) {
                continue;
            }
            lock.unlock();
            job->readable = hash(*job, job->hash);
            job->done.store(true, std::memory_order_release);
            lock.lock();
        }
    }

    Hash hash;
    void (*thread_setup)();
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::shared_ptr<Job>> quick;
    std::deque<std::shared_ptr<Job>> slow;
    std::thread thread;
    bool stop{};
};

} // namespace OpenGL
