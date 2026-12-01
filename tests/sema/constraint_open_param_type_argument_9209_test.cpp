// fix #9209 (spec §14.2 *A type parameter as the type argument* case 1 and
// *Interface conformance* rule 6, v0.361): a naming whose type argument is an
// OPEN type parameter SKIPPED the bound check, so an unsatisfiable naming was
// silently ADMITTED.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *A type parameter as the type
// argument*).
//   "Where a constraint's satisfaction turns on a type parameter in scope, it
//    is decided at the instantiation site (§14.1) that names the argument, by
//    the constraints of the parameters it turns on"
//   "The argument is a type parameter `P` ... the constraint is decided at
//    that site, by `P`'s own constraints. `P` satisfies the constraint
//    exactly when its constraints guarantee it at every substitution they
//    admit, as a matter of language rule — an ordinary interface's
//    conforming set is open, so an interface bound excludes only what a
//    language rule excludes."
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *Interface conformance* rule 6).
//   "T is a type parameter whose constraints guarantee conformance to I: a
//    type-bound constraint naming I or an interface extending I, or a class
//    bound naming a class that conforms to I under rule 1, directly or through
//    a `where T: U` chain."
//
// THE ISSUE'S OWN REPRO (verbatim): `Repo<B, A>` inside
// `class Wrap<A, B> where B: IEntity<A>`, where `class Repo<K, T> where T:
// IEntity<K>`. The arguments are SWAPPED, so the naming states the bound
// `A: IEntity<B>` — which `Wrap`'s own bounds do NOT imply (`Wrap` constrains
// `B`, not `A`). The naming must be REFUSED (§14.2); it was ADMITTED.
//
// WHY IT WAS ADMITTED. The naming's argument is a type parameter of the type
// whose body is being resolved, so `checkGenericConstraints` DEFERRED the
// check: the obligation was recorded and discharged against `Wrap`'s
// INSTANTIATION sites. `Wrap` is never instantiated in the repro, so the
// obligation had nothing to discharge against and the naming was never
// examined.
//
// THE FIX. The constraint is decided AT THE NAMING SITE, by the argument
// parameter's own declared constraints (§14.2 case 1 + rule 6) — the same
// question #5998 already asks for the other constraint kinds. The deferred
// obligation is then redundant: a parameter's own constraints decide the
// bound at EVERY substitution, which is strictly stronger than the
// instantiation-site discharge.
//
// ROWS.
//   Row 1 — the issue's own repro, verbatim: the naming is REFUSED, with the
//           §14.2 bound diagnostic at the naming site. RED on the base (the
//           base ADMITS the naming).
//   Row 2 — the MUST-STILL-ADMIT shape: the SAME declaration naming the
//           UNSWAPPED `Repo<A, B>`, which `Wrap`'s own bounds DO imply
//           (`B: IEntity<A>`), is ADMITTED — and it is admitted even when
//           `Wrap` IS instantiated, which the base refused for the wrong
//           reason (the deferred check reads the bound UNSUBSTITUTED and
//           reports `where T: IEntity`). RED on the base (the base refuses
//           it), GREEN with the fix.
//
// The base-green admitting shapes (the unswapped naming with `Wrap` never
// instantiated) are in the conformance corpus, not here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's own program. The naming `Repo<B, A>` is on line 11, column 25
// — the diagnostic must land there (§3.6 rule 2: the per-instantiation
// diagnostic is at the instantiation site).
const std::string kIssueRepro =
    "module M;\n"
    "public interface IEntity<K>\n"
    "  readonly property Id: K;\n"
    "end IEntity;\n"
    "public class User(id: int): IEntity<int>\n"
    "  public readonly property Id: int := id;\n"
    "end User;\n"
    "public class Repo<K, T> where T: IEntity<K>\n"
    "end Repo;\n"
    "public class Wrap<A, B> where B: IEntity<A>\n"
    "  public method Make(): Repo<B, A>? => null;\n"
    "end Wrap;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The same program, with `Wrap` INSTANTIATED — the shape the base refused
// with the unsubstituted bound (`where T: IEntity`).
const std::string kIssueReproInstantiated =
    "module M;\n"
    "public interface IEntity<K>\n"
    "  readonly property Id: K;\n"
    "end IEntity;\n"
    "public class User(id: int): IEntity<int>\n"
    "  public readonly property Id: int := id;\n"
    "end User;\n"
    "public class Repo<K, T> where T: IEntity<K>\n"
    "end Repo;\n"
    "public class Wrap<A, B> where B: IEntity<A>\n"
    "  public method Make(): Repo<B, A>? => null;\n"
    "end Wrap;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var w := new Wrap<int, User>();\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The UNSWAPPED naming — `Repo<A, B>` — which `Wrap`'s own bounds DO imply
// (`B: IEntity<A>`), with `Wrap` instantiated so the base's deferred check
// fires. The same program with `Wrap` NOT instantiated is base-green and
// lives in the conformance corpus.
const std::string kSatisfiedNaming =
    "module M;\n"
    "public interface IEntity<K>\n"
    "  readonly property Id: K;\n"
    "end IEntity;\n"
    "public class User(id: int): IEntity<int>\n"
    "  public readonly property Id: int := id;\n"
    "end User;\n"
    "public class Repo<K, T> where T: IEntity<K>\n"
    "end Repo;\n"
    "public class Wrap<A, B> where B: IEntity<A>\n"
    "  public method Make(): Repo<A, B>? => null;\n"
    "end Wrap;\n"
    "public class Program\n"
    "  public static method Main()\n"
    // 200 iterations, so the allocation this program makes is exercised under
    // the sanitizer the way a leak check must be: a leak repro that runs ONCE
    // can hide under the sanitizer's noise (lane contract §8).
    "    for var i in 0..<200 do\n"
    "      using var w := new Wrap<int, User>();\n"
    "    end for;\n"
    "    Console.WriteLine(\"ok\");\n"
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

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer: detected") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

}  // namespace

// ── Row 1 (the issue's own repro, verbatim — §14.2 case 1 + rule 6): the
// unsatisfiable naming `Repo<B, A>` is REFUSED, and the §14.2 bound
// diagnostic names the constraint AS THIS NAMING STATES IT — `IEntity<B>`,
// the bound with the inner type's own argument substituted (§14.1) — and
// lands at the naming site (line 11, column 25).
//
// RED on the base — the base ADMITS the naming (no diagnostic at all) —
// GREEN with the fix.
BEZEL_TEST(constraint_open_param_type_argument_9209,
           issue_repro_swapped_open_argument_is_refused) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `A` does not satisfy the constraint "
           "`where T: IEntity<B>` (§14.2)"));
    // The diagnostic lands AT THE NAMING SITE (§3.6 rule 2).
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":11:25: "));
}

// ── Row 1b (the same repro with `Wrap` INSTANTIATED — the shape the base
// refused for the WRONG reason): the naming is still REFUSED, and with the
// SAME diagnostic — the bound, substituted — not the base's unsubstituted
// `where T: IEntity`.
//
// RED on the base — the base refuses it with `where T: IEntity` (the bound's
// type argument dropped) — GREEN with the fix.
BEZEL_TEST(constraint_open_param_type_argument_9209,
           issue_repro_swapped_open_argument_is_refused_when_wrap_is_instantiated) {
    auto r = runAot(kIssueReproInstantiated);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `A` does not satisfy the constraint "
           "`where T: IEntity<B>` (§14.2)"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":11:25: "));
}

// ── Row 2 (the MUST-STILL-ADMIT shape — §14.2 case 1): the UNSWAPPED naming
// `Repo<A, B>`, which `Wrap`'s own bounds DO imply (`B: IEntity<A>`), is
// ADMITTED — and the program runs (200 iterations, so the allocation it
// makes is exercised under the sanitizer).
//
// RED on the base — the base refuses it ("type argument `User` does not
// satisfy the constraint `where T: IEntity`"), because the deferred check
// reads the bound UNSUBSTITUTED — GREEN with the fix.
BEZEL_TEST(constraint_open_param_type_argument_9209,
           satisfied_open_naming_is_admitted) {
    expectClean(runAot(kSatisfiedNaming), 0, "ok\n");
}
