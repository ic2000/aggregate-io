#pragma once

#include <arpa/inet.h>
#include <array>
#include <bit>
#include <boost/pfr.hpp>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace aggregate_io {

inline void check_buffer_overflow(std::span<const std::byte> buffer,
                                  size_t offset, size_t size) {
  if (offset + size > buffer.size()) {
    throw std::out_of_range("Buffer overflow at offset " +
                            std::to_string(offset) + ", requested size " +
                            std::to_string(size) + ", buffer size " +
                            std::to_string(buffer.size()));
  }
}

namespace net {

inline uint64_t htonll(uint64_t value) noexcept {
  if constexpr (std::endian::native == std::endian::little) {
#if defined(__has_builtin) && __has_builtin(__builtin_bswap64)
    return __builtin_bswap64(value);
#else
    return (static_cast<uint64_t>(
                htonl(static_cast<uint32_t>(value & 0xFFFFFFFF)))
            << 32) |
           htonl(static_cast<uint32_t>(value >> 32));
#endif
  }

  return value;
}

inline uint64_t ntohll(uint64_t value) noexcept {
  if constexpr (std::endian::native == std::endian::little) {
#if defined(__has_builtin) && __has_builtin(__builtin_bswap64)
    return __builtin_bswap64(value);
#else
    return (static_cast<uint64_t>(
                ntohl(static_cast<uint32_t>(value & 0xFFFFFFFF)))
            << 32) |
           ntohl(static_cast<uint32_t>(value >> 32));
#endif
  }

  return value;
}

template <typename T> T to(T value) noexcept {
  static_assert(std::is_integral_v<T> && sizeof(T) <= 8,
                "Unsupported integral type");

  if constexpr (sizeof(T) == 1) {
    return value;
  } else if constexpr (sizeof(T) == 2) {
    return static_cast<T>(htons(static_cast<uint16_t>(value)));
  } else if constexpr (sizeof(T) == 4) {
    return static_cast<T>(htonl(static_cast<uint32_t>(value)));
  } else if constexpr (sizeof(T) == 8) {
    return static_cast<T>(htonll(static_cast<uint64_t>(value)));
  }
}

template <typename T> T from(T value) noexcept {
  static_assert(std::is_integral_v<T> && sizeof(T) <= 8,
                "Unsupported integral type");

  if constexpr (sizeof(T) == 1) {
    return value;
  } else if constexpr (sizeof(T) == 2) {
    return static_cast<T>(ntohs(static_cast<uint16_t>(value)));
  } else if constexpr (sizeof(T) == 4) {
    return static_cast<T>(ntohl(static_cast<uint32_t>(value)));
  } else if constexpr (sizeof(T) == 8) {
    return static_cast<T>(ntohll(static_cast<uint64_t>(value)));
  }
}

} // namespace net

namespace types {

using ByteBuffer = std::vector<std::byte>;
using SizeType = std::uint64_t;

template <typename T>
concept Integral =
    std::is_integral_v<T> && std::is_trivially_copyable_v<T> && sizeof(T) <= 8;

template <typename T>
concept FloatingPoint = std::is_floating_point_v<T> && sizeof(T) <= 8;

template <typename T>
concept Enum =
    std::is_enum_v<T> && std::is_trivially_copyable_v<T> && sizeof(T) <= 8;

template <typename T>
concept BoundedArray = std::is_array_v<T> && (std::extent_v<T> > 0);

template <typename C>
concept Sequence = requires(C c) {
  typename C::value_type;
  { c.size() } -> std::convertible_to<std::size_t>;
  { c.clear() };
  { c.push_back(std::declval<typename C::value_type>()) };
  { c.begin() };
  { c.end() };
};

template <typename M>
concept Map = requires(M m) {
  typename M::key_type;
  typename M::mapped_type;
  { m.size() } -> std::convertible_to<std::size_t>;
  { m.clear() };
  {
    m.emplace(std::declval<typename M::key_type>(),
              std::declval<typename M::mapped_type>())
  };
  { m.begin() };
  { m.end() };
};

template <typename S>
concept Set = requires(S s) {
  typename S::key_type;
  { s.size() } -> std::convertible_to<std::size_t>;
  { s.clear() };
  { s.insert(std::declval<typename S::key_type>()) };
  { s.begin() };
  { s.end() };
};

template <typename T>
concept Aggregate = std::is_aggregate_v<T> && !std::is_array_v<T>;

template <typename T> struct Serialisable {
  static void serialise(ByteBuffer &, const T &) {
    static_assert(sizeof(T) == 0,
                  "Serialisation not implemented for this type");
  }

  static void deserialise(std::span<const std::byte>, size_t &, T &) {
    static_assert(sizeof(T) == 0,
                  "Deserialisation not implemented for this type");
  }
};

template <Integral T> struct Serialisable<T> {
  static void serialise(ByteBuffer &buffer, const T &value) {
    const T net_value{net::to(value)};
    const std::byte *byte_ptr{reinterpret_cast<const std::byte *>(&net_value)};

    buffer.insert(buffer.end(), byte_ptr, byte_ptr + sizeof(net_value));
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          T &value) {
    check_buffer_overflow(buffer, offset, sizeof(T));

    T net_value{};
    std::memcpy(&net_value, buffer.data() + offset, sizeof(T));

    offset += sizeof(T);
    value = net::from(net_value);
  }
};

// Portable bool: always 1 byte, normalised to 0/1 regardless of platform
// sizeof(bool).
template <> struct Serialisable<bool> {
  static void serialise(ByteBuffer &buffer, const bool &value) {
    const uint8_t byte_value{static_cast<uint8_t>(value ? 1 : 0)};
    buffer.push_back(static_cast<std::byte>(byte_value));
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          bool &value) {
    check_buffer_overflow(buffer, offset, 1);
    value = (buffer[offset] != std::byte{});
    offset += 1;
  }
};

template <FloatingPoint T> struct Serialisable<T> {
  using IntType = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;

  static void serialise(ByteBuffer &buffer, const T &value) {
    IntType int_val{};
    std::memcpy(&int_val, &value, sizeof(T));
    Serialisable<IntType>::serialise(buffer, int_val);
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          T &value) {
    IntType int_val{};
    Serialisable<IntType>::deserialise(buffer, offset, int_val);
    std::memcpy(&value, &int_val, sizeof(T));
  }
};

template <Enum T> struct Serialisable<T> {
  using Underlying = std::underlying_type_t<T>;

  static void serialise(ByteBuffer &buffer, const T &value) {
    Serialisable<Underlying>::serialise(buffer, static_cast<Underlying>(value));
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          T &value) {
    Underlying underlying{};
    Serialisable<Underlying>::deserialise(buffer, offset, underlying);
    value = static_cast<T>(underlying);
  }
};

// Note: Do not forward `std::size_t` (de)serialisation to
// `Serialisable<SizeType>`. On platforms where `SizeType == std::size_t`,
// that delegation would resolve to `Serialisable<std::size_t>` itself and
// cause infinite recursion. Implement explicit (de)serialisation here
// using `net::to`/`net::from` to avoid that.
template <> struct Serialisable<std::size_t> {
  static void serialise(ByteBuffer &buffer, const std::size_t &value) {
    const SizeType size_value{static_cast<SizeType>(value)};
    const SizeType net_value{net::to(size_value)};
    const std::byte *byte_ptr{reinterpret_cast<const std::byte *>(&net_value)};

    buffer.insert(buffer.end(), byte_ptr, byte_ptr + sizeof(net_value));
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::size_t &value) {
    check_buffer_overflow(buffer, offset, sizeof(SizeType));

    SizeType net_value{};
    std::memcpy(&net_value, buffer.data() + offset, sizeof(SizeType));
    offset += sizeof(SizeType);

    const SizeType size_value{net::from(net_value)};

    if constexpr (sizeof(std::size_t) < sizeof(SizeType)) {
      if (size_value > std::numeric_limits<std::size_t>::max()) {
        throw std::overflow_error(
            "Serialised size value exceeds target std::size_t");
      }
    }

    value = static_cast<std::size_t>(size_value);
  }
};

template <BoundedArray T> struct Serialisable<T> {
  using Elem = std::remove_extent_t<T>;

  static void serialise(ByteBuffer &buffer, const T &arr) {
    constexpr std::size_t N{std::extent_v<T>};

    for (std::size_t i{}; i < N; ++i) {
      Serialisable<Elem>::serialise(buffer, arr[i]);
    }
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          T &arr) {
    constexpr std::size_t N{std::extent_v<T>};

    for (std::size_t i{}; i < N; ++i) {
      Serialisable<Elem>::deserialise(buffer, offset, arr[i]);
    }
  }
};

template <typename T, std::size_t N> struct Serialisable<std::array<T, N>> {
  static void serialise(ByteBuffer &buffer, const std::array<T, N> &arr) {
    for (const auto &elem : arr) {
      Serialisable<T>::serialise(buffer, elem);
    }
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::array<T, N> &arr) {
    for (std::size_t i{}; i < N; ++i) {
      Serialisable<T>::deserialise(buffer, offset, arr[i]);
    }
  }
};

template <Sequence Seq> struct Serialisable<Seq> {
  using T = typename Seq::value_type;

  static void serialise(ByteBuffer &buffer, const Seq &seq) {
    const SizeType size{static_cast<SizeType>(seq.size())};
    Serialisable<SizeType>::serialise(buffer, size);

    for (const auto &elem : seq) {
      Serialisable<T>::serialise(buffer, elem);
    }
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          Seq &seq) {
    SizeType size{};
    Serialisable<SizeType>::deserialise(buffer, offset, size);

    seq.clear();

    if constexpr (requires(Seq &s) { s.reserve(static_cast<size_t>(size)); }) {
      seq.reserve(static_cast<size_t>(size));
    }

    for (SizeType i{}; i < size; ++i) {
      T elem{};
      Serialisable<T>::deserialise(buffer, offset, elem);
      seq.push_back(std::move(elem));
    }
  }
};

template <Map T> struct Serialisable<T> {
  using K = typename T::key_type;
  using V = typename T::mapped_type;

  static void serialise(ByteBuffer &buffer, const T &map) {
    const SizeType size{static_cast<SizeType>(map.size())};
    Serialisable<SizeType>::serialise(buffer, size);

    for (const auto &pair : map) {
      Serialisable<K>::serialise(buffer, pair.first);
      Serialisable<V>::serialise(buffer, pair.second);
    }
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          T &map) {
    SizeType size{};
    Serialisable<SizeType>::deserialise(buffer, offset, size);

    map.clear();

    for (SizeType i{}; i < size; ++i) {
      K key{};
      V value{};

      Serialisable<K>::deserialise(buffer, offset, key);
      Serialisable<V>::deserialise(buffer, offset, value);

      map.emplace(std::move(key), std::move(value));
    }
  }
};

template <Set S> struct Serialisable<S> {
  using K = typename S::key_type;

  static void serialise(ByteBuffer &buffer, const S &set) {
    const SizeType size{static_cast<SizeType>(set.size())};
    Serialisable<SizeType>::serialise(buffer, size);

    for (const auto &key : set) {
      Serialisable<K>::serialise(buffer, key);
    }
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          S &set) {
    SizeType size{};
    Serialisable<SizeType>::deserialise(buffer, offset, size);

    set.clear();

    for (SizeType i{}; i < size; ++i) {
      K key{};
      Serialisable<K>::deserialise(buffer, offset, key);
      set.insert(std::move(key));
    }
  }
};

template <> struct Serialisable<std::string> {
  static void serialise(ByteBuffer &buffer, const std::string &str) {
    const SizeType size{static_cast<SizeType>(str.size())};
    Serialisable<SizeType>::serialise(buffer, size);

    buffer.insert(buffer.end(), reinterpret_cast<const std::byte *>(str.data()),
                  reinterpret_cast<const std::byte *>(str.data() + str.size()));
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::string &str) {
    SizeType size{};
    Serialisable<SizeType>::deserialise(buffer, offset, size);

    check_buffer_overflow(buffer, offset, size);

    str.assign(reinterpret_cast<const char *>(buffer.data() + offset), size);
    offset += size;
  }
};

template <typename T1, typename T2> struct Serialisable<std::pair<T1, T2>> {
  static void serialise(ByteBuffer &buffer, const std::pair<T1, T2> &pair) {
    Serialisable<T1>::serialise(buffer, pair.first);
    Serialisable<T2>::serialise(buffer, pair.second);
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::pair<T1, T2> &pair) {
    Serialisable<T1>::deserialise(buffer, offset, pair.first);
    Serialisable<T2>::deserialise(buffer, offset, pair.second);
  }
};

template <typename... Ts> struct Serialisable<std::tuple<Ts...>> {
  static void serialise(ByteBuffer &buffer, const std::tuple<Ts...> &tuple) {
    std::apply(
        [&](const auto &...args) {
          (Serialisable<std::decay_t<decltype(args)>>::serialise(buffer, args),
           ...);
        },
        tuple);
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::tuple<Ts...> &tuple) {
    std::apply(
        [&](auto &...args) {
          (Serialisable<std::decay_t<decltype(args)>>::deserialise(
               buffer, offset, args),
           ...);
        },
        tuple);
  }
};

template <typename T> struct Serialisable<std::optional<T>> {
  static void serialise(ByteBuffer &buffer, const std::optional<T> &opt) {
    const bool has_value{opt.has_value()};
    Serialisable<bool>::serialise(buffer, has_value);

    if (has_value) {
      Serialisable<T>::serialise(buffer, *opt);
    }
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::optional<T> &opt) {
    bool has_value{};
    Serialisable<bool>::deserialise(buffer, offset, has_value);

    if (has_value) {
      T value{};
      Serialisable<T>::deserialise(buffer, offset, value);
      opt = std::move(value);
    }

    else {
      opt = std::nullopt;
    }
  }
};

template <typename... Ts> struct Serialisable<std::variant<Ts...>> {
  static void serialise(ByteBuffer &buffer, const std::variant<Ts...> &var) {
    const SizeType index{static_cast<SizeType>(var.index())};
    Serialisable<SizeType>::serialise(buffer, index);

    std::visit(
        [&](const auto &value) {
          Serialisable<std::decay_t<decltype(value)>>::serialise(buffer, value);
        },
        var);
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          std::variant<Ts...> &var) {
    SizeType index{};
    Serialisable<SizeType>::deserialise(buffer, offset, index);

    deserialise_impl(buffer, offset, var, index,
                     std::index_sequence_for<Ts...>{});
  }

private:
  template <std::size_t... Is>
  static void deserialise_impl(std::span<const std::byte> buffer,
                               size_t &offset, std::variant<Ts...> &var,
                               std::size_t index, std::index_sequence<Is...>) {
    const bool found{
        ((index == Is ? (deserialise_at<Is>(buffer, offset, var), true)
                      : false) ||
         ...)};

    if (!found) {
      throw std::out_of_range("Invalid variant index " + std::to_string(index));
    }
  }

  template <std::size_t I>
  static void deserialise_at(std::span<const std::byte> buffer, size_t &offset,
                             std::variant<Ts...> &var) {
    std::variant_alternative_t<I, std::variant<Ts...>> value{};

    Serialisable<
        std::variant_alternative_t<I, std::variant<Ts...>>>::deserialise(buffer,
                                                                         offset,
                                                                         value);
    var = std::move(value);
  }
};

template <Aggregate T> struct Serialisable<T> {
  static void serialise(ByteBuffer &buffer, const T &value) {
    boost::pfr::for_each_field(value, [&](const auto &field) {
      Serialisable<std::decay_t<decltype(field)>>::serialise(buffer, field);
    });
  }

  static void deserialise(std::span<const std::byte> buffer, size_t &offset,
                          T &value) {
    boost::pfr::for_each_field(value, [&](auto &field) {
      Serialisable<std::decay_t<decltype(field)>>::deserialise(buffer, offset,
                                                               field);
    });
  }
};

} // namespace types

using types::ByteBuffer;

template <typename T> void serialise(ByteBuffer &buffer, const T &value) {
  types::Serialisable<T>::serialise(buffer, value);
}

template <typename T>
void deserialise(std::span<const std::byte> buffer, size_t &offset, T &value) {
  types::Serialisable<T>::deserialise(buffer, offset, value);
}

template <typename T> ByteBuffer serialise(const T &obj) {
  ByteBuffer buffer{};
  serialise(buffer, obj);
  return buffer;
}

template <typename T> T deserialise(std::span<const std::byte> buffer) {
  size_t offset{};
  T obj{};

  deserialise(buffer, offset, obj);

  if (offset != buffer.size()) {
    throw std::runtime_error("Extra data in buffer after deserialising");
  }

  return obj;
}

} // namespace aggregate_io
