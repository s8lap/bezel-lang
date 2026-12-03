// Spec-derived regression test for issue #10007 — `new DrainedEntry<K, V>(key,
// value)` IS REFUSED although the standard library declares the constructor
// (stdlib §4.9; language spec §17.7 / §22.5 / §22.3, v0.361).
//
// THE DECLARATION (stdlib §4.9 `OwningDictionary<K, V>`, the §4.9 code block),
// VERBATIM:
//
//     public class DrainedEntry<K, V>: IDisposable where V: class
//       public constructor(key: K, owned value: V);  // ownership of value transfers in
//       public readonly property Key: K;             // borrow / value copy of the key
//       public owned Value: V;                        // owned — DrainedEntry is a class,
//                                                     //   so it may own its Value field
//     end DrainedEntry;
//
// ⇒ The declared constructor surface of `DrainedEntry<K, V>` is exactly
// `new DrainedEntry<K, V>(key, value)` — arity 2, both parameters required —
// and the values it produces are the entry's own two components.
//
// THE DEFECT (issue #10007, reproduced on staging r30-c1):
//
//     module P;
//     public class R
//       public constructor(v: int) end constructor;
//     end R;
//     public class Program
//       public static method Main(): int
//         var e := new DrainedEntry<string, R>("a", new R(1));
//         Console.WriteLine("ok");
//         e.Dispose();
//         return 0;
//       end Main;
//     end Program;
//
// was REFUSED with
//
//     `new DrainedEntry(…)` produced no value, so it cannot initialize this
//     local. `DrainedEntry` has no user declaration, so its CONSTRUCTOR
//     surface is exactly what the standard library documents for it: … (#2974)
//
// — an OVER-REJECTION: the surface the standard library documents IS the
// `new DrainedEntry<K, V>(key, value)` call the program writes. The
// diagnostic is the #2974 gate (`Emitter::unconstructedBuiltinNewName`,
// src/codegen/LlvmBackend_Setup.cpp), which fires because `lowerNew` had NO
// arm for the type and the construction therefore produced no value.
//
// THE FIX, IN FOUR HALVES.
//
//  1. THE SURFACE. `DrainedEntry<K, V>` joins a new registry arm — the builtin
//     CLASSES whose only declared constructor takes NAMED parameters — with
//     its DECLARED ARITY (2). §17.7 then rejects every argument list that is
//     not the declared one: the parameterless form and every wrong-arity
//     form are compile errors, exactly as for an identically-shaped USER
//     class.
//
//  2. THE ARGUMENTS. The declared parameter types are the type's own TYPE
//     PARAMETERS (`key: K`, `owned value: V`), which the parameter table's
//     fixed `kinds` vocabulary cannot express. The argument types are
//     therefore checked against the CONCRETE K and V of the construction's own
//     target type, by `checkAssignable` (§5.1's arithmetic). Without that,
//     `new DrainedEntry<string, R>(5, new R(1))` would reach codegen and
//     store an `i32` into the Key's `ptr` slot — an LLVM IR-verifier abort,
//     and (had the widths matched) a SILENT field permutation.
//
//  3. THE CONSTRUCTION. `lowerNew` grows the arm that builds the entry's own
//     `{K, V}` value — the layout `lowerTypeRef` gives the type and the
//     field-read path (`e.Key` / `e.Value`) GEPs into. The arguments resolve
//     BY NAME (§22.5: stdlib §4.9 declares the parameter names `key` and
//     `value`), so `new DrainedEntry<string, R>(value := r, key := "a")` is
//     the same value as the positional spelling and NOT a silent permutation
//     of the two fields.
//
//  4. THE OWNERSHIP. `owned value: V` means the value's ownership TRANSFERS
//     IN (§22.3, §28.8): the entry's `Value` field holds the value's single
//     reference and the entry disposes it (§28.5's owned-field cascade). The
//     `key: K` parameter is a BORROW ("borrow / value copy of the key",
//     stdlib §4.9), so for a `string` key the entry holds its OWN reference on
//     it (§28.9's owner model) and gives it back at its disposal.
//
// THE OWNERSHIP OF A `string` KEY. §28.9: a `string`'s lifetime "is managed
// by the runtime without user involvement" — "how the runtime manages their
// lifecycle (reference counting, region allocation, or other) is not part of
// this specification". THIS runtime chose reference counting, and reference
// counting has to be SYMMETRIC: the construction takes a reference of its OWN
// on a `string` key (retaining it, or taking the +1 a +1-producer hands over)
// and the entry's disposal gives it back.
//
// TWO HALVES HAVE TO LAND TOGETHER, or the reference count is off by one:
//
//   * THE MINT. The construction retains a BORROW argument (a local, a
//     parameter, a field read) and TRANSFERS a +1 PRODUCER's single reference
//     into the entry — §28.9's owner model, "every owner holds its own
//     reference". The source of a borrow argument therefore KEEPS its own
//     reference and its own scope-end release.
//
//   * THE DISCHARGE. The entry's disposal releases the entry's own reference.
//
// The escape walk has to agree with the mint: a `new DrainedEntry(…)` KEY
// argument position is a CALL-BOUNDED BORROW of the source (the §31.4
// built-in-exception constructor's shape, which the walker already admits),
// not an escape — so the source's own scope-end release stays armed. Without
// that half the source's +1 is orphaned (a leak), and with a mint but no
// discharge the entry's own +1 leaks.
//
// The ownership rows below therefore use a RUNTIME-PRODUCED string (a
// concatenation), not a literal: a literal is an immortal sentinel
// (`BZ_STRING_RC_SENTINEL` — "static/literal — never freed"), so a literal
// would make the row VACUOUS (it would pass under every ownership model,
// including a broken one). The runtime-produced string is what makes the row
// able to see a missing retain, a missing discharge, or a double free.
//
// ⚠ THE ORACLE TRAP. A use-after-free ABORTS the process before
// LeakSanitizer prints its summary, so a leak assertion alone also reads as
// "clean" for a crash. Every leak row is therefore paired with a crash-oracle
// row that asserts the program RAN TO COMPLETION (`r.ran`) and printed the
// expected bytes. Every leak row goes through `runAotChecked` (which hardcodes
// `detect_leaks = true`); `runAotCheckedLenient` passes `detect_leaks = 0`, so a
// leak assertion written against it would be VACUOUS.
//
// ⚠ THE OTHER ORACLE TRAP. `runAot` fills `diagnostics` only on a REJECT, so
// "this program draws no diagnostic X" is VACUOUS on a program that compiles
// (scripts/check_vacuous_tests.py). The §28.3 auto-drop note is a WARNING on
// a COMPILING program, so it is observed through the OWNERSHIP pass
// (`parseAndCheckOwnership`), which reports warnings — not through `runAot`.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/ownership_support.hpp"  // parseAndCheckOwnership, hasAutoDropWarning
#include "test_harness.hpp"

using bezel::test::hasAutoDropWarning;
using bezel::test::JitResult;
using bezel::test::parseAndCheckOwnership;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// The issue's repro, VERBATIM.
std::string reproProgram() {
    return
        "module P;\n"
        "public class R\n"
        "  public constructor(v: int) end constructor;\n"
        "end R;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var e := new DrainedEntry<string, R>(\"a\", new R(1));\n"
        "    Console.WriteLine(\"ok\");\n"
        "    e.Dispose();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A program whose local is bound to the given construction, and which prints
// the entry's two declared components.
std::string ctorProgram(const std::string& ctor) {
    return
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := " + ctor + ";\n"
        "    Console.WriteLine(e.Key);\n"
        "    Console.WriteLine(e.Value.V);\n"
        "    e.Dispose();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// An ERROR-severity diagnostic whose message carries `needle`.
bool hasError(const std::string& program, const char* needle) {
    JitResult r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The §17.7 closed-constructor-surface shape for a builtin whose only
// declared constructor takes NAMED parameters: an argument list that does not
// match the declared arity is refused with the §17.7 diagnostic. NOT
// `hasErrors()`: `runAot` reports a runtime SIGSEGV as an Error too, and the
// rule's own text is what distinguishes the rejection from a crash.
bool rejectsWrongArity(const std::string& program) {
    return hasError(program, "is not a declared constructor of") &&
           hasError(program, "\xC2\xA7""17.7");
}

// A LEAK-oracle row: strict LSan armed, and the program must run clean.
// `expected` lists the substrings the program's output must carry — one per
// line the program prints (`Console.WriteLine` terminates each with a newline,
// so the two outputs are NOT one contiguous substring).
void expectNoLeak(const std::string& program,
                  std::initializer_list<const char*> expected) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    for (const char* e : expected)
        BEZEL_EXPECT_TRUE(r.stdoutText.find(e) != std::string::npos);
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("byte(s) leaked") == std::string::npos);
}

// A CRASH-oracle row: the program must RUN TO COMPLETION, print `expected`,
// and exit 0. A leak row alone cannot prove the absence of a use-after-free
// (a UAF aborts before LSan prints its summary, so it reads as 0 leaked).
void expectRunsClean(const std::string& program,
                     std::initializer_list<const char*> expected) {
    JitResult r = runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    for (const char* e : expected)
        BEZEL_EXPECT_TRUE(r.stdoutText.find(e) != std::string::npos);
}

// A runtime-produced string, NOT a literal: a literal is an immortal sentinel
// (`BZ_STRING_RC_SENTINEL`), so a literal could not tell a balanced reference
// count from an unbalanced one.
std::string producedKey() { return "\"ab\" + \"c\""; }

}  // namespace

// ── THE REPRO ───────────────────────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           the_repro_constructs_and_disposes_the_entry_spec_17_7_stdlib_4_9) {
    JitResult r = runAot(reproProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // The over-rejection is GONE: on the pre-fix build the #2974 gate
    // REJECTED this program ("`new DrainedEntry(…)` produced no value, so
    // it cannot initialize this local"), so `hasErrors()` is the assertion
    // that is RED there and GREEN here.
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ok") != std::string::npos);
}

// ── FIELD READS ─────────────────────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           the_two_declared_components_are_readable_spec_17_7_stdlib_4_9) {
    // stdlib §4.9 declares a readonly `Key: K` property and an owned
    // `Value: V` field. The Key is component 0 and the Value is component 1
    // of the entry's `{K, V}` layout — the layout `lowerTypeRef` gives the
    // type and the field-read path GEPs into.
    JitResult r = runAot(ctorProgram(
        "new DrainedEntry<string, R>(\"ab\", new R(5))"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ab") != std::string::npos);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("5") != std::string::npos);
}

BEZEL_TEST(drained_entry_ctor_10007,
           the_named_argument_spelling_is_the_same_value_spec_22_5) {
    // §22.5 + stdlib §4.9: the declared parameter names are `key` and
    // `value`, so `value := …, key := …` is the same value as the positional
    // spelling — and NOT a silent permutation of the two components (the
    // permuted build would store the `R*` into the Key slot and the string
    // into the Value slot, and reading `e.Value.V` would dereference the
    // string pointer as an object header).
    JitResult r = runAot(ctorProgram(
        "new DrainedEntry<string, R>(value := new R(5), key := \"ab\")"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ab") != std::string::npos);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("5") != std::string::npos);
}

BEZEL_TEST(drained_entry_ctor_10007,
           an_int_key_and_a_class_key_are_both_admitted_spec_17_7) {
    // The declared parameter type is `K` — the type's own type parameter — so
    // every instantiation's K is admitted at the key position. An `int` key
    // (a value type) and a class key (a borrow) are the two shapes the
    // stdlib's own `Drain()` yields.
    {
        JitResult r = runAot(ctorProgram(
            "new DrainedEntry<int, R>(7, new R(5))"));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("7") != std::string::npos);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("5") != std::string::npos);
    }
    {
        // A CLASS key: the key is a BORROW ("borrow / value copy of the key",
        // stdlib §4.9), so the key object keeps its own owner.
        std::string program =
            "module M;\n"
            "public class R\n"
            "  public V: int;\n"
            "  public constructor(v: int) V := v; end constructor;\n"
            "end R;\n"
            "public class C\n"
            "  public static method Main(): int\n"
            "    var k := new R(3);\n"
            "    var e := new DrainedEntry<R, R>(k, new R(5));\n"
            "    Console.WriteLine(e.Key.V);\n"
            "    Console.WriteLine(e.Value.V);\n"
            "    e.Dispose();\n"
            "    return 0;\n"
            "  end Main;\n"
            "end C;\n";
        JitResult r = runAot(program);
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("3") != std::string::npos);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("5") != std::string::npos);
    }
}

// ── THE OWNERSHIP OF THE VALUE (`owned value: V`) ───────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           the_value_argument_is_an_owned_sink_spec_22_3_spec_28_8) {
    // stdlib §4.9 declares `owned value: V` — "ownership of value transfers
    // in". §22.3: passing a named owned binding to an `owned` parameter
    // transfers ownership and leaves it moved-from, and the call site must
    // announce it with `move`. So the value argument is an owned SINK: the
    // entry takes the value's ownership, and the entry's disposal discharges
    // it (§28.5's owned-field cascade).
    //
    // The needle is the §22.3 rule's own sentence, so the row cannot pass on
    // some other rule's diagnostic.
    BEZEL_EXPECT_TRUE(hasError(
        "module M;\n"
        "public class R\n"
        "  public constructor(v: int) end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var r := new R(1);\n"
        "    var e := new DrainedEntry<string, R>(\"a\", r);\n"
        "    e.Dispose();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "this call consumes `r`"));
}

BEZEL_TEST(drained_entry_ctor_10007,
           the_moved_value_is_disposed_exactly_once_spec_28_3_spec_28_5) {
    // The `move` spelling: the value's ownership transfers into the entry and
    // the source binding is left moved-from. The entry's disposal disposes the
    // value ONCE — a double free would abort under ASan, and a missing
    // disposal would leak. The program's own destructor prints, so the row
    // also pins THAT the value was disposed (and disposed once).
    std::string program =
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor Console.WriteLine(\"disposed\"); end destructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var r := new R(5);\n"
        "    var e := new DrainedEntry<string, R>(\"a\", move r);\n"
        "    Console.WriteLine(e.Value.V);\n"
        "    e.Dispose();\n"
        "    Console.WriteLine(\"after\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectNoLeak(program, {"5", "disposed", "after"});
    // The CRASH oracle on the same program — a leak row alone cannot prove
    // the absence of a use-after-free or a double free.
    expectRunsClean(program, {"5", "disposed", "after"});
}

// ── OWNERSHIP OF A `string` KEY ─────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           a_runtime_produced_string_key_leaks_nothing_spec_28_9) {
    // 200 iterations of the construction, each with a RUNTIME-PRODUCED string
    // key and a fresh class value: the reference counts have to balance
    // exactly (the construction's retain, the producer's discharge, and the
    // entry's disposal), or this leaks.
    std::string program =
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var e := new DrainedEntry<string, R>(" + producedKey() +
        ", new R(i));\n"
        "      Console.WriteLine(e.Key);\n"
        "      Console.WriteLine(e.Value.V);\n"
        "      e.Dispose();\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectNoLeak(program, {"abc"});
    // The CRASH oracle on the same program — a leak row alone cannot prove
    // the absence of a use-after-free or a double free.
    expectRunsClean(program, {"abc"});
}

BEZEL_TEST(drained_entry_ctor_10007,
           a_string_key_from_a_local_leaks_nothing_spec_28_9) {
    // The same construction, but the key comes from a NAMED local that owns
    // its own reference. The construction must take a reference of its own (a
    // retain) rather than consuming the local's, and the local must keep its
    // own scope-end release — the two halves of §28.9's owner model. If the
    // construction consumed the local's reference instead, the local's own
    // release would drive the count negative; if the escape walk treated the
    // argument position as an escape, the local's release would be dropped
    // and its reference orphaned (a leak).
    std::string program =
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var k := " + producedKey() + ";\n"
        "      var e := new DrainedEntry<string, R>(k, new R(i));\n"
        "      Console.WriteLine(e.Key);\n"
        "      e.Dispose();\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectNoLeak(program, {"abc"});
    expectRunsClean(program, {"abc"});
}

// ── THE ENTRY IS AN OWNED VALUE (§28.3) ─────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           the_construction_is_an_owned_value_spec_28_3_spec_8_7) {
    // stdlib §4.9 declares `DrainedEntry<K, V>` a CLASS with an `owned Value:
    // V` field and an `IDisposable` conformance, so a construction of it
    // carries a disposal obligation (§28.3) — unlike a record, which is a
    // value type with nothing to dispose (§9.7). The §28.3 auto-drop note is
    // a WARNING on a COMPILING program, so it is read through the OWNERSHIP
    // pass — `runAot` fills its diagnostics only on a reject, which would
    // make the assertion vacuous.
    auto r = parseAndCheckOwnership(
        "module M;\n"
        "public class R\n"
        "  public constructor(v: int) end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := new DrainedEntry<string, R>(\"a\", new R(1));\n"
        "    Console.WriteLine(e.Key);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasAutoDropWarning(r, "e"));
}

// ── THE ENTRY IN A COLLECTION ───────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           the_entry_reads_back_out_of_a_collection_spec_17_7) {
    // The constructed entry is an ordinary VALUE, so it can be stored in a
    // collection and read back out of it. The holder form is the one the
    // §15.4 fresh-store rule itself names ("bind the source to a named holder
    // first — `using var t := …;`, then store `t`"): the fresh-temporary
    // spelling is refused for a borrowing-family collection (the same refusal
    // the user-class twin gets), because the argument would die at the end of
    // its statement while the slot keeps a reference to it.
    std::string program =
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    using var e := new DrainedEntry<string, R>(\"ab\", new R(5));\n"
        "    var list: Array<DrainedEntry<string, R>> := [];\n"
        "    list.Add(e);\n"
        "    Console.WriteLine(list[0].Key);\n"
        "    Console.WriteLine(list[0].Value.V);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectNoLeak(program, {"ab", "5"});
    expectRunsClean(program, {"ab", "5"});
}

// ── THE WRONG ARITY IS STILL REJECTED ───────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           the_wrong_arity_is_rejected_spec_17_7_stdlib_4_9) {
    // §17.7: "the constructor surface is exactly what that document declares
    // — `new T(...)` resolves only against a declared constructor, never
    // against a compiler-supplied fallback." stdlib §4.9 declares exactly TWO
    // parameters, so the parameterless form and every other arity are
    // compile errors — exactly as for an identically-shaped user class.
    BEZEL_EXPECT_TRUE(rejectsWrongArity(
        ctorProgram("new DrainedEntry<string, R>()")));
    BEZEL_EXPECT_TRUE(rejectsWrongArity(
        ctorProgram("new DrainedEntry<string, R>(\"ab\")")));
    BEZEL_EXPECT_TRUE(rejectsWrongArity(
        ctorProgram("new DrainedEntry<string, R>(\"ab\", new R(5), new R(6))")));
}

BEZEL_TEST(drained_entry_ctor_10007,
           the_declared_arity_is_admitted_spec_17_7_stdlib_4_9) {
    // The positive control for the row above: the DECLARED arity is admitted,
    // so the rejection above is the arity rule and not a blanket refusal.
    JitResult r = runAot(
        ctorProgram("new DrainedEntry<string, R>(\"ab\", new R(5))"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(rejectsWrongArity(
        ctorProgram("new DrainedEntry<string, R>(\"ab\", new R(5))")));
}

// ── THE ARGUMENT TYPES ──────────────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10007,
           an_argument_of_the_wrong_type_is_rejected_spec_5_1) {
    // The parameter types are the type's own TYPE PARAMETERS (`key: K`,
    // `owned value: V`), so the argument types are checked against the
    // CONCRETE K and V of this construction's target type. Without that check
    // the `5` would be stored into the Key's `ptr` slot — an LLVM
    // IR-verifier abort. The needle is the check's own `what` — "argument to
    // `DrainedEntry` constructor" — so the row cannot pass on some other
    // rule's diagnostic.
    BEZEL_EXPECT_TRUE(hasError(
        ctorProgram("new DrainedEntry<string, R>(5, new R(1))"),
        "DrainedEntry` constructor"));
    BEZEL_EXPECT_TRUE(hasError(
        ctorProgram("new DrainedEntry<string, R>(5, new R(1))"),
        "\xC2\xA7""5.1"));
}
