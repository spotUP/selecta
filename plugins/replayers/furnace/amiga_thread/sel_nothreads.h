/* Single-thread stand-ins for <mutex>, <thread>, <condition_variable> and <future> (I1503A): the Amiga libstdc++ has no gthreads, so
 * std::mutex and friends do not exist. The Furnace engine uses them for its work pool (off: DivWorkPool(0)), the file-log thread
 * (never started headless: no log file), the wave-export thread (never called) and the engine's busy lock (one caller, the host
 * render loop). Locks are no-ops, a thread object never runs its function. Found before the system headers by include order. */
#ifndef SEL_NOTHREADS_H
#define SEL_NOTHREADS_H

#include <chrono>
#include <exception>

namespace std {

struct mutex {
    void lock() {}
    void unlock() {}
    bool try_lock() { return true; }
};
struct recursive_mutex : mutex {};

template <class M> struct lock_guard {
    explicit lock_guard(M&) {}
};

template <class M> struct unique_lock {
    explicit unique_lock(M& m) : mtx(&m) {}
    void lock() {}
    void unlock() {}
    bool owns_lock() const { return true; }
    M* mtx;
};

struct condition_variable {
    void notify_one() {}
    void notify_all() {}
    template <class L> void wait(L&) {}
    template <class L, class P> void wait(L&, P) {}
};

struct thread {
    thread() {}
    template <class F, class... A> explicit thread(F&&, A&&...) {}
    bool joinable() const { return false; }
    void join() {}
    void detach() {}
};

struct future_error : exception {};
template <class T> struct future {
    void wait() const {}
    T get() { return T(); }
    bool valid() const { return false; }
};
template <> struct future<void> {
    void wait() const {}
    void get() {}
    bool valid() const { return false; }
};
template <class T> struct promise {
    future<T> get_future() { return future<T>(); }
    void set_value(const T&) {}
};
template <> struct promise<void> {
    future<void> get_future() { return future<void>(); }
    void set_value() {}
};

namespace this_thread {
inline void yield() {}
}

} // namespace std

#endif
