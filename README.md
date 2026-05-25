# aggregate-io

Header-only C++20 aggregate serialisation library. Serialise/deserialise integrals, floats, enums, strings, STL containers, and aggregate structs to a binary byte buffer.

## Dependencies

- C++20 compiler
- [Boost.PFR](https://www.boost.org/doc/libs/release/doc/html/boost_pfr.html) (header-only, for aggregate reflection)

## Usage

```cpp
#include <aggregate_io.hpp>

struct Config {
  int version{};
  std::string app_name{};
  std::vector<int> ports{};
};

// Serialise
Config config{1, "demo-app", {8080, 8081}};
aggregate_io::ByteBuffer buffer{aggregate_io::serialise(config)};

// Deserialise (buffer is read-only view)
Config restored{aggregate_io::deserialise<Config>(buffer)};
```

Integers and floats are serialised in network byte order. Sequences, maps and sets write a `uint64_t` size prefix followed by elements. Optional writes a bool presence flag. Variant writes a `uint64_t` index followed by the active alternative. Aggregate structs serialise field-by-field via Boost.PFR.

## Supported types

| Category | Types |
|----------|-------|
| Integral | All integer types up to 64-bit, plus portable `bool` (1 byte) |
| Floating point | `float`, `double` |
| Enum | Any enum with integral underlying type up to 64-bit |
| String | `std::string` |
| Sequence | `std::vector`, `std::deque`, `std::list`, etc. |
| Map | `std::map`, `std::unordered_map` |
| Set | `std::set`, `std::unordered_set` |
| Bounded array | C-style arrays (`T[N]`), `std::array<T, N>` |
| Pair | `std::pair<T1, T2>` |
| Tuple | `std::tuple<Ts...>` |
| Optional | `std::optional<T>` |
| Variant | `std::variant<Ts...>` |
| Aggregate | Any aggregate struct (fields serialised in declaration order) |

All deserialisation functions accept a `std::span<const std::byte>` (read‑only view) and throw `std::out_of_range` on buffer underflow or `std::overflow_error` if a serialised size exceeds the target `std::size_t`.
