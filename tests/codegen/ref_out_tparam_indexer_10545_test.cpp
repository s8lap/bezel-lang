// Codegen — fix #10545 (§22.3 / §14.2 / §23.4, v0.361): a `ref`/`out`
// argument whose operand is an INDEX expression whose RECEIVER's static type
// is a TYPE PARAMETER is refused, and the two spellings of the refusal are
// both wrong.
//
// THE DEFECT (MEASURED on the base `r30-c1`, `build/bezelc -c`). The issue's
// own repro — a `Box<T> where T: IBox` whose field `V: T` is indexed through
// the type parameter — produced, for the `ref` spelling:
//
//   call to `Inc` has a call-site `ref`/`out` mismatch: parameter `x` is
//   `ref` — pass the argument with `ref` at the call site (§22.3 — the caller
//   writes `ref`/`out` at the call site, and only for a `ref`/`out` parameter)
//
// and, for the `out` spelling:
//
//   internal: no setter for the `ref`/`out` accessor write-back — #1302
//
// while the IDENTICAL program whose receiver's static type is the CONCRETE
// `IBox` compiled clean. The diagnostic also misstated the cause: the
// argument IS written `ref`, and the second message is an INTERNAL one that
// leaked to a user program.
//
// The issue attributed the `ref` message to the SEMa call-site modifier filter
// (`src/sema/ExprTypecheck_Calls.cpp`). MEASURED: it does not. The sema filter
// reports at the CALL's own span (the concrete spelling's missing-`ref` twin
// reports at the call's column), while this message is reported at the
// ARGUMENT's span (`a.value->span.begin`) — it is codegen's
// `buildOrderedArgs` fallback (`src/codegen/LlvmBackend_Assign.cpp`), reached
// because the §22.3 copy-in bracket had no getter to call.
//
// THE ROOT CAUSE, in two parts.
//
//   * SEMa (`src/sema/ExprTypecheck_Exprs.cpp`): the IndexExpr typing block
//     resolved a type parameter's indexer through its CONSTRAINT and typed the
//     access, but did NOT attach the resolved indexer's PropertySymbol to the
//     IndexExpr — the attachment the CONCRETE-receiver path makes (#2530). The
//     §22.3 ref/out operand gate dispatches an IndexExpr through
//     `exprSymbol(target)` -> PropertySymbol -> `checkRefOutPropertyOperand`,
//     so a `ref`/`out` over a type parameter's indexer skipped the "has an
//     accessible setter" / "has a getter" checks the concrete spelling runs.
//
//   * CODEGEN (`src/codegen/LlvmBackend_Assign.cpp`): the generic body's index
//     access over a type parameter has no lowering at all — a bare type
//     parameter has no declaring TypeSymbol, and the erased template's
//     receiver has no addressable representation to dispatch through — so the
//     §22.3 bracket had no getter to copy in and no setter to write back
//     through. Every OTHER unlowerable access in that erased template DEGRADES
//     (the plain read degrades to a zero with the `internal:` #2491
//     announcement; the direct `:=` store is silent); the ref/out bracket was
//     the only one that turned the degradation into a user-visible ERROR.
//
// §22.3 (v0.361) *`ref` and `out` argument locations*: "A `ref` or `out`
// argument must be an **assignable storage location** — the §17.6 lvalue
// categories: … an indexer slot, or a property with an accessible setter"; and
// the same section's *copy-in / copy-out* paragraph: "for `ref`, the getter is
// called once to produce the callee's slot value (for `out` no getter call
// occurs); on **normal return** the setter is called once with the slot's
// final value."
//
// §14.2 (v0.361) *Type-parameter bounds*: the type parameter's surface
// includes the constraint's members, and §23.4 (v0.361) *Indexers*: "Indexers
// may be declared in interfaces with the body-less form (write `readonly`
// before `property` to expose only a getter)" — so an interface indexer
// declared WITHOUT `readonly` is READ-WRITE and its slot is writable.
//
// THE ORACLE. `runAot` — the real AOT path (the strict oracle). The value
// rows assert the PRINTED value, so a write-back that is dropped, a write-back
// that lands on the wrong slot, and a compile that never happens all fail the
// row. The leak row runs the checked oracle (`runAotChecked`, ASan/LSan
// armed) over 200 iterations, so a bracket that leaks the slot's value fails
// there.
//
// THE ROWS.
//   * the `ref` spelling — the issue's own repro; the written value must be
//     observable through the constraint's setter (11);
//   * the `out` spelling — §22.3's "for `out` no getter call occurs" twin;
//     the written value must be observable too (7);
//   * the leak row — 200 iterations of the `ref` bracket, LSan-clean;
//   * the getter-only-bound twin — a `readonly` interface indexer (stdlib §4.19
//     / §23.4: `readonly` "expose[s] only a getter") is NOT a writable slot,
//     so the `ref` over it stays refused, with the §22.3 diagnostic the
//     CONCRETE spelling of the same bound produces.

#include <cstdlib>
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool has(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0. The
// harness embeds the sanitizer report in the diagnostic text when it fires;
// `r.ran` is false then too, so a leak fails the row on two independent legs.
void assertNoLeak(const JitResult& r) {
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(
            [&] {
                std::string text;
                for (const auto& d : r.diagnostics.diagnostics()) {
                    text += d.message;
                    text += '\n';
                }
                return text;
            }(),
            leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
}

// The issue's own repro, with the value OBSERVABLE through the constraint's
// setter: the `Holder` the program keeps a concrete reference to reads the
// slot the generic body wrote through `IBox`'s indexer.
//
// The `ref` and the `out` spellings are SEPARATE programs, so each row pins
// its own shape: the `ref` program must compile AND write back 11; the `out`
// program must compile AND write back 7 (§22.3: "for `out` no getter call
// occurs").
const char* kRefProgram =
    "module P; import System; "
    "public interface IBox "
    "  property [i: int]: int; "
    "end IBox; "
    "public class Holder: IBox "
    "  private _v: int := 10; "
    "  public constructor() end constructor; "
    "  public property [i: int]: int "
    "    get => _v + i; "
    "    set => do _v := value; end; "
    "  end; "
    "end Holder; "
    "public class Box<T> where T: IBox "
    "  public V: T; "
    "  public constructor(v: T) this.V := v; end constructor; "
    "  public method Bump(): int "
    "    Program.Inc(ref this.V[0]); "
    "    return 0; "
    "  end Bump; "
    "end Box; "
    "public class Program "
    "  public static method Inc(ref x: int) x := x + 1; end Inc; "
    "  public static method Main(): int "
    "    using var h := new Holder(); "
    "    using var b := new Box<Holder>(h); "
    "    _ := b.Bump(); "
    "    Console.WriteLine(h[0]); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

const char* kOutProgram =
    "module P; import System; "
    "public interface IBox "
    "  property [i: int]: int; "
    "end IBox; "
    "public class Holder: IBox "
    "  private _v: int := 10; "
    "  public constructor() end constructor; "
    "  public property [i: int]: int "
    "    get => _v + i; "
    "    set => do _v := value; end; "
    "  end; "
    "end Holder; "
    "public class Box<T> where T: IBox "
    "  public V: T; "
    "  public constructor(v: T) this.V := v; end constructor; "
    "  public method Set(): int "
    "    Program.Set(out this.V[0]); "
    "    return 0; "
    "  end Set; "
    "end Box; "
    "public class Program "
    "  public static method Set(out x: int) x := 7; end Set; "
    "  public static method Main(): int "
    "    using var h := new Holder(); "
    "    using var b := new Box<Holder>(h); "
    "    _ := b.Set(); "
    "    Console.WriteLine(h[0]); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// The getter-only-bound twin: §23.4 (v0.361) — "write `readonly` before
// `property` to expose only a getter". A `readonly` interface indexer is NOT
// a writable slot, so the `ref` over it is refused, exactly as the CONCRETE
// spelling of the same bound is.
const char* kReadOnlyProgram =
    "module P; import System; "
    "public interface IGetOnly "
    "  readonly property [i: int]: int; "
    "end IGetOnly; "
    "public class Holder: IGetOnly "
    "  private _v: int := 10; "
    "  public constructor() end constructor; "
    "  public property [i: int]: int "
    "    get => _v + i; "
    "  end; "
    "end Holder; "
    "public class Box<T> where T: IGetOnly "
    "  public V: T; "
    "  public constructor(v: T) this.V := v; end constructor; "
    "  public method Bump(): int "
    "    Program.Inc(ref this.V[0]); "
    "    return 0; "
    "  end Bump; "
    "end Box; "
    "public class Program "
    "  public static method Inc(ref x: int) x := x + 1; end Inc; "
    "  public static method Main(): int "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// ---------------------------------------------------------------------------
// §22.3 / §14.2 / §23.4: the `ref` spelling of the issue's own repro. The
// copy-in calls the getter through the constraint's indexer and the write-back
// calls its setter, so the value the callee wrote is visible through the
// `Holder` the program keeps a concrete reference to: 10 + 1 = 11.
//
// FAIL-WITHOUT: the base refuses the program ("call-site `ref`/`out` mismatch:
// parameter `x` is `ref` — pass the argument with `ref` at the call site"),
// so the row fails on `r.ran` and on the missing value.
// ---------------------------------------------------------------------------
BEZEL_TEST(ref_out_tparam_indexer_10545,
           ref_over_type_param_indexer_writes_back_through_the_bound) {
    JitResult r = runAot(kRefProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "11"));
}

// ---------------------------------------------------------------------------
// §22.3: "for `out` no getter call occurs" — the twin of the row above. The
// slot starts null, the callee writes 7, and the write-back calls the setter
// through the constraint: 7.
//
// FAIL-WITHOUT: the base reaches codegen's internal backstop ("internal: no
// setter for the `ref`/`out` accessor write-back — #1302"), so the row fails
// on `r.ran`.
// ---------------------------------------------------------------------------
BEZEL_TEST(ref_out_tparam_indexer_10545,
           out_over_type_param_indexer_writes_back_through_the_bound) {
    JitResult r = runAot(kOutProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "7"));
}

// ---------------------------------------------------------------------------
// The leak row: 200 iterations of the §22.3 copy-in / copy-out bracket over a
// type parameter's indexer, under the checked oracle (ASan/LSan armed). A
// bracket that stranded the slot's value would leak here.
//
// FAIL-WITHOUT: the base refuses the program, so the row fails on `r.ran`.
// ---------------------------------------------------------------------------
BEZEL_TEST(ref_out_tparam_indexer_10545,
           ref_over_type_param_indexer_is_leak_clean) {
    const std::string src =
        "module P; import System; "
        "public interface IBox "
        "  property [i: int]: int; "
        "end IBox; "
        "public class Holder: IBox "
        "  private _v: int := 10; "
        "  public constructor() end constructor; "
        "  public property [i: int]: int "
        "    get => _v + i; "
        "    set => do _v := value; end; "
        "  end; "
        "end Holder; "
        "public class Box<T> where T: IBox "
        "  public V: T; "
        "  public constructor(v: T) this.V := v; end constructor; "
        "  public method Bump(): int "
        "    Program.Inc(ref this.V[0]); "
        "    return 0; "
        "  end Bump; "
        "end Box; "
        "public class Program "
        "  public static method Inc(ref x: int) x := x + 1; end Inc; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      using var h := new Holder(); "
        "      using var b := new Box<Holder>(h); "
        "      _ := b.Bump(); "
        "      t := t + h[0]; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    assertNoLeak(r);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "2200"));  // 200 x 11
}

// ---------------------------------------------------------------------------
// The getter-only-bound twin: a `readonly` interface indexer (§23.4) exposes
// only a getter, so the slot is NOT writable and the `ref` over it stays
// refused — with the §22.3 SETTER diagnostic the CONCRETE spelling of the
// same bound produces, NOT the misleading call-site-mismatch message and NOT
// the internal #1302 backstop.
//
// FAIL-WITHOUT: the base never runs the §22.3 operand gate for this shape
// (the constraint's indexer PropertySymbol is not attached to the IndexExpr),
// so it reaches codegen and reports the MISLEADING message ("call to `Inc`
// has a call-site `ref`/`out` mismatch: parameter `x` is `ref` — pass the
// argument with `ref` at the call site") — the row fails on the missing
// setter diagnostic and on the presence of the misleading one.
// ---------------------------------------------------------------------------
BEZEL_TEST(ref_out_tparam_indexer_10545,
           getter_only_bound_still_refused_with_the_section_22_3_diagnostic) {
    JitResult r = runAot(kReadOnlyProgram);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    // The §22.3 setter diagnostic the CONCRETE spelling produces.
    BEZEL_EXPECT_TRUE(has(text, "must be a property with an accessible setter"));
    BEZEL_EXPECT_TRUE(has(text, "§22.3"));
    // NOT the misleading call-site-mismatch message (the argument IS `ref`).
    BEZEL_EXPECT_FALSE(has(text, "call-site `ref`/`out` mismatch"));
    // NOT the internal write-back backstop.
    BEZEL_EXPECT_FALSE(has(text, "internal:"));
}
