#pragma once
// MTB Adaptive Kernel 1.1 (R13 CP44) - opt-in shared worker budget.
//
// * Disabled by default. With Config::enabled == false every submit() runs on
//   the caller's thread, which is the existing execution path.
// * One shared worker budget, sized to leave `reserved_threads` hardware
//   threads for render, physics, audio and input.
// * Three bounded queues: FrameCritical > Interactive > Background.
//   With two or more workers, worker 0 takes only FrameCritical work from the
//   queues, so frame work never waits behind an Interactive or Background job.
// * Dependencies:
//   - submit_after(deps, ...) is the supported way to express dependencies:
//     the job is queued only when every dependency has finished, so no worker
//     waits. Chains of any length run iteratively (dependency release goes
//     through a per-thread trampoline, never recursion). If a dependency did
//     not finish Ok, the dependant finishes Failed ("dependency ...") without
//     running, and so do its own dependants. Cycles cannot be expressed: a
//     dependency must already exist when the dependant is submitted.
//   - Synchronous Ticket::wait() on a worker thread helps: if the awaited job
//     has not started, the waiter claims and runs it (exactly once). Helping
//     stops at max_help_depth nested levels or when less than min_help_stack
//     bytes of the thread's stack remain. Where blocking could then never
//     finish, wait() returns Status::WaitRefused instead of blocking:
//       (a) the awaited job has not started and this worker may not help, or
//       (b) blocking would close a wait cycle (the awaited job is running on a
//           thread that is, directly or transitively, waiting on this thread).
//     get()/take() turn WaitRefused into an exception, so a job that waited
//     finishes Failed and the error reaches its dependants. This is a
//     recoverable error; use submit_after for deep or dynamic chains.
//   - Ticket::wait_for() never helps and never refuses: timeouts are honoured.
//     Non-worker threads (e.g. the frame thread) never run other jobs while
//     waiting, but waits from them are still checked for cycles.
// * Cancellation through std::stop_token (checked at submit and when a job is
//   claimed; a running job must poll its own token), deadlines checked when a
//   job is claimed, overload policy (Reject or RunInline; FrameCritical is
//   never rejected), exceptions captured per job (the worker survives),
//   memory admission for Background jobs including admitted-but-unfinished
//   estimates.
// * Lifetime: workers and queues live in a shared object, not in the Kernel,
//   and job accounting lives in a shared Core, so nothing a worker or a job
//   touches dies with the Kernel object. ~Kernel on a non-worker thread joins
//   the workers. ~Kernel on any kernel's worker never joins: it hands the
//   worker threads to a process-wide reaper thread (not a worker), which joins
//   them once they exit. No self-join or join cycle is possible.
// * deterministic_reduce(): chunking depends only on n and grain; results are
//   combined in chunk order, so output is bitwise identical for any worker
//   count, including the disabled/inline path.
// * shutdown() cancels queued jobs; afterwards submit() runs inline and
//   dependants released after shutdown finish Cancelled. From a non-worker
//   thread it also joins the workers; from any kernel's worker it only cancels
//   and signals.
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
#include <unordered_map>
#include <utility>
#include <vector>
#if defined(__linux__)
#include <pthread.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define MTB_KERNEL_HAS_SUBMIT_AFTER 1
#define MTB_KERNEL_HAS_NESTING_PROBE 1

namespace mtb::kernel {

enum class Priority : std::uint8_t { FrameCritical = 0, Interactive = 1, Background = 2 };
// WaitRefused is only ever returned by Ticket::wait(); it is never a job's own status.
enum class Status : std::uint8_t { Pending, Ok, Cancelled, DeadlineMissed, Rejected, Failed, WaitRefused };
enum class Overflow : std::uint8_t { Reject, RunInline };

inline const char *to_string(Status s) noexcept {
  switch (s) {
  case Status::Pending: return "pending";
  case Status::Ok: return "ok";
  case Status::Cancelled: return "cancelled";
  case Status::DeadlineMissed: return "deadline_missed";
  case Status::Rejected: return "rejected";
  case Status::Failed: return "failed";
  case Status::WaitRefused: return "wait_refused";
  }
  return "?";
}

using Clock = std::chrono::steady_clock;

struct Config {
  bool enabled = false;          // opt-in; false keeps the existing inline path
  unsigned workers = 0;          // 0 = auto (hardware threads - reserved)
  unsigned reserved_threads = 2; // left free for frame threads
  std::size_t capacity[3] = {64, 256, 1024};
  bool protect_worker0 = true;   // worker 0 dequeues FrameCritical only (>= 2 workers)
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
  std::uint64_t dependency_failed = 0; // subset of failed: a dependency did not finish Ok
  std::uint64_t waits_refused = 0;     // Ticket::wait() calls that returned WaitRefused
  std::size_t queue_high_water[3] = {0, 0, 0};
  std::size_t memory_reserved = 0;
  std::uint64_t purges = 0; // full-lane purges of already-helped jobs
  unsigned workers = 0;
  bool enabled = false;
};

namespace detail {
// Accounting shared by a kernel and every job it created (outlives both as needed).
struct Core {
  std::mutex m;
  Stats stats;
  std::atomic<std::size_t> reserved{0};
  std::atomic<std::uint64_t> helped{0}; // jobs claimed by a helping waiter (purge trigger)

  void bump(std::uint64_t Stats::*f) { std::lock_guard l(m); ++(stats.*f); }
  void release(std::size_t n) { if (n) reserved.fetch_sub(n); }
};

// Runs callbacks iteratively: a callback scheduled while another runs on this
// thread is queued, not nested. Dependency release and failure propagation go
// through here, so a 100000-long chain uses constant stack.
struct Trampoline {
  using Queue = std::deque<std::function<void()>>;
  static Queue *&active() { thread_local Queue *q = nullptr; return q; }
  static void run(std::function<void()> f) {
    if (auto *q = active()) { q->push_back(std::move(f)); return; }
    Queue q;
    active() = &q;
    struct Reset { ~Reset() { active() = nullptr; } } reset;
    q.push_back(std::move(f));
    while (!q.empty()) {
      auto g = std::move(q.front());
      q.pop_front();
      try { g(); } catch (...) {} // callbacks report through tickets, never throw out
    }
  }
  // Runs callbacks this thread has deferred (from inside a running callback)
  // until done() holds. Used before a thread blocks in Ticket::wait(): nobody
  // else would ever run them (review: a disabled-kernel job that waited on a
  // submit_after ticket registered inside it blocked forever).
  static bool has_pending() { auto *q = active(); return q && !q->empty(); }
  template <class Done> static void drain(Done done, int &depth, int max_depth) {
    auto *q = active();
    if (depth >= max_depth) return; // nested drains are bounded like helping
    ++depth;
    struct Back { int &d; ~Back() { --d; } } back{depth};
    while (q && !q->empty() && !done()) {
      auto g = std::move(q->front());
      q->pop_front();
      try { g(); } catch (...) {}
    }
  }
};

// Exactly one of run() / drop() takes effect per job. The job's captures are
// destroyed before the ticket is signalled; continuations fire after it.
struct Claim {
  std::atomic<bool> claimed{false};
  std::function<Status()> body; // runs the job, stores value or error, accounts; returns Ok/Failed
  std::shared_ptr<Core> core;
  std::size_t reserve = 0;
  std::stop_token stop;
  Clock::time_point deadline = Clock::time_point::max();
  std::atomic<std::thread::id> runner{}; // thread running the body (wait-cycle detection)
  std::atomic<Status> terminal{Status::Pending};
  // submit_after jobs start unreleased: nothing may run them until every
  // dependency has finished. Their dependencies are kept (guarded by cm) until
  // release so a waiting worker can help those first.
  std::atomic<bool> released{true};
  std::vector<std::shared_ptr<Claim>> deps; // guarded by cm
  std::mutex cm;
  std::vector<std::function<void(Status)>> continuations; // guarded by cm
  bool fired = false;                                     // guarded by cm

  virtual ~Claim() = default;
  virtual void signal(Status s) = 0;        // publish to waiters
  virtual void set_error(const char *e) noexcept = 0;

  void finish(Status s) {
    terminal = s;
    signal(s);
    std::vector<std::function<void(Status)>> v;
    { std::lock_guard l(cm); fired = true; v.swap(continuations); }
    for (auto &f : v) {
      try { Trampoline::run([f, s] { f(s); }); }
      catch (...) { try { f(s); } catch (...) {} } // could not queue (out of memory): run it here
    }
  }
  // Calls f(terminal status) once this job has finished (at once if it has).
  void on_done(std::function<void(Status)> f) {
    {
      std::lock_guard l(cm);
      if (!fired) { continuations.push_back(std::move(f)); return; }
    }
    const Status s = terminal.load();
    Trampoline::run([f = std::move(f), s] { f(s); });
  }
  // helper = true when a waiting worker claims this job: counted at claim time
  // so a full lane can purge the stale entry while the helped job still runs.
  bool run(bool helper = false) {
    if (claimed.exchange(true)) return false;
    if (helper && core) core->helped.fetch_add(1);
    Status st;
    {
      auto b = std::move(body);
      body = nullptr;
      if (stop.stop_requested()) st = Status::Cancelled;
      else if (Clock::now() > deadline) st = Status::DeadlineMissed;
      else {
        runner = std::this_thread::get_id();
        st = b();
        runner = std::thread::id();
      }
    } // captures destroyed here, before finish()
    if (st != Status::Ok && st != Status::Failed) account_abandon(st);
    finish(st);
    return true;
  }
  // extra: an additional counter bumped before waiters are woken (review: a
  // counter bumped after drop() was stale when wait() returned).
  bool drop(Status st, const char *why = nullptr, std::uint64_t Stats::*extra = nullptr) {
    if (claimed.exchange(true)) return false;
    { auto b = std::move(body); body = nullptr; }
    if (why) set_error(why);
    if (extra && core) core->bump(extra);
    account_abandon(st);
    finish(st);
    return true;
  }
  void account_abandon(Status st) {
    if (!core) return;
    core->release(reserve);
    core->bump(st == Status::Cancelled ? &Stats::cancelled
             : st == Status::DeadlineMissed ? &Stats::deadline_missed
             : st == Status::Failed ? &Stats::failed
             : &Stats::rejected);
  }
};

template <class T> struct State final : Claim {
  std::mutex m;
  std::condition_variable cv;
  Status status = Status::Pending;
  std::optional<T> value;
  bool taken = false;
  std::string error;
  void signal(Status s) override {
    { std::lock_guard l(m); status = s; }
    cv.notify_all();
  }
  void set_error(const char *e) noexcept override {
    try { std::lock_guard l(m); error = e; } catch (...) {} // string built inside the guard (review: OOM lost a job)
  }
};
struct Unit {};

// Identity of the kernel (its shared worker state) whose worker runs on this thread.
inline thread_local const void *current_kernel = nullptr;
inline thread_local int help_depth = 0;
inline thread_local Core *current_core = nullptr; // Core of the kernel whose worker runs here
// Nesting limit for helping. Stack safety is measured separately in bytes.
inline constexpr int max_help_depth = 512;

// Stack range of the calling thread (cached per thread); lo == nullptr when unknown.
struct StackRange { const char *lo = nullptr, *hi = nullptr; };
inline StackRange stack_range() noexcept {
#if defined(__linux__)
  thread_local const StackRange r = [] {
    StackRange x;
    pthread_attr_t a;
    if (pthread_getattr_np(pthread_self(), &a) == 0) {
      void *addr = nullptr; std::size_t sz = 0;
      if (pthread_attr_getstack(&a, &addr, &sz) == 0) { x.lo = static_cast<const char *>(addr); x.hi = x.lo + sz; }
      pthread_attr_destroy(&a);
    }
    return x;
  }();
  return r;
#elif defined(_WIN32)
  ULONG_PTR lo = 0, hi = 0;
  GetCurrentThreadStackLimits(&lo, &hi); // unverified: no Windows build in this environment
  return {reinterpret_cast<const char *>(lo), reinterpret_cast<const char *>(hi)};
#else
  return {};
#endif
}
// Bytes of stack left below the caller's frame; SIZE_MAX when unknown. Not
// inlined, so its own frame address lies below everything the caller has
// used (review: an inlined version ignored the caller's own allocations). Uses
// the frame address, not a local: under AddressSanitizer locals may live on a
// heap "fake stack" (an earlier version read 0 there and refused every help).
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
inline std::size_t stack_left() noexcept {
  const StackRange r = stack_range();
#if defined(__GNUC__) || defined(__clang__)
  const char *f = static_cast<const char *>(__builtin_frame_address(0));
#else
  volatile char here = 0;
  const char *f = const_cast<const char *>(&here);
#endif
  if (!r.lo || f <= r.lo || f > r.hi) return SIZE_MAX;
  return std::size_t(f - r.lo);
}
// Helping is refused when less than this much stack remains: a quarter of
// the thread's stack, between 32 KB and 128 KB. (A fixed 128 KB refused a
// 30-job chain of 4 KB jobs on 256 KB stacks that used to complete; the old
// nesting-only cap crashed such stacks at 60 jobs.) A helped job must fit in
// this margin.
inline std::size_t min_help_stack() noexcept {
  const StackRange r = stack_range();
  if (!r.lo) return 128 * 1024;
  const std::size_t q = std::size_t(r.hi - r.lo) / 4;
  return std::clamp<std::size_t>(q, 32 * 1024, 128 * 1024);
}

enum class Help { Ran, Taken, Limited, NotWorker };
inline bool help_limited() noexcept { return help_depth >= max_help_depth || stack_left() < min_help_stack(); }
// On a worker thread, run a not-yet-started job instead of blocking on it.
// An unreleased submit_after job is never run here; its dependencies are
// helped instead (their completion releases it).
inline Help help(Claim &c) {
  if (!current_kernel) return Help::NotWorker;
  if (!c.released.load()) {
    std::vector<std::shared_ptr<Claim>> d;
    { std::lock_guard l(c.cm); d = c.deps; }
    for (auto &x : d) {
      if (!x || x->terminal.load() != Status::Pending) continue;
      if (help_limited()) return Help::Limited;
      struct Depth { Depth() { ++help_depth; } ~Depth() { --help_depth; } } g;
      help(*x);
    }
    if (!c.released.load()) return Help::Taken; // a dependency is running elsewhere
  }
  if (c.claimed.load()) return Help::Taken;
  if (help_limited()) return Help::Limited;
  struct Depth { Depth() { ++help_depth; } ~Depth() { --help_depth; } } d;
  return c.run(true) ? Help::Ran : Help::Taken;
}
// At the help limit a worker may not run the awaited (unstarted) job itself.
// It keeps helping for this long; if nobody has claimed the job by then, the
// wait is refused (recoverable) instead of risking a permanent block. (A
// "free worker" estimate used before could double-count the waiter or count a
// worker that never frees up; review D5/D6.)
inline constexpr std::chrono::milliseconds limited_wait_grace{200};

// Wait-for graph over threads: which job each blocked thread waits on.
// enter() registers the wait unless it would close a cycle (checked and
// registered atomically, so two threads cannot both miss the same cycle).
class WaitGraph {
public:
  // Never destroyed: worker threads joined late at process exit may still use it.
  static WaitGraph &get() { static WaitGraph *g = new WaitGraph; return *g; }
  bool enter(const Claim *c) {
    const auto self = std::this_thread::get_id();
    std::lock_guard l(m_);
    if (closes_cycle(c, self)) return false;
    waiting_[self].push_back(c); // a stack: nested waits reached through helping keep the outer entry
    return true;
  }
  void leave() {
    std::lock_guard l(m_);
    auto it = waiting_.find(std::this_thread::get_id());
    if (it == waiting_.end()) return;
    it->second.pop_back();
    if (it->second.empty()) waiting_.erase(it);
  }

private:
  // Depth-first search from c: a running job leads to the job its runner is
  // blocked on (its innermost wait); an unreleased job leads to each of its
  // unfinished dependencies (review D1: a cycle through an unreleased
  // dependant was missed). Bounded.
  bool closes_cycle(const Claim *c, std::thread::id self) {
    std::vector<const Claim *> stack{c};
    std::vector<const Claim *> seen;
    int budget = 100000;
    while (!stack.empty() && budget-- > 0) {
      const Claim *cur = stack.back();
      stack.pop_back();
      if (!cur || std::find(seen.begin(), seen.end(), cur) != seen.end()) continue;
      seen.push_back(cur);
      const auto r = cur->runner.load();
      if (r == self) return true;
      if (r != std::thread::id()) {
        auto it = waiting_.find(r);
        if (it != waiting_.end() && !it->second.empty()) stack.push_back(it->second.back());
        continue;
      }
      if (!cur->released.load()) {
        auto *mut = const_cast<Claim *>(cur);
        std::lock_guard l(mut->cm);
        for (auto &d : mut->deps) if (d && d->terminal.load() == Status::Pending) stack.push_back(d.get());
      }
    }
    return false;
  }
  std::mutex m_;
  std::unordered_map<std::thread::id, std::vector<const Claim *>> waiting_;
};

// Joins worker threads handed over by a Kernel destroyed on a worker thread.
// Its own thread is never a kernel worker, so it can always join.
class Reaper {
public:
  // Never destroyed (no static destruction-order hazards with WaitGraph or
  // with workers still running at exit). Threads left at exit end with the process.
  static Reaper &get() { static Reaper *r = new Reaper; return *r; }
  void adopt(std::vector<std::jthread> &&v) {
    {
      std::lock_guard l(m_);
      for (auto &t : v) q_.push_back(std::move(t));
      if (!thread_.joinable()) thread_ = std::thread([this] { loop(); });
    }
    cv_.notify_all();
    v.clear();
  }
  ~Reaper() {
    { std::lock_guard l(m_); stop_ = true; }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
  }

private:
  void loop() {
    std::unique_lock l(m_);
    for (;;) {
      cv_.wait(l, [&] { return stop_ || !q_.empty(); });
      while (!q_.empty()) {
        auto t = std::move(q_.front());
        q_.pop_front();
        l.unlock();
        t.request_stop();
        if (t.joinable()) t.join();
        l.lock();
      }
      if (stop_) return;
    }
  }
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<std::jthread> q_;
  std::thread thread_;
  bool stop_ = false;
};
} // namespace detail

template <class T> class Ticket {
public:
  Ticket() = default;
  explicit Ticket(std::shared_ptr<detail::State<T>> s) : s_(std::move(s)) {}
  bool valid() const noexcept { return bool(s_); }
  // Dependency handle for submit_after().
  std::shared_ptr<detail::Claim> dependency() const { check(); return s_; }

  // Blocks until the job finishes, helping on worker threads; returns
  // WaitRefused instead of blocking where blocking could never finish (see the
  // header comment). The job itself is unaffected by a refused wait.
  Status wait() const {
    check();
    auto done = [&] { std::lock_guard l(s_->m); return s_->status != Status::Pending; };
    detail::Trampoline::drain(done, detail::help_depth, detail::max_help_depth); // own deferred callbacks
    // Past the nesting limit this thread may not drain further; if the job is
    // still waiting on callbacks only this thread can run, blocking would never
    // end (review: a 10000-deep nested drain hung), so refuse.
    if (!done() && detail::help_depth >= detail::max_help_depth && detail::Trampoline::has_pending()) return refuse();
    auto h = detail::help(*s_);
    if (done()) return status();
    if (!detail::WaitGraph::get().enter(s_.get())) return refuse();
    struct Leave { ~Leave() { detail::WaitGraph::get().leave(); } } leave;
    if (h == detail::Help::NotWorker) {
      std::unique_lock l(s_->m);
      s_->cv.wait(l, [&] { return s_->status != Status::Pending; });
      return s_->status;
    }
    // Worker threads block in short slices (1 ms, backing off to 8 ms) and
    // keep helping: the job may be released or queued later, and this thread
    // may be the only one free to run it. At the help limit, an unstarted job
    // nobody has claimed within limited_wait_grace is refused.
    auto limited_since = Clock::time_point::max();
    auto slice = std::chrono::milliseconds(1);
    for (;;) {
      if (h == detail::Help::Limited && !s_->claimed.load()) {
        const auto now = Clock::now();
        if (limited_since == Clock::time_point::max()) limited_since = now;
        else if (now - limited_since > detail::limited_wait_grace) return refuse();
      } else {
        limited_since = Clock::time_point::max();
      }
      {
        std::unique_lock l(s_->m);
        if (s_->cv.wait_for(l, slice, [&] { return s_->status != Status::Pending; })) return s_->status;
      }
      slice = std::min(slice * 2, std::chrono::milliseconds(8));
      h = detail::help(*s_);
      if (done()) return status();
    }
  }
  // Never helps and never refuses, so the timeout is honoured. NaN or >= ~100
  // years behaves as an unchecked blocking wait.
  // Like wait(), it first runs callbacks this thread deferred (review D3: on a
  // disabled kernel a job waiting with wait_for inside a callback timed out).
  template <class Rep, class Per> std::optional<Status> wait_for(std::chrono::duration<Rep, Per> d) const {
    check();
    detail::Trampoline::drain([&] { std::lock_guard g(s_->m); return s_->status != Status::Pending; },
                              detail::help_depth, detail::max_help_depth);
    std::unique_lock l(s_->m);
    if (!(std::chrono::duration<double>(d).count() < 3.15e9)) {
      s_->cv.wait(l, [&] { return s_->status != Status::Pending; });
      return s_->status;
    }
    if (!s_->cv.wait_for(l, d, [&] { return s_->status != Status::Pending; })) return std::nullopt;
    return s_->status;
  }
  Status status() const { check(); std::lock_guard l(s_->m); return s_->status; }
  // Copy of the value after a successful wait(); throws otherwise (including on
  // WaitRefused). Returned by value so `const auto& r = k.submit(...).get();`
  // never dangles.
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
  Status refuse() const {
    if (s_->core) s_->core->bump(&Stats::waits_refused);
    return Status::WaitRefused;
  }
  void check() const { if (!s_) throw std::logic_error("empty kernel ticket"); }
  void require_ok() const {
    const Status w = wait();
    if (w == Status::WaitRefused)
      throw std::runtime_error("kernel wait refused: the awaited job cannot be run or waited for here "
                               "(help depth/stack limit or wait cycle); use submit_after");
    if (w != Status::Ok) throw std::runtime_error(std::string("kernel job ") + to_string(w) + ": " + error());
  }
  std::shared_ptr<detail::State<T>> s_;
};

using Dependency = std::shared_ptr<detail::Claim>;
namespace detail {
template <class F> using result_t =
    std::conditional_t<std::is_void_v<std::invoke_result_t<F &>>, Unit, std::invoke_result_t<F &>>;
}

class Kernel {
  struct Job { std::shared_ptr<detail::Claim> c; };
  // Everything the workers touch. Owned jointly by the Kernel and its workers.
  struct Shared {
    Config cfg;
    std::shared_ptr<detail::Core> core = std::make_shared<detail::Core>();
    std::mutex m;
    std::condition_variable_any cv;
    std::deque<Job> q[3];
    std::size_t high_water[3] = {0, 0, 0}; // guarded by m
    std::uint64_t last_helped[3] = {0, 0, 0};
    std::uint64_t purges = 0;
    bool closed = false;
    unsigned active = 0;
    std::atomic<bool> closing{false};
  };

public:
  explicit Kernel(Config c = {}) : sh_(std::make_shared<Shared>()) {
    sh_->cfg = std::move(c);
    auto &cfg = sh_->cfg;
    sh_->core->stats.enabled = cfg.enabled;
    if (!cfg.enabled) return;
    unsigned n = cfg.workers;
    if (n == 0) {
      const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
      n = hw > cfg.reserved_threads ? hw - cfg.reserved_threads : 1u;
    }
    {
      // Workers wait on m until the final count is published, so the
      // protected-worker rule never sees a partial count.
      std::lock_guard l(sh_->m);
      try {
        for (unsigned i = 0; i < n; ++i)
          threads_.emplace_back([sh = sh_, i](std::stop_token st) { loop(sh, i, st); });
      } catch (...) {
        // Thread creation failed: keep whatever started; zero workers = inline.
      }
      sh_->active = unsigned(threads_.size());
    }
    { std::lock_guard l(sh_->core->m); sh_->core->stats.workers = sh_->active; }
    sh_->cv.notify_all();
  }
  Kernel(const Kernel &) = delete;
  Kernel &operator=(const Kernel &) = delete;
  ~Kernel() {
    shutdown();
    if (detail::current_kernel) detail::Reaper::get().adopt(std::move(threads_)); // never join on a worker
    else for (auto &t : threads_) if (t.joinable()) t.join();
  }

  bool enabled() const { return sh_->cfg.enabled && !sh_->closing.load() && workers() > 0; }
  unsigned workers() const { std::lock_guard l(sh_->core->m); return sh_->core->stats.workers; }

  // Cancels everything still queued and signals the workers to stop; enabled()
  // is false at once and later submit() calls run inline. From a non-worker
  // thread it then joins the workers (concurrent non-worker callers
  // serialise). From any kernel's worker it returns without joining.
  void shutdown() {
    sh_->closing = true;
    const bool on_worker = detail::current_kernel != nullptr;
    std::unique_lock once(shutdown_m_, std::defer_lock);
    if (on_worker) { if (!once.try_lock()) return; } else once.lock();
    std::deque<Job> drop[3];
    bool first = false;
    {
      std::lock_guard l(sh_->m);
      if (!sh_->closed) { sh_->closed = first = true; for (int p = 0; p < 3; ++p) drop[p].swap(sh_->q[p]); }
    }
    if (first) {
      { std::lock_guard l(sh_->core->m); sh_->core->stats.workers = 0; }
      for (auto &d : drop) for (auto &j : d) j.c->drop(Status::Cancelled);
      for (auto &t : threads_) t.request_stop();
      sh_->cv.notify_all();
    }
    if (!on_worker)
      for (auto &t : threads_) if (t.joinable()) t.join();
  }

  template <class F> auto submit(Priority p, F f, Options o = {}) {
    auto s = make_state(f, p, o);
    Ticket<detail::result_t<F>> t(s);
    if (s->claimed.load()) return t; // rejected at admission
    if (o.stop.stop_requested()) { s->drop(Status::Cancelled); return t; }
    if (Clock::now() > o.deadline) { s->drop(Status::DeadlineMissed); return t; }
    // Inline path: disabled or shut-down kernel, no workers, or a nested
    // submit from one of *this* kernel's workers (which would wait on itself).
    if (!enabled() || detail::current_kernel == sh_.get()) { sh_->core->bump(&Stats::inline_runs); s->run(); return t; }
    enqueue(s, p, o.overflow);
    return t;
  }

  // Runs f after every dependency has finished. If any dependency did not
  // finish Ok, the job is not run and finishes Failed ("dependency ..."),
  // which propagates to its own dependants. No thread waits for dependencies.
  // Released jobs are queued even if their lane is full (they were admitted
  // here). Disabled kernel: runs inline on the thread that releases it.
  // Released after shutdown or after the kernel is destroyed: Cancelled.
  template <class F> auto submit_after(std::vector<Dependency> deps, Priority p, F f, Options o = {}) {
    auto s = make_state(f, p, o);
    Ticket<detail::result_t<F>> t(s);
    if (s->claimed.load()) return t; // rejected at admission
    for (auto &d : deps) if (!d) { s->drop(Status::Failed, "dependency: empty ticket"); return t; }
    struct Join {
      std::atomic<std::size_t> left{0};
      std::atomic<int> bad{int(Status::Ok)};
    };
    try {
      s->released = false;
      { std::lock_guard l(s->cm); s->deps = deps; }
      auto j = std::make_shared<Join>();
      j->left = deps.size() + 1; // +1 released below, after all registrations
      std::weak_ptr<Shared> wk = sh_;
      auto release = [j, s, wk, p](Status st) {
        if (st != Status::Ok) { int ok = int(Status::Ok); j->bad.compare_exchange_strong(ok, int(st)); }
        if (j->left.fetch_sub(1) != 1) return;
        try {
          { std::lock_guard l(s->cm); s->deps.clear(); }
          if (j->bad.load() != int(Status::Ok)) {
            const std::string why = std::string("dependency ") + to_string(Status(j->bad.load()));
            // Stays unreleased: a helper must never run it (drop claims it).
            s->drop(Status::Failed, why.c_str(), &Stats::dependency_failed);
            return;
          }
          auto sh = wk.lock();
          if (!sh) { s->drop(Status::Cancelled, "kernel destroyed before release"); return; }
          bool queued = false, closed = false;
          {
            std::lock_guard l(sh->m);
            closed = sh->closed;
            if (!closed && sh->cfg.enabled && sh->active > 0) {
              const int pi = int(p);
              sh->q[pi].push_back(Job{s});
              sh->high_water[pi] = std::max(sh->high_water[pi], sh->q[pi].size());
              queued = true;
            }
            if (!closed) s->released = true; // queued, or about to run inline here: a helper may now claim it
          }
          if (queued) { sh->cv.notify_all(); return; }
          if (closed) { s->drop(Status::Cancelled, "kernel shut down before release"); return; }
          sh->core->bump(&Stats::inline_runs);
          s->run(); // disabled kernel: inline (inside the trampoline, so no recursion)
        } catch (...) {
          s->drop(Status::Failed, "out of memory while releasing the job");
        }
      };
      for (auto &d : deps) d->on_done(release);
      release(Status::Ok);
    } catch (...) {
      s->drop(Status::Failed, "submit_after: out of memory");
      throw;
    }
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
    auto fn = std::make_shared<ChunkFn>(std::move(chunk)); // shared: outlives any unwinding
    std::vector<Ticket<R>> parts;
    struct WaitAll { // runs on every exit path; waits fully (never refuses)
      std::vector<Ticket<R>> &v;
      ~WaitAll() { for (auto &t : v) if (t.valid()) t.wait_for(std::chrono::hours::max()); }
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
      Status s = t.wait();
      if (s == Status::WaitRefused) s = *t.wait_for(std::chrono::hours::max()); // own chunks: safe to block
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
    std::uint64_t purges;
    { std::lock_guard l(sh_->m); std::copy(sh_->high_water, sh_->high_water + 3, hw); purges = sh_->purges; } // never nested with core->m
    std::lock_guard l(sh_->core->m);
    Stats s = sh_->core->stats;
    std::copy(hw, hw + 3, s.queue_high_water);
    s.memory_reserved = sh_->core->reserved.load();
    s.purges = purges;
    return s;
  }

private:
  template <class F> std::shared_ptr<detail::State<detail::result_t<F>>> make_state(F &f, Priority p, const Options &o) {
    using R0 = std::invoke_result_t<F &>;
    using R = detail::result_t<F>;
    auto s = std::make_shared<detail::State<R>>();
    s->core = sh_->core;
    sh_->core->bump(&Stats::submitted);
    // Memory admission (enabled kernels only; the disabled path is unchanged).
    if (sh_->cfg.enabled && p == Priority::Background && sh_->cfg.memory_limit && sh_->cfg.memory_in_use) {
      if (!admit(o.memory_estimate)) {
        s->claimed = true;
        sh_->core->bump(&Stats::rejected);
        s->finish(Status::Rejected);
        return s;
      }
      s->reserve = o.memory_estimate;
    }
    // The body captures the state by raw pointer: the state owns the body (no
    // shared_ptr cycle) and it only runs through a live shared_ptr. It uses
    // the shared Core, never the Kernel, so it may outlive the kernel.
    detail::State<R> *sp = s.get();
    // If moving or copying the callable throws, the job still reaches a
    // terminal state and its reservation is released.
    try {
      s->body = [sp, f = std::move(f)]() mutable -> Status {
        try {
          if constexpr (std::is_void_v<R0>) { f(); sp->value.emplace(); }
          else sp->value.emplace(f());
          sp->core->release(sp->reserve); sp->core->bump(&Stats::completed);
          return Status::Ok;
        } catch (const std::exception &e) {
          sp->set_error(e.what()); // noexcept: never escapes run()
        } catch (...) {
          sp->set_error("unknown exception");
        }
        sp->core->release(sp->reserve); sp->core->bump(&Stats::failed);
        return Status::Failed;
      };
    } catch (...) {
      s->claimed = true;
      sh_->core->release(s->reserve);
      sh_->core->bump(&Stats::failed);
      s->finish(Status::Failed);
      throw;
    }
    s->stop = o.stop;
    s->deadline = o.deadline;
    return s;
  }

  void enqueue(const std::shared_ptr<detail::Claim> &s, Priority p, Overflow overflow) {
    const int pi = int(p);
    auto &sh = *sh_;
    std::vector<Job> purged; // destroyed after m is released (results may call back in)
    {
      std::unique_lock l(sh.m);
      if (sh.closed) { l.unlock(); sh.core->bump(&Stats::inline_runs); s->run(); return; } // shutting down: inline
      // Jobs already run by a helping waiter stay queued until dequeued. When
      // the lane is full, purge them, but only if some job was helped since the
      // last purge, so a lane full of unclaimed work costs no O(n) scan.
      if (sh.q[pi].size() >= sh.cfg.capacity[pi]) {
        const std::uint64_t h = sh.core->helped.load();
        if (h != sh.last_helped[pi]) {
          auto keep = std::stable_partition(sh.q[pi].begin(), sh.q[pi].end(), [](const Job &j) { return !j.c->claimed.load(); });
          // Reserve first: if that throws, nothing has moved and the job is
          // dropped (accounted, reservation released); the moves cannot throw.
          try { purged.reserve(std::size_t(sh.q[pi].end() - keep)); }
          catch (...) { l.unlock(); s->drop(Status::Rejected); throw; }
          purged.insert(purged.end(), std::make_move_iterator(keep), std::make_move_iterator(sh.q[pi].end()));
          sh.q[pi].erase(keep, sh.q[pi].end());
          sh.last_helped[pi] = h;
          ++sh.purges;
        }
      }
      if (sh.q[pi].size() >= sh.cfg.capacity[pi]) {
        l.unlock();
        // Frame-critical work is never dropped: it runs on the caller.
        if (overflow == Overflow::RunInline || p == Priority::FrameCritical) { sh.core->bump(&Stats::inline_runs); s->run(); }
        else s->drop(Status::Rejected);
        return;
      }
      try { sh.q[pi].push_back(Job{s}); }
      catch (...) { l.unlock(); s->drop(Status::Rejected); throw; } // releases the reservation
      sh.high_water[pi] = std::max(sh.high_water[pi], sh.q[pi].size());
    }
    sh.cv.notify_all();
  }

  // Saturating admission that also counts admitted-but-unfinished estimates.
  bool admit(std::size_t estimate) {
    const std::size_t used = sh_->cfg.memory_in_use();
    auto &reserved = sh_->core->reserved;
    std::size_t cur = reserved.load();
    for (;;) {
      const std::size_t lim = sh_->cfg.memory_limit;
      if (estimate > lim || used > lim - estimate || cur > lim - estimate - used) return false;
      if (reserved.compare_exchange_weak(cur, cur + estimate)) return true;
    }
  }

  // Highest priority index worker idx may dequeue (called with m held). With
  // a single worker nothing is reserved, otherwise lower lanes would starve.
  static int lanes(const Shared &sh, unsigned idx) noexcept {
    return (sh.cfg.protect_worker0 && idx == 0 && sh.active > 1) ? 0 : 2;
  }
  static void loop(std::shared_ptr<Shared> sh, unsigned idx, std::stop_token st) {
    detail::current_kernel = sh.get();
    detail::current_core = sh->core.get();
    for (;;) {
      Job j;
      {
        std::unique_lock l(sh->m);
        sh->cv.wait(l, [&] {
          if (st.stop_requested() || sh->closed) return true;
          if (sh->active == 0) return false; // startup not yet published
          for (int p = 0; p <= lanes(*sh, idx); ++p) if (!sh->q[p].empty()) return true;
          return false;
        });
        if (st.stop_requested() || sh->closed) break;
        bool got = false;
        for (int p = 0; p <= lanes(*sh, idx) && !got; ++p)
          if (!sh->q[p].empty()) { j = std::move(sh->q[p].front()); sh->q[p].pop_front(); got = true; }
        if (!got) continue;
      }
      j.c->run(); // no-op if a waiting worker already claimed it
    }
    detail::current_kernel = nullptr;
    detail::current_core = nullptr;
  }

  std::shared_ptr<Shared> sh_;
  std::mutex shutdown_m_;
  std::vector<std::jthread> threads_;
};

} // namespace mtb::kernel
