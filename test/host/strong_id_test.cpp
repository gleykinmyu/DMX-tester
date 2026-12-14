#include "types/StrongId.hpp"
#include <cstdint>
#include <type_traits>

struct SourceTag;
struct SinkTag;
using Source = util::StrongId<SourceTag, std::uint16_t>;
using Sink = util::StrongId<SinkTag, std::uint16_t>;

static_assert(sizeof(Source) == sizeof(std::uint16_t));
static_assert(std::is_trivially_copyable_v<Source>);
static_assert(!std::is_convertible_v<Sink, Source>);
static_assert(!std::is_constructible_v<Source, Sink>);
static_assert(!std::is_convertible_v<std::uint16_t, Source>);
static_assert(!std::is_convertible_v<Source, std::uint16_t>);
static_assert(Source{42}.value() == 42);
static_assert(Source{42} == Source{42});
static_assert(Source{42} != Source{43});

int main() { return Source{7}.value() == 7 ? 0 : 1; }
