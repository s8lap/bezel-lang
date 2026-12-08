// Regression tests for issue #7354 (shape 3) and its filed twin #7394 —
// a `record` that lists `IAsyncDisposable` COMPILED, while a `record` that
// lists `IDisposable` was REJECTED.
//
// THE GOVERNING TEXT.
//
//   spec §28.12 (v0.345), Bezel_Language_Spec.md:7475 — "`IAsyncDisposable`
//   extends `IDisposable`, so it conforms to `IDisposable` under §14.2's rule
//   3 … and only a class implements it — a record, enum or choice that lists
//   it, or lists an interface extending it, is a compile error at the
//   declaration, as no value kind implements `IDisposable`."
//
//   spec §9.7 (v0.345), Bezel_Language_Spec.md:1409 — "Records cannot have
//   destructors, `owned` fields, or implement `IDisposable` — directly or
//   through an interface extending it, `IAsyncDisposable` among them."
//
//   spec §8.7 (v0.345), Bezel_Language_Spec.md:1180 — "`Dispose()` is
//   class-only. The compiler generates `IDisposable` on every non-static
//   class. Static classes, records, enums, choices, primitives, and inline
//   arrays do not implement `IDisposable`."
//
// THE DEFECT.
//
//   The record-declaration check was NAME-BASED: it matched the spelled name
//   `IDisposable` and nothing else. So `record R: IAsyncDisposable` compiled
//   while `record R: IDisposable` was rejected — the asymmetry the issue
//   names — and a record listing a USER-DEFINED interface that extends
//   `IDisposable` (or `IAsyncDisposable`) compiled too.
//
//   THE RULE IS ABOUT THE INTERFACE CHAIN, NOT ABOUT A NAME. Adding
//   `"IAsyncDisposable"` to the name test would have fixed the asymmetry and
//   left the chain broken. The rows below pin the CHAIN: the user-interface
//   rows are the ones a name-based test cannot reach.
//
// THE ORACLE.
//
//   A rejection is pinned by the DIAGNOSTIC'S TEXT at a REAL LOCATION — never
//   by "the program did not compile" and never by an exit code.
//
// THE CONTROLS.
//
//   A CLASS implementing `IAsyncDisposable` (or a user interface extending
//   `IDisposable`) is still ADMITTED; a record listing a NON-disposal
//   interface is still admitted; and §28.12's other three shapes — the
//   `where T: IDisposable` bound admitting `IAsyncDisposable` and
//   `IAsyncEnumerator<T>`, the synchronous `Dispose()` on a value held at
//   `IAsyncDisposable`, and `using var` over an `IAsyncDisposable` — are
//   unchanged.
//
// Cite: language spec §28.12 / §9.7 / §8.7 / §14.2 rule 3 (v0.345);
// stdlib §2.10, §4.2, §4.12, §4.13 for the built-in extension chain.

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot, runAotChecked
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Builds a program from `lines`; the 1-based line number of `lines[i]` is
// i + 1, so a row can name the line it expects the diagnostic on without
// counting newlines by hand.
std::string prog(const std::vector<std::string>& lines) {
    std::string s;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        s += lines[i];
        s += "\n";
    }
    return s;
}

// The oracle: the program was REJECTED AT COMPILE TIME, and the diagnostic
// carrying the expected TEXT sits at the expected REAL LOCATION.
bool rejectedAt(const std::string& program, int line, int col,
                const char* text) {
    JitResult r = runAot(program);
    if (!bezel::test::failedAtCompileTimeWithRealLocation(r)) return false;
    const std::string needle =
        ":" + std::to_string(line) + ":" + std::to_string(col) + ": ";
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        std::size_t pos = 0;
        while ((pos = d.message.find(needle, pos)) != std::string::npos) {
            const std::size_t start = pos + needle.size();
            const std::size_t eol = d.message.find('\n', start);
            const std::string one =
                d.message.substr(start, eol == std::string::npos
                                          ? std::string::npos
                                          : eol - start);
            if (one.find(text) != std::string::npos) return true;
            pos += needle.size();
        }
    }
    return false;
}

// The control oracle: the program compiles, links, runs, exits 0 and prints
// exactly `expectedStdout`.
void expectRunsClean(const std::string& program,
                     const std::string& expectedStdout) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "sanitizer fired"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "AddressSanitizer"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedStdout);
}

// The control oracle for a program that must COMPILE (it need not run).
void expectCompiles(const std::string& program) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// §28.12's chain, named in the diagnostic.
const char* kAsyncDisposableChain =
    "`IAsyncDisposable` extends `IDisposable`";

}  // namespace

// ═══════════════════════════════════════════════════════════════════════════
// REJECT rows — §28.12 / §9.7 (v0.345).
// ═══════════════════════════════════════════════════════════════════════════

// The pre-fix behavior, pinned: `record R: IDisposable` was ALREADY rejected
// (the name-based check caught it) with this exact wording. The wording is
// unchanged by this fix — a diagnostic-text rename would be a behavior flip.
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_idisposable_is_rejected_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public record R: IDisposable public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(
        rejectedAt(p, 2, 8, "record `R` may not implement `IDisposable` (§9.7)"));
}

// THE SHAPE THE ISSUE NAMES: `record R: IAsyncDisposable` compiled before
// the fix, while `record R: IDisposable` was rejected — the asymmetry.
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_i_async_disposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public record R: IAsyncDisposable public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 2, 8,
        "record `R` may not implement `IAsyncDisposable` — "
        "`IAsyncDisposable` extends `IDisposable` (§9.7, §28.12)"));
}

// THE CHAIN ROW — the one a name-based test CANNOT reach: a record listing a
// USER-DEFINED interface that extends `IDisposable`. §28.12: "a record, enum
// or choice that lists it, or lists an interface extending it, is a compile
// error at the declaration."
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_a_user_interface_extending_idisposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public interface MyDisp: IDisposable end MyDisp;",
        "public record R: MyDisp public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 3, 8,
        "record `R` may not implement `MyDisp` — `MyDisp` extends "
        "`IDisposable` (§9.7, §28.12)"));
}

// THE SAME CHAIN, one link deeper: a user interface that extends
// `IAsyncDisposable` (which extends `IDisposable`).
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_a_user_interface_extending_i_async_disposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public interface MyDisp2: IAsyncDisposable end MyDisp2;",
        "public record R: MyDisp2 public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 3, 8,
        "record `R` may not implement `MyDisp2` — `MyDisp2` extends "
        "`IAsyncDisposable`, which extends `IDisposable` (§9.7, §28.12)"));
}

// §28.12 names the enum in the same declaration-site ban: "a record, enum or
// choice that lists it, or lists an interface extending it, is a compile
// error at the declaration". MEASURED on the pre-fix tip: this compiled.
BEZEL_TEST(disposal_interface_chain_7354,
           enum_listing_i_async_disposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public enum E: IAsyncDisposable A, B; end E;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 2, 8,
        "enum `E` may not implement `IAsyncDisposable` — "
        "`IAsyncDisposable` extends `IDisposable` (§8.7, §28.12)"));
}

// §28.12 names the choice too ("a record, enum or choice that lists it").
// MEASURED on the pre-fix tip: this compiled.
BEZEL_TEST(disposal_interface_chain_7354,
           choice_listing_i_async_disposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public choice C: IAsyncDisposable A, B; end C;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 2, 8,
        "choice `C` may not implement `IAsyncDisposable` — "
        "`IAsyncDisposable` extends `IDisposable` (§8.7, §28.12)"));
}

// A built-in interface that extends `IDisposable` one link further down the
// chain: `IAsyncEnumerator<T>` extends `IAsyncDisposable` (stdlib §4.12).
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_i_async_enumerator_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public record R: IAsyncEnumerator<int> public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 2, 8,
        "record `R` may not implement `IAsyncEnumerator` — `IAsyncEnumerator` "
        "extends `IAsyncDisposable`, which extends `IDisposable` "
        "(§9.7, §28.12)"));
}

// ---------------------------------------------------------------------------
// #7424 — the two owning-collection interfaces the chain table OMITTED.
//
// The chain table is the BUILT-IN side of the rule, and it is hand-written
// (the built-in interfaces have no user declaration, so the compiler holds no
// extension chain for them anywhere). The standard library declares TEN
// interfaces in this family — §2.10's `IDisposable` and `IAsyncDisposable`,
// §4.2's `IOwningCollection<T>` and `IOwningList<T>`, §4.12's `IEnumerator<T>`
// and `IAsyncEnumerator<T>`, §4.13's four owning iteration interfaces — and
// NINE of them extend `IDisposable`. The table listed EIGHT: `IOwningCollection<T>`
// (stdlib §4.2) and `IOwningList<T>` (stdlib §4.2, through
// `IOwningCollection<T>`) were missing, so a record listing either was
// ADMITTED.
//
// §28.12: "a record, enum or choice that lists it, or lists an interface
// extending it, is a compile error at the declaration" — and `IOwningCollection<T>`
// IS "an interface extending it" (stdlib §4.2: "public interface
// IOwningCollection<T>: IReadOnlyCollection<T>, IDisposable").
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_i_owning_collection_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Res",
        "  public constructor() end constructor;",
        "end Res;",
        "public record R: IOwningCollection<Res> public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 5, 8,
        "record `R` may not implement `IOwningCollection` — "
        "`IOwningCollection` extends `IDisposable` (§9.7, §28.12)"));
}

// The SECOND missing head, and the one that reaches `IDisposable` only
// THROUGH `IOwningCollection<T>` (stdlib §4.2: "public interface
// `IOwningList<T>: IReadOnlyList<T>, IOwningCollection<T>`").
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_i_owning_list_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Res",
        "  public constructor() end constructor;",
        "end Res;",
        "public record R: IOwningList<Res> public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 5, 8,
        "record `R` may not implement `IOwningList` — `IOwningList` extends "
        "`IOwningCollection`, which extends `IDisposable` (§9.7, §28.12)"));
}

// THE CHAIN ROW for the newly-added head: a USER interface that extends
// `IOwningCollection<T>` is a disposal interface too, so a record listing IT
// is a compile error at the declaration (§28.12).
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_a_user_interface_extending_i_owning_collection_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Res",
        "  public constructor() end constructor;",
        "end Res;",
        "public interface MyDisp: IOwningCollection<Res> end MyDisp;",
        "public record R: MyDisp public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 6, 8,
        "record `R` may not implement `MyDisp` — `MyDisp` extends "
        "`IOwningCollection`, which extends `IDisposable` (§9.7, §28.12)"));
}

// THE SAME CHAIN, ONE LINK FURTHER: a USER interface that extends
// `IOwningList<T>` — which reaches `IDisposable` through
// `IOwningCollection<T>` (stdlib §4.2). The diagnostic names the head the
// user interface extends and then the `IDisposable` it reaches through it.
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_a_user_interface_extending_i_owning_list_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Res",
        "  public constructor() end constructor;",
        "end Res;",
        "public interface MyDisp: IOwningList<Res> end MyDisp;",
        "public record R: MyDisp public _x: int := 0; end R;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 6, 8,
        "record `R` may not implement `MyDisp` — `MyDisp` extends "
        "`IOwningList`, which extends `IDisposable` (§9.7, §28.12)"));
}

// §28.12 names the enum in the same declaration-site ban.
BEZEL_TEST(disposal_interface_chain_7354,
           enum_listing_i_owning_collection_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public enum E: IOwningCollection<int> A, B; end E;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 2, 8,
        "enum `E` may not implement `IOwningCollection` — "
        "`IOwningCollection` extends `IDisposable` (§8.7, §28.12)"));
}

// §28.12 names the choice too.
BEZEL_TEST(disposal_interface_chain_7354,
           choice_listing_i_owning_list_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public choice C: IOwningList<int> A, B; end C;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 2, 8,
        "choice `C` may not implement `IOwningList` — `IOwningList` extends "
        "`IOwningCollection`, which extends `IDisposable` (§8.7, §28.12)"));
}

// ═══════════════════════════════════════════════════════════════════════════
// CONTROL rows — green on BOTH arms; they prove the fix widened nothing.
// ═══════════════════════════════════════════════════════════════════════════

// §28.12: "only a class implements it". A CLASS implementing
// `IAsyncDisposable` is still ADMITTED.
BEZEL_TEST(disposal_interface_chain_7354,
           class_listing_i_async_disposable_is_still_admitted_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Res: IAsyncDisposable",
        "  public async method DisposeAsync(): Task",
        "  end DisposeAsync;",
        "end Res;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// A CLASS implementing a USER interface that extends `IDisposable` is still
// admitted — the chain rule bars the VALUE kinds, not the classes.
BEZEL_TEST(disposal_interface_chain_7354,
           class_listing_a_user_interface_extending_idisposable_is_still_admitted_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public interface MyDisp: IDisposable end MyDisp;",
        "public class C: MyDisp end C;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// A record listing a NON-disposal interface is still admitted — the check
// keys on the disposal CHAIN, not on "the record lists an interface".
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_a_non_disposal_interface_is_still_admitted_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public interface IFoo method Bar(): int; end IFoo;",
        "public record R: IFoo",
        "  public method Bar(): int => 7;",
        "end R;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// §28.12 / §14.2 rule 3: "`where T: IDisposable` admits it and every
// interface extending it (`IAsyncEnumerator<T>` among them)". The bound
// still admits `IAsyncDisposable` …
BEZEL_TEST(disposal_interface_chain_7354,
           where_idisposable_still_admits_i_async_disposable_spec_14_2) {
    const std::string p = prog({
        "module Conf;",
        "public class Box<T> where T: IDisposable end Box;",
        "public class Program",
        "  public static method Main()",
        "    var b := new Box<IAsyncDisposable>();",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// … and `IAsyncEnumerator<T>` (stdlib §4.12: it extends
// `IAsyncDisposable`).
BEZEL_TEST(disposal_interface_chain_7354,
           where_idisposable_still_admits_i_async_enumerator_spec_14_2) {
    const std::string p = prog({
        "module Conf;",
        "public class Box<T> where T: IDisposable end Box;",
        "public class Program",
        "  public static method Main()",
        "    var b := new Box<IAsyncEnumerator<int>>();",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// §28.12 step 1: "for plain `using` (or a synchronous `Dispose()` call) on a
// class that implements both, the destructor body runs synchronously". A
// value held at `IAsyncDisposable` still has the synchronous `Dispose()`.
BEZEL_TEST(disposal_interface_chain_7354,
           dispose_on_an_i_async_disposable_value_runs_the_destructor_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class AsyncRes: IAsyncDisposable",
        "  destructor",
        "    Console.WriteLine(\"dtor\");",
        "  end destructor;",
        "  public async method DisposeAsync(): Task",
        "    Console.WriteLine(\"async\");",
        "  end DisposeAsync;",
        "end AsyncRes;",
        "public class Program",
        "  public static method Main()",
        "    var r := new AsyncRes();",
        "    var d: IAsyncDisposable := move r;",
        "    d.Dispose();",
        "    Console.WriteLine(\"done\");",
        "  end Main;",
        "end Program;",
    });
    expectRunsClean(p, "dtor\ndone\n");
}

// §28.12: `using var` over an `IAsyncDisposable` takes the SYNCHRONOUS
// disposal path (the object has no `DisposeAsync` obligation on that path).
BEZEL_TEST(disposal_interface_chain_7354,
           using_var_over_an_i_async_disposable_takes_the_sync_path_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class AsyncRes: IAsyncDisposable",
        "  destructor",
        "    Console.WriteLine(\"dtor\");",
        "  end destructor;",
        "  public async method DisposeAsync(): Task",
        "    Console.WriteLine(\"async\");",
        "  end DisposeAsync;",
        "end AsyncRes;",
        "public class Program",
        "  public static method Main()",
        "    using var d: IAsyncDisposable := new AsyncRes();",
        "    Console.WriteLine(\"done\");",
        "  end Main;",
        "end Program;",
    });
    expectRunsClean(p, "done\ndtor\n");
}

// §28.12 / §14.2 rule 3: "`where T: IDisposable` admits it and every
// interface extending it". The bound still admits `IOwningCollection<T>` —
// the compiler SEES the edge (stdlib §4.2: it extends `IDisposable`), and the
// omission was in the hand-written chain table alone (fix #7424).
BEZEL_TEST(disposal_interface_chain_7354,
           where_idisposable_still_admits_i_owning_collection_spec_14_2) {
    const std::string p = prog({
        "module Conf;",
        "public class Res",
        "  public constructor() end constructor;",
        "end Res;",
        "public class Box<T> where T: IDisposable end Box;",
        "public class Program",
        "  public static method Main()",
        "    var b := new Box<IOwningCollection<Res>>();",
        "    var c := new Box<IOwningList<Res>>();",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// The ENUM half of the "a non-disposal interface is still admitted" control:
// the check keys on the disposal CHAIN, not on "the enum lists an interface".
//
// fix #9398 (§10.5 / §14.2 rule 4, v0.360): the enum now declares the
// matching PUBLIC member for the interface member it lists — "The enum must
// provide matching public members for every interface member" (§10.5; §14.2
// rule 4) — so an enum that lists `IFoo` and declares no `Bar` is rejected at
// the DECLARATION, for a reason unrelated to the §28.12 disposal chain this
// row controls. The row's subject is unchanged: an enum that lists a
// NON-disposal interface is still admitted; it now spells the enum the way
// the rule requires (the conforming form), so the row still measures the
// disposal check's scope and nothing else.
BEZEL_TEST(disposal_interface_chain_7354,
           enum_listing_a_non_disposal_interface_is_still_admitted_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public interface IFoo method Bar(): int; end IFoo;",
        "public enum E: IFoo A, B;",
        "  public method Bar(): int => 0;",
        "end E;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// The CHOICE half of the same control.
BEZEL_TEST(disposal_interface_chain_7354,
           choice_listing_a_non_disposal_interface_is_still_admitted_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public interface IFoo method Bar(): int; end IFoo;",
        // #9493 (§14.2 rule 7): a choice listing IFoo must declare Bar.
        "public choice C: IFoo A, B; public method Bar(): int => 1; end C;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// A NESTED enum is reached by the declaration-site ban too (§28.12 names the
// enum, at whatever nesting depth it is declared).
BEZEL_TEST(disposal_interface_chain_7354,
           nested_enum_listing_i_async_disposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Outer",
        "  public enum E: IAsyncDisposable A, B; end E;",
        "end Outer;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 3, 10,
        "enum `E` may not implement `IAsyncDisposable` — "
        "`IAsyncDisposable` extends `IDisposable` (§8.7, §28.12)"));
}

// The CHOICE half of the nested row.
BEZEL_TEST(disposal_interface_chain_7354,
           nested_choice_listing_i_async_disposable_is_rejected_spec_28_12) {
    const std::string p = prog({
        "module Conf;",
        "public class Outer",
        "  public choice C: IAsyncDisposable A, B; end C;",
        "end Outer;",
    });
    BEZEL_EXPECT_TRUE(rejectedAt(
        p, 3, 10,
        "choice `C` may not implement `IAsyncDisposable` — "
        "`IAsyncDisposable` extends `IDisposable` (§8.7, §28.12)"));
}

// The nested enum's "a non-disposal interface is still admitted" control.
//
// fix #10440 (§11.2 / §10.5 / §14.2 rule 4, v0.361): the enum now declares
// the matching PUBLIC member for the interface member it lists — "The enum
// must provide matching public members for every interface member" (§10.5;
// §14.2 rule 4) — so an enum that lists `IFoo` and declares no `Bar` is
// rejected at the DECLARATION, for a reason unrelated to the §28.12 disposal
// chain this row controls. This is the NESTED twin of the module-level row
// above, which #9398 already spelled this way; the nested enum was still
// spelled the non-conforming way because the §11.2 conformance obligation
// was never judged for a NESTED type (the check's outer walk read
// `ctx_.module()->children` only), so this row measured nothing of §11.2.
// The row's subject is unchanged: a nested enum that lists a NON-disposal
// interface is still admitted; it now spells the enum the way the rule
// requires (the conforming form), so the row still measures the disposal
// check's scope and nothing else.
BEZEL_TEST(disposal_interface_chain_7354,
           nested_enum_listing_a_non_disposal_interface_is_still_admitted_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public interface IFoo method Bar(): int; end IFoo;",
        "public class Outer",
        "  public enum E: IFoo A, B;",
        "    public method Bar(): int => 0;",
        "  end E;",
        "end Outer;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// The nested choice's "a non-disposal interface is still admitted" control.
//
// The CHOICE twin of the row above, and the NESTED twin of the module-level
// choice row, which #9493 (§14.2 rule 7 — a choice conforms by the "enum
// model", the same direct, public-member obligation) already spelled in the
// conforming form. The nested choice was still spelled the non-conforming
// way for the same reason as the nested enum above (fix #10440): the §11.2
// conformance obligation was never judged for a nested type.
BEZEL_TEST(disposal_interface_chain_7354,
           nested_choice_listing_a_non_disposal_interface_is_still_admitted_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public interface IFoo method Bar(): int; end IFoo;",
        "public class Outer",
        "  public choice C: IFoo A, B; public method Bar(): int => 1; end C;",
        "end Outer;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}

// A USER interface that SHADOWS the built-in `IDisposable` is not the
// built-in one: §2.3 lets a current-module declaration shadow an
// auto-imported name (only `Object` and `Type` are barred), and §9.7's ban is
// on the BUILT-IN `IDisposable` — "Records cannot have … or implement
// `IDisposable` — directly or through an interface extending it". The user's
// interface extends nothing, so the record implements no disposal interface
// and is ADMITTED.
//
// This row pins the flip: the pre-fix check was NAME-BASED
// (`bt->name->parts.back() == "IDisposable"`), so it REJECTED this program on
// the strength of the SPELLING alone. The chain-based check admits it, which
// is the correct behaviour (fix #7354).
BEZEL_TEST(disposal_interface_chain_7354,
           record_listing_a_shadowing_user_idisposable_is_still_admitted_spec_9_7) {
    const std::string p = prog({
        "module Conf;",
        "public interface IDisposable end IDisposable;",
        "public record R: IDisposable public _x: int := 0; end R;",
        "public class Program",
        "  public static method Main()",
        "    Console.WriteLine(\"hi\");",
        "  end Main;",
        "end Program;",
    });
    expectCompiles(p);
}
