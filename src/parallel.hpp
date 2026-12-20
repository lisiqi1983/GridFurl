#pragma once
#include <algorithm>
#include <atomic>
#include <exception>
#include <thread>
#include <vector>
#include <mutex>

#ifndef GF_NS
#define GF_NS gf
#endif
namespace GF_NS {
// A worker owns all mutable scratch memory. Scheduling never enters the
// bitstream. Results are merged in tile order.
template <class F> void parallel(unsigned n, unsigned jobs, F run) {
    jobs = std::min(jobs, n);
    if (jobs <= 1) {
        unsigned at = 0;
        run([&]() { return at++; });
        return;
    }
    std::atomic<unsigned> next{0};
    std::vector<std::thread> workers;
    std::mutex lock;
    std::exception_ptr error;
    auto worker = [&]() {
        try {
            run([&]() { return next.fetch_add(1, std::memory_order_relaxed); });
        } catch (...) {
            next.store(n);
            std::lock_guard<std::mutex> guard(lock);
            if (!error)
                error = std::current_exception();
        }
    };
    try {
        for (unsigned i = 1; i < jobs; ++i)
            workers.emplace_back(worker);
        worker();
    } catch (...) {
        next.store(n);
        for (auto &t : workers)
            t.join();
        throw;
    }
    for (auto &t : workers)
        t.join();
    if (error)
        std::rethrow_exception(error);
}
} // namespace GF_NS
