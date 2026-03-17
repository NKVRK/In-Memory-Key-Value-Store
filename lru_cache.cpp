#include "lru_cache.h"

// ── Construction / destruction ───────────────────────────────────────────────

LRUCache::LRUCache(int capacity)
    : capacity_(capacity),
      size_(0),
      head_(new LRUNode("", "")),
      tail_(new LRUNode("", "")) {
    head_->next = tail_;
    tail_->prev = head_;
}

LRUCache::~LRUCache() {
    LRUNode* cur = head_;
    while (cur) {
        LRUNode* next = cur->next;
        delete cur;
        cur = next;
    }
}

// ── Private helpers ──────────────────────────────────────────────────────────

void LRUCache::detach(LRUNode* node) {
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev = nullptr;
    node->next = nullptr;
}

void LRUCache::addToFront(LRUNode* node) {
    node->next = head_->next;
    node->prev = head_;
    head_->next->prev = node;
    head_->next = node;
}

void LRUCache::moveToFront(LRUNode* node) {
    detach(node);
    addToFront(node);
}

// Remove and return the node just before the tail sentinel (LRU item).
// Returns nullptr if the list is empty.
LRUNode* LRUCache::removeLast() {
    if (tail_->prev == head_) return nullptr;
    LRUNode* last = tail_->prev;
    detach(last);
    return last;
}

// ── Public interface ─────────────────────────────────────────────────────────

bool LRUCache::get(const std::string& key, std::string& value) {
    LRUNode* node = nullptr;
    if (!map_.get(key, node)) return false;
    value = node->value;
    moveToFront(node);
    return true;
}

void LRUCache::put(const std::string& key, const std::string& value,
                   std::string* evicted_key) {
    LRUNode* node = nullptr;
    if (map_.get(key, node)) {
        // Update existing entry and refresh recency.
        node->value = value;
        moveToFront(node);
        return;
    }

    if (size_ >= capacity_) {
        // Evict the least recently used entry.
        LRUNode* last = removeLast();
        if (last) {
            if (evicted_key) *evicted_key = last->key;
            map_.remove(last->key);
            delete last;
            --size_;
        }
    }

    LRUNode* newNode = new LRUNode(key, value);
    addToFront(newNode);
    map_.insert(key, newNode);
    ++size_;
}

bool LRUCache::remove(const std::string& key) {
    LRUNode* node = nullptr;
    if (!map_.get(key, node)) return false;
    detach(node);
    map_.remove(key);
    delete node;
    --size_;
    return true;
}

bool LRUCache::contains(const std::string& key) const {
    return map_.contains(key);
}

std::vector<std::string> LRUCache::keys() const {
    return map_.keys();
}
