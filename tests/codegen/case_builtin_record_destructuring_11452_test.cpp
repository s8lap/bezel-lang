// fix #11452 / §19.3 / §14.1 / §9.1 (v0.377): a `case` whose scrutinee is a
// BUILT-IN GENERIC record — stdlib §4.8's `DictionaryEntry<K, V>` — and whose
// arm is a RECORD DESTRUCTURING pattern over that type did not match.
//
// THE FAULT. §19.3 (v0.377), *Record destructuring*, QUOTED: "**Record
// destructuring:** `Point(x, y)`, `MyRecord(a, b, c)`. The type name followed
// by parenthesized bindings matches the type and binds positional fields by
// position. The number of bindings must match the record's positional-field
// count." — `DictionaryEntry<K, V>` is declared `public record
// DictionaryEntry<K, V>(Key: K, Value: V)` (stdlib §4.8), so it HAS two
// positional fields and `DictionaryEntry(a, b)` must bind them.
//
// The compiler models `DictionaryEntry` WITHOUT a user TypeDecl: it resolves
// to a declaration-less Named TypeRef (sema/TypeResolution_Names.cpp's
// `builtinTypeArity` admits the name at arity 2), so it has NO storage
// members and no `recordStruct`. The destructuring lowering resolved the
// pattern's head to a `sema::TypeSymbol` of kind `Record` and found NOTHING
// (a built-in record has no TypeSymbol at all), so:
//
//   * in the STATEMENT form the arm was SILENTLY DROPPED — the arm's body
//     never ran, the program exited 0, and NO diagnostic was printed;
//   * in the EXPRESSION form the same construct left `case.end` without a
//     terminator, and the IR verifier aborted the compile.
//
// THE FIX. The built-in records' POSITIONAL fields are published from the ONE
// components table (sema::builtinRecordComponents, the table the built-in
// records' equality and hash halves already read — §9.1 / §8.3) together
// with the SCRUTINEE's instantiation (§14.1: `Key: K` / `Value: V` are the
// scrutinee's type arguments), and both the semantic and the codegen side
// read that one list (src/sema/BuiltinRecordFields.hpp).
//
// The rows below are the built-in records whose runtime layout IS their
// declared components' slots — stdlib §4.8's `DictionaryEntry<K, V>`, spec
// §31.4's `ExceptionInfo`, stdlib §2.15's `JsonOptions`. The USER-record
// twin is the CONTROL: it worked before the fix and must keep working (it is
// the positive control that the fix is about the BUILT-IN record's missing
// declaration, not about record destructuring at all).

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT test harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {
int run(const std::string& prog) {
    auto r = runAot(prog);
    return r.ran ? r.exitCode : -999;
}

// A checked run is SKIPPED (not failed) when the ASan link toolchain is absent.
// "runAotChecked: SKIP — C toolchain (clang) unavailable for the ASan link"
// means the sanitizer never ran; "runAotChecked: sanitizer fired (LSan/ASan at
// exit)" means it ran and found something. The two are DIFFERENT outcomes, and
// only the former may be returned past — a bare find("SKIP") would discard a
// genuine leak as if the box merely lacked clang (the #3733 silent-skip
// defect).
bool asanSkipped(const JitResult& r) {
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("SKIP") == std::string::npos) continue;
        if (d.message.find("sanitizer fired") != std::string::npos) return false;
        return true;
    }
    return false;
}

// ── (a) THE KEYSTONE REPRO — the STATEMENT form over `DictionaryEntry<K, V>`.
//
// Pre-fix the arm was silently dropped: `r` stayed 0 and the program exited
// 0 with no diagnostic at all. With the fix the arm runs and binds both
// positional fields by position (§19.3), so 3 + 4 = 7.
const char* kStmtForm =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DictionaryEntry(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (b) The EXPRESSION form of the same construct.
//
// Pre-fix the compiler ABORTED here ("Basic Block in function 'main' does
// not have terminator! label %case.end" + "IR verification failed"), so
// `runAot` never produced a process and `run()` returns -999. With the fix
// the arm matches and the value is 7.
const char* kExprForm =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    return (case e of DictionaryEntry(a, b) => a + b, _ => 0); "
    "  end Main; "
    "end Program; ";

// ── (c) THE USER-RECORD TWIN — the CONTROL.
//
// The same shape over a USER record (`Pair<K, V>`) worked before the fix and
// must keep working: 3 + 4 = 7. This row is green on the base arm and on the
// fix, so it shows the shape is genuinely admitted and the fix is about the
// BUILT-IN record's missing declaration, not about the shape itself.
const char* kUserRecordTwin =
    "module M; "
    "import System; "
    "record Pair<K, V>(Key: K, Value: V); "
    "class Program "
    "  public static method Main(): int "
    "    var e := new Pair<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      Pair(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (d) The other two built-in records whose layout IS their components'
// slots — spec §31.4's `ExceptionInfo(TypeName, Message, StackTrace)`.
//
// Each of the THREE positional fields is checked, so a binding that read the
// wrong slot would show up: 1 + 2 + 4 = 7.
const char* kExceptionInfo =
    "module M; "
    "import System; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new ExceptionInfo(\"T\", \"M\", \"S\"); "
    "    var r := 0; "
    "    case e of "
    "      ExceptionInfo(a, b, c) => "
    "        r := (if a = \"T\" then 1 else 0) + "
    "             (if b = \"M\" then 2 else 0) + "
    "             (if c = \"S\" then 4 else 0) "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (e) stdlib §2.15's `JsonOptions` — FIVE positional fields.
//
// 1 (Indented) + 2 (IndentWidth) + 4 (AllowTrailingCommas) + 8
// (IgnoreUnknownFields) + 16 (MaxDepth) = 31. Every slot is checked, so a
// binding at the wrong slot shows up.
const char* kJsonOptions =
    "module M; "
    "import System; "
    "import System.Serialization; "
    "class Program "
    "  public static method Main(): int "
    "    var o := new JsonOptions(true, 2, true, true, 2); "
    "    var r := 0; "
    "    case o of "
    "      JsonOptions(a, b, c, d, e) => "
    "        r := (if a then 1 else 0) + b + (if c then 4 else 0) + "
    "             (if d then 8 else 0) + (if e = 2 then 16 else 0) "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (f) The NAMED-slot form of the same destructuring (§19.3, *Named
// destructuring*: "A destructuring pattern's parenthesized slot list may be
// written by name instead of by position: each named slot is `Identifier "="
// Pattern`").
//
// The named list is resolved to DECLARATION order before the arm binds, so
// `Value = var b, Key = var a` binds the same two fields as the positional
// form: 3 + 4 = 7.
const char* kNamedSlots =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DictionaryEntry(Value = var b, Key = var a) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (g) A CLASS-typed value slot — the issue's own repro shape.
//
// The slot's declared type comes from the SCRUTINEE's instantiation
// (§14.1: `Value: V` is the scrutinee's second type argument), so the
// binding's type is the CLASS, and the arm body reads its member: 3 + 7 = 10.
const char* kClassValuedSlot =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Kc "
    "  public N: int; "
    "  public constructor(n: int) N := n; end constructor; "
    "end Kc; "
    "class Program "
    "  public static method Main(): int "
    "    var k := new Kc(7); "
    "    var e := new DictionaryEntry<int, Kc>(3, k); "
    "    var r := 0; "
    "    case e of "
    "      DictionaryEntry(a, b) => r := a + b.N "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (h) §19.3's unresolved head: "A destructuring head that resolves to
// nothing is a compile error naming the unresolved name — an unresolved head
// is never a silently non-matching pattern."
//
// Pre-fix the head resolved to nothing, the arm was silently dropped and
// the program compiled and ran (exit 0, the arm's body never ran). With the
// fix the module is REJECTED, with a diagnostic at the head's own location.
const char* kUnresolvedHead =
    "module M; "
    "import System; "
    "record Pt(A: int, B: string); "
    "class Program "
    "  public static method Main(): int "
    "    var p := new Pt(1, \"x\"); "
    "    var r := 0; "
    "    case p of "
    "      Undefined(a, b) => r := 1 "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (i) §27.8's ALIAS as the destructuring HEAD — the review's F1.
//
// §27.8 (v0.377), QUOTED: "Type aliases — generic or not — see through to the
// aliased type for identity, equality, method dispatch, and overload
// resolution. They are a naming convenience, not a separate type kind." So
// `type DE := DictionaryEntry<int, int>` makes the head `DE` name the record
// `DictionaryEntry<int, int>` — and `DE(a, b)` is the §19.3 destructuring of
// that record, exactly as the built-in name spells it.
//
// THE DEFECT (the review's F1). The head was resolved to a `TypeSymbol` of
// kind `Record`, and a BUILT-IN record has NONE (the compiler models it as a
// declaration-less Named TypeRef), so the head resolved to NOTHING and the
// module was REFUSED with a false "unresolved identifier `DE`" — a name that
// resolves. §19.3's error is for a head "that resolves to nothing", so it did
// not apply.
//
// With the fix the head's alias is resolved to its target BEFORE that
// conclusion, and the arm binds: 3 + 4 = 7.
const char* kAliasHead =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "type DE := DictionaryEntry<int, int>; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DE(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (j) The same alias head in the EXPRESSION form.
const char* kAliasHeadExprForm =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "type DE := DictionaryEntry<int, int>; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    return (case e of DE(a, b) => a + b, _ => 0); "
    "  end Main; "
    "end Program; ";

// ── (k) The alias head with the WRONG ARITY — §19.3's own error.
//
// §19.3 (v0.377): "The number of bindings must match the record's
// positional-field count." `DictionaryEntry<int, int>` has TWO positional
// fields, so `DE(a)` is one binding too few.
//
// The point of this row is the REASON: with the head unresolved, the false
// "unresolved identifier" masked §19.3's arity error — the module was refused
// for the wrong reason. With the fix the head resolves, so the arity error is
// the one that fires, and it names the head.
const char* kAliasHeadWrongArity =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "type DE := DictionaryEntry<int, int>; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DE(a) => r := a "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (l) A GENERIC alias of the built-in record (§27.8: "Type aliases —
// generic or not — see through to the aliased type").
const char* kGenericAliasHead =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "type DE<K, V> := DictionaryEntry<K, V>; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DE(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (m) An alias of a NON-GENERIC built-in record — spec §31.4's
// `ExceptionInfo(TypeName, Message, StackTrace)`.
const char* kAliasHeadExceptionInfo =
    "module M; "
    "import System; "
    "type EI := ExceptionInfo; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new ExceptionInfo(\"T\", \"M\", \"S\"); "
    "    var r := 0; "
    "    case e of "
    "      EI(a, b, c) => "
    "        r := (if a = \"T\" then 1 else 0) + "
    "             (if b = \"M\" then 2 else 0) + "
    "             (if c = \"S\" then 4 else 0) "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (n) The alias as the SCRUTINEE's type as well (§27.8's synonym read on
// both sides of the match).
const char* kAliasHeadAliasScrutinee =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "type DE := DictionaryEntry<int, int>; "
    "class Program "
    "  public static method Main(): int "
    "    var e: DE := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DE(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (o) The MODULE-QUALIFIED built-in head — the control that names the
// record in full: `System.Collections.Generic.DictionaryEntry(a, b)`.
const char* kQualifiedBuiltinHead =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      System.Collections.Generic.DictionaryEntry(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (p) The alias as the SCRUTINEE's type, the built-in NAME as the head —
// the other side of §27.8's synonym read.
const char* kAliasScrutineeBuiltinHead =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "type DE := DictionaryEntry<int, int>; "
    "class Program "
    "  public static method Main(): int "
    "    var e: DE := new DictionaryEntry<int, int>(3, 4); "
    "    var r := 0; "
    "    case e of "
    "      DictionaryEntry(a, b) => r := a + b "
    "    end case; "
    "    return r; "
    "  end Main; "
    "end Program; ";

// ── (q) §4.6's runtime-managed lifetime on the `case`-consumption path —
// the LEAK.
//
// THE DEFECT. §4.6 (v0.377): "`string` is runtime-managed: its memory is
// reclaimed automatically", and §37.8 (v0.377): a runtime-managed value is
// reclaimed once no live location refers to it. The reference counting has
// to be SYMMETRIC: the `new` arm takes a reference of its own on a `string`
// component, so the reference has to be given back when the record dies. The record's scope end is that discharge point — and the
// `case` CONSUMES the record: the match reads the scrutinee, so the escape
// walk read the local as escaping and the discharge was never armed.
//
// MEASURED (before the fix): 6400 B direct + 890 B indirect per 200
// iterations — both of the record's string components, every round. The
// USER-record twin leaks nothing.
//
// The strings are built at RUN TIME (a literal is an rc sentinel and would make
// the oracle vacuous) and the loop runs 200 times, so the leak is 200
// distinct objects rather than one.
const char* kLeakStmtForm =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Program "
    "  static method Run(i: int): int "
    "    var x := new DictionaryEntry<string, string>(\"p\" + i.ToString(), "
    "\"q\" + i.ToString()); "
    "    var r := \"\"; "
    "    case x of "
    "      DictionaryEntry(var a, var b) => r := a + b "
    "    end case; "
    "    return r.Length; "
    "  end Run; "
    "  public static method Main(): int "
    "    var t := 0; "
    "    for var i in 0..<200 do t := t + Run(i); end for; "
    "    Console.WriteLine($\"{t}\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (r) The same shape in the EXPRESSION form.
//
// On the base this form was REFUSED outright (the compiler's own "internal:
// lowerLocalDecl's initializer expression failed to lower" degradation), so
// the leak was unobservable there; with the built-in record's destructuring
// admitted, the same leak became observable — and a program refused before may
// not become a memory error.
const char* kLeakExprForm =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "class Program "
    "  static method Run(i: int): int "
    "    var x := new DictionaryEntry<string, string>(\"p\" + i.ToString(), "
    "\"q\" + i.ToString()); "
    "    var r := (case x of DictionaryEntry(var a, var b) => a + b, _ => \"z\"); "
    "    return r.Length; "
    "  end Run; "
    "  public static method Main(): int "
    "    var t := 0; "
    "    for var i in 0..<200 do t := t + Run(i); end for; "
    "    Console.WriteLine($\"{t}\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// ---------------------------------------------------------------------------
// (a) THE KEYSTONE REPRO (statement form). Pre-fix: the arm was silently
// dropped and the program exited 0; with the fix it returns 7.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           statement_form_over_dictionary_entry_binds_both_slots_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kStmtForm)), 7);
}

// ---------------------------------------------------------------------------
// (b) The EXPRESSION form. Pre-fix: the compiler aborted with an
// IR-verification failure (run() returned -999); with the fix it returns 7.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           expression_form_over_dictionary_entry_binds_both_slots_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kExprForm)), 7);
}

// ---------------------------------------------------------------------------
// (c) THE USER-RECORD TWIN — the CONTROL (green before and after).
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           user_record_twin_still_matches_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kUserRecordTwin)), 7);
}

// ---------------------------------------------------------------------------
// (d) The second built-in components record — spec §31.4's `ExceptionInfo`.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           exception_info_slots_bind_by_position_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kExceptionInfo)), 7);
}

// ---------------------------------------------------------------------------
// (e) The third — stdlib §2.15's `JsonOptions` (five positional fields).
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           json_options_slots_bind_by_position_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kJsonOptions)), 31);
}

// ---------------------------------------------------------------------------
// (f) The NAMED-slot form of the same destructuring.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           named_slots_bind_by_declaration_order_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kNamedSlots)), 7);
}

// ---------------------------------------------------------------------------
// (g) A CLASS-typed value slot — the issue's own repro shape.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           class_valued_slot_binds_at_its_declared_type_spec_14_1) {
    BEZEL_EXPECT_EQ(run(std::string(kClassValuedSlot)), 10);
}

// ---------------------------------------------------------------------------
// (h) §19.3's unresolved head — a COMPILE ERROR naming the unresolved name,
// never a silently non-matching pattern.
//
// Pre-fix this program COMPILED and ran (the arm was silently dropped and
// the exit code was 0); with the fix the module is rejected at the head's
// own location.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           unresolved_head_is_a_compile_error_spec_19_3) {
    auto r = runAot(std::string(kUnresolvedHead));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    bool named = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("unresolved identifier `Undefined`") !=
            std::string::npos)
            named = true;
    BEZEL_EXPECT_TRUE(named);
}

// ---------------------------------------------------------------------------
// (i) §27.8's ALIAS as the destructuring head. Pre-fix: the module was
// REFUSED with a false "unresolved identifier `DE`" (the review's F1); with
// the fix the arm binds and returns 7.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           alias_head_over_builtin_record_binds_both_slots_spec_27_8) {
    BEZEL_EXPECT_EQ(run(std::string(kAliasHead)), 7);
}

// ---------------------------------------------------------------------------
// (j) The same alias head in the EXPRESSION form.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           alias_head_expression_form_binds_both_slots_spec_27_8) {
    BEZEL_EXPECT_EQ(run(std::string(kAliasHeadExprForm)), 7);
}

// ---------------------------------------------------------------------------
// (k) The alias head with the WRONG ARITY — §19.3's arity error, not the
// false "unresolved identifier" that masked it.
//
// Pre-fix the module was refused for the WRONG reason (the head resolved to
// nothing); with the fix the head resolves, so §19.3's own arity error fires
// and it names the head and both counts.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           alias_head_wrong_arity_is_the_arity_error_spec_19_3) {
    auto r = runAot(std::string(kAliasHeadWrongArity));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    bool arity = false;
    bool falseUnresolved = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("record-destructuring pattern `DE(...)` binds 1 "
                           "value(s) but record `DE` has 2 positional field(s)") !=
            std::string::npos)
            arity = true;
        if (d.message.find("unresolved identifier `DE`") != std::string::npos)
            falseUnresolved = true;
    }
    BEZEL_EXPECT_TRUE(arity);
    BEZEL_EXPECT_FALSE(falseUnresolved);
}

// ---------------------------------------------------------------------------
// (l) A GENERIC alias of the built-in record.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           generic_alias_head_binds_both_slots_spec_27_8) {
    BEZEL_EXPECT_EQ(run(std::string(kGenericAliasHead)), 7);
}

// ---------------------------------------------------------------------------
// (m) An alias of the non-generic built-in record — spec §31.4's
// `ExceptionInfo`.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           alias_head_over_exception_info_binds_by_position_spec_27_8) {
    BEZEL_EXPECT_EQ(run(std::string(kAliasHeadExceptionInfo)), 7);
}

// ---------------------------------------------------------------------------
// (n) The alias as the SCRUTINEE's type as well.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           alias_head_with_alias_typed_scrutinee_binds_spec_27_8) {
    BEZEL_EXPECT_EQ(run(std::string(kAliasHeadAliasScrutinee)), 7);
}

// ---------------------------------------------------------------------------
// (o) The MODULE-QUALIFIED built-in head.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           qualified_builtin_head_binds_both_slots_spec_19_3) {
    BEZEL_EXPECT_EQ(run(std::string(kQualifiedBuiltinHead)), 7);
}

// ---------------------------------------------------------------------------
// (p) The alias as the SCRUTINEE's type, the built-in NAME as the head.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           alias_typed_scrutinee_with_builtin_head_binds_spec_27_8) {
    BEZEL_EXPECT_EQ(run(std::string(kAliasScrutineeBuiltinHead)), 7);
}

// ---------------------------------------------------------------------------
// (q) §4.6's runtime-managed lifetime on the `case`-consumption path — the
// built-in
// record's string component is RELEASED when the record dies.
//
// Pre-fix: 6400 B direct + 890 B indirect per 200 iterations — both of the
// record's string components, every round; the USER-record twin leaks
// nothing. With the fix the generated program is LSan-clean.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           builtin_record_string_component_released_on_case_consumption_spec_28_9) {
    auto r = runAotChecked(std::string(kLeakStmtForm));
    if (asanSkipped(r)) return;  // the ASan toolchain is absent: nothing to say
    BEZEL_EXPECT_TRUE(r.ran);    // a leak is a sanitizer report: ran=false
}

// ---------------------------------------------------------------------------
// (r) The same shape in the EXPRESSION form — the form the base REFUSED, so
// the leak was unobservable there. A program refused before may not become a
// memory error.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_builtin_record_destructuring_11452,
           builtin_record_string_component_released_expression_form_spec_28_9) {
    auto r = runAotChecked(std::string(kLeakExprForm));
    if (asanSkipped(r)) return;  // the ASan toolchain is absent: nothing to say
    BEZEL_EXPECT_TRUE(r.ran);    // a leak is a sanitizer report: ran=false
}
