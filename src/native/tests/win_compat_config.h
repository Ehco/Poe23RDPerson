#pragma once

// Portability shim for the runtime_config unit tests (mirrors win_compat_cull.h). The only
// Win32 surface runtime_config.cpp uses is GetPrivateProfileStringW; this shim parses real
// INI files from disk with the same lookup semantics the Win32 API guarantees:
//   * case-insensitive section and key matching,
//   * value returned verbatim after the first '=' (trimmed, no inline-comment stripping),
//   * default value returned when the file, the section, or the key does not exist,
//   * value truncated to the buffer.
// wcsncpy_s / wcstok_s / wcstoull / wcstod are provided by the MinGW CRT and need no shim.
// Compile with: g++ -std=c++20 -include tests/win_compat_config.h ...

#if !defined(_WIN32) || !defined(WINBASE_H) // no real Windows API declarations present

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <unordered_map>

#ifndef _TRUNCATE
#define _TRUNCATE ((std::size_t)-1)
#endif

using DWORD = unsigned long;

inline std::string shim_wide_to_utf8(const wchar_t* text)
{
    std::string out;
    if (text == nullptr)
    {
        return out;
    }
    for (; *text != L'\0'; ++text)
    {
        const std::uint32_t cp = static_cast<std::uint32_t>(*text);
        if (cp < 0x80u)
        {
            out.push_back(static_cast<char>(cp));
        }
        else if (cp < 0x800u)
        {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
        else if (cp < 0x10000u)
        {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }
    return out;
}

inline std::wstring shim_utf8_to_wide(const std::string& text)
{
    std::wstring out;
    std::size_t i = 0;
    auto byte = [&](std::size_t k) { return static_cast<std::uint8_t>(text[k]); };
    while (i < text.size())
    {
        const std::uint8_t b0 = byte(i);
        if (b0 < 0x80u)
        {
            out.push_back(static_cast<wchar_t>(b0));
            ++i;
        }
        else if ((b0 & 0xE0u) == 0xC0u && i + 1 < text.size())
        {
            out.push_back(static_cast<wchar_t>(((b0 & 0x1Fu) << 6) | (byte(i + 1) & 0x3Fu)));
            i += 2;
        }
        else if ((b0 & 0xF0u) == 0xE0u && i + 2 < text.size())
        {
            out.push_back(static_cast<wchar_t>(((b0 & 0x0Fu) << 12) | ((byte(i + 1) & 0x3Fu) << 6) | (byte(i + 2) & 0x3Fu)));
            i += 3;
        }
        else if ((b0 & 0xF8u) == 0xF0u && i + 3 < text.size())
        {
            out.push_back(static_cast<wchar_t>(((b0 & 0x07u) << 18) | ((byte(i + 1) & 0x3Fu) << 12) |
                                               ((byte(i + 2) & 0x3Fu) << 6) | (byte(i + 3) & 0x3Fu)));
            i += 4;
        }
        else
        {
            out.push_back(static_cast<wchar_t>(b0)); // invalid sequence: keep raw byte value
            ++i;
        }
    }
    return out;
}

inline std::string shim_trim(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return std::string();
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

inline std::string shim_lower(const std::string& text)
{
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Parses one INI file into its (case-folded) key/value table. Malformed or unreadable files
// yield an empty table; every lookup then falls through to the caller's default value.
inline std::unordered_map<std::string, std::string> shim_ini_parse(const std::string& raw)
{
    std::unordered_map<std::string, std::string> entries;
    std::string section;
    std::size_t pos = 0;
    while (pos < raw.size())
    {
        const std::size_t nl = raw.find('\n', pos);
        const std::string line = raw.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? raw.size() : nl + 1;
        const std::string trimmed = shim_trim(line);
        if (trimmed.empty() || trimmed.front() == ';' || trimmed.front() == '#')
        {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']')
        {
            section = shim_lower(shim_trim(trimmed.substr(1, trimmed.size() - 2)));
            continue;
        }
        const std::size_t eq = trimmed.find('=');
        if (eq == std::string::npos)
        {
            continue;
        }
        const std::string key = shim_lower(shim_trim(trimmed.substr(0, eq)));
        const std::string value = shim_trim(trimmed.substr(eq + 1));
        entries[section + "\x01" + key] = value; // \x01 cannot appear in parsed text
    }
    return entries;
}

inline const std::unordered_map<std::string, std::string>& shim_ini_cache(const wchar_t* file)
{
    static std::unordered_map<std::string, std::unordered_map<std::string, std::string>> cache;
    const std::string utf8_path = shim_wide_to_utf8(file);
    auto it = cache.find(utf8_path);
    if (it == cache.end())
    {
        std::unordered_map<std::string, std::string> entries;
        std::ifstream stream(utf8_path, std::ios::binary);
        if (stream)
        {
            std::string raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            if (raw.size() >= 3 && static_cast<std::uint8_t>(raw[0]) == 0xEF &&
                static_cast<std::uint8_t>(raw[1]) == 0xBB && static_cast<std::uint8_t>(raw[2]) == 0xBF)
            {
                raw.erase(0, 3); // UTF-8 BOM
            }
            entries = shim_ini_parse(raw);
        }
        it = cache.emplace(utf8_path, std::move(entries)).first;
    }
    return it->second;
}

inline DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key,
    const wchar_t* default_value, wchar_t* buffer, DWORD size, const wchar_t* file)
{
    if (buffer == nullptr || size == 0)
    {
        return 0;
    }
    buffer[0] = L'\0';
    std::wstring value;
    if (section != nullptr && key != nullptr && file != nullptr)
    {
        const std::string needle = shim_lower(shim_wide_to_utf8(section)) + "\x01" +
                                   shim_lower(shim_wide_to_utf8(key));
        const auto& entries = shim_ini_cache(file);
        const auto it = entries.find(needle);
        if (it != entries.end())
        {
            value = shim_utf8_to_wide(it->second);
        }
    }
    if (value.empty() && default_value != nullptr)
    {
        value = default_value;
    }
    const DWORD copy = value.size() < size - 1 ? static_cast<DWORD>(value.size()) : size - 1;
    for (DWORD i = 0; i < copy; ++i)
    {
        buffer[i] = value[i];
    }
    buffer[copy] = L'\0';
    return copy;
}

#endif // no real Windows API declarations present
