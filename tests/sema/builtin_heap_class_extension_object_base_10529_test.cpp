// Regression test for issue #10529 — an `extension Object` block over a
// BUILT-IN HEAP CLASS receiver (stdlib §6.1-§6.10 / §8.1 / §2.11 / §2.15 /
// §2.16) must be a §26.5 rule-2 candidate, and the member must DISPATCH.
//
// THE DEFECT. stdlib declares these heads as CLASSES — stdlib §6.2's
//
//     public class Mutex
//
// `public class CancellationTokenSource` — stdlib §6.1;
// `public class Mutex` — stdlib §6.2;
// `public class Semaphore` — stdlib §6.3;
// `public class Atomic<T> where T: value` — stdlib §6.4;
// `public class EventSource<T>: IEvent<T>` — stdlib §6.5;
// `public class TaskScope: IAsyncDisposable` — stdlib §6.10;
// `public class Stopwatch` — stdlib §8.1;
// `public class Subscription` — stdlib §2.11;
// `public class BinarySerializer: ISerializer` — stdlib §2.15;
// `public class Shared<T>: IDisposable where T: class` — stdlib §2.16;
// so §2 ("every type
// derives from `Object`") and §12 ("if no base class is specified, the
// implicit base is `Object`") make `Object` a BASE TYPE of each, and §26.5
// rule 2 (v0.361) searches "extension blocks on `x`'s type, base types, or
// implemented interfaces", so an `extension Object` block IS a candidate for
// such a receiver.
//
// MEASURED on the base (r30-c1 @ 7015bada8, `bezelc`), the access was REFUSED
// in three different shapes:
//
//   * `CancellationTokenSource` — codegen's #2457 backstop ("`Xyz` on built-in
//     type `CancellationTokenSource` produced no value, and no dispatch arm
//     emitted any code for this call"): sema left the call UNTYPED, because the
//     `Object` head was not a candidate for the receiver;
//   * `Mutex` — sema's own closed-surface refusal ("no member `Xyz` on
//     `Mutex`; documented surface: Acquire(), TryAcquire(timeout: TimeSpan),
//     ...");
//   * `AtomicInteger` — the same closed-surface refusal with its own
//     documented surface.
//
// WHERE THE GAP LIVES. `builtinHeadReachesObjectExtension`
// (`src/sema/ExprTypecheck_Calls.cpp`) is the compiler's `Object`-reachability
// table — the heads for which the §26.5 rule-2 search reaches the implicit
// `Object` base. It admitted `StringBuilder` / the collection heads /
// `DateTime` / `DateOnly` / `TimeOnly` / `Random` and, after #10513, `Stream` /
// `FileStream`, and NOT the built-in heap classes.
//
// THE `Object` VIEW IS SOUND, and the proof is ONE: a value of each is a heap
// object REFERENCE (codegen's `lowerTypeRef` answers `ptr`), and the runtime
// stamps the concrete object's class slot with that class's descriptor —
// `BZ_BUILTIN_TAG` in `src/runtime/bezel_runtime_refcounting.cpp`
// (`bz_mutex`, `bz_cts` / `bz_tcs`, `bz_atomic`, ...) — so the ordinary vtable
// dispatch IS the `Object` view, exactly the `Random` shape (stdlib §2.7) and
// the `Stream` shape (#10513). The #7822 exclusion (the dictionary / set /
// linked-list families and the collection INTERFACE heads, whose `Object` view
// reads freed or foreign memory) is KEPT: those heads stay out of the table.
//
// THE COMPANION RULE-1 COMMITMENT. §26.5 rule 1: "If `x`'s declared type (or
// any base type) *declares* any instance member named `Foo` — of any arity,
// applicability, or accessibility — instance resolution is committed and
// extension blocks are **never consulted** for that name on that receiver."
// The built-in heap classes carry no user `TypeDecl`, so the ordinary member
// walk cannot answer that question for them — the same gap the value records
// have. Admitting the heads requires the commitment: an `extension Object`
// member of a DECLARED name (stdlib §6.1's `CancellationTokenSource.Cancel`,
// §6.2's `Mutex.Acquire`, ...) must NOT be a candidate on such a receiver.
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row below is a POSITIVE observable: a
// program that RUNS and prints the expected stdout.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 the programs are REFUSED at compile
// time (each in its own shape — see above), so `ran` is false and the stdout
// assertion fails. MEASURED, per row, with `--no-results-cache`.
//
// Spec: §26.5 rule 1 (the by-name instance-member commitment) and rule 2
// (the base-type extension search), §2 / §12 ("every type derives from
// Object"; "the implicit base is Object"), §8.1 (`Object`'s universal
// surface), §8.5 (the class default `ToString` is the qualified name),
// §8.7 (`Dispose` is a member of a class type), stdlib §6.1
// (`CancellationTokenSource`), §6.2 (`Mutex`), §6.4 (`AtomicInteger`), §6.5
// (`EventSource`), §6.10 (`TaskScope`), §8.1 (`Stopwatch`), §2.11
// (`Subscription`), §2.15 (`BinarySerializer`), §2.16 (`Shared`).
// Spec revision v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's block: a USER `extension Object` — a head that is a BASE type of
// the receiver's own type (§2, §12).
const char* kExtObject =
    "module M;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

// THE ISSUE'S REPRO, looped 200x so a per-call leak cannot hide under the
// sanitizer's noise (the suite's own leak check, §28.4 / §28.10).
//
// The receiver is a `CancellationTokenSource` — stdlib §6.1's class — and it is
// `using var`, so its §6.1 destructor (signals cancellation, unregisters from
// linked parents, releases the registered-callback list) runs at the end of
// each iteration: the extension's `this: Object` is a BORROW (§26.7), and the
// scope-end disposal must still release the source exactly once.
//
// The block is written out per program (the receiver's declaration differs),
// so the loop body is a separate piece.
const char* kCtsLoop =
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var c: CancellationTokenSource := "
    "new CancellationTokenSource();\n"
    "      total := total + c.Xyz();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `Mutex` twin — stdlib §6.2's class, the receiver the issue's table
// names. Same block, same member, same shape; only the receiver's static type
// differs. The mutex is `using var` too, so its §6.2 destructor releases the
// held lock exactly once per iteration.
const char* kMutexLoop =
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var mx: Mutex := new Mutex();\n"
    "      total := total + mx.Xyz();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `AtomicInteger<int>` twin — stdlib §6.4's class (the generic form the
// stdlib declares: `public class AtomicInteger<T> where T: value`). The atomic
// cell owns only its block, so its §8.7 disposal is a no-op beyond the
// reclaim.
const char* kAtomicLoop =
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var a: AtomicInteger<int> := new AtomicInteger<int>(0);\n"
    "      total := total + a.Xyz();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE `Object` VIEW. The extension body reads `this` at the head type
// (`Object`), so `this.ToString()` dispatches through the receiver's own
// class slot: §8.5's class default is the type's QUALIFIED NAME, and the
// runtime's descriptor for a `CancellationTokenSource` is
// `bz_cts_obj_tostring` — "System.Threading.CancellationTokenSource". That is
// the per-class soundness proof the issue asks for: the `Object` view of a
// built-in heap class IS the ordinary vtable dispatch, not a fabricated one.
const char* kDescribeProgram =
    "module M;\n"
    "public extension Object\n"
    "  public method Describe(): string => this.ToString();\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c: CancellationTokenSource := "
    "new CancellationTokenSource();\n"
    "    Console.WriteLine(c.Describe());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE SERIALIZER twin — stdlib §2.15's `public class BinarySerializer:
// ISerializer`. The serializer is a heap object like the others (the runtime
// stamps its class slot with `bz_binser`), so its `Object` view is the
// ordinary vtable dispatch — but it also has a CODegen interceptor of its own,
// and that interceptor claimed EVERY member call on a serializer receiver.
//
// MEASURED: with the reachability table alone (and the interceptor left as it
// was), `x.Xyz()` over a `BinarySerializer` receiver compiled to NOTHING —
// the interceptor returned "not handled", and its caller read that as "a void
// call", so the statement degraded to a zero-initialised slot behind #2434's
// `internal:` note. The §26.5 rule-2 candidate was RESOLVED by sema and then
// DROPPED by codegen — the silent-wrong-code shape the ratchet exists to
// catch. The interceptor now yields a call that sema bound to an EXTENSION
// member (it lowers none of those, and it never did).
const char* kSerializerProgram =
    "module M;\n"
    "import System.Serialization;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var x: BinarySerializer := new BinarySerializer();\n"
    "    Console.WriteLine(x.Xyz().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ---- the issue's repro --------------------------------------------------------

// The ISSUE'S REPRO over a `CancellationTokenSource` receiver, 200x: the
// `extension Object` member DISPATCHES and prints 1 each time.
//
// On the base this was REFUSED at compile time (codegen's #2457 "produced no
// value, and no dispatch arm emitted any code for this call"), so the program
// never ran and nothing was printed.
BEZEL_TEST(builtin_heap_class_extension_object_base_10529,
           the_issue_repro_over_a_cancellation_token_source_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kCtsLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// The `Mutex` twin — stdlib §6.2's class. On the base this was REFUSED by
// sema's own closed-surface check ("no member `Xyz` on `Mutex`; documented
// surface: ..."), so the program never ran and nothing was printed.
BEZEL_TEST(builtin_heap_class_extension_object_base_10529,
           the_mutex_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kMutexLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// The `AtomicInteger<int>` twin — stdlib §6.4's class. On the base this was
// REFUSED by sema's own closed-surface check ("no member `Xyz` on
// `AtomicInteger<T>`; documented surface: Value (get/set), Exchange(T), ...").
BEZEL_TEST(builtin_heap_class_extension_object_base_10529,
           the_atomic_integer_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kAtomicLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// THE `Object` VIEW IS THE ORDINARY VTABLE DISPATCH: the extension body's
// `this.ToString()` reads the receiver's own class slot, so it renders the
// §8.5 class default — the qualified name the runtime's descriptor carries.
//
// On the base this was REFUSED at compile time, so the program never ran and
// nothing was printed.
BEZEL_TEST(builtin_heap_class_extension_object_base_10529,
           the_object_view_is_the_ordinary_vtable_dispatch) {
    const JitResult r = runAot(kDescribeProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "System.Threading.CancellationTokenSource\n");
}

// THE SERIALIZER twin — stdlib §2.15's `BinarySerializer`. Two defects are
// measured by this row, and both are the same row's program:
//
//   * on the base the access was REFUSED at compile time ("no member `Xyz` on
//     `BinarySerializer`; documented surface: ToBytes(), ..."), so the program
//     never ran;
//   * with the reachability table alone — and the serializer's own codegen
//     interceptor left as it was — the access compiled and printed NOTHING
//     (the interceptor swallowed the call), which is the silent wrong code
//     this row's stdout assertion catches.
//
// So the row is RED on the base AND on the half-fixed tree: it pins the
// interceptor fix as well as the reachability table.
BEZEL_TEST(builtin_heap_class_extension_object_base_10529,
           the_serializer_receiver_dispatches) {
    const JitResult r = runAot(kSerializerProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// ---- the ASan leg -------------------------------------------------------------

// The same 200-iteration program under the CHECKED oracle: the generated code
// is instrumented and run under AddressSanitizer / LeakSanitizer.
//
// The extension's receiver position is a BORROW (§26.7: the receiver position
// of an extension is borrow-erasing), so the callee may not release it — the
// source's own §6.1 destructor must still run exactly once at the end of each
// iteration. A release inside the callee would double-release the source (the
// scope-end disposal would free an already-freed cell); a retained copy would
// leak it; both are what this leg measures.
BEZEL_TEST(builtin_heap_class_extension_object_base_10529,
           the_cancellation_token_source_receiver_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(std::string(kExtObject) + kCtsLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
