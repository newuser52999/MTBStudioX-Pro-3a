#pragma once
// MTB Adaptive Kernel 1.0 (R13 CP44) - opt-in shared worker budget.
//
// * Disabled by default. With Config::enabled == false every submit() runs on
//   the caller's thread, which is the existing execution path.
// * One shared worker budget, sized to leave `reserved_threads` hardware
//   threads for render, physics, audio and input.
// * Three bounded queues: FrameCritical > Interactive > Background.
//   With two or more workers, worker 0 is reserved for FrameCritical work, so
//   frame work never waits behind an Interactive or Background job.
// * Cancellation through std::stop_token (checked at submit and at dequeue; a
//   job that is already running must poll its own token), deadlines checked at
//   dequeue, overload policy (Reject or RunInline; FrameCritical is never
//   rejected), exceptions captured per job (the worker survives), memory
//   admission for Background jobs including admitted-but-unfinished estimates.
// * deterministic_reduce(): chunking depends only on n and grain; results are
//   combined in chunk order, so output is bitwise identical for any worker
//   count, including the disabled/inline path.
// * Blocking waits help instead of blocking: when a worker thread (of any
//   kernel) waits on a ticket whose job has not started, it claims and runs
//   that job itself. Jobs that wait on later jobs therefore cannot deadlock on
//   a busy or reserved worker. Non-worker threads (e.g. the frame thread) never
//   run other jobs while waiting.
// * shutdown() cancels queued jobs; afterwards submit() runs inline. Called
//   from a non-worker thread it also joins the workers. Called from one of this
//   kernel's workers it only cancels and signals (joining peers there could
//   deadlock); the destructor joins later. Destroying the kernel from one of
//   its own workers is not supported (it would self-join).
// C++20 (std::stop_token, std::jthread).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace mtb::kernel {

enum class Priority : std::uint8_t { FrameCritical = 0, Interactive = 1, Background = 2 };
enum class Status : std::uint8_t { Pending, Ok, Cancelled, DeadlineMissed, Rejected, Failed };
enum class Overflow : std::uint8_t { Reject, RunInline };

inline const char *to_string(Status s) noexcept {
  switch (s) {
  case Status::Pending: return "pending";
  case Status::Ok: return "ok";
  case Status::Cancelled: return "cancelled";
  case Status::DeadlineMissed: return "deadline_missed";
  case Status::Rejected: return "rejected";
  case Status::Failed: return "failed";
  }
  return "?";
}

using Clock = std::chrono::steady_clock;

struct Config {
  bool enabled = false;          // opt-in; false keeps the existing inline path
  unsigned workers = 0;          // 0 = auto (hardware threads - reserved)
  unsigned reserved_threads = 2; // left free for frame threads
  std::size_t capacity[3] = {64, 256, 1024};
  bool protect_worker0 = true;   // worker 0 runs FrameCritical only (>= 2 workers)
  // Background admission: reject when memory_in_use() + reserved + estimate > limit.
  std::function<std::size_t()> memory_in_use;
  std::size_t memory_limit = 0;  // 0 = no memory admission

  // MTB_ADAPTIVE_KERNEL=1 enables; MTB_KERNEL_WORKERS=N overrides the count.
  static Config from_environment() {
    Config c;
    if (const char *e = std::getenv("MTB_ADAPTIVE_KERNEL")) c.enabled = e[0] == '1';
    if (const char *w = std::getenv("MTB_KERNEL_WORKERS")) {
      const long n = std::strtol(w, nullptr, 10);
      if (n >= 0 && n <= 256) c.workers = unsigned(n);
    }
    return c;
  }
};

struct Options {
  Clock::time_point deadline = Clock::time_point::max();
  std::stop_token stop{};
  Overflow overflow = Overflow::Reject;
  std::size_t memory_estimate = 0;
};

struct Stats {
  std::uint64_t submitted = 0, completed = 0, inline_runs = 0, rejected = 0,
                cancelled = 0, deadline_missed = 0, failed = 0;
  std::size_t queue_high_water[3] = {0, 0, 0};
  std::size_t memory_reserved = 0;
  unsigned workers = 0;
  bool enabled = false;
};

class Kernel;
namespace detail {
struct Claim { // exactly one of run/drop executes per job
  std::atomic<bool> claimed{false};
  std::function<void()> body;          // runs the job, sets Ok/Failed
  std::function<void(Status)> abandon; // sets Cancelled/DeadlineMissed/Rejected
  std::stop_token stop;
  std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max();
  bool run() {
    if (claimed.exchange(true)) return false;
    if (stop.stop_requested()) abandon(Status::Cancelled);
    else if (std::chrono::steady_clock::now() > deadline) abandon(Status::DeadlineMissed);
    else body();
    body = nullptr; abandon = nullptr; // release captures promptly (winner only)
    return true;
  }
  bool drop(Status st) {
    if (claimed.exchange(true)) return false;
    abandon(st);
    body = nullptr; abandon = nullptr;
    return true;
  }
};
template <class T> struct State : Claim {
  std::mutex m;
  std::condition_variable cv;
  Status status = Status::Pending;
  std::optional<T> value;
  bool taken = false;
  std::string error;
  void finish(Status s) {
    { std::lock_guard l(m); status = s; }
    cv.notify_all();
  }
};
struct Unit {};
// The kernel whose worker is running on this thread (nullptr elsewhere).
inline thread_local const Kernel *current_kernel = nullptr;
// On a worker thread, run a not-yet-started job instead of blocking on it.
inline void help(Claim &c) { if (current_kernel) c.run(); }
} // namespace detail

template <class T> class Ticket {
public:
  Ticket() = default;
  explicit Ticket(std::shared_ptr<detail::State<T>> s) : s_(std::move(s)) {}
  bool valid() const noexcept { return bool(s_); }
  Status wait() const {
    check();
    detail::help(*s_);
    std::unique_lock l(s_->m);
    s_->cv.wait(l, [&] { return s_->status != Status::Pending; });
    return s_->status;
  }
  // Very long waits (beyond ~100 years, e.g. duration::max()) behave as wait();
  // libstdc++ overflows internally on such durations.
  template <class Rep, class Per> std::optional<Status> wait_for(std::chrono::duration<Rep, Per> d) const {
    check();
    // NaN or >= ~100 years behaves as wait(); libstdc++ overflows internally.
    if (!(std::chrono::duration<double>(d).count() < 3.15e9)) return wait();
    detail::help(*s_);
    std::unique_lock l(s_->m);
    if (!s_->cv.wait_for(l, d, [&] { return s_->status != Status::Pending; })) return std::nullopt;
    return s_->status;
  }
  Status status() const { check(); std::lock_guard l(s_->m); return s_->status; }
  // Copy of the value after a successful wait(); throws otherwise. Returned
  // by value so `const auto& r = k.submit(...).get();` never dangles.
  T get() const {
    require_ok();
    std::lock_guard l(s_->m);
    if (s_->taken) throw std::logic_error("kernel ticket value already taken");
    return *s_->value;
  }
  // Moves the value out once; a second take() or a later get() throws.
  T take() {
    require_ok();
    std::lock_guard l(s_->m);
    if (s_->taken) throw std::logic_error("kernel ticket value already taken");
    s_->taken = true;
    return std::move(*s_->value);
  }
  std::string error() const { check(); std::lock_guard l(s_->m); return s_->error; }

private:
  void check() const { if (!s_) throw std::logic_error("empty kernel ticket"); }
  void require_ok() const {
    if (wait() != Status::Ok) throw std::runtime_error(std::string("kernel job ") + to_string(status()) + ": " + error());
  }
  std::shared_ptr<detail::State<T>> s_;
};

class Kernel {
  struct Job { std::shared_ptr<detail::Claim> c; };

public:
  explicit Kernel(Config c = {}) : cfg_(std::move(c)) {
    stats_.enabled = cfg_.enabled;
    if (!cfg_.enabled) return;
    unsigned n = cfg_.workers;
    if (n == 0) {
      const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
      n = hw > cfg_.reserved_threads ? hw - cfg_.reserved_threads : 1u;
    }
    {
      // Workers wait on m_ until the final count is published, so the
      // protected-worker rule never sees a partial count.
      std::lock_guard l(m_);
      try {
        for (unsigned i = 0; i < n; ++i) threads_.emplace_back([this, i](std::stop_token st) { loop(i, st); });
      } catch (...) {
        // Thread creation failed: keep whatever started; zero workers = inline.
      }
      active_ = unsigned(threads_.size());
    }
    { std::lock_guard l(sm_); stats_.workers = active_; }
    cv_.notify_all();
  }
  Kernel(const Kernel &) = delete;
  Kernel &operator=(const Kernel &) = delete;
  ~Kernel() { shutdown(); }

  bool enabled() const { return cfg_.enabled && stats_workers() > 0; }
  unsigned workers() const { return stats_workers(); }

  // Cancels everything still queued and signals the workers to stop. From a
  // non-worker thread it then joins them (idempotent; concurrent non-worker
  // callers serialise). From one of this kernel's workers it returns without
  // joining; the destructor joins. Either way enabled() is false afterwards and
  // later submit() calls run inline.
  void shutdown() {
    const bool on_own_worker = detail::current_kernel == this;
    std::unique_lock once(shutdown_m_, std::defer_lock);
    if (on_own_worker) { if (!once.try_lock()) return; } else once.lock();
    std::deque<Job> drop[3];
    bool first = false;
    {
      std::lock_guard l(m_);
      if (!closed_) { closed_ = first = true; for (int p = 0; p < 3; ++p) drop[p].swap(q_[p]); }
    }
    if (first) {
      { std::lock_guard l(sm_); stats_.workers = 0; } // submits now run inline
      for (auto &d : drop) for (auto &j : d) j.c->drop(Status::Cancelled);
      for (auto &t : threads_) t.request_stop();
      cv_.notify_all();
    }
    if (!on_own_worker)
      for (auto &t : threads_) if (t.joinable()) t.join();
  }

  template <class F> auto submit(Priority p, F f, Options o = {}) {
    using R0 = std::invoke_result_t<F &>;
    using R = std::conditional_t<std::is_void_v<R0>, detail::Unit, R0>;
    auto s = std::make_shared<detail::State<R>>();
    bump(&Stats::submitted);
    const bool background = p == Priority::Background;
    std::size_t reserve = 0;
    // Memory admission (enabled kernels only; the disabled path is unchanged).
    if (cfg_.enabled && background && cfg_.memory_limit && cfg_.memory_in_use) {
      if (!admit(o.memory_estimate)) { s->claimed = true; bump(&Stats::rejected); s->finish(Status::Rejected); return Ticket<R>(s); }
      reserve = o.memory_estimate;
    }
    auto release = [this, reserve] { if (reserve) reserved_.fetch_sub(reserve); };
    // Body and abandon capture the state by raw pointer: the state owns them
    // (no shared_ptr cycle) and they only run through a live shared_ptr.
    detail::State<R> *sp = s.get();
    s->body = [sp, f = std::move(f), this, release]() mutable {
      try {
        if constexpr (std::is_void_v<R0>) { f(); sp->value.emplace(); }
        else sp->value.emplace(f());
        release(); bump(&Stats::completed); sp->finish(Status::Ok);
      } catch (const std::exception &e) {
        release(); bump(&Stats::failed);
        { std::lock_guard l(sp->m); sp->error = e.what(); }
        sp->finish(Status::Failed);
      } catch (...) {
        release(); bump(&Stats::failed);
        { std::lock_guard l(sp->m); sp->error = "unknown exception"; }
        sp->finish(Status::Failed);
      }
    };
    s->abandon = [sp, this, release](Status st) {
      release();
      bump(st == Status::Cancelled ? &Stats::cancelled : st == Status::DeadlineMissed ? &Stats::deadline_missed : &Stats::rejected);
      sp->finish(st);
    };
    s->stop = o.stop;
    s->deadline = o.deadline;
    Ticket<R> t(s);
    if (o.stop.stop_requested()) { s->drop(Status::Cancelled); return t; }
    if (Clock::now() > o.deadline) { s->drop(Status::DeadlineMissed); return t; }
    // Inline path: disabled or shut-down kernel, no workers, or a nested
    // submit from one of *this* kernel's workers (which would wait on itself).
    if (!enabled() || detail::current_kernel == this) { bump(&Stats::inline_runs); s->run(); return t; }
    const int pi = int(p);
    {
      std::unique_lock l(m_);
      if (closed_) { l.unlock(); bump(&Stats::inline_runs); s->run(); return t; } // shutting down: inline
      if (q_[pi].size() >= cfg_.capacity[pi]) {
        l.unlock();
        // Frame-critical work is never dropped: it runs on the caller.
        if (o.overflow == Overflow::RunInline || p == Priority::FrameCritical) { bump(&Stats::inline_runs); s->run(); }
        else s->drop(Status::Rejected);
        return t;
      }
      try { q_[pi].push_back(Job{s}); }
      catch (...) { l.unlock(); s->drop(Status::Rejected); throw; } // releases the reservation
      high_water_[pi] = std::max(high_water_[pi], q_[pi].size());
    }
    cv_.notify_all();
    return t;
  }

  // Deterministic chunked reduction. Chunk boundaries depend only on n and
  // grain; partial results are combined in chunk order on the caller. Every
  // chunk job has finished before this returns or throws.
  template <class R, class ChunkFn, class Combine>
  std::pair<Status, R> deterministic_reduce(std::size_t n, std::size_t grain, R init, ChunkFn chunk,
                                            Combine combine, Priority p = Priority::Interactive,
                                            std::stop_token stop = {}) {
    grain = std::max<std::size_t>(1, grain);
    const std::size_t chunks = n / grain + (n % grain != 0); // no overflow
    // Each chunk is a job record; refuse absurd counts instead of throwing
    // from vector::reserve (or exhausting memory).
    if (chunks > max_reduce_chunks) return {Status::Rejected, R{}};
    auto fn = std::make_shared<ChunkFn>(std::move(chunk));   // shared: outlives any unwinding
    std::vector<Ticket<R>> parts;
    struct WaitAll { // runs on every exit path, including exceptions
      std::vector<Ticket<R>> &v;
      ~WaitAll() { for (auto &t : v) if (t.valid()) t.wait(); }
    } guard{parts};
    parts.reserve(chunks);
    for (std::size_t c = 0; c < chunks; ++c) {
      const std::size_t b = c * grain, e = b + std::min(grain, n - b);
      Options o; o.stop = stop; o.overflow = Overflow::RunInline;
      parts.push_back(submit(p, [fn, b, e] { return (*fn)(b, e); }, o));
    }
    R acc = std::move(init);
    Status worst = Status::Ok;
    for (auto &t : parts) {
      const Status s = t.wait();
      if (s != Status::Ok) { if (worst == Status::Ok) worst = s; continue; }
      if (worst == Status::Ok) acc = combine(std::move(acc), t.take());
    }
    return {worst, worst == Status::Ok ? std::move(acc) : R{}};
  }

  // About 0.3 KB per chunk job record: 2^16 chunks ~ 20 MB. Use a larger
  // grain for more work; 2^22 peaked at ~800 MB (review N6).
  static constexpr std::size_t max_reduce_chunks = std::size_t(1) << 16;

  Stats stats() const {
    std::size_t hw[3];
    { std::lock_guard l(m_); std::copy(high_water_, high_water_ + 3, hw); }
    std::lock_guard l(sm_);
    Stats s = stats_;
    std::copy(hw, hw + 3, s.queue_high_water);
    s.memory_reserved = reserved_.load();
    return s;
  }

private:
  unsigned stats_workers() const { std::lock_guard l(sm_); return stats_.workers; }
  void bump(std::uint64_t Stats::*f) { std::lock_guard l(sm_); ++(stats_.*f); }

  // Saturating admission that also counts admitted-but-unfinished estimates.
  bool admit(std::size_t estimate) {
    const std::size_t used = cfg_.memory_in_use();
    std::size_t cur = reserved_.load();
    for (;;) {
      const std::size_t lim = cfg_.memory_limit;
      if (estimate > lim || used > lim - estimate || cur > lim - estimate - used) return false;
      if (reserved_.compare_exchange_weak(cur, cur + estimate)) return true;
    }
  }

  // Highest priority index worker idx may take (called with m_ held). With a
  // single worker nothing is reserved, otherwise lower lanes would starve.
  int lanes(unsigned idx) const noexcept { return (cfg_.protect_worker0 && idx == 0 && active_ > 1) ? 0 : 2; }
  bool take(unsigned idx, Job &out) {
    const int last = lanes(idx);
    for (int p = 0; p <= last; ++p)
      if (!q_[p].empty()) { out = std::move(q_[p].front()); q_[p].pop_front(); return true; }
    return false;
  }
  bool has_work_for(unsigned idx) const {
    if (active_ == 0) return false; // startup not yet published
    const int last = lanes(idx);
    for (int p = 0; p <= last; ++p) if (!q_[p].empty()) return true;
    return false;
  }

  void loop(unsigned idx, std::stop_token st) {
    detail::current_kernel = this;
    for (;;) {
      Job j;
      {
        std::unique_lock l(m_);
        cv_.wait(l, [&] { return st.stop_requested() || closed_ || has_work_for(idx); });
        if (st.stop_requested() || closed_) break;
        if (!take(idx, j)) continue;
      }
      j.c->run(); // no-op if a waiting worker already claimed it
    }
    detail::current_kernel = nullptr;
  }

  Config cfg_;
  mutable std::mutex m_;
  std::condition_variable_any cv_;
  std::deque<Job> q_[3];
  std::size_t high_water_[3] = {0, 0, 0}; // guarded by m_
  bool closed_ = false;                   // guarded by m_
  unsigned active_ = 0;                   // guarded by m_
  std::atomic<std::size_t> reserved_{0};
  std::mutex shutdown_m_;
  mutable std::mutex sm_;
  Stats stats_;
  std::vector<std::jthread> threads_;
};

} // namespace mtb::kernel
