// Regression tests for issue #9271 — an assignment to the READ-ONLY `Length`
// of a NULLABLE `string` / `StringBuilder` / `OwningBuffer<T>` /
// `FrozenArray<T>` COMPILED with only an `internal:` warning, and the store was
// silently dropped.
//
// THE DEFECT. #9250 (08b1bc334) rejected the write to the same GET-ONLY
// properties on a NON-NULLABLE receiver, but its receiver predicate carried
// `!rt->nullable`, so a receiver whose DECLARED type is nullable was left to
// whatever rule governs a nullable access — and there is none in this family
// (§7.4's "member access on a nullable value" diagnostic does not fire here).
// The write therefore reached codegen, where a builtin member has no lvalue
// address to store into, and the store was DROPPED.
//
// The stdlib declares `Length` on four heads the compiler knows, and every one
// of them is a GET-ONLY property:
//
//   stdlib §3.1  (v0.360)  StringBuilder — `public readonly property Length: int;`
//   stdlib §4.14 (v0.360)  OwningBuffer<T> — `public pure readonly property Length: int;`
//   stdlib §4.19 (v0.360)  FrozenArray<T> — `public readonly property Length: int;`
//   stdlib §9.6  (v0.360)  String — `public pure readonly property Length: int;`
//
// Language spec §23.3 (v0.360) makes a property with no setter read-only ("A
// read-only property in block form omits `set`"), §23.1 (v0.360) says a
// `readonly` auto-property's assignment "is a store to the backing field (no
// setter exists to invoke, §22.7 rule 1)" and is admitted "only in a field
// initializer or in a constructor" of the declaring type — which a
// compiler-intrinsic `StringBuilder` / `OwningBuffer<T>` / `FrozenArray<T>` /
// `string` never has. §17.6 (v0.360) adds "Read-only locations cannot be
// incremented." So every one of these writes is a compile error.
//
// THE NULLABILITY DOES NOT CHANGE THAT. The question is about the WRITE
// TARGET, not the receiver: the target names `Length`, and `Length` is
// get-only, so it is not an assignable location whatever the receiver's
// nullability is. A nullable receiver does not make a read-only property
// writable; it adds §7.4's own question (an unnarrowed member access on a
// nullable value is a compile error too) — and that question is not this
// check's, because the compiler raises no §7.4 diagnostic for a member access
// on a nullable receiver in this family (MEASURED on the base r30-c1
// (`bc729a887`): `Console.WriteLine(t.Length)` and `sb.Append("x")` over a
// nullable receiver compile CLEAN). Both readings reject the program.
//
// MEASURED on the base r30-c1 (`bc729a887`), on the issue's own programs
// (`bezelc -c`):
//
//     var t: string? := "abc";
//     t.Length := 3;
//       -> COMPILED (exit 0) with exactly one diagnostic:
//          "internal: assignment target lvalue address failed to resolve
//           (store dropped — target retains its previous value) — #4045"
//
// i.e. a SILENT ACCEPTANCE: the store was DROPPED and the program ran. The
// same held for `sb.Length := 3;` (a `StringBuilder?`), `b.Length := 3;` (an
// `OwningBuffer<byte>?`) and `f.Length := 3;` (a `FrozenArray<int>?`). The
// NARROWED spelling (§7.4's `if t <> null then … end;`) was accepted too — the
// TypeRef still carries the `nullable` flag after the narrowing.
//
// THE FIX. The same function, `ExprTC::checkPropertyWriteTarget`, now runs the
// SAME check on a nullable receiver: the `!rt->nullable` exclusion is gone and
// nothing else changed, so the diagnostic is byte-identical to #9250's:
//
//     cannot assign to read-only property `Length` — it has no setter (§23.3)
//
// and, for the increment spelling, §17.6's wording:
//
//     cannot increment/decrement read-only property `Length` — it has no
//     setter (§17.6 / §23.3)
//
// Every rejection below asserts on diagnostic TEXT, never on the coarse "did
// not run" signal: runAot's WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash. Each row therefore pairs `failedAtCompileTimeWithRealLocation` (the
// house discriminator for "the driver rejected the program at compile time,
// with a real source location, and not a crash / timeout / signal") with an
// assertion on the SPECIFIC diagnostic, and that the diagnostic is an ERROR
// (not the `internal:` #4045 warning the base produced).
//
// Spec: stdlib §9.6 / §3.1 / §4.14 / §4.19 (the four `Length` declarations —
// the `readonly` ones), language spec §23.3 (the read-only-property rule),
// §23.1 (a `readonly` auto-property's assignable context), §17.6 ("Read-only
// locations cannot be incremented"), §6.6 (the compound-assignment family),
// §7.4 (member access on a nullable value), §2.3 / §2.7 rule 1 (the shadowing
// of an always-available name). Spec revision v0.360.
//
// Model: none — the spec decides the case (stdlib §9.6 / §3.1 / §4.14 / §4.19
// + §23.3).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §9.6's `string` — the issue's own program, with the NULLABLE
// receiver spelling.
const char* kNullableString =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t: string? := \"abc\";\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same head through its FIELD spelling (a nullable `string` field).
const char* kNullableStringField =
    "module P; import System;\n"
    "public class Box\n"
    "  public S: string?;\n"
    "  public constructor(s: string?) this.S := s; end constructor;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box(\"abc\");\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §3.1's `StringBuilder` — the issue's own program.
const char* kNullableStringBuilder =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var sb: StringBuilder? := new StringBuilder();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §4.14's `OwningBuffer<T>` — the issue's own program.
const char* kNullableOwningBuffer =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b: OwningBuffer<byte>? := new OwningBuffer<byte>(4);\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §4.19's `FrozenArray<T>` — the issue's own program.
const char* kNullableFrozenArray =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var f: FrozenArray<int>? := FrozenArray<int>.From([1, 2, 3]);\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The §7.4 NARROWED spelling — the receiver is narrowed non-null, so the
// member access is legal (§7.4) and the write is the §23.3 error.
const char* kNullableStringNarrowed =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t: string? := \"abc\";\n"
    "    if t <> null then\n"
    "      %s\n"
    "    end;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string with(const char* tmpl, const char* stmt) {
    std::string out(tmpl);
    const std::string needle = "%s";
    const size_t at = out.find(needle);
    if (at != std::string::npos) out.replace(at, needle.size(), stmt);
    return out;
}

// The rejection every row below asserts: the driver rejected the program at
// compile time (a real source location, not a crash / timeout / signal), and
// the diagnostic is the SPECIFIC read-only-property one.
bool rejectedWith(const char* tmpl, const char* stmt,
                  std::initializer_list<const char*> needles) {
    auto r = runAot(with(tmpl, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const char* n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

// The needles of the ASSIGNMENT spelling of the rejection.
const std::initializer_list<const char*> kAssignNeedles = {
    "assign to", "read-only property `Length`", "no setter", "23.3"};

// The needles of the INCREMENT spelling (§17.6's wording).
const std::initializer_list<const char*> kIncrementNeedles = {
    "increment/decrement", "read-only property `Length`", "no setter", "17.6",
    "23.3"};

}  // namespace

// stdlib §9.6 + §23.3: a NULLABLE `string`'s `Length` is get-only, so the
// write is rejected with the ordinary read-only-property diagnostic.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_string_local_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t.Length := 3;", kAssignNeedles));
}

// §6.6: the compound family (`x op= e` is `x := x op e`) reaches the same
// write-target check and takes the same rejection.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_string_local_length_compound_assignment_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t.Length += 1;", kAssignNeedles));
}

// §17.6: "The operand must be an assignable lvalue … Read-only locations
// cannot be incremented." The increment spelling of the same write reaches
// the same check (the `incOp` argument of the shared check) and is rejected
// with the increment wording.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_string_local_length_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t.Length++;", kIncrementNeedles));
}

// §17.6: the decrement spelling is the same rule (the shared check carries
// the operator token, and both spellings take the same wording).
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_string_local_length_decrement_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t.Length--;", kIncrementNeedles));
}

// §7.4 + §23.3: the NARROWED spelling — inside `if t <> null then … end;` the
// member access is legal (§7.4), and the write is the §23.3 error.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_string_narrowed_length_assignment_rejected_spec_7_4_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableStringNarrowed, "t.Length := 3;", kAssignNeedles));
}

// stdlib §9.6 + §23.3: the same write through a nullable FIELD's `string`.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_string_field_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableStringField, "b.S.Length := 3;", kAssignNeedles));
}

// stdlib §3.1 + §23.3: a NULLABLE `StringBuilder`'s `Length` is get-only, so
// the write is rejected with the ordinary read-only-property diagnostic.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_stringbuilder_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableStringBuilder, "sb.Length := 3;", kAssignNeedles));
}

// §17.6: the increment spelling on a nullable `StringBuilder`.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_stringbuilder_length_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableStringBuilder, "sb.Length++;", kIncrementNeedles));
}

// stdlib §4.14 + §23.3: a NULLABLE `OwningBuffer<T>`'s `Length` is get-only.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_owningbuffer_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableOwningBuffer, "b.Length := 3;", kAssignNeedles));
}

// stdlib §4.19 + §23.3: a NULLABLE `FrozenArray<T>`'s `Length` is get-only.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_frozenarray_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableFrozenArray, "f.Length := 3;", kAssignNeedles));
}

// §7.4 + §23.3 + §17.6: the READ of the same property over a NARROWED
// nullable receiver stays admitted — §23.3 governs the WRITE, and a read-only
// property is still READABLE (the whole point of a `readonly` property is that
// its value can be observed). This row is a boundary control: it is red under
// the plausible wrong fix that rejects every `Length` member access over a
// nullable receiver instead of every `Length` WRITE.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           nullable_readonly_length_read_stays_admitted_spec_23_3_7_4) {
    auto r = runAot(
        "module P; import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t: string? := \"abc\";\n"
        "    if t <> null then\n"
        "      Console.WriteLine(t.Length);\n"
        "    end;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// §2.3 / §2.7 rule 1 + §23.3: a USER type's own WRITABLE `Length` stays
// admitted — the always-available names are shadowable, so a user
// `class StringBuilder` wins the name and its own members answer, over a
// NULLABLE receiver too (the §2.3 / #5272 `isUserDeclaredTypeSym`
// discriminator is the same one the non-nullable spelling uses). This row is a
// boundary control: it is red under the plausible wrong fix that keys on the
// head NAME without that discriminator.
BEZEL_TEST(builtin_readonly_length_property_nullable_9271,
           user_writable_length_through_nullable_receiver_stays_admitted_spec_2_3) {
    auto r = runAot(
        "module P; import System;\n"
        "public class StringBuilder\n"
        "  private _n: int := 0;\n"
        "  public property Length: int\n"
        "    get => _n;\n"
        "    set => _n := value;\n"
        "  end Length;\n"
        "end StringBuilder;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var sb: StringBuilder? := new StringBuilder();\n"
        "    sb.Length := 5;\n"
        "    sb.Length++;\n"
        "    Console.WriteLine(sb.Length);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("6\n"));
}
