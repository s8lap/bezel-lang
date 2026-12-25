// fix #11444 (§2.3 / §2.7 rule 1 / §11.8 / §5.1, v0.377) — a TYPE
// PARAMETER that shadows an always-available NAME wins over the built-in.
//
// THE DEFECT (measured on this lane's base, `51cdea943`, `build/bezelc`):
//
//   class C
//     public static method Main(): int
//       var v: long := 200L;
//       Console.WriteLine(F(v));
//       return 0;
//     end Main;
//     public static method F<Task>(x: Task): int
//       return Task.Delay(x);
//     end F;
//   end C;
//
//   -> REFUSED with
//      "`Task.Delay` expects an `int` argument (stdlib §6.7); got `Task`"
//      (the BUILT-IN class's `Task.Delay` was called), and beside it
//      "the returned value has a type that is not implicitly convertible to
//      the target type (§5.1): `Task` IS A TYPE PARAMETER" — the two
//      diagnostics disagree about the same name, which is the issue's
//      complaint.
//
// WHY THE BUILT-IN WON. The always-available class names are resolved in
// EXPRESSION position by an identifier arm that matched the SPELLING
// (`Console`, `Math`, `Array`, `Task`, …) and gave the name a synthetic
// built-in class symbol. §2.3's table marks every one of those names
// SHADOWABLE — "Only the first row's names cannot be shadowed (§3.4);
// every other always-available name may be shadowed by local declarations
// under the normal name-resolution rules" — and §2.7 rule 1 puts "the type
// parameters in scope" FIRST among the types it finds, "a method's … in
// local scope". So the type parameter was in scope and had to win, and the
// spelling-based arm took it away.
//
// THE FIX: the always-available arm stands down when the identifier is a
// MEMBER-ACCESS TARGET whose name is a type parameter in scope (§2.7 rule
// 1), which hands the position to the §11.8 arm that already existed for
// "the receiver is a type-parameter name" — the house precedent is #5449
// ("no member `Push` on bare type parameter `Stack`"). The §5.1 gate's
// own predicate was taught the same rule (#6530's per-resolution
// `TypeRef::isResolvedTypeParam()` stamp), so a resolved type parameter is
// never read as the built-in class.
//
// THE REJECTION ORACLE is the named diagnostic at a real location. The
// ACCEPTING row asserts the program's OUTPUT, so a row that would go
// green on a program that prints the wrong thing cannot.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotOut;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The rejection oracle: the named diagnostic, at a real location.
void expectRefused(const JitResult& r, const std::string& needle) {
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            found = true;
    BEZEL_EXPECT_TRUE(found);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// The NEGATIVE half: the program must NOT carry this text. A diagnostic
// that names the BUILT-IN class where the spec says the TYPE PARAMETER is
// the defect itself, so "the diagnostic is absent" is a real assertion
// here, not a vacuous one.
void expectNoDiagnostic(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find(needle) == std::string::npos);
}

// A method-level type parameter, called with the type argument INFERRED, so
// the call site raises no diagnostic of its own and the ONLY diagnostic the
// program carries is the one in the method's body.
std::string methodLevelProg(const std::string& paramName,
                             const std::string& memberName) {
    return
        "\nmodule M;\n"
        "import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var v: long := 200L;\n"
        "    Console.WriteLine(F(v));\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "  public static method F<" + paramName + ">(x: " + paramName +
        "): int\n"
        "    return " + paramName + "." + memberName + "(x);\n"
        "  end F;\n"
        "end C;\n";
}

}  // namespace

// ---------------------------------------------------------------------------
// THE REPRO: the type parameter wins over the built-in class.
// ---------------------------------------------------------------------------

// §2.7 rule 1: "The type parameters in scope are among the types this rule
// finds … inside `class Box<Array>`, a bare `Array` is the type parameter".
// So inside `F<Task>` the bare `Task` is the TYPE PARAMETER, and `Task.Delay`
// is a static member access on a type parameter — §11.8's refusal, the very
// same refusal a type parameter named `Foo` draws.
//
// Before the fix this program was refused with the BUILT-IN class's
// `Task.Delay` ("`Task.Delay` expects an `int` argument (stdlib §6.7)").
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_a_type_parameter_named_task_shadows_the_builtin_task) {
    auto r = runAot(methodLevelProg("Task", "Delay"));
    expectRefused(r, "type parameter `Task` has no static member `Delay`");
    // The body must not be read as the built-in class.
    expectNoDiagnostic(r, "the built-in class `Task`");
    expectNoDiagnostic(r, "`Task.Delay` expects an `int` argument");
}

// The issue's OWN program, with its explicit type argument at the call
// site: the body's reading of `Task` is the same.
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_the_issue_repro_body_names_the_type_parameter) {
    auto r = runAot(R"(
module M;
import System;
class C
  public static method Main(): int
    var v: long := 200L;
    Console.WriteLine(F<Task>(v));
    return 0;
  end Main;
  public static method F<Task>(x: Task): int
    return Task.Delay(x);
  end F;
end C;
)");
    expectRefused(r, "type parameter `Task` has no static member `Delay`");
    // The body must not be read as the built-in class's static helper.
    expectNoDiagnostic(r, "`Task.Delay` expects an `int` argument");
}

// ---------------------------------------------------------------------------
// THE FIRST BOUNDARY CONTROL.
//
// The suite keeps at most two rows that are green on the BASE arm (the
// owner's ruling of 2026-11-12: a row green on the base pins nothing, and a
// control a spec sentence decides belongs to the CONFORMANCE CORPUS, not to
// the gtest suite). This is one of the two exceptions: the issue's OWN
// control row ("the same method with a type parameter named `Foo` and
// `Foo.Delay(x)` in the body"). It is RED under a wrong fix that refuses a
// member access on a type parameter under any name -- the invariant this
// fix restores is that the reading is a question about the NAME'S ROLE, not
// about the spelling.
// ---------------------------------------------------------------------------

// The CONTROL: the same method with a type parameter named `Foo`, whose
// body reads `Foo.Delay(x)`. The two programs must draw the SAME KIND of
// diagnostic — that is the invariant the fix restores, and the row that
// shows the `Task` reading is a question about the NAME'S ROLE, not about
// the spelling.
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_the_task_twin_draws_the_foo_twins_refusal) {
    auto r = runAot(methodLevelProg("Foo", "Delay"));
    expectRefused(r, "type parameter `Foo` has no static member `Delay`");
}

// The spec's OWN worked example: "inside `class Box<Array>`, a bare `Array`
// is the type parameter". `Array.New` is a static member access on the type
// parameter, so §11.8 refuses it — it does NOT reach the built-in
// `Array`'s member table.
//
// Before the fix the built-in won here too: "'Array' has no static method
// or property 'New' (§3.4)".
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_the_specs_array_example_names_the_type_parameter) {
    auto r = runAot(R"(
module M;
import System;
class Box<Array>
  public static method Go(x: Array): int
    return Array.New();
  end Go;
end Box;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "type parameter `Array` has no static member `New`");
    expectNoDiagnostic(r, "'Array' has no static method or property 'New'");
}

// The SAME rule over another always-available family: `Math`.
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_a_type_parameter_named_math_shadows_the_builtin_math) {
    auto r = runAot(R"(
module M;
import System;
class Box<Math>
  public static method Go(x: Math): int
    return Math.Max(1, 2);
  end Go;
end Box;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "type parameter `Math` has no static member `Max`");
}

// ... and over `Console`, the always-available name the §2.3 table lists
// first among the shadowable ones.
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_a_type_parameter_named_console_shadows_the_builtin_console) {
    auto r = runAot(R"(
module M;
import System;
class Box<Console>
  public static method Go(): int
    Console.WriteLine("ok");
    return 0;
  end Go;
end Box;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "type parameter `Console` has no static member `WriteLine`");
}

// ---------------------------------------------------------------------------
// THE ACCEPTING ROW — the direction the fix OPENS.
// ---------------------------------------------------------------------------

// §11.8: "`T.Member(...)` requires a `where T: <interface>` constraint whose
// interface declares that static member". So a type parameter named `Task`
// with a `where Task: ITask` constraint reaches ITask's static `Delay` —
// exactly as a type parameter named `Foo` reaches IFoo's.
//
// Before the fix this program was REFUSED: the body's `Task.Delay(3)`
// reached the BUILT-IN class's `Task.Delay` (which returns a `Task`, not an
// `int`), and the §5.1 gate then reported the result as "`Task` is a type
// parameter" — the two disagreeing diagnostics of the issue, on ONE line.
//
// The `Foo` twin of this program compiled and ran BEFORE the fix, so the
// pair is the accept/reject twin the defect broke.
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_11_8_a_constrained_task_parameter_reaches_its_constraint) {
    auto r = runAot(R"(
module M;
import System;
interface ITask
  static method Delay(v: int): int;
end ITask;
class Impl : ITask
  public static method Delay(v: int): int
    return v + 1;
  end Delay;
end Impl;
class C
  public static method Main(): int
    Console.WriteLine(F<Impl>(new Impl()));
    Console.WriteLine("ok");
    return 0;
  end Main;
  public static method F<Task>(x: Task): int where Task: ITask
    return Task.Delay(3);
  end F;
end C;
)");
    // The program COMPILES and prints the constraint's static result.
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\nok\n");
}

// ---------------------------------------------------------------------------
// THE SECOND BOUNDARY CONTROL.
//
// A program that declares NO type parameter of that name is untouched: the
// built-in `Task` still resolves as the built-in. It is RED under a wrong
// fix that treats the always-available names as type parameters
// unconditionally (the guard that reads the SCOPE), which would refuse
// `Task.FromResult<int>(5)`.
//
// The other base-green rows of this lane's matrix -- a type parameter in a
// TYPE position, a LOCAL named `Task`, and a USER class named `Task` -- are
// in the lane's `corpus-candidates/` directory for the harvest lane.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_shadows_builtin_2_7_11444,
           spec_2_7_the_builtin_task_is_unchanged_without_a_shadowing_parameter) {
    BEZEL_EXPECT_EQ(runAotOut(R"(
module M;
import System;
import System.Threading;
public class Program
  public static method Main(): int
    using var t := Task.FromResult<int>(5);
    Console.WriteLine(t.Result);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)"),
                    "5\nok");
}
