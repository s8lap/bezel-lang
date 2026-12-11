// Codegen — a CONSOLE STREAM passed where an `Object` is expected emitted
// MALFORMED IR. Issue #10608.
//
// Spec (language spec revision v0.361; stdlib citations are marked as such):
//   §8.1 "`Object` is the universal root. Every type derives from it: classes
//     (including heap-array classes `Array<T>` and `OwningArray<T>`) directly
//     through the inheritance chain" — stdlib §7.4 declares
//     `public abstract class TextReader` and `public abstract class TextWriter`,
//     so a console stream reaches `Object` by INHERITANCE.
//   §8.6 "Boxing" — "When a value type is used where `Object` (or an interface
//     implemented by the value type) is expected, the value is **boxed**". The
//     rule governs VALUE types; a `TextWriter` is a CLASS, so an `Object`-typed
//     position for it is an ordinary REFERENCE UPCAST, not a boxing.
//   §12.7 "`is T` tests whether a value is an instance of `T`" — the console
//     stream's `Object` view carries the runtime's `TextWriter` /
//     `TextReader` tag, so `o is TextWriter` over an `Object` carrier holding
//     one is TRUE.
//   stdlib §2.1 / §7.4 — "public static readonly property In: TextReader; …
//     Out: TextWriter; … Error: TextWriter;" — the three standard streams,
//     typed by the §7.4 heads.
//   stdlib §7.4 — `TextReader` / `TextWriter` are abstract CLASSES; exactly
//     one `TextReader` instance (`Console.In`) and exactly two `TextWriter`s
//     (`Console.Out` / `Console.Error`) exist, so each stream is ONE value
//     (§8.3's reference equality says so).
//   §8.5 — a class's default `ToString` is the type's qualified name, so the
//     stream's `Object` view renders as "System.IO.TextWriter" /
//     "System.IO.TextReader".
//
// THE DEFECT, measured on r30-c1 @ 012af5805 (`bezelc`). A console-stream
// VALUE is the i32 standard-stream DESCRIPTOR (codegen's `lowerTypeRef`
// answers `i32` for `TextWriter`), NOT a heap reference — so the `Object`
// upcast had NOTHING to carry: the call site lowered the argument as `i32`
// while the callee's `Object` formal is a `ptr`.
//
//   Call parameter type does not match function signature!
//     %1 = load i32, ptr %0, align 4
//    ptr  %2 = call i1 @"bz$M.Program$Takes"(i32 %1)
//   bezelc: codegen error: IR verification failed (malformed IR emitted; see
//   report above)
//
// The LOCAL position degraded instead of failing loudly: `var o: Object :=
// Console.Out;` left the slot zero-initialised behind the sanctioned
// `internal:` note "#3079" ("the argument of this `Console.WriteLine` failed
// to lower to a value …"), and `o.ToString()` then emitted nothing at all.
//
// THE FIX (`Emitter::boxForTarget`, the ONE "value → `Object`/interface
// target" conversion, §8.6): at an `Object` slot a console-stream value
// becomes the stream's `Object` VIEW — the runtime-owned SINGLETON that the
// stream denotes (`bz_console_stream_object`), whose class slot carries the
// runtime's `TextWriter` / `TextReader` tag.
//
// ⇒ THE TWO SOURCE SHAPES. The SYNTACTIC property read (`Console.Out` /
// `Console.Error` / `Console.In`), which sema leaves UNTYPED outside a
// call-argument position (§2.1's rule), and the TYPED source (a `TextWriter` /
// `TextReader` local, parameter, field or call result), whose value IS the
// descriptor. Both produce the SAME object.
//
// ⇒ OWNERSHIP. The singleton is STATIC storage, so there is nothing to
// release: the runtime's `bz_obj_is_tagged_builtin` answers "a tagged
// built-in" for it, and `emitObjectSlotDisposal`'s tagged arm discharges
// NOTHING for a tagged built-in that is not an array — so an `Object` slot
// holding it is neither disposed nor reclaimed. The 200-iteration rows below
// are the leak leg.
//
// ⇒ THE DESCRIPTOR IDENTITY. The console stream's `Object` view carries the
// RUNTIME's descriptor (`bz_textwriter_desc`), while the `is` test compared
// it against the MODULE's `btd$TextWriter` — two addresses for ONE type —
// so `o is TextWriter` over an `Object` carrier holding a console stream
// answered FALSE while a user class deriving from `TextWriter` answered TRUE.
// The heads' descriptor is now the runtime's ONE, so both answers hold.
//
// ⚠ ORACLE DISCIPLINE. Every row below asserts a POSITIVE observable — a
// program that COMPILES, RUNS and prints the expected stdout — so a row that
// cannot run is red rather than vacuously green. The `runAotChecked` leg is
// the ASan + LSan leak check (a leak forces exit 1, which the asserted exit
// code would contradict).

#include <string>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string out(const JitResult& r) {
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

// --- The issue's LITERAL repro, in the ARGUMENT position. -----------------
// §8.1 (the `Object` upcast of a class) + stdlib §2.1 / §7.4 (the three
// standard streams are `TextWriter` / `TextReader` CLASSES).
//
// The 200-iteration loop is the LEAK leg: the `Object` view is the runtime's
// static singleton, so a scope-end discharge of it would be a free() of
// static storage — the shape the ASan/LSan leg would catch.
const char* kArgumentPosition =
    "module M10608A; "
    "public class C10608A "
    "  public static method Takes(o: Object): bool => o = o; "
    "  public static method Main(): int "
    "    var t: int := 0; "
    "    var k: int := 0; "
    "    while k < 200 do "
    "      var w: TextWriter := Console.Out; "
    "      Console.WriteLine(Takes(w).ToString()); "
    "      t := t + 1; "
    "      k := k + 1; "
    "    end while; "
    "    if t = 200 then return 0; end; "
    "    return 1; "
    "  end Main; "
    "end C10608A;";

// --- The LOCAL position, and §12.7's type test over the `Object` carrier. --
// §8.1 + §12.7 + §8.5 (the class default `ToString` is the qualified name).
const char* kLocalPosition =
    "module M10608B; "
    "public class C10608B "
    "  public static method Main(): int "
    "    var o: Object := Console.Out; "
    "    Console.WriteLine(o.ToString()); "
    "    Console.WriteLine((o is TextWriter).ToString()); "
    "    Console.WriteLine((o is TextReader).ToString()); "
    "    return 0; "
    "  end Main; "
    "end C10608B;";

// --- The COLLECTION-SLOT position, over both stream classes. --------------
// §8.1 (every class reaches `Object`) + stdlib §2.1 (`In` is the `TextReader`).
const char* kCollectionSlot =
    "module M10608C; "
    "public class C10608C "
    "  public static method Main(): int "
    "    var a: Array<Object> := new Array<Object>(); "
    "    a.Add(Console.Out); "
    "    a.Add(Console.In); "
    "    Console.WriteLine(a.Count.ToString()); "
    "    Console.WriteLine((a[0] is TextWriter).ToString()); "
    "    Console.WriteLine((a[1] is TextReader).ToString()); "
    "    return 0; "
    "  end Main; "
    "end C10608C;";

}  // namespace

// ===========================================================================
// (A) The issue's literal repro: a console stream in an `Object`-typed
// ARGUMENT position. Pre-fix: "Call parameter type does not match function
// signature! / IR verification failed" — no executable, so the row is red.
// ===========================================================================
BEZEL_TEST(codegen_console_stream_object_upcast_10608,
           a_console_stream_in_an_object_argument_compiles_and_runs_8_1) {
    JitResult plain = runAot(kArgumentPosition);
    BEZEL_EXPECT_TRUE(plain.ran);
    BEZEL_EXPECT_EQ(plain.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "True\n";
    BEZEL_EXPECT_TRUE(out(plain) == expected);
    // The ASan + LSan leg: the `Object` view is the runtime's static
    // singleton, so a scope-end discharge of it would free static storage.
    JitResult r = runAotChecked(kArgumentPosition);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// ===========================================================================
// (B) The LOCAL position, and §12.7's type test over the `Object` carrier.
// Pre-fix: the slot stayed zero-initialised behind #3079's `internal:` note,
// so the program printed NOTHING (and the type test answered false).
// ===========================================================================
BEZEL_TEST(codegen_console_stream_object_upcast_10608,
           the_local_object_carries_the_stream_and_its_type_12_7) {
    JitResult plain = runAot(kLocalPosition);
    BEZEL_EXPECT_TRUE(plain.ran);
    BEZEL_EXPECT_EQ(plain.exitCode, 0);
    BEZEL_EXPECT_TRUE(out(plain) ==
                      "System.IO.TextWriter\nTrue\nFalse\n");
}

// ===========================================================================
// (C) The COLLECTION-SLOT position. Pre-fix: malformed IR (the `Object`
// element slot is a `ptr` and the argument was the i32 descriptor).
// ===========================================================================
BEZEL_TEST(codegen_console_stream_object_upcast_10608,
           a_console_stream_in_an_object_collection_slot_runs_8_1) {
    JitResult plain = runAot(kCollectionSlot);
    BEZEL_EXPECT_TRUE(plain.ran);
    BEZEL_EXPECT_EQ(plain.exitCode, 0);
    BEZEL_EXPECT_TRUE(out(plain) == "2\nTrue\nTrue\n");
}
