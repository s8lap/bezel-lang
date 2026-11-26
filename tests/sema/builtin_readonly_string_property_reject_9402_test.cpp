// Regression tests for issue #9402 — an assignment to a `string`'s read-only
// `IsEmpty` / `IsAscii` COMPILED with only an `internal:` warning (#4045) and
// the store was silently dropped.
//
// THE DEFECT. stdlib §9.6 (v0.360) declares, on `String`:
//
//   public pure readonly property Length: int;            // l.5435
//   public pure readonly property IsEmpty: bool;          // l.5436
//   public pure readonly property IsAscii: bool;          // l.5437
//   public pure readonly property [i: int]: char;          // l.5438
//   public pure readonly property [r: Range<int>]: string; // l.5474
//
// — FIVE `readonly property` declarations, all GET-ONLY, so none of them is an
// assignable location: language spec §23.3 (v0.360) makes a property with no
// setter read-only ("A read-only property in block form omits `set`"), §23.4
// (v0.360) makes an indexer "a property whose name is replaced by
// `[parameters]`" (so §23.3's setter rule governs it identically, and a
// `readonly` indexer exposes "only a getter"), and §17.6 (v0.360) adds "Read-
// only locations cannot be incremented."
//
// `Length` was already refused (#9214 / #9250 / #9271 / #9272). The OTHER
// declarations were not, because the `string` primitive's members are typed
// as INTRINSICS — the §9.6 read arm in ExprTypecheck_Calls.cpp gives
// `s.IsEmpty` / `s.IsAscii` the type `bool` outright — so they carry NO
// PropertySymbol, and every symbol-keyed rule in
// `ExprTC::checkPropertyWriteTarget` was skipped. The write therefore
// reached codegen, where a builtin member has no lvalue address to store
// into: the store was DROPPED and the program compiled with exit 0.
//
// MEASURED on the base r30-c1 (`a574b90d7`), `bezelc -c`:
//
//     var s: string := "abc";
//     s.IsEmpty := true;    -> exit 0, ONE diagnostic, and it is a WARNING:
//                              "internal: assignment target lvalue address
//                               failed to resolve (store dropped — target
//                               retains its previous value) — #4045"
//     s.IsAscii := false;   -> exit 0, the same single warning
//     s.IsEmpty++;          -> exit 0, NO diagnostic at all
//     s[0] := 'x';          -> exit 0, NO diagnostic at all; the program RAN
//                              and printed "abc" — the store was silently lost
//     s[0..2] := "xy";      -> exit 0, NO diagnostic at all; "abc"
//
// and the same over a NULLABLE receiver and over the §7.4 NARROWED spelling:
// the receiver's nullability is not this question (#9271's reading, §23.3 /
// §17.6) — the question is about the WRITE TARGET.
//
// THE FIX. `ExprTC::checkPropertyWriteTarget` (src/sema/ExprTypecheck.cpp)
// now refuses a write to the §9.6 `string` primitive's read-only NAMED
// properties `IsEmpty` and `IsAscii`, with the compiler's ORDINARY
// read-only-property diagnostic (byte-identical in shape to #9250's `Length`
// one):
//
//     cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
//     cannot increment/decrement read-only property `IsEmpty` — it has no
//     setter (§17.6 / §23.3)
//
// and a write through the §9.6 `string` primitive's read-only INDEXERS, with
// the sibling of the `FrozenArray<T>` indexer's own message:
//
//     cannot assign through a `string` indexer — it is read-only and declares
//     no setter (§9.6 / §23.3 / §23.4)
//
// Every rejection below asserts on diagnostic TEXT, never on the coarse "did
// not run" signal: runAot's WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash. Each row therefore pairs `failedAtCompileTimeWithRealLocation` (the
// house discriminator for "the driver rejected the program at compile time,
// with a real source location, and not a crash / timeout / signal") with an
// assertion on the SPECIFIC diagnostic, and that the diagnostic is an ERROR —
// not the base's `internal:` #4045 warning.
//
// Spec: stdlib §9.6 (the five `readonly property` declarations on `String`),
// language spec §23.3 (the read-only-property rule), §23.4 (an indexer is a
// property; a `readonly` indexer exposes only a getter), §17.6 ("Read-only
// locations cannot be incremented"), §6.6 (the compound-assignment family),
// §7.4 (member access on a nullable value), §2.3 / §2.7 rule 1 (the shadowing
// of an always-available name), §3.4 (the `string` / `String` alias and the
// reserved type names). Spec revision v0.360.
//
// Model: none — the spec decides the case (stdlib §9.6 + §23.3 / §23.4).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §9.6's `string` — the issue's own program.
const char* kStringLocal =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var s: string := \"abc\";\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The NULLABLE receiver spelling.
const char* kNullableString =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t: string? := \"abc\";\n"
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

// The §3.4 class-form spelling of the same head (`string` and `System.String`
// are interchangeable, and `String` is a reserved type name — so this is the
// stdlib's head and not a user twin).
const char* kStringCapital =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var s: String := \"abc\";\n"
    "    %s\n"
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
// the diagnostic is the SPECIFIC read-only-property one — and it is an ERROR,
// not the base's `internal:` #4045 warning.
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
    "assign to", "read-only property `IsEmpty`", "no setter", "23.3"};
const std::initializer_list<const char*> kAssignAsciiNeedles = {
    "assign to", "read-only property `IsAscii`", "no setter", "23.3"};

// The needles of the INCREMENT spelling (§17.6's wording).
const std::initializer_list<const char*> kIncrementNeedles = {
    "increment/decrement", "read-only property `IsEmpty`", "no setter",
    "17.6", "23.3"};
const std::initializer_list<const char*> kIncrementAsciiNeedles = {
    "increment/decrement", "read-only property `IsAscii`", "no setter",
    "17.6", "23.3"};

// The needles of the INDEXER spellings (§23.4's read-only indexer).
const std::initializer_list<const char*> kIndexerAssignNeedles = {
    "assign through", "`string` indexer", "no setter", "9.6", "23.3",
    "23.4"};
const std::initializer_list<const char*> kIndexerIncrementNeedles = {
    "increment/decrement through", "`string` indexer", "no setter", "9.6",
    "17.6", "23.3", "23.4"};

}  // namespace

// stdlib §9.6 + §23.3: the ISSUE'S OWN PROGRAM — a `string`'s `IsEmpty` is
// get-only, so the write is rejected with the ordinary read-only-property
// diagnostic.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isempty_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s.IsEmpty := true;", kAssignNeedles));
}

// stdlib §9.6 + §23.3: the issue's second store — `IsAscii` is get-only too.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isascii_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s.IsAscii := false;", kAssignAsciiNeedles));
}

// §6.6: the compound family (`x op= e` is `x := x op e`) reaches the same
// write-target check and takes the same rejection. `bool` has no compound
// operator, so the shape is the assignment whose right-hand side READS the
// same property.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isempty_assignment_from_read_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(kStringLocal, "s.IsEmpty := not s.IsEmpty;",
                                   kAssignNeedles));
}

// §7.4 + §23.3: a NULLABLE receiver's `IsEmpty` is get-only as well — the
// receiver's nullability is not this question (§23.3 / §17.6).
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isempty_nullable_receiver_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t.IsEmpty := true;", kAssignNeedles));
}

// §7.4 + §23.3: the same for `IsAscii`.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isascii_nullable_receiver_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t.IsAscii := false;", kAssignAsciiNeedles));
}

// §7.4 + §23.3: the NARROWED spelling — inside `if t <> null then … end;` the
// member access is legal (§7.4), and the write is the §23.3 error.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isempty_narrowed_receiver_assignment_rejected_spec_7_4_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kNullableStringNarrowed,
                                   "t.IsEmpty := true;", kAssignNeedles));
}

// §7.4 + §23.3: the NARROWED spelling of `IsAscii`.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isascii_narrowed_receiver_assignment_rejected_spec_7_4_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kNullableStringNarrowed,
                                   "t.IsAscii := false;", kAssignAsciiNeedles));
}

// §17.6: "The operand must be an assignable lvalue … Read-only locations
// cannot be incremented." The increment spelling of the same write reaches
// the same check (the `incOp` argument of the shared check) and is rejected
// with the increment wording.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isempty_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s.IsEmpty++;", kIncrementNeedles));
}

// §17.6: the decrement spelling is the same rule (the shared check carries
// the operator token, and both spellings take the same wording).
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_isascii_decrement_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s.IsAscii--;", kIncrementAsciiNeedles));
}

// §3.4 + §9.6 + §23.3: the class-form spelling of the same head — `string`
// and `System.String` are interchangeable, so `s.IsEmpty` is the same
// read-only property.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_capital_isempty_assignment_rejected_spec_3_4_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringCapital, "s.IsEmpty := true;", kAssignNeedles));
}

// stdlib §9.6 + §23.4: the §9.6 `string` indexer `[i: int]: char` is
// `readonly` — §23.4 makes an indexer a property, so §23.3's setter rule
// governs it — and the write is rejected.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_indexer_char_assignment_rejected_spec_9_6_23_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s[0] := 'x';", kIndexerAssignNeedles));
}

// stdlib §9.6 + §23.4: the SLICING indexer is rejected the same way — the
// stdlib declares it `public pure readonly property [r: Range<int>]: string;`
// (l.5474), so it is `readonly` too.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_indexer_range_assignment_rejected_spec_9_6_23_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s[0..2] := \"xy\";", kIndexerAssignNeedles));
}

// §7.4 + §9.6 + §23.4: the NULLABLE receiver's indexer write — the
// receiver's nullability is not this question (§23.3 / §17.6).
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_indexer_nullable_receiver_assignment_rejected_spec_9_6_23_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kNullableString, "t[0] := 'x';", kIndexerAssignNeedles));
}

// §17.6 + §23.4: the increment spelling through the read-only indexer.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_indexer_increment_rejected_spec_17_6_23_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStringLocal, "s[0]++;", kIndexerIncrementNeedles));
}

// §9.6 + §23.3: the READ of the same properties stays admitted — §23.3
// governs the WRITE, and a read-only property is still READABLE (the whole
// point of a `readonly` property is that its value can be observed); the
// §9.6 indexers are readable for the same reason. This row is a boundary
// control: it is red under the plausible wrong fix that rejects every
// `IsEmpty` / `IsAscii` member access, or every `string` indexer access,
// instead of every WRITE to them.
BEZEL_TEST(builtin_readonly_string_property_9402,
           string_readonly_property_reads_stay_admitted_spec_9_6) {
    auto r = runAot(
        "module P; import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: string := \"abc\";\n"
        "    Console.WriteLine(s.IsEmpty);\n"
        "    Console.WriteLine(s.IsAscii);\n"
        "    Console.WriteLine(s.Length);\n"
        "    Console.WriteLine(s[0]);\n"
        "    Console.WriteLine(s[0..2]);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nTrue\n3\na\nabc\n"));
}

// §2.3 / §2.7 rule 1 + §9.6 + §23.3: a USER type's own WRITABLE `IsEmpty`
// and a USER type's own WRITABLE indexer stay admitted — the always-
// available names are shadowable, so a user type wins the name and its own
// members answer. This row is a boundary control: it is red under the
// plausible wrong fix that keys on the member NAME (or on the indexer shape)
// without the user-type discriminator.
//
// (`String` itself is NOT such a twin: §3.4 (v0.360) makes `String` a
// reserved type name — "a program may not declare a user type (class,
// record, enum, interface, or type alias) whose name is one of them" — so
// the §9.6 head has no user twin at all.)
BEZEL_TEST(builtin_readonly_string_property_9402,
           user_writable_isempty_and_indexer_stay_admitted_spec_2_3) {
    auto r = runAot(
        "module P; import System;\n"
        "public class Bag\n"
        "  private _e: bool := false;\n"
        "  public property IsEmpty: bool\n"
        "    get => _e;\n"
        "    set => _e := value;\n"
        "  end IsEmpty;\n"
        "end Bag;\n"
        "public class Box\n"
        "  private _c: char := 'a';\n"
        "  public property [i: int]: char\n"
        "    get => _c;\n"
        "    set => _c := value;\n"
        "  end;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b := new Bag();\n"
        "    b.IsEmpty := true;\n"
        "    var x := new Box();\n"
        "    x[0] := 'z';\n"
        "    Console.WriteLine(b.IsEmpty);\n"
        "    Console.WriteLine(x[0]);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nz\n"));
}
