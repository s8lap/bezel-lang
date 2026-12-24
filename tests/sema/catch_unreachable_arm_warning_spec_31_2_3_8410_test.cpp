// Spec-derived tests for §31.2.3's UNREACHABLE-ARM WARNING (issue #8410).
//
// WHAT THE SPEC SAYS (v0.376, §31.2.3, verbatim):
//
//   "**An unreachable arm draws a warning.** An arm is unreachable when an
//   earlier, unguarded arm already matches every exception it could match —
//   each type the later arm names being the earlier arm's type, a class
//   deriving from it, or a class implementing an interface type the earlier
//   arm names (§31.2.1 admits both class and interface arm types) — and an
//   earlier unguarded bare `Exception` arm covers every later arm, interface
//   arms included (`var ex: Exception => …, IFailure => ()` draws the warning
//   at the `IFailure` arm), because every throwable is an `Exception` (§31.1)
//   and so is every implementer an arm can ever match; a multi-type
//   alternative is unreachable only when every listed type is so covered. The
//   compiler emits a warning (not an error) at the later arm, naming the
//   earlier arm that covers it and prescribing this section's own ordering
//   remedy: place the more specific arm first, or delete it. Three clauses
//   bound it. A guarded earlier arm covers nothing — its guard may decline,
//   leaving the later arm reachable — while a guard on the later arm does not
//   rescue it, the guard never being reached. Where either arm's type is a
//   generic type parameter (§31.2.1), coverage is not determined […]"
//
// THE DEFECT: the compiler drew NO warning at all for an arm an earlier
// interface arm covers — the class arm after an `IFailure` arm was silently
// dead (the issue's repro; proposal 0211's probe f05 case (4)).
//
// THE ROWS BELOW pin the two shapes the rule names in so many words:
//
//   * an earlier INTERFACE arm, then a class arm whose class implements that
//     interface — the class arm is unreachable;
//   * an earlier bare `Exception` arm (the catch-all), then an interface arm
//     — the interface arm is unreachable ("an earlier unguarded bare
//     `Exception` arm covers every later arm, interface arms included").
//
// The shapes that must NOT warn — a class that does not implement the
// interface, an OPEN class, a guarded earlier arm, a partially covered
// multi-type alternative — are conformance-corpus cases, not gtest rows: they
// are green on the base as well as on the fix, and a row that is green on
// both arms pins nothing. They are in the lane's probe directory under
// `corpus-candidates/`.
//
// THE ORACLE. The diagnostic is a WARNING on a program that COMPILES, and the
// AOT harness fills its diagnostics only on a REJECT — so the warning's
// presence and severity are read through the SEMANTIC path
// (`parseAndTypecheckGated`, the driver's own staging: parse → collect →
// resolve → typecheck), and the RUNTIME half ("a warning, not an error": the
// program still compiles and still runs, and the earlier arm still wins) is
// read through the AOT oracle (`runAotChecked`).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::parseAndTypecheckGated;
using bezel::test::runAotChecked;

namespace {

// True iff the program drew the §31.2.3 unreachable-arm warning — at
// WARNING severity, naming the earlier arm that covers the later one.
bool hasUnreachableWarning(const std::string& prog,
                            const std::string& earlierArm) {
    auto r = parseAndTypecheckGated(prog);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Warning) continue;
        if (d.message.find("unreachable") == std::string::npos) continue;
        if (d.message.find("31.2.3") == std::string::npos) continue;
        // §31.2.3: the warning names "the earlier arm that covers it".
        if (d.message.find(earlierArm) == std::string::npos) continue;
        return true;
    }
    return false;
}

// True iff the program drew ANY §31.2.3 unreachable-arm warning — the
// negative reader, for the arm that must NOT be called unreachable.
bool hasAnyUnreachableWarning(const std::string& prog) {
    auto r = parseAndTypecheckGated(prog);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Warning) continue;
        if (d.message.find("unreachable") == std::string::npos) continue;
        if (d.message.find("31.2.3") == std::string::npos) continue;
        return true;
    }
    return false;
}

}  // namespace

// An earlier INTERFACE arm, then a class arm whose class implements that
// interface: the class arm is unreachable — every exception it could match is
// an instance of a class implementing the interface, so the earlier arm takes
// them all.
//
// The warning is a warning: the program still compiles and still runs, and the
// earlier arm still wins.
BEZEL_TEST(catch_unreachable_arm_8410,
           interface_arm_covers_a_later_class_arm_spec_31_2_3) {
    const std::string prog =
        "module M; "
        "public interface IFailure end IFailure; "
        "public class BadInput: Exception, IFailure "
        "  public constructor(msg: string) base(msg); end constructor; "
        "end BadInput; "
        "public class C "
        "  public static method Main(): int "
        "    try "
        "      throw new BadInput(\"bad input\"); "
        "    catch "
        "      IFailure => Console.WriteLine(\"the interface arm wins\"), "
        "      BadInput => Console.WriteLine(\"unreachable\"), "
        "    end try; "
        "    return 0; "
        "  end Main; "
        "end C;";
    BEZEL_EXPECT_TRUE(hasUnreachableWarning(prog, "IFailure"));
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("the interface arm wins\n"));
}

// An earlier bare `Exception` arm (the catch-all), then an INTERFACE arm:
// the interface arm is unreachable — "an earlier unguarded bare `Exception`
// arm covers every later arm, interface arms included".
BEZEL_TEST(catch_unreachable_arm_8410,
           catch_all_arm_covers_a_later_interface_arm_spec_31_2_3) {
    const std::string prog =
        "module M; "
        "public class C "
        "  public static method Main(): int "
        "    try "
        "      throw new InvalidOperationException(\"x\"); "
        "    catch "
        "      var ex: Exception => Console.WriteLine(ex.Message), "
        "      IFailure => Console.WriteLine(\"unreachable\"), "
        "    end try; "
        "    return 0; "
        "  end Main; "
        "end C;";
    BEZEL_EXPECT_TRUE(hasUnreachableWarning(prog, "Exception"));
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("x\n"));
}

// A GENERIC interface arm, then the SAME interface at DIFFERENT type
// arguments: `IGen<string>` first, `IGen<int>` second.
//
// §31.2.3's coverage is decided on the TYPE, and the type arguments are part
// of a generic type's identity: §14.2 rule 3 (an interface conforms to the
// instantiation it names) and §12.9 ("A variance conversion establishes no
// conformance") — so an `IGen<string>` arm does NOT cover an `IGen<int>` one.
// The thrown exception implements `IGen<int>`, so the SECOND arm is the live
// one and the first must not be reported as covering it.
//
// RED on the base (r30-c1 @ 9ccf7808e): the warning named the LIVE arm
// unreachable ("this `catch` arm is unreachable: the earlier arm on
// `IGen<string>` already matches every exception this one could match
// (§31.2.3)") — a false alarm on a program that runs correctly. GREEN with
// the repair: no warning, and the live arm runs.
BEZEL_TEST(catch_unreachable_arm_8410,
           generic_interface_arms_at_different_type_arguments_are_not_unreachable_spec_31_2_3) {
    const std::string prog =
        "module M; "
        "public interface IGen<T> "
        "  method Get(): T; "
        "end IGen; "
        "public class G: Exception, IGen<int> "
        "  public constructor(msg: string) base(msg); end constructor; "
        "  public method Get(): int => 5; "
        "end G; "
        "public class C "
        "  public static method Main(): int "
        "    try "
        "      throw new G(\"x\"); "
        "    catch "
        "      var a: IGen<string> => Console.WriteLine(\"a\"), "
        "      var b: IGen<int> => Console.WriteLine(\"b\"), "
        "    end try; "
        "    return 0; "
        "  end Main; "
        "end C;";
    BEZEL_EXPECT_FALSE(hasAnyUnreachableWarning(prog));
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("b\n"));
}

// The type arguments that count are those at which the later type IMPLEMENTS
// the interface, not its own (§14.2 rule 3). `B<int>` implements `IGen<string>`
// here, so an `IGen<int>` arm does not cover it.
BEZEL_TEST(catch_unreachable_arm_8410,
           arm_is_compared_at_the_interface_it_implements_spec_31_2_3) {
    struct Case { const char* decls; const char* earlier; const char* later; };
    for (const Case& c : {
             Case{"public class B<T>: Exception, IGen<string> "
                  "public constructor() base(\"x\"); end constructor; end B; ",
                  "IGen<int>", "B<int>"},
             Case{"public interface IB<T>: IGen<string> end IB; "
                  "public class B<T>: Exception, IB<T> "
                  "public constructor() base(\"x\"); end constructor; end B; ",
                  "IGen<int>", "IB<int>"},
             Case{"public interface IGen2<X, Y> end IGen2; "
                  "public class B<T>: Exception, IGen2<string, T> "
                  "public constructor() base(\"x\"); end constructor; end B; ",
                  "IGen2<int, string>", "B<int>"},
         }) {
        const std::string prog =
            "module M; public interface IGen<T> end IGen; " +
            std::string(c.decls) +
            "public class C public static method Main(): int "
            "try throw new B<int>(); catch var a: " +
            c.earlier + " => Console.WriteLine(\"a\"), var b: " + c.later +
            " => Console.WriteLine(\"b\"), end try; return 0; end Main; end C;";
        BEZEL_EXPECT_FALSE(hasAnyUnreachableWarning(prog));
        auto r = runAotChecked(prog);
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.stdoutText, std::string("b\n"));
    }
}

// An interface that extends the earlier arm's interface is covered, also when
// it has no type arguments of its own.
BEZEL_TEST(catch_unreachable_arm_8410,
           generic_interface_arm_covers_a_later_extending_interface_spec_31_2_3) {
    BEZEL_EXPECT_TRUE(hasUnreachableWarning(
        "module M; public interface IGen<T> end IGen; "
        "public interface IB: IGen<string> end IB; "
        "public class B: Exception, IB "
        "public constructor() base(\"x\"); end constructor; end B; "
        "public class C public static method Main(): int "
        "try throw new B(); catch var a: IGen<string> => Console.WriteLine(\"a\"), "
        "var b: IB => Console.WriteLine(\"b\"), end try; return 0; end Main; "
        "end C;",
        "IGen<string>"));
}
