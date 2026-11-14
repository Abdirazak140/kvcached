#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>


class ThreadPool{
    private:
        std::vector<std::thread> workers {};
        std::queue<std::function<void()>> tasks {};
        std::mutex mtx;
        std::condition_variable ready;
        bool stopping { false };

        void worker_handler();

    public:
        explicit ThreadPool(unsigned int cores = std::thread::hardware_concurrency());
        ~ThreadPool();

        bool submit(std::function<void()> task);
};

#endif
