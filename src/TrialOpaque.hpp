#pragma once
#include <array>
#include <cstddef>
#include <cstring>
#include <type_traits>
namespace fwc {
// An unknown binding may label packed native values as a pointer. Preserve its
// representation without evaluating, retaining or dereferencing that pointer.
template<class T> struct TrialOpaqueValue {
    static_assert(std::is_trivially_copyable_v<T>);
    std::array<std::byte,sizeof(T)> bytes{};
    void capture(T const& field){std::memcpy(bytes.data(),&field,sizeof(T));}
    void restore(T& field) const{std::memcpy(&field,bytes.data(),sizeof(T));}
};
}
