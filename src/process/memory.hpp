// src/process/memory.hpp
// External process access. Fail-closed: every read is range checked against the
// target's committed address space before it touches the kernel.
#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

class Memory {
public:
    Memory() = default;
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;
    ~Memory() { detach(); }

    bool attach(const wchar_t* process_name);
    void detach();

    bool          attached() const { return m_handle != nullptr; }
    DWORD         pid() const      { return m_pid; }
    uintptr_t     base(const wchar_t* module) const;
    size_t        module_size(const wchar_t* module) const;

    // Raw, range-checked read. Returns false and leaves nothing written on failure.
    bool read_raw(uintptr_t address, void* out, size_t size) const;
    bool write_raw(uintptr_t address, const void* in, size_t size) const;

    template <typename T>
    T read(uintptr_t address) const {
        T value{};
        read_raw(address, &value, sizeof(T));
        return value;
    }

    template <typename T>
    bool read(uintptr_t address, T& out) const {
        return read_raw(address, &out, sizeof(T));
    }

    template <typename T>
    bool write(uintptr_t address, const T& value) const {
        return write_raw(address, &value, sizeof(T));
    }

    // NUL-terminated string, hard capped. Never trusts the target's length.
    std::string read_string(uintptr_t address, size_t max_len = 128) const;

private:
    bool refresh_ranges();
    bool range_ok(uintptr_t address, size_t size) const;

    struct Range {
        uintptr_t base;
        size_t    size;
        DWORD     protect;
    };

    HANDLE               m_handle{ nullptr };
    DWORD                m_pid{ 0 };
    std::vector<Range>   m_ranges;
};

inline Memory g_mem;
