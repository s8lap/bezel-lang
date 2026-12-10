#pragma once

// §12.10 (v0.361) — the INHERITANCE-CYCLE refusal.
//
// SPEC BASIS (QUOTED, v0.361 — spec §12.10 "Inheritance cycles"): "An
// inheritance cycle is a compile error. A type may not, directly or
// transitively, list itself among its base types — neither as the base class
// of a class, nor as an extended interface of an interface. … The compiler
// detects the cycle and reports an error naming the participating types; the
// cycle is never silently broken or otherwise tolerated."
//
// WHY THIS HEADER EXISTS (fix #10593, §12.10 / §2.6, v0.361). The §12.10
// refusal is FATAL for the program: the base-type graph it names is
// ILL-FORMED, so no later phase may walk it. The driver therefore stops the
// front-end at the refusal (src/driver/Driver.cpp) instead of running the
// expression phase on a program the resolution phase has already rejected.
//
// The refusal is identified by its MESSAGE PREFIX, and the prefix is defined
// HERE, once: the report site (Resolver::checkCycleFrom,
// src/sema/TypeResolution_Checks.cpp) builds its message from this constant,
// so the report site and the phase gate cannot drift apart. This is the house
// pattern already used for the §30.5 Pattern A rejection, whose prefix
// (`proto::kPatternARejectPrefix`, src/driver/ScopedAwaitBind.hpp) is keyed
// on the same way by Driver.cpp.
//
// WHY NOT A SemaContext FIELD. The refusal has to survive the resolution
// phase (the Resolver that detects it is destroyed when `resolveTypes`
// returns), so it would have to live on the SemaContext — and
// src/sema/SemaContext.hpp is included by ~290 translation units, so a new
// field there invalidates every one of their ccache entries for the sake of
// one bit. The diagnostic the engine already holds carries the same fact, and
// the engine is the phase boundary's own shared state.

#include "support/Diagnostic.hpp"

namespace bezel::sema {

// The distinctive PREFIX of the §12.10 circular-inheritance refusal
// ("circular inheritance detected at `X` — base-type chain re-enters this
// type …"). No other diagnostic begins with these words, so a diagnostic whose
// message starts with this prefix IS the §12.10 refusal.
extern const char kCircularInheritancePrefix[];

// Did `diags` record the §12.10 circular-inheritance refusal?
//
// Scans the engine's recorded diagnostics for an ERROR whose message starts
// with `kCircularInheritancePrefix`. Every other diagnostic the compiler
// emits begins with its own rule's wording, so the match is the §12.10
// refusal and nothing else — in particular it is NOT a program that merely
// mentions the words (a program text is always quoted INSIDE another
// diagnostic's wording, never at its start).
bool refusedCircularInheritance(const DiagnosticEngine& diags);

}  // namespace bezel::sema
