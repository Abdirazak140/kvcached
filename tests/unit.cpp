#include "instruction.h"
#include "kvstore.h"
#include "thread_pool.h"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <list>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>


void require(bool condition){
    if (!condition){
        std::cerr << "Test failed\n";
        std::exit(1);
    }
}


void test_parser(){
    Command command {};
    command.socket = 10;
    require(parse_and_validate_query("  SET\tname  hello world \r\n", &command));
    require(command.opcode == Opcodes::SET);
    require(command.key == "name" && command.value == "hello world");
    require(command.socket == 10);
    require(parse_and_validate_query("GET x", &command));
    require(command.key == "x" && command.value.empty());
    require(parse_and_validate_query("DELETE name\r\n", &command));
    require(command.opcode == Opcodes::DELETE && command.key == "name");

    for (auto query : {"", " ", "GET", "GET ", "SET", "SET x", "SET x  ",
        "DELETE", "GET x y", "DELETE x y", "get x", "UNKNOWN x", "GET x\nGET y"}){
        require(!parse_and_validate_query(query, &command));
    }

    require(!parse_and_validate_query(std::string_view {"GET x\0y", 7}, &command));
    require(!parse_and_validate_query("GET x", nullptr));
}


void test_store(){
    bool rejected {false};

    try{
        KVStore store {0};
    }
    catch (const std::invalid_argument&){
        rejected = true;
    }

    require(rejected);
    KVStore store {2};
    std::string value {};
    require(store.get("missing", &value) == 1);
    require(store.remove("missing") == 1);
    require(store.set("a", "one") == 0);
    require(store.set("b", "two") == 0);
    require(store.get("a", &value) == 0 && value == "one");
    require(store.set("c", "three") == 0);
    require(store.get("b", &value) == 1);
    require(store.set("a", "updated") == 0);
    require(store.set("d", "four") == 0);
    require(store.get("c", &value) == 1);
    require(store.get("a", &value) == 0 && value == "updated");
    require(store.get("a", nullptr) == 1);
    require(store.remove("d") == 0);
    require(store.remove("a") == 0);
    require(store.set("e", "five") == 0);
    require(store.remove("e") == 0);

    KVStore single {1};

    for (int i {0}; i < 1000; ++i){
        require(single.set(std::to_string(i), "value") == 0);
        require(single.get(std::to_string(i), &value) == 0 && value == "value");
        require(single.get(std::to_string(i - 1), &value) == 1);
    }
}


void test_eviction(){
    KVStore store {64};
    std::unordered_map<std::string, std::string> expected {};
    std::list<std::string> order {};
    std::mt19937 random {17};

    for (int i {0}; i < 20000; ++i){
        std::string key = std::to_string(random() % 128);
        int operation = random() % 3;
        auto it = expected.find(key);

        if (operation == 0){
            std::string value = std::to_string(i);
            require(store.set(key, value) == 0);
            expected[key] = value;
            order.remove(key);
            order.push_front(key);

            if (order.size() > 64){
                expected.erase(order.back());
                order.pop_back();
            }
        }
        else if (operation == 1){
            std::string value {};
            require(store.get(key, &value) == (it == expected.end() ? 1 : 0));

            if (it != expected.end()){
                require(value == it->second);
                order.remove(key);
                order.push_front(key);
            }
        }
        else{
            require(store.remove(key) == (it == expected.end() ? 1 : 0));
            expected.erase(key);
            order.remove(key);
        }
    }
}


void test_workers(){
    KVStore store {1000};
    std::atomic_int completed {0};

    {
        ThreadPool workers {4};

        for (int i {0}; i < 1000; ++i){
            require(workers.submit([&store, &completed, i]{
                std::string key = std::to_string(i);
                std::string value {};
                require(store.set(key, key) == 0);
                require(store.get(key, &value) == 0 && value == key);
                require(store.remove(key) == 0);
                ++completed;
            }));
        }
    }

    require(completed == 1000);

    {
        ThreadPool workers {0};
        require(!workers.submit({}));
        require(workers.submit([&completed]{ ++completed; }));
    }

    require(completed == 1001);
}


void test_shared_keys(){
    KVStore store {8};
    std::vector<std::thread> workers {};

    for (int i {0}; i < 8; ++i){
        workers.emplace_back([&store, i]{
            for (int j {0}; j < 5000; ++j){
                std::string key = std::to_string(j % 16);
                std::string value {};
                store.set(key, std::to_string(i));
                int result = store.get(key, &value);
                require(result == 1 || (value.size() == 1 && value[0] >= '0' && value[0] <= '7'));
                store.remove(key);
            }
        });
    }

    for (auto& worker : workers){
        worker.join();
    }

    require(store.set("final", "value") == 0);
    std::string value {};
    require(store.get("final", &value) == 0 && value == "value");
}


int main(){
    test_parser();
    test_store();
    test_eviction();
    test_workers();
    test_shared_keys();
    std::cout << "Unit tests passed\n";
}
