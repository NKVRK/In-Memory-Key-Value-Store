#pragma once

#include <string>
#include <vector>

// A single node in the hash map's separate-chaining linked list.
template <typename V>
struct HashNode {
    std::string key;
    V value;
    HashNode* next;

    HashNode(const std::string& k, const V& v)
        : key(k), value(v), next(nullptr) {}
};

// Hash map with separate chaining.
// Provides O(1) average insert / get / remove.
// Template parameter V is the value type stored alongside each string key.
template <typename V>
class HashMap {
public:
    static constexpr int DEFAULT_CAPACITY = 1024;

    explicit HashMap(int capacity = DEFAULT_CAPACITY)
        : capacity_(capacity), size_(0), buckets_(capacity, nullptr) {}

    ~HashMap() {
        for (int i = 0; i < capacity_; ++i) {
            HashNode<V>* node = buckets_[i];
            while (node) {
                HashNode<V>* next = node->next;
                delete node;
                node = next;
            }
        }
    }

    // Non-copyable
    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;

    // Insert or update a key-value pair.
    void insert(const std::string& key, const V& value) {
        int idx = hash(key);
        HashNode<V>* node = buckets_[idx];
        while (node) {
            if (node->key == key) {
                node->value = value;
                return;
            }
            node = node->next;
        }
        HashNode<V>* newNode = new HashNode<V>(key, value);
        newNode->next = buckets_[idx];
        buckets_[idx] = newNode;
        ++size_;
    }

    // Get the value for a key. Returns true and sets `value` on success.
    bool get(const std::string& key, V& value) const {
        int idx = hash(key);
        HashNode<V>* node = buckets_[idx];
        while (node) {
            if (node->key == key) {
                value = node->value;
                return true;
            }
            node = node->next;
        }
        return false;
    }

    // Remove a key. Returns true if the key existed.
    bool remove(const std::string& key) {
        int idx = hash(key);
        HashNode<V>* node = buckets_[idx];
        HashNode<V>* prev = nullptr;
        while (node) {
            if (node->key == key) {
                if (prev) prev->next = node->next;
                else buckets_[idx] = node->next;
                delete node;
                --size_;
                return true;
            }
            prev = node;
            node = node->next;
        }
        return false;
    }

    // Check whether a key exists.
    bool contains(const std::string& key) const {
        int idx = hash(key);
        HashNode<V>* node = buckets_[idx];
        while (node) {
            if (node->key == key) return true;
            node = node->next;
        }
        return false;
    }

    // Return all keys currently in the map.
    std::vector<std::string> keys() const {
        std::vector<std::string> result;
        for (int i = 0; i < capacity_; ++i) {
            HashNode<V>* node = buckets_[i];
            while (node) {
                result.push_back(node->key);
                node = node->next;
            }
        }
        return result;
    }

    int size() const { return size_; }

private:
    int capacity_;
    int size_;
    std::vector<HashNode<V>*> buckets_;

    // FNV-1a hash function for strings.
    int hash(const std::string& key) const {
        unsigned long long h = 14695981039346656037ULL;
        for (unsigned char c : key) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return static_cast<int>(h % static_cast<unsigned long long>(capacity_));
    }
};
