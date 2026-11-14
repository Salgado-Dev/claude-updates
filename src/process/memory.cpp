// src/process/memory.cpp
#include "memory.hpp"

#include <TlHelp32.h>
#include <algorithm>

namespace {

constexpr size_t kMaxStringRead = 512;

bool readable_protect(DWORD p) {
    if (p & (PAGE_GUARD | PAGE_NOACCESS)) return false;
    switch (p & 0xFF) {
        case PAGE_READONLY:
        case PAGE_READWRITE:
        case PAGE_WRITECOPY:
        case PAGE_EXECUTE_READ:
        case PAGE_EXECUTE_READWRITE:
        case PAGE_EXECUTE_WRITECOPY:
            return true;
        default:
            return false;
    }
}

} // namespace

bool Memory::attach(const wchar_t* process_name) {
    detach();
    if (!process_name) return false;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);

    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, process_name) == 0) {
                m_pid = pe.th32ProcessID;
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    if (!found) return false;

    m_handle = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION,
                           FALSE, m_pid);
    if (m_handle == nullptr || m_handle == INVALID_HANDLE_VALUE) {
        m_handle = nullptr;
        m_pid = 0;
        return false;
    }

    if (!refresh_ranges()) {
        detach();
        return false;
    }
    return true;
}

void Memory::detach() {
    if (m_handle) CloseHandle(m_handle);
    m_handle = nullptr;
    m_pid = 0;
    m_ranges.clear();
}

bool Memory::refresh_ranges() {
    m_ranges.clear();
    if (!m_handle) return false;

    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t cursor = 0;
    const uintptr_t user_max = 0x00007FFFFFFEFFFFull;

    while (cursor < user_max) {
        if (VirtualQueryEx(m_handle, reinterpret_cast<LPCVOID>(cursor), &mbi, sizeof(mbi)) == 0)
            break;

        if (mbi.State == MEM_COMMIT && readable_protect(mbi.Protect)) {
            m_ranges.push_back({ reinterpret_cast<uintptr_t>(mbi.BaseAddress),
                                 mbi.RegionSize, mbi.Protect });
        }

        uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= cursor) break;   // corrupt walk — refuse, never spin
        cursor = next;
    }

    std::sort(m_ranges.begin(), m_ranges.end(),
              [](const Range& a, const Range& b) { return a.base < b.base; });
    return !m_ranges.empty();
}

bool Memory::range_ok(uintptr_t address, size_t size) const {
    if (address == 0 || size == 0) return false;
    if (size > 0x10000000) return false;                 // 256 MB single read ceiling

    uintptr_t end = address + size;
    if (end < address) return false;                     // wrap

    auto it = std::upper_bound(m_ranges.begin(), m_ranges.end(), address,
                               [](uintptr_t v, const Range& r) { return v < r.base; });
    if (it == m_ranges.begin()) return false;
    --it;
    return address >= it->base && end <= it->base + it->size;
}

bool Memory::read_raw(uintptr_t address, void* out, size_t size) const {
    if (!m_handle || !out || !range_ok(address, size)) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(m_handle, reinterpret_cast<LPCVOID>(address),
                             out, size, &got) != FALSE && got == size;
}

bool Memory::write_raw(uintptr_t address, const void* in, size_t size) const {
    if (!m_handle || !in || !range_ok(address, size)) return false;
    SIZE_T put = 0;
    return WriteProcessMemory(m_handle, reinterpret_cast<LPVOID>(address),
                              in, size, &put) != FALSE && put == size;
}

uintptr_t Memory::base(const wchar_t* module) const {
    if (!m_handle || !module) return 0;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, m_pid);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);

    uintptr_t found = 0;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, module) == 0) {
                found = reinterpret_cast<uintptr_t>(me.modBaseAddr);
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

size_t Memory::module_size(const wchar_t* module) const {
    if (!m_handle || !module) return 0;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, m_pid);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);

    size_t found = 0;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, module) == 0) {
                found = static_cast<size_t>(me.modBaseSize);
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

std::string Memory::read_string(uintptr_t address, size_t max_len) const {
    if (max_len == 0) return {};
    const size_t cap = (std::min)(max_len, kMaxStringRead);

    char buf[kMaxStringRead + 1]{};
    if (!read_raw(address, buf, cap)) return {};

    buf[cap] = '\0';
    const size_t len = strnlen(buf, cap);
    return std::string(buf, len);
}
