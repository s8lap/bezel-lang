// Spec-derived regression test for issue #10942.
//
// §11.2 (*Interface declaration*, and its `owned` in interface signatures
// subsection), stdlib §6.5 (`IEvent`, `IAsyncEvent`, `ISharedEvent`), v0.376.
//
// THE RULE. §11.2's matching rule: "A member matches an interface member when
// it is declared `public`, has the same name, the same arity …, the same
// parameter modifiers …, parameter types that are exactly equal under the
// interface's substitution, and a return type that are exactly equal under
// the interface's substitution" — and its `owned` subsection: "The 'must match
// exactly' rule above applies to every position where `owned` may appear … A
// mismatch in any position is a compile error at the implementing class."
//
// stdlib §6.5 declares the three event faces with the marker on the RETURN:
//
//   public interface IEvent<out T>
//     method Subscribe(scoped handler: (T) -> ()): owned Subscription;
//   public interface IAsyncEvent<out T>
//     method Subscribe(scoped handler: (T) -> Task): owned Subscription;
//   public interface ISharedEvent<out T>
//     method Subscribe(handler: (T) -> ()): owned Subscription;
//
// THE DEFECT. The compiler's own model of the standard library's DECLARED
// built-in interfaces — the member table (`kBuiltinIfaceMembers`, sema/
// BuiltinIfaceMembers.hpp) — spelled the return as a BARE `Subscription`: the
// `owned` marker was nowhere in the table, and the §11.2 match compared the
// parameter and return TYPES alone. So a class that implemented the face with
// `Subscribe(…): Subscription` — WITHOUT the marker — MATCHED the member and
// compiled clean.
//
// WHY IT MATTERS. §11.2 gives the reason itself: "Loosening `owned` off a
// return type would leak ownership. If the interface declares `Acquire():
// owned Connection` and the implementation declares `Acquire(): Connection`,
// callers calling through the interface classify the call at the interface's
// declaration … and take ownership, while the body is admitted under row 4 to
// return a receiver-sourced borrow: the caller would dispose a value the
// receiver still owns." Here the caller through `IEvent<T>` OWNS the
// `Subscription` and disposes it, while the implementation still owns it.
//
// THE USER-INTERFACE TWIN ALREADY ANSWERED. The same class over a USER
// interface with the same member is refused — "method `Subscribe` does not
// match interface member `Subscribe`'s `owned` return modifier (§11.2): the
// interface declares the return type `owned`; the implementation declares it
// without `owned` (§11.2)" — so the built-in path was the only one that
// admitted the shape.
//
// THE FIX. The built-in member table's `owned` return is read from the HOUSE'S
// ONE table of the standard library's `owned`-returning built-in members
// (`kBuiltinOwnedReturns`, src/common/BuiltinRegistry.cpp — the list
// `scripts/check_builtin_owned_returns.py` derives from the standard library
// document), with §11.2's two carve-outs read at the comparison site: a
// mint-announcing return (`Task`-family or iterable-family) and a bare
// type-parameter return are NOT compared ("either spelling matches, in either
// direction"). What remains is the concrete, non-mint-announcing return — and
// there the standard library declares the marker on exactly the three event
// faces.
//
// THE ROWS. Every refusal row below is RED on the base: the base ADMITS the
// program (no diagnostic at all), so the refusal assertions fail. The
// admitting twin is GREEN on the base and on the fix, and is RED under the
// plausible WRONG fix — one that compares the marker the wrong way round (the
// implementation's marker against the interface's, the two swapped) — which
// would refuse the face the standard library declares.
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §11.2 refusal for the `owned` RETURN modifier. The wording is the
// USER-declared interface path's own — the same rule, the same words, so the
// two paths cannot drift.
void expectOwnedReturnRefused(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not match interface member `Subscribe`'s `owned` return "
           "modifier"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§11.2"));
}

// The ISSUE'S REPRO: a class that implements the built-in `IEvent<T>` face
// with a `Subscribe` whose return carries no `owned`.
//
// The BODY is the issue's own: the handler is kept in a `scoped` field and the
// method throws — so the class compiles on the base, and the defect is the
// SIGNATURE alone, not the body.
std::string eventFaceProgram() {
    return
        "module Conf;\n"
        "public class T1: IEvent<double>\n"
        "  private scoped _h: ((double) -> ())?;\n"
        "  public method Subscribe(scoped handler: (double) -> ()): Subscription\n"
        "    _h := handler;\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end Subscribe;\n"
        "end T1;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The ASYNC face — stdlib §6.5's second declaration, the same `owned`
// Subscription.
std::string asyncEventFaceProgram() {
    return
        "module Conf;\n"
        "public class T1: IAsyncEvent<double>\n"
        "  private scoped _h: ((double) -> Task)?;\n"
        "  public method Subscribe(scoped handler: (double) -> Task): Subscription\n"
        "    _h := handler;\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end Subscribe;\n"
        "end T1;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The SHARED face — stdlib §6.5's third declaration. Its handler is NOT
// `scoped` (the capture-free register), so the row reads the RETURN's marker
// alone: the body keeps no handler, and the base admits the program outright.
std::string sharedEventFaceProgram() {
    return
        "module Conf;\n"
        "public class T1: ISharedEvent<double>\n"
        "  public method Subscribe(handler: (double) -> ()): Subscription\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end Subscribe;\n"
        "end T1;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The INHERITED witness: §14.2 rule 1 admits an inherited implementation
// ("Implementation may be direct (the class declares the matching members),
// inherited (a base class declares them)"), so the marker is read on the base
// class's member too.
std::string inheritedEventFaceProgram() {
    return
        "module Conf;\n"
        "public class Base: IEvent<double>\n"
        "  private scoped _h: ((double) -> ())?;\n"
        "  public method Subscribe(scoped handler: (double) -> ()): Subscription\n"
        "    _h := handler;\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end Subscribe;\n"
        "end Base;\n"
        "public class Derived: Base\n"
        "end Derived;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The ADMITTING TWIN — the suite's boundary control. stdlib §6.5 declares the
// face's return `owned Subscription`, so an implementation that spells the
// marker MUST still be admitted, and the program must still run.
//
// This row is RED under a plausible WRONG fix — one that compares the marker
// the wrong way round (the implementation's against the interface's, the two
// swapped), which would refuse the face the standard library declares.
std::string admittingEventFaceProgram() {
    return
        "module Conf;\n"
        "public class T1: IEvent<double>\n"
        "  private owned readonly _s: EventSource<double> := new();\n"
        "  public method Subscribe(scoped handler: (double) -> ()): owned Subscription\n"
        "    return _s.Subscribe(handler);\n"
        "  end Subscribe;\n"
        "end T1;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var t := new T1();\n"
        "    var e: IEvent<double> := t;\n"
        "    using var s := e.Subscribe(lambda(x: double) => Console.WriteLine(x));\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// THE ISSUE'S REPRO. stdlib §6.5's `IEvent<T>` declares
// `method Subscribe(scoped handler: (T) -> ()): owned Subscription;`, and
// §11.2 matches the `owned` modifier of the return exactly — so an
// implementation that drops the marker does not match the member, and the
// class does not conform.
//
// Before the fix the compiler ADMITTED the program (rc=0, no diagnostic).
BEZEL_TEST(builtin_event_face_owned_return_10942,
           an_ievent_implementation_without_the_owned_return_is_refused) {
    expectOwnedReturnRefused(runAot(eventFaceProgram()));
}

// THE ASYNC FACE — stdlib §6.5's `IAsyncEvent<T>`, the same `owned
// Subscription`.
BEZEL_TEST(builtin_event_face_owned_return_10942,
           an_iasyncevent_implementation_without_the_owned_return_is_refused) {
    expectOwnedReturnRefused(runAot(asyncEventFaceProgram()));
}

// THE SHARED FACE — stdlib §6.5's `ISharedEvent<T>`.
BEZEL_TEST(builtin_event_face_owned_return_10942,
           an_isharedevent_implementation_without_the_owned_return_is_refused) {
    expectOwnedReturnRefused(runAot(sharedEventFaceProgram()));
}

// THE INHERITED WITNESS — §14.2 rule 1's inherited implementation. The
// member is declared on the base class, so the marker is read there.
BEZEL_TEST(builtin_event_face_owned_return_10942,
           an_inherited_ievent_implementation_without_the_owned_return_is_refused) {
    expectOwnedReturnRefused(runAot(inheritedEventFaceProgram()));
}

// THE ADMITTING TWIN — the suite's boundary control. stdlib §6.5's
// `IEvent<T>` declares the return `owned Subscription`, so an implementation
// that spells the marker is ADMITTED, and the program RUNS.
BEZEL_TEST(builtin_event_face_owned_return_10942,
           an_ievent_implementation_with_the_owned_return_is_still_admitted) {
    const JitResult r = runAot(admittingEventFaceProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ok") != std::string::npos);
}
