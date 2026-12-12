//===- FuzzedDataProvider.h - Utility header for fuzz targets ---*- C++ -* ===//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// Simplified self-contained header compatible with both libFuzzer and standalone
// fuzz runners.

#ifndef LLVM_FUZZER_FUZZED_DATA_PROVIDER_H_
#define LLVM_FUZZER_FUZZED_DATA_PROVIDER_H_

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

class FuzzedDataProvider
{
public:
    FuzzedDataProvider(const uint8_t* data, size_t size)
        : data_ptr_(data), remaining_bytes_(size) {}
    ~FuzzedDataProvider() = default;

    template <typename T>
    std::vector<T> ConsumeBytes(size_t num_bytes)
    {
        num_bytes = std::min(num_bytes, remaining_bytes_);
        std::vector<T> result(num_bytes);
        if (num_bytes > 0) {
            std::memcpy(result.data(), data_ptr_, num_bytes);
            Advance(num_bytes);
        }
        return result;
    }

    template <typename T>
    std::vector<T> ConsumeRemainingBytes()
    {
        return ConsumeBytes<T>(remaining_bytes_);
    }

    std::string ConsumeBytesAsString(size_t num_bytes)
    {
        num_bytes = std::min(num_bytes, remaining_bytes_);
        std::string result(reinterpret_cast<const char*>(data_ptr_), num_bytes);
        Advance(num_bytes);
        return result;
    }

    std::string ConsumeRandomLengthString(size_t max_length)
    {
        std::string result;
        result.reserve(std::min(max_length, remaining_bytes_));
        for (size_t i = 0; i < max_length && remaining_bytes_ > 0; ++i) {
            char next = static_cast<char>(data_ptr_[0]);
            Advance(1);
            if (next == '\\' && remaining_bytes_ > 0) {
                char escaped = static_cast<char>(data_ptr_[0]);
                Advance(1);
                if (escaped == '\\') {
                    result.push_back('\\');
                } else {
                    break;
                }
            } else {
                result.push_back(next);
            }
        }
        return result;
    }

    std::string ConsumeRemainingBytesAsString()
    {
        return ConsumeBytesAsString(remaining_bytes_);
    }

    template <typename T>
    T ConsumeIntegral()
    {
        return ConsumeIntegralInRange(std::numeric_limits<T>::min(), std::numeric_limits<T>::max());
    }

    template <typename T>
    T ConsumeIntegralInRange(T min, T max)
    {
        static_assert(std::is_integral<T>::value, "An integral type is required.");
        if (min >= max) return min;

        using UnsignedT = typename std::make_unsigned<T>::type;
        const UnsignedT range = static_cast<UnsignedT>(max) - static_cast<UnsignedT>(min);
        UnsignedT result = 0;
        size_t offset = 0;
        while (offset < sizeof(T) * CHAR_BIT && (range >> offset) > 0 && remaining_bytes_ > 0) {
            --remaining_bytes_;
            result = (result << CHAR_BIT) | data_ptr_[remaining_bytes_];
            offset += CHAR_BIT;
        }
        if (range != std::numeric_limits<UnsignedT>::max()) {
            result = result % (range + 1);
        }
        return static_cast<T>(static_cast<UnsignedT>(min) + result);
    }

    bool ConsumeBool()
    {
        return (1U & ConsumeIntegral<uint8_t>()) == 1U;
    }

    template <typename T, size_t size>
    T PickValueInArray(const T (&array)[size])
    {
        static_assert(size > 0, "The array must be non-empty.");
        return array[ConsumeIntegralInRange<size_t>(0, size - 1)];
    }

    template <typename T>
    T PickValueInArray(std::initializer_list<const T> list)
    {
        size_t idx = ConsumeIntegralInRange<size_t>(0, list.size() - 1);
        return *(list.begin() + idx);
    }

    size_t remaining_bytes() const { return remaining_bytes_; }

private:
    FuzzedDataProvider(const FuzzedDataProvider&) = delete;
    FuzzedDataProvider& operator=(const FuzzedDataProvider&) = delete;

    void Advance(size_t num_bytes)
    {
        data_ptr_ += num_bytes;
        remaining_bytes_ -= num_bytes;
    }

    const uint8_t* data_ptr_;
    size_t remaining_bytes_;
};

#endif // LLVM_FUZZER_FUZZED_DATA_PROVIDER_H_
