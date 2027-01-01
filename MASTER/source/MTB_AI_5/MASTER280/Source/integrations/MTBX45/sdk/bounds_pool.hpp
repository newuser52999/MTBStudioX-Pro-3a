#pragma once
#include <future>
#include <condition_variable>
#include <queue>
#include <thread>
#include <functional>
namespace mtbx::core {
class BoundsPool {
 std::mutex mutex_; std::condition_variable cv_; bool stop_=false;
 std::queue<std::packaged_task<void()>> jobs_; std::vector<std::thread> threads_;
 void shutdown(){ {std::lock_guard<std::mutex> lock(mutex_);stop_=true;}cv_.notify_all();for(auto& t:threads_)t.join();}
public:
 explicit BoundsPool(unsigned n){if(!n||n>64)throw std::invalid_argument("worker count");try{for(unsigned i=0;i<n;++i)threads_.emplace_back([this]{for(;;){std::packaged_task<void()> job;{std::unique_lock<std::mutex> lock(mutex_);cv_.wait(lock,[this]{return stop_||!jobs_.empty();});if(stop_&&jobs_.empty())return;job=std::move(jobs_.front());jobs_.pop();}job();}});}catch(...){shutdown();throw;}}
 ~BoundsPool(){shutdown();}
 BoundsPool(const BoundsPool&)=delete; BoundsPool& operator=(const BoundsPool&)=delete;
 unsigned size()const{return static_cast<unsigned>(threads_.size());}
 std::future<void> submit(std::function<void()> f){std::packaged_task<void()> job(std::move(f));auto result=job.get_future();{std::lock_guard<std::mutex> lock(mutex_);jobs_.push(std::move(job));}cv_.notify_one();return result;}
};
}
