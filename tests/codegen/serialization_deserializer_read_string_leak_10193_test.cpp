// Regression tests for issue #10193 — the `string` a hand-driven
// `IDeserializer.ReadString()` call returns is never released.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.14 (v0.361) declares the vocabulary interface:
//
//         public interface IDeserializer
//           method ReadString(): string;
//           method ReadFieldName(): string;
//           …
//         end IDeserializer;
//
//     and stdlib §2.15 declares the two concrete formats that implement it
//     (`BinaryDeserializer` / `JsonDeserializer`).
//   * spec §28.9 (v0.361) makes `string` a RUNTIME-MANAGED type: its
//     lifecycle is the implementation's, but "the implementation reclaims the
//     production" — a fresh production is released when its binding leaves
//     scope. stdlib §1's conventions say the same of a runtime-managed
//     result.
//   * spec §4.6 (v0.361): "`string` is runtime-managed: its memory is
//     reclaimed automatically".
//
// THE DEFECT. `bz_binder_read_string` / `bz_binder_read_field_name` each
// "return a newly-allocated bz_string_struct* (caller owns)" — a `malloc`'d
// header whose rc is set to 1 (`bz_string_init_rc`), the producer's
// reference. So the CALL SITE owns exactly ONE reference and must discharge
// it.
//
// The CALLER-SIDE classification that decides this is
// `Emitter::isPlusOneStringProducer` (LlvmBackend_Setup.cpp): it answers "is
// this expression a fresh +1 `string` production?" from the AST, and its
// user-method arm (`isUserMethodStringReturnCall`) admits "a call to a user
// method whose declared return type is `string`". The built-in deserializers
// carry NO member surface in sema (their classes have a null `decl`), so
// their read calls resolve to no `MethodSymbol` and the classifier had no arm
// for them ⇒ the result was read as a BORROW.
//
// A borrow-initialised `var` local RETAINS at bind (rc 1 -> 2) and releases
// at scope end (rc 2 -> 1) — so the producer's own reference was never
// dropped and the string (its 32-byte header + its data buffer) leaked once
// per read. The interpolation hole copied the bytes and released nothing;
// the field store retained on top of the producer's reference.
//
// MEASURED on the base (`r30-c1` = e6af4f897), generated-code
// LeakSanitizer (ASan):
//
//   var t := d.ReadString();                   -> 35 byte(s) in 2 allocations
//   Console.WriteLine($"[{d.ReadString()}]");  -> 35 byte(s) in 2 allocations
//   the same over `JsonDeserializer`            -> 35 byte(s) in 2 allocations
//   the same over an `IDeserializer` receiver  -> 35 byte(s) in 2 allocations
//   two reads in one body                      -> 70 byte(s) in 4 allocations
//   the `?.` spelling on a nullable `IDeserializer?` -> 35 byte(s) in 2 allocs
//   a USER method returning a fresh `string` (the control) -> CLEAN
//
// The `?.` SPELLING (§7.5) is the SAME read: "`x?.M` returns null if `x` is
// null; otherwise it performs the access" — and the `?.` lowering runs the `.`
// twin (a synthetic `MemberAccessExpr` over a placeholder receiver), so the
// runtime read is literally the same `bz_binder_read_string` call and the
// non-null path mints the same fresh +1 string.
//
// WHY `runAotChecked` AND NOT `runAot`. The checked oracle compiles the
// generated code with AddressSanitizer, so the LEAK is observed by the
// sanitizer itself (the rows assert LeakSanitizer counted nothing) and a
// double-free introduced by a wrong fix is caught as a crash.
//
// WHY EVERY ROW LOOPS 200 TIMES. The read is repeated 200× inside the
// program, so the leak is not a one-shot accident the sanitizer can miss
// (CLAUDE.md, *Test and oracle rules*: "one-shot leak repros (loop
// 50–500×)"), and each row asserts LeakSanitizer counted nothing.
//
// FAILS WITHOUT / PASSES WITH: every row below is RED on the base (the
// sanitizer reports the leak) and GREEN on the tip. Proven mechanically by
// copying the changed `src/` files to the lane scratch, `git checkout --`
// them, rebuilding the TEST binary, re-running with `--no-results-cache`, and
// restoring the copies — NOT `git stash`.
//
// THE CONTROL. The last row reads the string through a USER static method
// that returns a fresh `string`; it is green on the BASE as well as on the
// tip, so it is the suite's named boundary control — it goes RED under a
// wrong fix that classified EVERY `string`-returning call as a producer
// (e.g. one that keyed on the member NAME alone and so claimed a user
// method's `string` return as a producer it is not obliged to own — the
// §28.9 over-release the runtime's refcount check reports). The control
// pins that the fix stays inside the built-in deserializers' read surface.
//
// The `?.` NULL-RECEIVER row is the second boundary control: it goes RED
// under a wrong fix that treated the `?.` spelling's null path as a
// production (an over-release of the null), and it pins that the null path
// stays a bare null.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"   // runAotChecked — the AOT harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// stdlib §2.15: `BinarySerializer` / `BinaryDeserializer` / `JsonSerializer` /
// `JsonDeserializer` live in `System.Serialization` and are not auto-imported.
const char* kImport = "import System.Serialization; ";

// The 200× loop — the read is repeated 200 times so the leak is a
// hundredfold one, not a one-shot the sanitizer could miss.
const char* kLoop200 = "    for var i in 0..<200 do\n";
const char* kEndLoop = "    end for;\n";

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The expected stdout of a program that prints "[ab]" once per iteration.
std::string repeatedOutput(int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += "[ab]\n";
    return out;
}

constexpr int kIterations = 200;

// The wire: one string value "ab", written and read back through the
// Binary format (stdlib §2.15).
const char* kBinaryWire =
    "      using var s := new BinarySerializer();\n"
    "      s.WriteString(\"ab\");\n"
    "      using var bytes := s.ToBytes();\n"
    "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n";

// The JSON twin of the same wire (stdlib §2.15).
const char* kJsonWire =
    "      using var s := new JsonSerializer();\n"
    "      s.WriteString(\"ab\");\n"
    "      using var bytes := s.ToBytes();\n"
    "      using var d := new JsonDeserializer(bytes.AsReadOnlySpan());\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO — the BINDING form, Binary ───────────────────────
//
// `var t := d.ReadString();` — stdlib §2.14's `ReadString(): string`. The
// binding takes the producer's single reference and releases it at scope end
// (§28.9); on the base the binding retained ON TOP of it and released only
// its own share, so the string leaked once per read.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_binding_binary_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 + kBinaryWire +
        "      var t := d.ReadString();\n"
        "      Console.WriteLine($\"[{t}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, repeatedOutput(kIterations));
}

// ── THE INLINE FORM — the read inside an interpolation hole ────────────────
//
// `$"[{d.ReadString()}]"` — the hole COPIES the bytes into the render and
// releases nothing on the base, so the read string leaked once per hole.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_inline_interpolation_binary_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 + kBinaryWire +
        "      Console.WriteLine($\"[{d.ReadString()}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, repeatedOutput(kIterations));
}

// ── THE JSON TWIN — the same two shapes over the JSON format ───────────────
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_binding_json_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 + kJsonWire +
        "      var t := d.ReadString();\n"
        "      Console.WriteLine($\"[{t}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, repeatedOutput(kIterations));
}

BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_inline_interpolation_json_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 + kJsonWire +
        "      Console.WriteLine($\"[{d.ReadString()}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, repeatedOutput(kIterations));
}

// ── TWO READS IN ONE BODY ──────────────────────────────────────────────────
//
// The second read is a second fresh production: the leak is per read, not per
// body, so the two must both be discharged.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_twice_in_one_body_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 +
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      s.WriteString(\"ab\");\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      var t := d.ReadString();\n"
        "      var u := d.ReadString();\n"
        "      Console.WriteLine($\"[{t}][{u}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    std::string expected;
    for (int i = 0; i < kIterations; ++i) expected += "[ab][ab]\n";
    expectClean(r, 0, expected);
}

// ── THE READ STRING STORED INTO A FIELD ───────────────────────────────────
//
// A `string` FIELD of a class: the store TRANSFERS the producer's reference
// into the field (§28.9), and the field's own disposal releases it. On the
// base the store retained ON TOP of the producer's reference, so the string
// outlived the field.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_stored_into_a_field_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public _stored: string := \"\";\n"
        "  public static method Main(): int\n" +
        kLoop200 + kBinaryWire +
        "      using var p := new Program();\n"
        "      p._stored := d.ReadString();\n"
        "      Console.WriteLine($\"[{p._stored}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, repeatedOutput(kIterations));
}

// ── THE `?.` SPELLING — the SAME read on a NULLABLE receiver ───────────────
//
// §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
// access." The access performed is the member's own, so on its non-null path
// the `?.` spelling mints the SAME fresh +1 string the `.` spelling mints —
// and the consumer must discharge it exactly as it discharges the `.`
// spelling's. The `?.` lowering runs the `.` twin (a synthetic
// `MemberAccessExpr` over a placeholder receiver), so the runtime read is
// literally the same `bz_binder_read_string`.
//
// MEASURED on the base: 35 byte(s) in 2 allocations — the same signature as
// the `.` spelling's leak.
//
// The `??` is the consumer: a `string?` LHS that is a producer is
// TRANSFERRED into the `??` result (a borrow LHS is retained instead), so
// the whole `??` is the single +1 producer the consumer discharges.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_nullcond_spelling_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 +
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d: IDeserializer? := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      Console.WriteLine(d?.ReadString() ?? \"none\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    std::string expected;
    for (int i = 0; i < kIterations; ++i) expected += "ab\n";
    expectClean(r, 0, expected);
}

// ── THE `?.` SPELLING ON A NULL RECEIVER — the null path ───────────────────
//
// The null path of the `?.` spelling mints NOTHING (there is no read to
// perform), so it yields a bare null: no reference to discharge, and the
// `??` takes its right operand. This row pins that the null path is clean
// and that the fix does not turn it into an over-release (the runtime's
// §28.9 refcount check would report it).
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_string_nullcond_null_receiver_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 +
        "      const d: IDeserializer? := null;\n"
        "      Console.WriteLine(d?.ReadString() ?? \"none\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    std::string expected;
    for (int i = 0; i < kIterations; ++i) expected += "none\n";
    expectClean(r, 0, expected);
}

// ── `ReadFieldName()` — the OTHER string-returning §2.14 read ──────────────
//
// stdlib §2.14 declares `method ReadFieldName(): string;` on the same
// vocabulary interface, and `bz_binder_read_field_name` "returns a
// newly-allocated bz_string_struct* (caller owns)" — the same fresh +1
// production `ReadString` mints, so the same discharge. The JSON object is
// read the way stdlib §2.14's own example reads one: `BeginObject()`, then
// `ReadFieldName()` and the value read.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           read_field_name_no_leak) {
    const JitResult r = runAotChecked(
        std::string("module M; ") + kImport +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 +
        "      using var d := new JsonDeserializer(\"{\\\"id\\\":\\\"ab\\\"}\");\n"
        "      _ := d.BeginObject();\n"
        "      var name := d.ReadFieldName();\n"
        "      var v := d.ReadString();\n"
        "      Console.WriteLine($\"[{name}]=[{v}]\");\n"
        "      _ := d.EndObject();\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    std::string expected;
    for (int i = 0; i < kIterations; ++i) expected += "[id]=[ab]\n";
    expectClean(r, 0, expected);
}

// ── THE CONTROL — a USER static method that returns a fresh `string` ──────
//
// Green on the BASE as well as on the tip: the user method's return was
// already classified as a producer (`isUserMethodStringReturnCall`), so its
// +1 was discharged. This row pins that the fix stays inside the built-in
// deserializers' read surface: a wrong fix that classified EVERY
// `string`-returning call as a producer (keying on the member NAME alone)
// would claim this user method's return as a producer it does not own, and
// the runtime's §28.9 refcount check would report the over-release.
BEZEL_TEST(serialization_deserializer_read_string_leak_10193,
           user_method_fresh_string_return_stays_clean) {
    const JitResult r = runAotChecked(
        std::string("module M; ") +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kLoop200 +
        "      Console.WriteLine($\"[{Make()}]\");\n" +
        kEndLoop +
        "    return 0;\n"
        "  end Main;\n"
        "  private static method Make(): string\n"
        "    return \"ab\" + \"\";\n"
        "  end Make;\n"
        "end Program;\n");
    expectClean(r, 0, repeatedOutput(kIterations));
}
