#ifndef KVSTORE_H
#define KVSTORE_H

#include <mutex>
#include <string>
#include <unordered_map>


class KVStore{
    private:
        struct Node{
            std::string key {};
            std::string value {};
            Node *next { nullptr };
            Node *prev { nullptr };
        };

        const int capacity;
        std::unordered_map<std::string, Node> store {};
        Node *head { nullptr };
        Node *tail { nullptr };
        std::mutex mtx;

        void lru_remove(Node *node);
        void lru_add(Node *node);

    public:
        explicit KVStore(int max_capacity);

        int set(std::string key, std::string value);
        int get(std::string key, std::string *value);
        int remove(std::string key);
};

#endif
