#pragma once
// MTB Adaptive Kernel 1.0 (R13 CP44) - opt-in shared worker budget.
//
// * Disabled by default. With Config::enabled == false every submit() runs on
//   the caller's thread, which is the existing execution path.
// * One shared worker budget, sized to leave `reserved_threads` hardware
//   threads for render, physics, audio and input.
// * Three bounded queues: FrameCritical > Interactive > Background.
//   Worker 0 is protected: it never takes Background work, so frame-critical
//   work always has a worker that is not stuck in a long batch.
// * Cancellation through std::stop_token, deadlines checked at dequeue,
//   overload policy (Reject or RunInline), exceptions captured per job
//   (the worker survives), memory admission for Background jobs.
// * deterministic_reduce(): fixed chunking independent of worker count and
//   ordered combination, so the result is bitwise identical for any number of
//   workers, including the disabled/inline path.
// C++20 (std::stop_token, std::jthread). No allocation on the worker loop
// other than the job record itself.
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
  bool protect_worker0 = true;   // worker 0 never runs Background jobs
  // Background admission: reject when memory_in_use() + estimate > limit.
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
  unsigned workers = 0;
  bool enabled = false;
};

namespace detail {
template <class T> struct State {
  std::mutex m;
  std::condition_variable cv;
  Status status = Status::Pending;
  std::optional<T> value;
  std::string error;
  void finish(Status s) {
    { std::lock_guard l(m); status = s; }
    cv.notify_all();
  }
};
struct Unit {};
inline thread_local bool on_worker = false;
} // namespace detail

template <class T> class Ticket {
public:
  Ticket() = default;
  explicit Ticket(std::shared_ptr<detail::State<T>> s) : s_(std::move(s)) {}
  bool valid() const noexcept { return bool(s_); }
  Status wait() const {
    std::unique_lock l(s_->m);
    s_->cv.wait(l, [&] { return s_->status != Status::Pending; });
    return s_->status;
  }
  template <class Rep, class Per> std::optional<Status> wait_for(std::chrono::duration<Rep, Per> d) const {
    std::unique_lock l(s_->m);
    if (!s_->cv.wait_for(l, d, [&] { return s_->status != Status::Pending; })) return std::nullopt;
    return s_->status;
  }
  Status status() const { std::lock_guard l(s_->m); return s_->status; }
  // Copy of the value after a successful wait(); throws otherwise. Returned
  // by value so `const auto& r = k.submit(...).get();` never dangles.
  T get() const { require_ok(); std::lock_guard l(s_->m); return *s_->value; }
  // Moves the value out (once) to avoid copying large results.
  T take() { require_ok(); std::lock_guard l(s_->m); return std::move(*s_->value); }
  std::string error() const { std::lock_guard l(s_->m); return s_->error; }

private:
  void require_ok() const {
    if (wait() != Status::Ok) throw std::runtime_error(std::string("kernel job ") + to_string(status()) + ": " + error());
  }
  std::shared_ptr<detail::State<T>> s_;
};

class Kernel {
  struct Job {
    std::function<void()> run;          // sets Ok or Failed
    std::function<void(Status)> abandon; // sets Cancelled / DeadlineMissed
    Clock::time_point deadline;
    std::stop_token stop;
  };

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

  // Stops workers and cancels everything still queued. Idempotent.
  void shutdown() {
    std::deque<Job> drop[3];
    {
      std::lock_guard l(m_);
      if (closed_) return;
      closed_ = true;
      for (int p = 0; p < 3; ++p) drop[p].swap(q_[p]);
    }
    cv_.notify_all();
    for (auto &t : threads_) t.request_stop();
    cv_.notify_all();
    for (auto &t : threads_) if (t.joinable()) t.join();
    // After shutdown submit() falls back to the inline (existing) path.
    { std::lock_guard l(sm_); stats_.workers = 0; }
    for (auto &d : drop) for (auto &j : d) { j.abandon(Status::Cancelled); bump(&Stats::cancelled); }
  }

  template <class F> auto submit(Priority p, F f, Options o = {}) {
    using R0 = std::invoke_result_t<F &>;
    using R = std::conditional_t<std::is_void_v<R0>, detail::Unit, R0>;
    auto s = std::make_shared<detail::State<R>>();
    bump(&Stats::submitted);
    auto run = [s, f = std::move(f), this]() mutable {
      try {
        if constexpr (std::is_void_v<R0>) { f(); s->value.emplace(); }
        else s->value.emplace(f());
        s->finish(Status::Ok);
        bump(&Stats::completed);
      } catch (const std::exception &e) {
        { std::lock_guard l(s->m); s->error = e.what(); }
        s->finish(Status::Failed); bump(&Stats::failed);
      } catch (...) {
        { std::lock_guard l(s->m); s->error = "unknown exception"; }
        s->finish(Status::Failed); bump(&Stats::failed);
      }
    };
    auto abandon = [s](Status st) { s->finish(st); };
    Ticket<R> t(s);
    if (o.stop.stop_requested()) { abandon(Status::Cancelled); bump(&Stats::cancelled); return t; }
    if (Clock::now() > o.deadline) { abandon(Status::DeadlineMissed); bump(&Stats::deadline_missed); return t; }
    // Inline path: disabled kernel, no workers, or nested submit from a worker
    // that would otherwise wait on itself.
    if (!enabled() || detail::on_worker) { bump(&Stats::inline_runs); run(); return t; }
    if (p == Priority::Background && cfg_.memory_limit && cfg_.memory_in_use &&
        cfg_.memory_in_use() + o.memory_estimate > cfg_.memory_limit) {
      abandon(Status::Rejected); bump(&Stats::rejected); return t;
    }
    const int pi = int(p);
    {
      std::unique_lock l(m_);
      if (closed_) { l.unlock(); abandon(Status::Cancelled); bump(&Stats::cancelled); return t; }
      if (q_[pi].size() >= cfg_.capacity[pi]) {
        l.unlock();
        // Frame-critical work is never dropped: it runs on the caller.
        if (o.overflow == Overflow::RunInline || p == Priority::FrameCritical) { bump(&Stats::inline_runs); run(); }
        else { abandon(Status::Rejected); bump(&Stats::rejected); }
        return t;
      }
      q_[pi].push_back(Job{std::move(run), std::move(abandon), o.deadline, o.stop});
      auto &hw = stats_.queue_high_water[pi];
      hw = std::max(hw, q_[pi].size());
    }
    cv_.notify_all();
    return t;
  }

  // Deterministic chunked reduction. Chunk boundaries depend only on n and
  // grain; partial results are combined in chunk order on the caller.
  template <class R, class ChunkFn, class Combine>
  std::pair<Status, R> deterministic_reduce(std::size_t n, std::size_t grain, R init, ChunkFn chunk,
                                            Combine combine, Priority p = Priority::Interactive,
                                            std::stop_token stop = {}) {
    grain = std::max<std::size_t>(1, grain);
    const std::size_t chunks = (n + grain - 1) / grain;
    std::vector<Ticket<R>> parts;
    parts.reserve(chunks);
    for (std::size_t c = 0; c < chunks; ++c) {
      const std::size_t b = c * grain, e = std::min(n, b + grain);
      Options o; o.stop = stop; o.overflow = Overflow::RunInline;
      parts.push_back(submit(p, [=, &chunk] { return chunk(b, e); }, o));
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

  Stats stats() const { std::lock_guard l(sm_); return stats_; }
  unsigned stats_workers() const { std::lock_guard l(sm_); return stats_.workers; }

private:
  void bump(std::uint64_t Stats::*f) { std::lock_guard l(sm_); ++(stats_.*f); }

  bool take(unsigned idx, Job &out) {
    const int last = lanes(idx);
    for (int p = 0; p <= last; ++p)
      if (!q_[p].empty()) { out = std::move(q_[p].front()); q_[p].pop_front(); return true; }
    return false;
  }
  // Highest priority index worker idx may take (called with m_ held). With a
  // single worker nothing is protected, otherwise Background would starve.
  int lanes(unsigned idx) const noexcept { return (cfg_.protect_worker0 && idx == 0 && active_ > 1) ? 1 : 2; }

  void loop(unsigned idx, std::stop_token st) {
    detail::on_worker = true;
    for (;;) {
      Job j;
      {
        std::unique_lock l(m_);
        cv_.wait(l, [&] { return st.stop_requested() || closed_ || has_work_for(idx); });
        if (st.stop_requested() || closed_) return;
        if (!take(idx, j)) continue;
      }
      if (j.stop.stop_requested()) { j.abandon(Status::Cancelled); bump(&Stats::cancelled); continue; }
      if (Clock::now() > j.deadline) { j.abandon(Status::DeadlineMissed); bump(&Stats::deadline_missed); continue; }
      j.run();
    }
  }
  bool has_work_for(unsigned idx) const {
    if (active_ == 0) return false; // startup not yet published
    const int last = lanes(idx);
    for (int p = 0; p <= last; ++p) if (!q_[p].empty()) return true;
    return false;
  }

  Config cfg_;
  mutable std::mutex m_;
  std::condition_variable_any cv_;
  std::deque<Job> q_[3];
  bool closed_ = false;
  unsigned active_ = 0; // guarded by m_
  mutable std::mutex sm_;
  Stats stats_;
  std::vector<std::jthread> threads_;
};

} // namespace mtb::kernel
