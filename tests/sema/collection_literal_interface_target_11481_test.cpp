// fix #11481 — a collection literal at an INTERFACE-typed formal is refused
// wherever an argument reaches a constructor (spec §15.4 *Collection
// literals*, §2.8.3 rule 4, §22.5, §22.10, v0.377).
//
// WHAT THE SPEC REQUIRES. §15.4's target list is POSITIVE and CLOSED:
//
//   "The target types that admit collection literals are: Inline arrays
//    `[N]T`, `[N]T?`, `[N owned]T`, `[N owned]T?` … `Array<T>`
//    (heap-borrowing) and `OwningArray<T>` (heap-owning); `Set<T>` and
//    `OwningSet<T>` (sets); `LinkedList<T>` and `OwningLinkedList<T>` …
//    `Dictionary<K, V>` and `OwningDictionary<K, V>` … Any class that is a
//    sequence-literal target under §15.4.1 …"
//
// An interface is not on that list: a collection literal has no standalone
// type, so it has nothing to materialise into at an interface-typed formal.
// §15.4 also says where the target comes from — "the parameter type of a
// method call" — so the question is asked at EVERY position where an
// argument is bound to a formal.
//
// §2.8.3 rule 4 closes the cross-module half: "the program types the same
// way whichever artifact declared the type". So the imported constructor and
// the one-module constructor must give the SAME answer for the same
// program.
//
// THE DEFECT. The §15.4 target check was a block INSIDE
// `checkArgsAgainstParams` — the one-module method-call and one-module
// constructor-call path — so it ran only where that function ran. Every other
// route by which an argument reaches a formal admitted the literal:
//
//   * an IMPORTED constructor: the call was lowered, the imported
//     constructor's body never ran, and every field it assigns kept its
//     default — a SILENTLY WRONG value (the issue's repro: the literal's
//     three elements read 0);
//   * a PRIMARY constructor (`class C(x: IEnumerable<int>)`): the program
//     SEGFAULTED at the first read of the parameter;
//   * a `base(...)` chain into a primary, and the inheritance clause —
//     §22.10's two spellings of the base call: the program compiled, ran,
//     and the base's parameter held a value no literal could have produced;
//   * the inheritance clause binding an EXPLICIT base constructor: codegen
//     could not lower the argument and said so with an `internal:` note
//     ("internal: lowerExpr returned null for positional base-constructor
//     argument — #1386") instead of the §15.4 refusal.
//
// THE FIX. The check is ONE body — `checkCollectionLiteralArgTarget` — asked
// by every site that binds an argument to a formal, with the formal's own
// type. No second copy of the rule, and no list of type names: the target
// question is answered by the shared predicates (§15.4's closed list, the
// literal's form, the empty-literal carve-out).
//
// ORACLE. `runAot` / `runAotModules`. Each reject row asserts the rejection
// AND the diagnostic's own wording — so a row cannot pass on an unrelated
// rejection — and that the rejection was a COMPILE-time reject with a real
// location (never a crash, a timeout or a sanitizer report). The two
// admitting twins (a CONCRETE collection target at the same positions) are
// the suite's NAMED BOUNDARY CONTROLS: they are green on the base and on the
// fix, and they assert a distinctive NON-ZERO value, so "everything returned
// 0" cannot pass them.
//
// Cite: spec §15.4 (a collection literal's target types; the target comes from
// "the parameter type of a method call"), §2.8.3 rule 4 (the program types
// the same way whichever artifact declared the type), §22.5 (every
// construction site reaches the binding through the same binding), §22.10
// (primary constructors; the inheritance clause replaces an explicit
// `base(...)` call), v0.377. Related: #1174 (the one-module call-argument
// refusal this fix shares out), #2914 (§15.4's closed list), #11458 / #11436
// (one conversion of an argument to `IEnumerable<T>`, asked by every call
// path — the sibling of this fix).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// §15.4's refusal, in the compiler's own wording: the literal, the target
// type it cannot have, and the §15.4 authority.
constexpr const char* kCollectionLiteralCannotTarget =
    "a collection literal `[...]` cannot target";

// True when the program was REFUSED AT COMPILE TIME with a real location and
// one Error diagnostic carries §15.4's refusal, naming `spelledTarget`.
bool refusedByRule15_4(const JitResult& r, const std::string& spelledTarget) {
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find(kCollectionLiteralCannotTarget) !=
                std::string::npos &&
            d.message.find("`" + spelledTarget + "`") != std::string::npos &&
            d.message.find("§15.4") != std::string::npos)
            return true;
    }
    return false;
}

// A one-module program: `decls` is the type surface, `body` the statements
// of `Main`.
JitResult oneModule(const std::string& decls, const std::string& body) {
    return runAot("module M; import System; import System.Collections; " +
                  decls +
                  " public class Program "
                  "  public static method Main(): int "
                  "    " + body +
                  "    return 0; "
                  "  end Main; "
                  "end Program; ");
}

// The library module `OLib` and the program module `M` that constructs from
// it.
std::vector<ModuleSource> pair(const std::string& library,
                                const std::string& statement) {
    return {{"OLib", library},
            {"M",
             "module M; import System; import System.Collections; import OLib; "
             "public class Program "
             "  public static method Main(): int "
             "    " + statement +
                 "    return 0; "
             "  end Main; "
             "end Program; "}};
}

}  // namespace

// =====================================================================
// RED WITHOUT THE FIX — the positions that admitted the literal.
// =====================================================================

// The issue's own shape, one module: a PRIMARY constructor whose parameter is
// `IEnumerable<int>`. Pre-fix the literal was admitted with NO diagnostic and
// the program SEGFAULTED (exit 139) at the first read of the parameter.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           local_primary_ctor_refused_spec_15_4) {
    const auto r = oneModule(
        "public class C(x: IEnumerable<int>) "
        "  public method Count(): int "
        "    var t := 0; "
        "    for var q in x do t := t + q; end for; "
        "    return t; "
        "  end Count; "
        "end C; ",
        "using var c := new C([1, 2, 3]); Console.WriteLine(c.Count());");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// The issue's own repro: an IMPORTED constructor whose parameter is
// `IEnumerable<int>`. Pre-fix the call was lowered, the imported
// constructor's body never ran, and the program printed 0 where 6 is
// correct — a silently wrong value behind one `internal:` warning.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_explicit_ctor_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class C "
             "  public N: int := 0; "
             "  public constructor(x: IEnumerable<int>) "
             "    var t := 0; "
             "    for var q in x do t := t + q; end for; "
             "    N := t; "
             "  end constructor; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(c.N);"),
        "M");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// The IMPORTED PRIMARY constructor: pre-fix the literal was admitted and the
// program SEGFAULTED.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_primary_ctor_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class C(x: IEnumerable<int>) "
             "  public method Count(): int "
             "    var t := 0; "
             "    for var q in x do t := t + q; end for; "
             "    return t; "
             "  end Count; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(c.Count());"),
        "M");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// A `base(...)` chain into a base whose PRIMARY parameter is
// `IEnumerable<int>`: pre-fix the chain was accepted, the program ran, and
// the base's parameter held a value no literal could have produced.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           base_chain_into_primary_refused_spec_15_4) {
    const auto r = oneModule(
        "public class B(x: IEnumerable<int>) end B; "
        "public class D: B "
        "  public constructor(y: int) base([1, 2]); end constructor; "
        "end D; ",
        "using var d := new D(7); Console.WriteLine(\"built\");");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// The INHERITANCE CLAUSE — §22.10's other spelling of the base call:
// `class D(a: int): B([1, 2])`. Pre-fix the clause was accepted, the program
// ran, and the base's parameter held a value no literal could have produced.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           inheritance_clause_into_primary_refused_spec_15_4) {
    const auto r = oneModule(
        "public class B(x: IEnumerable<int>) end B; "
        "public class D(a: int): B([1, 2]) end D; ",
        "using var d := new D(7); Console.WriteLine(\"built\");");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// The INHERITANCE CLAUSE binding an EXPLICIT base constructor: pre-fix the
// clause was accepted and codegen could not lower the argument, so the
// compiler said so with an `internal:` note instead of the §15.4 refusal.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           inheritance_clause_into_explicit_ctor_refused_spec_15_4) {
    const auto r = oneModule(
        "public class B "
        "  public constructor(x: IEnumerable<int>) end constructor; "
        "end B; "
        "public class D(a: int): B([1, 2]) end D; ",
        "using var d := new D(7); Console.WriteLine(\"built\");");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// A `this(...)` chain into the class's own PRIMARY parameter list: pre-fix
// the literal was admitted (the chain's per-slot check asked §5.1 but not
// §15.4).
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           this_chain_into_primary_refused_spec_15_4) {
    const auto r = oneModule(
        "public class C(x: IEnumerable<int>) "
        "  public constructor(y: int) this([1, 2]); end constructor; "
        "end C; ",
        "using var c := new C(7); Console.WriteLine(\"built\");");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// An IMPORTED class with BOTH a primary constructor and an explicit one: the
// two are ranked (§22.6, #11104) and neither takes the literal, so the refusal
// is the one that the same class gets in one module. Pre-fix the literal was
// admitted.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_class_with_primary_and_explicit_ctor_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class C(a: int) "
             "  public N: int := 0; "
             "  public constructor(x: IEnumerable<int>) "
             "    this(0); "
             "    N := -1; "
             "  end constructor; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(c.N);"),
        "M");
    BEZEL_EXPECT_EQ(r.ran, false);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no overload of `new C` is applicable"));
}

// A USER-declared interface at an IMPORTED constructor's parameter: pre-fix
// the literal was admitted and the imported constructor's body never ran.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_user_interface_ctor_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; "
             "public interface IMy method M(): int; end IMy; "
             "public class C "
             "  public constructor(x: IMy) end constructor; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(\"built\");"),
        "M");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IMy"));
}

// A NULLABLE interface at an IMPORTED constructor's parameter: pre-fix the
// literal was admitted.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_nullable_interface_ctor_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class C "
             "  public constructor(x: IEnumerable<int>?) end constructor; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(\"built\");"),
        "M");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// An IReadOnly interface at an IMPORTED constructor's parameter: pre-fix the
// literal was admitted.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_readonly_list_ctor_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class C "
             "  public constructor(x: IReadOnlyList<int>) end constructor; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(\"built\");"),
        "M");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IReadOnlyList"));
}

// A GENERIC imported constructor whose parameter is the class's own type
// parameter, the type argument bound to an interface at the call site.
BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_generic_ctor_bound_to_interface_refused_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class Box<T> "
             "  public constructor(x: T) end constructor; "
             "end Box; ",
             "using var b := new OLib.Box<IEnumerable<int>>([1, 2, 3]); "
             "Console.WriteLine(\"built\");"),
        "M");
    BEZEL_EXPECT_TRUE(refusedByRule15_4(r, "IEnumerable"));
}

// =====================================================================
// THE TWO NAMED BOUNDARY CONTROLS — a CONCRETE collection target at the
// same positions stays admitted and gives the SAME value.
//
// They are green on the base and on the fix, and they are red under the two
// wrong fixes the commit body names: a fix that rejects the primary /
// imported constructor path wholesale, and a fix that rejects a legal
// collection literal at a concrete collection target.
// =====================================================================

BEZEL_TEST(sema_collection_literal_interface_target_11481,
           local_primary_ctor_concrete_target_accepted_spec_15_4) {
    const auto r = oneModule(
        "public class C(x: Array<int>) "
        "  public method Count(): int "
        "    var t := 0; "
        "    for var q in x do t := t + q; end for; "
        "    return t; "
        "  end Count; "
        "end C; ",
        "using var c := new C([1, 2, 3]); Console.WriteLine(c.Count());");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("6") != std::string::npos);
}

BEZEL_TEST(sema_collection_literal_interface_target_11481,
           imported_ctor_concrete_target_accepted_spec_15_4) {
    const auto r = runAotModules(
        pair("module OLib; import System; import System.Collections; "
             "public class C "
             "  public N: int := 0; "
             "  public constructor(x: Array<int>) "
             "    var t := 0; "
             "    for var q in x do t := t + q; end for; "
             "    N := t; "
             "  end constructor; "
             "end C; ",
             "using var c := new OLib.C([1, 2, 3]); Console.WriteLine(c.N);"),
        "M");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("6") != std::string::npos);
}

