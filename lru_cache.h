#pragma once

#include <string>
#include <vector>
#include "hashmap.h"

// A node in the doubly linked list used by LRUCache.
struct LRUNode {
    std::string key;
    std::string value;
    LRUNode* prev;
    LRUNode* next;

    LRUNode(const std::string& k, const std::string& v)
        : key(k), value(v), prev(nullptr), next(nullptr) {}
};

// LRU Cache backed by a doubly linked list for recency ordering and a custom
// hash map for O(1) lookup.
//
// When the cache is full and a new key is inserted, the least recently used
// entry is evicted.  The evicted key is optionally returned via the `put()`
// method so callers can clean up any associated metadata (e.g., TTL entries).
class LRUCache {
public:
    explicit LRUCache(int capacity);
    ~LRUCache();

    // Non-copyable
    LRUCache(const LRUCache&) = delete;
    LRUCache& operator=(const LRUCache&) = delete;

    // Look up a key; moves it to the front of the LRU list on hit.
    // Returns true and sets `value` on success.
    bool get(const std::string& key, std::string& value);

    // Insert or update a key.  If capacity is exceeded the LRU item is
    // evicted; its key is written to *evicted_key when the pointer is non-null.
    void put(const std::string& key, const std::string& value,
             std::string* evicted_key = nullptr);

    // Remove a key explicitly.  Returns true if the key existed.
    bool remove(const std::string& key);

    // Return true if the key is present (without altering LRU order).
    bool contains(const std::string& key) const;

    // Return all keys currently in the cache (order is unspecified).
    std::vector<std::string> keys() const;

    int size() const { return size_; }
    int capacity() const { return capacity_; }

private:
    int capacity_;
    int size_;
    LRUNode* head_;  // dummy sentinel head
    LRUNode* tail_;  // dummy sentinel tail
    HashMap<LRUNode*> map_;

    void moveToFront(LRUNode* node);
    void addToFront(LRUNode* node);
    LRUNode* removeLast();
    void detach(LRUNode* node);
};
