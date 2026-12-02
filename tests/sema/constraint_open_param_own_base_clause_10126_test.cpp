// fix #10126 (spec §14.2 *A type parameter as the type argument* case 1 and
// *Interface conformance* rule 6, v0.361): in a type's OWN base clause, a
// naming whose type argument is a CONSTRAINED type parameter was not checked
// against the named generic's bound — the check was deferred to the enclosing
// type's instantiation sites, and an enclosing type that is never instantiated
// discharged it against nothing.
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
//   case 1: "a field `C<W>` in `class Box<W>`" — "rejected in an unconstrained
//    `class Box<W>`"
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *Interface conformance* rule 6).
//   "T is a type parameter whose constraints guarantee conformance to I: a
//    type-bound constraint naming I or an interface extending I, or a class
//    bound naming a class that conforms to I under rule 1, directly or through
//    a `where T: U` chain."
//
// THE ISSUE'S OWN REPRO (verbatim). The naming `Base<W>` is in the type's OWN
// base clause, so the constraint it states is decided THERE, by `W`'s own
// declared constraints:
//
//     module M;
//     interface IFoo method F(); end IFoo;
//     interface IBar method B(); end IBar;
//     class Base<T> where T: IFoo end Base;
//     class Box<W> : Base<W> where W: IBar end Box;   // Box never instantiated
//
// `Base<W>` states the bound `W: IFoo`. `W`'s own declared constraint is
// `IBar`, and `IBar` neither names `IFoo` nor extends it — so by rule 6 it
// does NOT guarantee the bound, and the naming must be REFUSED at the naming.
// The base ADMITTED the program with no diagnostic at all: the #10046 safety
// valve deferred every naming of this shape whose argument parameter carried
// a type constraint, so the naming was never examined, and the deferred
// obligation had nothing to discharge against (`Box` is never instantiated).
//
// THE FIX. The parameter's OWN declared constraints ARE readable while the
// header resolves (they are carried on the parameter SYMBOL), so the site
// decision runs for this shape too. The ONE thing that has no answer at the
// site is a guarantee question that needs the ENCLOSING declaration's own
// base list — §11.2 records each base clause as it is resolved, so while
// that declaration's header resolves, the clause being resolved is not in
// its list yet. That shape is answered as "cannot be told here" (the
// guarantee walk reports INDETERMINATE) and left to the deferred path, which
// is what keeps `IRich2359<T>: IBase2359<T> where T: IRich2359<T>` — the
// shape `tests/module/xmod_static_operator_2359_test.cpp` pins — admitted.
//
// ROWS.
//   Row 1 — the issue's literal repro: the naming `Base<W>` is REFUSED at the
//           naming site with EXACTLY ONE §14.2 bound diagnostic. RED on the
//           base — the base ADMITS the program, so no diagnostic is emitted
//           at all.
//   Row 2 — the same shape on an INTERFACE (`interface IRich<T> : IBase<T>
//           where T: IBar`), which the issue names as the second form: also
//           REFUSED at the naming site. RED on the base.
//   Row 3 — the FORWARD-DECLARED bound: the argument parameter's own bound
//           names a class declared LATER in the module. ADMITTED.
//   Row 4 — the same, with an INTERFACE bound declared later. ADMITTED.
//   Row 5 — the same, on an INTERFACE's own base clause (`IRich<T> :
//           IBase<T> where T: IMid<T>`, with `IMid` declared later).
//           ADMITTED.
//
// THE FORWARD-DECLARED SHAPES (rows 3-5). Module-level forward references
// are LEGAL — only LOCAL types forbid them (spec v0.361, the forward-reference
// rule) — so a bound may name a type declared later in the module:
//
//     module M;
//     interface IFoo method F(); end IFoo;
//     class Base<T> where T: IFoo end Base;
//     class Box<W> : Base<W> where W: Mid end Box;
//     abstract class Mid : IFoo end Mid;      ← declared AFTER `Box`
//
// `Mid : IFoo`, so `Mid` conforms to `IFoo` (§14.2 *Interface conformance*
// rule 1), so `W: Mid` GUARANTEES `W: IFoo` — the naming `Base<W>` is legal,
// and the same program with `Mid` declared BEFORE `Box` is admitted. The
// refusal of the forward-declared form is therefore an OVER-REJECTION: the
// guarantee walk met `Mid` — whose own base list is not resolved yet when
// `Box`'s header resolves — and answered "no" instead of "cannot be told
// here". The fix answers "cannot be told here" (INDETERMINATE) whenever the
// walk meets a declaration whose base list is not resolved yet, so the
// question is left to the deferred path and the legal program is admitted.
//
// Rows 3-5 are RED on the intermediate commit that answered "no" there (the
// first attempt at this fix) and GREEN on the fix: they pin the ADMITTED
// verdict of a legal program, which the first attempt refused.
//
// NO LEAK LOOP. Rows 1-2 are REFUSED at compile time, so they never run and
// allocate nothing at runtime — the 200-iteration leak loop the neighbouring
// runtime rows use has nothing to observe here, and a refusal does not leak.
// What IS checked instead is that the sanitizer leg did not fire: a refusal's
// diagnostics must carry no AddressSanitizer report and no LeakSanitizer
// summary.
//
// The admitting twin — the SAME declaration with `where W: IFoo`, which `W`'s
// own constraint DOES guarantee — is green on the base and lives in the
// conformance corpus, not here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's literal repro (#10126), with a `Program`/`Main` appended so
// that the BASE — which ADMITS the program — compiles AND RUNS it. Without
// that the base would fail the row for the wrong reason (a link error
// instead of a missing diagnostic), and the row would pin nothing.
//
// The naming `Base<W>` is on line 10, column 23 — the diagnostic must land
// there.
const std::string kIssueRepro =
    "module M;\n"
    "public interface IFoo\n"
    "  method F();\n"
    "end IFoo;\n"
    "public interface IBar\n"
    "  method B();\n"
    "end IBar;\n"
    "public class Base<T> where T: IFoo\n"
    "end Base;\n"
    "public class Box<W> : Base<W> where W: IBar\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape on an INTERFACE (the issue's second form). `IBase<T>` states
// the bound `T: IBase<T>`; `IRich`'s own parameter `T` declares `IBar`,
// which does not guarantee it — so the naming `IBase<T>` is refused at the
// naming site.
//
// The naming `IBase<T>` is on line 7, column 29.
const std::string kInterfaceRepro =
    "module M;\n"
    "public interface IBase<T> where T: IBase<T>\n"
    "end IBase;\n"
    "public interface IBar\n"
    "  method B();\n"
    "end IBar;\n"
    "public interface IRich<T> : IBase<T> where T: IBar\n"
    "end IRich;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The FORWARD-DECLARED bound (row 3): the argument parameter's own bound
// names a CLASS declared LATER in the module. `Mid : IFoo`, so `Mid`
// conforms to `IFoo` and `W: Mid` guarantees `W: IFoo` — the naming
// `Base<W>` is legal and the program is ADMITTED.
//
// Module-level forward references are legal (only LOCAL types forbid them),
// so the DECLARATION ORDER is not what decides this program.
const std::string kForwardDeclaredClassBound =
    "module M;\n"
    "public interface IFoo\n"
    "  method F();\n"
    "end IFoo;\n"
    "public class Base<T> where T: IFoo\n"
    "end Base;\n"
    "public class Box<W> : Base<W> where W: Mid\n"
    "end Box;\n"
    "public abstract class Mid : IFoo\n"
    "end Mid;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same, with an INTERFACE bound declared later (row 4): `IExt : IFoo`,
// so `W: IExt` guarantees `W: IFoo` through the extension chain (§14.2
// *Interface conformance* rule 6 — "an interface extending I").
const std::string kForwardDeclaredInterfaceBound =
    "module M;\n"
    "public interface IFoo\n"
    "  method F();\n"
    "end IFoo;\n"
    "public interface IB<T> where T: IFoo\n"
    "end IB;\n"
    "public class Box<W> : IB<W> where W: IExt\n"
    "end Box;\n"
    "public interface IExt : IFoo\n"
    "  method G();\n"
    "end IExt;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same, on an INTERFACE's own base clause (row 5): the naming
// `IBase<T>` inside `IRich<T>` states the bound `T: IBase<T>`, and `IRich`'s
// own parameter `T` declares `IMid<T>` — a type declared LATER in the
// module. `IMid<T> : IBase<T>`, so the guarantee holds, and the program is
// ADMITTED.
const std::string kForwardDeclaredInterfaceBoundInBase =
    "module M;\n"
    "public interface IBase<T> where T: IBase<T>\n"
    "end IBase;\n"
    "public interface IRich<T> : IBase<T> where T: IMid<T>\n"
    "end IRich;\n"
    "public interface IMid<T> : IBase<T> where T: IMid<T>\n"
    "end IMid;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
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

// A compile-time refusal must not have fired the sanitizer: the refusal is a
// compile error, so there is no runtime to leak, and an ASan/LSan report in
// the diagnostics would mean the toolchain failed rather than the program
// being rejected. A toolchain SKIP is a failure too, not a pass.
void expectCleanRefusal(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer: detected") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

// An ADMITTED program must COMPILE, RUN and print — and a toolchain SKIP is a
// failure, not a pass: a skip means the row proved nothing (see
// `checkedToolchainSkipped` — the skip must be LOUD).
void expectAdmittedAndRan(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors() == false);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText == "ok\n");
}

}  // namespace

// ── Row 1 (the issue's own repro, verbatim — §14.2 case 1 + rule 6): in the
// type's OWN base clause, the naming `Base<W>` states the bound `W: IFoo`,
// which `W`'s own `IBar` does not guarantee, so the naming is REFUSED there.
//
// RED on the base — the base ADMITS the program (no diagnostic at all) —
// GREEN with the fix.
BEZEL_TEST(constraint_open_param_own_base_clause_10126,
           own_base_clause_naming_over_constrained_param_is_refused) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    // The diagnostic names the ARGUMENT (`W`), the CONSTRAINT (`where T:
    // IFoo`) and the PARAMETER (`T`).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `W` does not satisfy the constraint "
           "`where T: IFoo` (§14.2)"));
    // EXACTLY ONE diagnostic: the deferred path must not add a second one.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    // ... and it lands AT THE NAMING `Base<W>` (line 10, column 23).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    // The program never ran, so it produced no output.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    expectCleanRefusal(r);
}

// ── Row 2 (the issue's second form — the same shape on an INTERFACE): the
// naming `IBase<T>` states the bound `T: IBase<T>`, which `IRich`'s own
// parameter constraint `IBar` does not guarantee, so the naming is REFUSED at
// the naming site.
//
// RED on the base — the base ADMITS the program — GREEN with the fix.
BEZEL_TEST(constraint_open_param_own_base_clause_10126,
           own_base_clause_naming_on_an_interface_is_refused) {
    auto r = runAot(kInterfaceRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `T` does not satisfy the constraint "
           "`where T: IBase<T>` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    // ... and it lands AT THE NAMING `IBase<T>` (line 7, column 29).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":7:29: "));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    expectCleanRefusal(r);
}

// ── Row 3 (the FORWARD-DECLARED bound — a CLASS declared later in the
// module): the argument parameter's own bound names `Mid`, which is declared
// AFTER `Box`. `Mid : IFoo`, so `Mid` conforms to `IFoo` and `W: Mid`
// GUARANTEES the bound `W: IFoo` that the naming `Base<W>` states — the
// program is legal and is ADMITTED. The same program with `Mid` declared
// BEFORE `Box` is admitted too: the declaration order must not decide it.
//
// RED on the intermediate commit that answered "no" when the walk met a
// declaration whose base list was not resolved yet (an over-rejection of a
// legal program) — GREEN with the fix.
BEZEL_TEST(constraint_open_param_own_base_clause_10126,
           forward_declared_class_bound_is_admitted) {
    auto r = runAot(kForwardDeclaredClassBound);
    expectAdmittedAndRan(r);
}

// ── Row 4 (the same, with an INTERFACE bound declared later): `IExt : IFoo`,
// so `W: IExt` guarantees `W: IFoo` through the extension chain (§14.2
// *Interface conformance* rule 6). ADMITTED.
//
// RED on the intermediate over-rejecting commit — GREEN with the fix.
BEZEL_TEST(constraint_open_param_own_base_clause_10126,
           forward_declared_interface_bound_is_admitted) {
    auto r = runAot(kForwardDeclaredInterfaceBound);
    expectAdmittedAndRan(r);
}

// ── Row 5 (the same, on an INTERFACE's own base clause): the naming
// `IBase<T>` inside `IRich<T>` states the bound `T: IBase<T>`, and `IRich`'s
// own parameter `T` declares `IMid<T>` — a type declared LATER in the module.
// `IMid<T> : IBase<T>`, so the guarantee holds. ADMITTED.
//
// RED on the intermediate over-rejecting commit — GREEN with the fix.
BEZEL_TEST(constraint_open_param_own_base_clause_10126,
           forward_declared_bound_on_an_interface_is_admitted) {
    auto r = runAot(kForwardDeclaredInterfaceBoundInBase);
    expectAdmittedAndRan(r);
}
