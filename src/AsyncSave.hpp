#pragma once
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace fwc {
// One writer owns the file. Keep at most the in-flight snapshot and the latest
// queued snapshot: a slow disk must not build an unbounded gameplay backlog.
template<class Snapshot> class AsyncSave {
    std::function<std::string(Snapshot const&)> m_write;
    mutable std::mutex m_mutex;
    std::condition_variable m_ready,m_done;
    std::optional<std::pair<std::uint64_t,Snapshot>> m_pending;
    std::uint64_t m_submitted=0,m_completed=0;
    bool m_closing=false;
    std::string m_error;
    std::thread m_thread;
    void work(){
        for(;;){
            std::unique_lock lock(m_mutex);
            m_ready.wait(lock,[&]{return m_closing||m_pending.has_value();});
            if(!m_pending)return;
            auto task=std::move(*m_pending);m_pending.reset();lock.unlock();
            std::string error;
            try{error=m_write(task.second);}
            catch(std::exception const& e){error=e.what();}
            catch(...){error="Unknown background recording save error";}
            lock.lock();
            // A failure stays visible even if a later retry succeeds.
            if(!error.empty()&&m_error.empty())m_error=std::move(error);
            m_completed=task.first;m_done.notify_all();
        }
    }
public:
    explicit AsyncSave(std::function<std::string(Snapshot const&)> write):m_write(std::move(write)),m_thread([this]{work();}){}
    AsyncSave(AsyncSave const&)=delete;
    AsyncSave& operator=(AsyncSave const&)=delete;
    ~AsyncSave(){
        {std::lock_guard lock(m_mutex);m_closing=true;}
        m_ready.notify_one();if(m_thread.joinable())m_thread.join();
    }
    std::uint64_t submit(Snapshot snapshot){
        std::lock_guard lock(m_mutex);auto id=++m_submitted;
        m_pending.emplace(id,std::move(snapshot));m_ready.notify_one();return id;
    }
    std::string flush(Snapshot snapshot){
        auto id=submit(std::move(snapshot));std::unique_lock lock(m_mutex);
        m_done.wait(lock,[&]{return m_completed>=id;});return m_error;
    }
    std::string error() const{std::lock_guard lock(m_mutex);return m_error;}
};
// Wall time is monotonic even when practice mode rewinds the level timeline.
struct SaveCadence {
    double next=0;
    void reset(double now){next=now+.5;}
    bool due(double now){if(now<next)return false;reset(now);return true;}
};
}
