#pragma once

#include "cJSON.h"
#include <cstddef>
#include <cstring>
#include <new>

// Build a coherent response before sending anything. Only the serialized bytes
// survive the monitor lock. cJSON handles escaping and numeric formatting one
// scalar at a time, so no tree or contiguous response-sized allocation is needed.
class JsonResponse {
  public:
    struct Block {
        Block *next;
        size_t used;
        char data[1024 - sizeof(Block *) - sizeof(size_t)];
    };
    JsonResponse() = default;
    JsonResponse(const JsonResponse &) = delete;
    JsonResponse &operator=(const JsonResponse &) = delete;
    ~JsonResponse() { clear(); }

    void clear() {
        while (head_) {
            auto *next = head_->next;
            cJSON_free(head_);
            head_ = next;
        }
        tail_ = nullptr;
        failed_ = comma_ = false;
    }

    const Block *first() const { return head_; }
    void object(const char *key = nullptr) {
        prefix(key);
        append("{");
        comma_ = false;
    }
    void end_object() {
        append("}");
        comma_ = true;
    }
    void array(const char *key) {
        prefix(key);
        append("[");
        comma_ = false;
    }
    void end_array() {
        append("]");
        comma_ = true;
    }
    void null(const char *key) {
        prefix(key);
        append("null");
    }
    void boolean(const char *key, bool value) {
        prefix(key);
        append(value ? "true" : "false");
    }
    void number(const char *key, double value) {
        prefix(key);
        cJSON node{};
        node.type = cJSON_Number;
        cJSON_SetNumberHelper(&node, value);
        scalar(node);
    }
    void string(const char *key, const char *value) {
        prefix(key);
        cJSON node{};
        node.type = cJSON_String | cJSON_IsReference;
        node.valuestring = const_cast<char *>(value);
        scalar(node);
    }

  private:
    Block *head_ = nullptr, *tail_ = nullptr;
    bool failed_ = false, comma_ = false;

    void fail() {
        // Leave memory available for the HTTP server to send the 503.
        clear();
        failed_ = true;
    }
    bool grow() {
        if (failed_)
            return false;
        void *memory = cJSON_malloc(sizeof(Block));
        if (!memory) {
            fail();
            return false;
        }
        auto *block = new (memory) Block;
        block->next = nullptr;
        block->used = 0;
        if (tail_)
            tail_->next = block;
        else
            head_ = block;
        tail_ = block;
        return true;
    }
    void append(const char *text) {
        if (failed_)
            return;
        const size_t length = std::strlen(text);
        if (length > sizeof(Block::data)) {
            fail();
            return;
        }
        if ((!tail_ || length > sizeof(Block::data) - tail_->used) && !grow())
            return;
        std::memcpy(tail_->data + tail_->used, text, length);
        tail_->used += length;
    }
    void prefix(const char *key) {
        if (comma_)
            append(",");
        // Keys are fixed ASCII field names. Array elements have no key.
        if (key) {
            append("\"");
            append(key);
            append("\":");
        }
        comma_ = true;
    }
    bool print(cJSON &node) {
        char *out = tail_->data + tail_->used;
        if (!cJSON_PrintPreallocated(&node, out, sizeof(Block::data) - tail_->used, false))
            return false;
        tail_->used += std::strlen(out);
        return true;
    }
    void scalar(cJSON &node) {
        if (failed_)
            return;
        // A failed print never advances used. Retry once in a fresh block.
        if (tail_ && tail_->used < sizeof(Block::data) && print(node))
            return;
        if (grow() && !print(node))
            fail();
    }
};
