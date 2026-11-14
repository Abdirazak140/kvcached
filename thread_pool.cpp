#include "thread_pool.h"

#include <utility>


ThreadPool::ThreadPool(unsigned int cores){
    if (cores == 0){
        cores = 1;
    }

    try{
        for (unsigned int i {0}; i < cores; ++i){
            workers.emplace_back(&ThreadPool::worker_handler, this);
        }
    }
    catch (...){
        {
            std::lock_guard<std::mutex> lock {mtx};
            stopping = true;
        }

        ready.notify_all();

        for (auto& worker : workers){
            worker.join();
        }

        throw;
    }
}


ThreadPool::~ThreadPool(){
    {
        std::lock_guard<std::mutex> lock {mtx};
        stopping = true;
    }

    ready.notify_all();

    for (auto& worker : workers){
        worker.join();
    }
}


bool ThreadPool::submit(std::function<void()> task){
    {
        std::lock_guard<std::mutex> lock {mtx};

        if (stopping || tasks.size() >= 1024 || !task){
            return false;
        }

        tasks.push(std::move(task));
    }

    ready.notify_one();

    return true;
}


void ThreadPool::worker_handler(){
    while (true){
        std::function<void()> task;

        {
            std::unique_lock<std::mutex> lock {mtx};
            ready.wait(lock, [this]{ return stopping || !tasks.empty(); });

            if (tasks.empty()){
                return;
            }

            task = std::move(tasks.front());
            tasks.pop();
        }

        task();
    }
}
