// Spec-derived regression test for issue #11099.
//
// §36.6 *`Task`-family substitutions are excluded from bare-parameter
// function slots*, §3.6 rule 2 (per-instantiation evaluation for generics),
// v0.376.
//
// THE RULE. §36.6 (spec v0.376), verbatim:
//
//   "a member whose declared type or signature contains, anywhere within a
//   parameter's declared type, a function type whose return slot is a bare
//   type parameter is inadmissible at an instantiation substituting a
//   `Task`-family type (`Task`/`Task<T>`/`OwningTask<T>`) for that parameter
//   — rejected at the instantiation under §3.6 rules 2/4's per-instantiation
//   pattern, the diagnostic naming the instantiation and the sound
//   spellings: a slot declared with a `Task`-family return (`f: () ->
//   Task<T>`, pre-substitution mint-classified) or a concrete function type,
//   or the task collection built by statement (`tasks.Add(FetchAsync(x))`)."
//
// and the rule's own carve-out, immediately after:
//
//   "Every non-mint substitution is untouched; a bare parameter in a
//   function type's parameter slots, or as a plain parameter type
//   (`Pick<T>(a: T, b: T): T` at `T = Task<int>` — a sound argument-sourced
//   lend), is outside this rule."
//
// THE DEFECT. The compiler admitted every shape the rule names:
//
//   * `Q.Make<Task<int>>(lambda() => Task.FromResult(3))` — a generic
//     METHOD's own type parameter bound to a `Task`-family type;
//   * `Q.Make(lambda() => Task.FromResult(3))` — the same, with the type
//     argument INFERRED;
//   * `new S<Task<int>>()` — a generic TYPE's own type parameter bound to a
//     `Task`-family type, where the member `Run(f: () -> T): T` is never
//     even called.
//
// MEASURED on the base (r30-c1 @ d74ba724b): all three compiled with NO
// diagnostic at any severity, and the first printed `3` and exited 0.
//
// WHERE THE RULE SITS. §3.6 rule 2 splits the two shapes: a generic
// METHOD's own parameter's use is "checked at each instantiation of the
// method, a call at explicit or inferred type arguments ... among them",
// and a generic TYPE's own parameter's use is "a requirement of the
// constructed type, checked at every site that names it whether or not the
// program reaches that member". So the two shapes are refused at two
// different sites — the call and the instantiation — and both ask ONE
// question, so both go through ONE predicate
// (`sema::taskFamilyBareParameterSlot`, sema/TaskFamilySlot.hpp).
//
// THE ROWS. Every row below is RED on the base: the base ADMITS the
// program (no diagnostic at all), so the refusal assertions fail. The
// admitting twins — the shapes §36.6's carve-out and the sound spellings
// keep — are GREEN on the base and on the fix, and are carried in the
// producer's probe directory under `corpus-candidates/` (the conformance
// corpus is where a spec-decided verdict belongs).
//
// THE FIX-FORWARD ROWS (review F2 / F3, at the end of the file) cover the
// two sites the #11099 fix did NOT reach:
//
//   * F2 — the METHOD-REFERENCE FORMATION (§3.6 rule 2: "a call at explicit
//     or inferred type arguments or a method-reference formation at its type
//     arguments (§27.6) among them"). The six call sites the fix added are
//     all `typeCall` sites, and a formation is not a call.
//
//   * F3 — the IMPORTED generic TYPE's instantiation. §3.6 rule 2 puts a
//     generic TYPE's own parameter's use "at every site that names it", and
//     the QUALIFIED spelling (`Lib.S<Task<int>>`) names it exactly as the
//     bare spelling (`S<Task<int>>`) does.
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The §36.6 refusal. The wording is the compiler's own — the diagnostic
// names the instantiation and the sound spellings, as §36.6 asks.
void expectTaskFamilySlotRefused(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is not admissible: the parameter"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "whose return slot is the bare type parameter"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§36.6"));
}

// THE ISSUE'S REPRO — a generic METHOD's own type parameter bound to a
// `Task`-family type at a parameter whose declared type is a function type
// whose return slot is that bare type parameter.
//
// The lambda is the issue's own: `lambda() => Task.FromResult(3)`.
std::string methodExplicitProgram() {
    return
        "module Conf;\n"
        "public class Q\n"
        "  public static method Make<T>(f: () -> T): T => f();\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var t := Q.Make<Task<int>>(lambda() => Task.FromResult(3));\n"
        "    Console.WriteLine(t.Result);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The same call with the type argument INFERRED — §3.6 rule 2 names "a call
// at explicit or inferred type arguments".
std::string methodInferredProgram() {
    return
        "module Conf;\n"
        "public class Q\n"
        "  public static method Make<T>(f: () -> T): T => f();\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var t := Q.Make(lambda() => Task.FromResult(3));\n"
        "    Console.WriteLine(t.Result);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The plain `Task` head — the family is "`Task`/`Task<T>`/`OwningTask<T>`"
// (§36.6).
std::string methodPlainTaskProgram() {
    return
        "module Conf;\n"
        "public class Q\n"
        "  public static method Make<T>(f: () -> T): T => f();\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var t := Q.Make<Task>(lambda() => Task.FromResult(3));\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The `OwningTask<T>` head — the family's third member.
std::string methodOwningTaskProgram() {
    return
        "module Conf;\n"
        "public class Dog\n"
        "end Dog;\n"
        "public class Q\n"
        "  public static method Make<T>(f: () -> T): T => f();\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var t := Q.Make<OwningTask<Dog>>(\n"
        "      lambda() => Task.FromOwnedResult(new Dog()));\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The generic TYPE half — the instantiation site. The member `Run` is
// called, so the leak is reachable.
std::string classCalledProgram() {
    return
        "module Conf;\n"
        "public class S<T>\n"
        "  public method Run(f: () -> T): T => f();\n"
        "end S;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var s := new S<Task<int>>();\n"
        "    using var t := s.Run(lambda() => Task.FromResult(3));\n"
        "    Console.WriteLine(t.Result);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The generic TYPE half with the member NEVER CALLED — §3.6 rule 2: "a use
// of a generic type's parameter, in any member body, accessor, constructor,
// initializer or destructor the program declares for the type, is therefore a
// requirement of the constructed type, checked at every site that names it
// whether or not the program reaches that member".
std::string classUncalledProgram() {
    return
        "module Conf;\n"
        "public class S<T>\n"
        "  public method Run(f: () -> T): T => f();\n"
        "end S;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var s := new S<Task<int>>();\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// "anywhere within a parameter's declared type" (§36.6) — the function type
// sits in a TYPE ARGUMENT of the parameter's declared type.
std::string methodNestedProgram() {
    return
        "module Conf;\n"
        "public class Q\n"
        "  public static method Make<T>(f: Array<() -> T>): T => f[0]();\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var fs := new Array<() -> Task<int>>();\n"
        "    fs.Add(lambda() => Task.FromResult(3));\n"
        "    using var t := Q.Make<Task<int>>(fs);\n"
        "    Console.WriteLine(t.Result);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// THE FORMATION (F2) — §3.6 rule 2's second site: "a method-reference
// formation at its type arguments (§27.6)". The formation names the same
// instantiation the call would, so §36.6's exclusion applies to it.
//
// §27.6's own row agrees: the formation "is read as the call with that list
// would be: the body's requirements at `T`, the constraints, the dispatched
// exclusion, §36.6's `Task`-family and exported-mint exclusions".
std::string methodFormationProgram() {
    return
        "module Conf;\n"
        "public class Q\n"
        "  public static method Make<T>(f: () -> T): T => f();\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var g: (() -> Task<int>) -> Task<int> := Q.Make<Task<int>>;\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// THE IMPORTED GENERIC TYPE (F3) — the generic TYPE half at a QUALIFIED
// spelling. The member is never called (§3.6 rule 2: the requirement is
// "checked at every site that names it whether or not the program reaches
// that member").
const char* kImportedGenericLibrary =
    "module Lib;\n"
    "public class S<T>\n"
    "  public method Run(f: () -> T): T => f();\n"
    "end S;\n";

const char* kImportedGenericEntry =
    "module App;\n"
    "import Lib;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var s := new Lib.S<Task<int>>();\n"
    "    Console.WriteLine(0);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The LOCAL type named by its OWN module's qualified name — the same
// spelling shape, on a type the importing module declares itself.
std::string localSelfQualifiedProgram() {
    return
        "module Conf;\n"
        "public class S<T>\n"
        "  public method Run(f: () -> T): T => f();\n"
        "end S;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var s := new Conf.S<Task<int>>();\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// THE ISSUE'S REPRO. §36.6: a member parameter whose declared type carries a
// function type whose return slot is a bare type parameter is inadmissible at
// an instantiation substituting a `Task`-family type for that parameter.
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_method_call_at_a_task_family_type_argument_is_refused) {
    expectTaskFamilySlotRefused(runAot(methodExplicitProgram()));
}

// The same call with the type argument INFERRED — §3.6 rule 2 names "a call
// at explicit or inferred type arguments".
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_method_call_at_an_inferred_task_family_type_argument_is_refused) {
    expectTaskFamilySlotRefused(runAot(methodInferredProgram()));
}

// The plain `Task` head — the family is "`Task`/`Task<T>`/`OwningTask<T>`"
// (§36.6).
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_method_call_at_a_plain_task_type_argument_is_refused) {
    expectTaskFamilySlotRefused(runAot(methodPlainTaskProgram()));
}

// The `OwningTask<T>` head — the family's third member.
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_method_call_at_an_owning_task_type_argument_is_refused) {
    expectTaskFamilySlotRefused(runAot(methodOwningTaskProgram()));
}

// The generic TYPE half — the instantiation site, with the member called.
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_type_instantiation_carrying_a_bare_parameter_function_slot_is_refused) {
    expectTaskFamilySlotRefused(runAot(classCalledProgram()));
}

// The generic TYPE half with the member NEVER CALLED — §3.6 rule 2's "checked
// at every site that names it whether or not the program reaches that
// member".
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_type_instantiation_is_refused_even_when_the_member_is_never_called) {
    expectTaskFamilySlotRefused(runAot(classUncalledProgram()));
}

// "anywhere within a parameter's declared type" (§36.6) — the function type
// sits in a TYPE ARGUMENT of the parameter's declared type.
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_nested_bare_parameter_function_slot_is_refused) {
    expectTaskFamilySlotRefused(runAot(methodNestedProgram()));
}

// =====================================================================
// THE FIX-FORWARD (review F2): the METHOD-REFERENCE FORMATION.
//
// §3.6 rule 2 names the formation as one of the two sites the generic
// METHOD's own parameter's use is checked at: "a use of a generic method's
// own parameter ... is checked at each instantiation of the method, a call at
// explicit or inferred type arguments or a method-reference formation at its
// type arguments (§27.6) among them".
//
// BEFORE the fix-forward, the formation was ADMITTED with no diagnostic at
// any severity — the six sites the #11099 fix added are all `typeCall`
// sites, and a formation is not a call.
// =====================================================================
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_generic_method_reference_formation_at_a_task_family_type_argument_is_refused) {
    expectTaskFamilySlotRefused(runAot(methodFormationProgram()));
}

// =====================================================================
// THE FIX-FORWARD (review F3): the IMPORTED generic TYPE's instantiation,
// named by the QUALIFIED spelling.
//
// §3.6 rule 2: a generic TYPE's own parameter's use is "a requirement of
// the constructed type, checked at every site that names it whether or not
// the program reaches that member" — and §2.2 / §2.7 rule 2 make the
// qualified spelling (`Lib.S<Task<int>>`) the SAME reference as the bare
// one (`S<Task<int>>`).
//
// BEFORE the fix-forward, the qualified spelling was ADMITTED with no
// diagnostic at any severity, while the bare spelling of the very same
// instantiation was refused: the qualified spelling never RECORDED the
// instantiation, so every per-instantiation requirement that walks the
// resolver's instantiation list was missed there.
// =====================================================================
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           an_imported_generic_type_instantiation_named_by_its_qualified_spelling_is_refused) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kImportedGenericLibrary});
    mods.push_back({"App", kImportedGenericEntry});
    expectTaskFamilySlotRefused(runAotModules(mods, "App"));
}

// The LOCAL twin of the same spelling shape — a type the module declares
// itself, named by its own module's qualified name. The same recording
// covers it, so the two spellings cannot disagree about the SAME
// instantiation.
BEZEL_TEST(task_family_bare_parameter_slot_11099,
           a_local_generic_type_instantiation_named_by_its_qualified_spelling_is_refused) {
    expectTaskFamilySlotRefused(runAot(localSelfQualifiedProgram()));
}
