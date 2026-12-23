// Regression test for issue #11239.
//
// THE SPEC RULES.
//
//   * §7.4 (v0.376) "Member access on nullable values": "Member access,
//     method calls, and indexing on a nullable value are compile errors
//     unless the compiler has narrowed it to non-null."
//   * §22.6 (v0.376): "a read of a binding §7.4 has narrowed non-null is of
//     its non-nullable type, as §7.11 reads it" — so a narrowed read of a
//     `T?` is the BARE `T`, and every consumer of that read wants the
//     payload.
//   * §7.2 (v0.376): the nullable form of a value type is the tagged
//     `{i8 hasValue; T}` CARRIER; the narrowed read's VALUE is the carrier's
//     PAYLOAD.
//   * stdlib §6.1 (v0.376) declares `public record CancellationToken` — a
//     VALUE type — so `CancellationToken?` is §7.2's optional value type and
//     its payload is the token HANDLE.
//
// THE DEFECT (MEASURED on the base r30-c1 @ 5f4b906a5, `build/bezelc`
// rebuilt from it). A narrowed `CancellationToken?` receiver carried the
// `{i8 hasValue; ptr}` CARRIER into the runtime helper that wants the bare
// handle:
//
//   var n := Nul();
//   if n <> null then
//     Console.WriteLine(n.IsCancellationRequested);
//   end if;
//
//   -> "Call parameter type does not match function signature!:
//        %5 = load { i8, ptr }, ptr %0, align 8
//        ptr  %ct.iscancelled = call i32 @bz_ctoken_is_cancelled({ i8, ptr } %5)"
//      bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// The compiler's own verifier rejected its own output — a compiler crash on a
// legal program, not a wrong value.
//
// THE CAUSE. Codegen's ONE central unwrap (fix #6674, `Emitter::lowerExpr`)
// extracts the payload of the carrier for a §7.4-narrowed read, and it fires
// for a read SEMa published (`SemaContext::markNarrowedValueRead`). Sema
// published the narrowed read of a nullable built-in VALUE receiver from
// SEVERAL partial publishers — the DateTime/TimeSpan/DateOnly/TimeOnly heads
// (#6842, spelled out by #10710), the span views (#8211) and the
// compiler-intrinsic `Range<T>` (#10794, widened to the `readonly` FIELD
// receiver by #10845). `CancellationToken` had NONE of them, and the
// DateTime/TimeSpan/DateOnly/TimeOnly publisher covered a LOCAL/PARAMETER
// receiver only.
//
// So the matrix on the base measured TWO holes of the SAME cause:
//
//   * `CancellationToken?` — no publisher at all: the carrier reached
//     `bz_ctoken_is_cancelled` (IR verification failure) for every narrowing
//     spelling (an `if` guard, an early return, an `and` guard, a `case`
//     guard, a parameter receiver, a `readonly` field receiver).
//   * a `readonly` FIELD receiver of the DateTime/TimeSpan/DateOnly/TimeOnly
//     family — the carrier reached `bz_datetime_year` & co. (the same IR
//     verification failure).
//
// THE FIX (sema, ONE publisher, #6842 / #8211 / #10710 / #10794 / #10845's
// precedent). §7.4's member-access gate now publishes the narrowed read of
// every nullable built-in VALUE receiver through ONE publisher, whose family
// test is `isNullableBuiltinValueTypeRef` (sema/BuiltinValueTypes.hpp) — the
// built-in value types whose §7.2 nullable form is the tagged carrier, spelled
// out as codegen's own carrier family — and whose receiver shapes are the
// local / parameter / `readonly`-field ones #10794 and #10845 established.
// Codegen's ONE central unwrap then extracts the payload for every consumer
// at once.
//
// SOUNDNESS. The publish happens ONLY where the narrowing FACT holds (the
// §7.4 flow fact for a local / parameter, the §7.4 `readonly`-field fact for
// a field) — the same facts §7.4's member-access gate consults, so the
// UN-narrowed read is still REFUSED by that gate, and a MUTABLE field — never
// narrowable — is still refused. Those two refusals are the corpus
// candidates named in the handback, not gtest rows: they are green on the
// base, so a gtest row would pin nothing.
//
// The oracle is the program's OUTPUT under the CHECKED oracle (the checked
// contracts AND the sanitizer build), and every row loops 200 times so a leak
// or a mis-read would show: a fix that only avoided the crash would pass a
// weaker assertion.
//
// BOUNDARY CONTROL: none in this file (see above).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The narrowing spellings, as programs. `read` is the member read, written
// with `x` as the receiver; the receiver spelling is substituted per shape.
//
// (a) a LOCAL, narrowed by an `if` guard — the issue's own repro shape.
std::string localProg(const std::string& ntype, const std::string& producer,
                      const std::string& read, const std::string& want) {
    return "module M; class C "
           "  static method Nul(): " + ntype + " => " + producer + "; "
           "  public static method Main(): int "
           "    var bad := 0; var s := \"\"; var i := 0; "
           "    while i < 200 do "
           "      var x := Nul(); "
           "      if x <> null then s := " + read + "; end if; "
           "      if s <> \"" + want + "\" then bad := bad + 1; end if; "
           "      i := i + 1; "
           "    end while; "
           "    Console.WriteLine(s + \" \" + bad.ToString()); "
           "    return 0; "
           "  end Main; end C; ";
}

// (b) an EARLY RETURN — §7.4's narrowing reaches the code after the guard.
std::string earlyProg(const std::string& ntype, const std::string& producer,
                      const std::string& read, const std::string& want) {
    return "module M; class C "
           "  static method Nul(): " + ntype + " => " + producer + "; "
           "  public static method Main(): int "
           "    var bad := 0; var s := \"\"; var i := 0; "
           "    while i < 200 do "
           "      var x := Nul(); "
           "      if x = null then i := i + 1; continue; end if; "
           "      s := " + read + "; "
           "      if s <> \"" + want + "\" then bad := bad + 1; end if; "
           "      i := i + 1; "
           "    end while; "
           "    Console.WriteLine(s + \" \" + bad.ToString()); "
           "    return 0; "
           "  end Main; end C; ";
}

// (c) a PARAMETER receiver.
std::string paramProg(const std::string& ntype, const std::string& producer,
                       const std::string& read, const std::string& want) {
    return "module M; class C "
           "  static method Use(x: " + ntype + "): string "
           "    if x <> null then return " + read + "; end if; "
           "    return \"none\"; "
           "  end Use; "
           "  public static method Main(): int "
           "    var bad := 0; var s := \"\"; var i := 0; "
           "    while i < 200 do "
           "      s := Use(" + producer + "); "
           "      if s <> \"" + want + "\" then bad := bad + 1; end if; "
           "      i := i + 1; "
           "    end while; "
           "    Console.WriteLine(s + \" \" + bad.ToString()); "
           "    return 0; "
           "  end Main; end C; ";
}

// (d) a `readonly` FIELD receiver — §7.4 narrows a `readonly` field
// ("Narrowing applies to locals — and `readonly` fields — only"), so the
// field path is a narrowable receiver and the read of it is of its
// non-nullable type (§22.6).
std::string fieldProg(const std::string& ntype, const std::string& producer,
                       const std::string& member, const std::string& want) {
    return "module M; class Box "
           "  public readonly F: " + ntype + " := " + producer + "; "
           "  public constructor() "
           "  end constructor; "
           "end Box; "
           "class C "
           "  public static method Main(): int "
           "    var bad := 0; var s := \"\"; var i := 0; "
           "    while i < 200 do "
           "      var b := new Box(); "
           "      if b.F <> null then s := b.F." + member + "; end if; "
           "      if s <> \"" + want + "\" then bad := bad + 1; end if; "
           "      i := i + 1; "
           "    end while; "
           "    Console.WriteLine(s + \" \" + bad.ToString()); "
           "    return 0; "
           "  end Main; end C; ";
}

// (e) an `and` guard — §7.4's boolean composition: "in `A and B`, `B` (and
// the true branch) is checked under `A`'s true-facts".
std::string andProg(const std::string& ntype, const std::string& producer,
                     const std::string& cond, const std::string& want) {
    return "module M; class C "
           "  static method Nul(): " + ntype + " => " + producer + "; "
           "  public static method Main(): int "
           "    var bad := 0; var s := \"\"; var i := 0; "
           "    while i < 200 do "
           "      var x := Nul(); "
           "      if x <> null and " + cond + " then s := \"T\"; else s := \"F\"; end if; "
           "      if s <> \"" + want + "\" then bad := bad + 1; end if; "
           "      i := i + 1; "
           "    end while; "
           "    Console.WriteLine(s + \" \" + bad.ToString()); "
           "    return 0; "
           "  end Main; end C; ";
}

// (f) a `case` guard — §7.4's narrowing reaches the arm whose `when` clause
// holds.
std::string caseProg(const std::string& ntype, const std::string& producer,
                      const std::string& read, const std::string& want) {
    return "module M; class C "
           "  static method Nul(): " + ntype + " => " + producer + "; "
           "  public static method Main(): int "
           "    var bad := 0; var s := \"\"; var i := 0; "
           "    while i < 200 do "
           "      var x := Nul(); "
           "      case x of "
           "        _ when x <> null => s := " + read + ", "
           "        _ => s := \"none\" "
           "      end case; "
           "      if s <> \"" + want + "\" then bad := bad + 1; end if; "
           "      i := i + 1; "
           "    end while; "
           "    Console.WriteLine(s + \" \" + bad.ToString()); "
           "    return 0; "
           "  end Main; end C; ";
}

// The program's output: the last value read and the number of iterations that
// disagreed with it. `0` disagreements is the claim.
void expectOut(const std::string& program, const std::string& want) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, want + " 0\n");
}

const char* kTokenNone = "CancellationToken.None";
const char* kDateTime = "new DateTime(2024, 3, 15, 13, 5, 9)";
const char* kTimeSpan = "TimeSpan.FromSeconds(5.0)";

} // namespace

// ── the issue's own family: `CancellationToken?` (stdlib §6.1) ─────────────

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           token_is_cancellation_requested_narrowed_local) {
    expectOut(localProg("CancellationToken?", kTokenNone,
                        "x.IsCancellationRequested.ToString()", "False"),
              "False");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           token_is_cancellation_requested_narrowed_early_return) {
    expectOut(earlyProg("CancellationToken?", kTokenNone,
                        "x.IsCancellationRequested.ToString()", "False"),
              "False");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           token_is_cancellation_requested_narrowed_parameter) {
    expectOut(paramProg("CancellationToken?", kTokenNone,
                        "x.IsCancellationRequested.ToString()", "False"),
              "False");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           token_is_cancellation_requested_narrowed_readonly_field) {
    expectOut(fieldProg("CancellationToken?", kTokenNone,
                        "IsCancellationRequested.ToString()", "False"),
              "False");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           token_is_cancellation_requested_narrowed_and_guard) {
    expectOut(andProg("CancellationToken?", kTokenNone,
                      "x.IsCancellationRequested", "F"),
              "F");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           token_is_cancellation_requested_narrowed_case_arm) {
    expectOut(caseProg("CancellationToken?", kTokenNone,
                       "x.IsCancellationRequested.ToString()", "False"),
              "False");
}

// ── the second hole of the SAME cause: a `readonly` FIELD receiver of the
//    DateTime / TimeSpan / DateOnly / TimeOnly family (#6842 published only
//    the LOCAL / PARAMETER receiver) ───────────────────────────────────────

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           datetime_year_narrowed_readonly_field) {
    expectOut(fieldProg("DateTime?", kDateTime, "Year.ToString()", "2024"),
              "2024");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           datetime_tostring_narrowed_readonly_field) {
    expectOut(fieldProg("DateTime?", kDateTime, "ToString()",
                        "2024-03-15T13:05:09"),
              "2024-03-15T13:05:09");
}

BEZEL_TEST(codegen_narrowed_nullable_member_receiver_11239,
           timespan_total_days_narrowed_readonly_field) {
    expectOut(fieldProg("TimeSpan?", kTimeSpan, "TotalDays.ToString()",
                        "5.787037037037037e-05"),
              "5.787037037037037e-05");
}
