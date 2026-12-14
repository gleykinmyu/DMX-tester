# C++ design rules

Accepted project-owner requirements: strong typing, reusable project-independent utilities in root src/lib/, use standard C++ library and ETL where appropriate, avoid unnecessary allocations and buffer duplication.

## Reusable code
Place reusable first-party utilities in src/lib/ (e.g. StrongId, typed flag operators, generic pool ownership helpers only when needed). No DMX-specific types, board dependencies or application dependencies in this layer. Domain-specific types belong to domain components. Do not duplicate standard or ETL functionality. No speculative empty abstractions. Test reusable utilities independently on host. Both firmware targets and host tests consume the same sources; expose them through explicit CMake targets/include paths, not duplicated files or implicit source discovery. Exact integration to be validated in skeleton.

## Library selection
Prefer standard C++ facilities with appropriate memory/time guarantees (array, span, string_view, optional, variant, bitset, chrono, algorithms, type_traits). Use ETL fixed-capacity containers and pools when suitable. Pin ETL version after integration test; verify error handling configuration, capacities, concurrency requirements, and allocations by element types/callbacks. Fixed-capacity storage is not free: size according to measurements and avoid huge stack objects. ETL pool is a candidate for storage, not a substitute for ownership, stale-handle or concurrency rules. Do not implement generic containers if existing ones meet requirements. No heap allocation in steady-state lighting and link hot paths; session preparation and other non-real-time allocations may be bounded and explicitly owned. No implicit claim that all STL or ETL calls are allocation-free. Verify toolchain support for C++20/23 features before adoption.

## Types and interfaces
Use enum class with explicit underlying type where appropriate; stable explicit wire values, validate decoded values. Use strong typed IDs where accidental mixing matters; distinguish internal IDs from protocol addresses. Centralize conversions at driver, serialization and RPC boundaries; avoid scattered casts. Use std::to_underlying when supported or a single reusable equivalent. Typed flags opt-in only. Prefer RAII, const correctness, explicit ownership, bounded lifetimes and symmetric lifecycle APIs. Prefer composition over unnecessary class hierarchies. Use explicit error results; no magic numbers. Do not force wrappers around ordinary scalar quantities without benefit. No native object layout as wire format.

## Verification
Host tests for reusable types and ownership, compile-time checks for incompatible IDs, invalid wire enum tests, measure allocations and pool usage on both targets. No implementation or toolchain verification yet.
