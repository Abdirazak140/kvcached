#include "kvstore.h"

#include <stdexcept>
#include <utility>


KVStore::KVStore(int max_capacity) : capacity {max_capacity}{
    if (capacity <= 0){
        throw std::invalid_argument("Capacity must be greater than zero");
    }
}


int KVStore::set(std::string key, std::string value){
    std::lock_guard<std::mutex> lock {mtx};
    auto it = store.find(key);

    if (it != store.end()){
        Node *node = &(it->second);
        node->value = std::move(value);
        lru_remove(node);
        lru_add(node);
    }
    else{
        auto [entry, inserted] = store.try_emplace(key);
        Node *node = &(entry->second);

        try{
            node->key = std::move(key);
            node->value = std::move(value);
        }
        catch (...){
            store.erase(entry);
            throw;
        }

        lru_add(node);

        if (store.size() > static_cast<std::size_t>(capacity)){
            Node *old_tail = tail;
            lru_remove(old_tail);
            store.erase(old_tail->key);
        }
    }

    return 0;
}


int KVStore::get(std::string key, std::string *value){
    if (value == nullptr){
        return 1;
    }

    std::lock_guard<std::mutex> lock {mtx};
    auto it = store.find(key);

    if (it == store.end()){
        return 1;
    }

    Node *node = &(it->second);
    *value = node->value;
    lru_remove(node);
    lru_add(node);

    return 0;
}


int KVStore::remove(std::string key){
    std::lock_guard<std::mutex> lock {mtx};
    auto it = store.find(key);

    if (it == store.end()){
        return 1;
    }

    lru_remove(&(it->second));
    store.erase(it);

    return 0;
}


void KVStore::lru_remove(Node *node){
    if (node->prev != nullptr){
        node->prev->next = node->next;
    }
    else{
        head = node->next;
    }

    if (node->next != nullptr){
        node->next->prev = node->prev;
    }
    else{
        tail = node->prev;
    }

    node->next = nullptr;
    node->prev = nullptr;
}


void KVStore::lru_add(Node *node){
    node->next = head;
    node->prev = nullptr;

    if (head != nullptr){
        head->prev = node;
    }
    else{
        tail = node;
    }

    head = node;
}
