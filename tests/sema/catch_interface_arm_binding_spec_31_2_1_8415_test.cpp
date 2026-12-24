// Spec-derived tests for §31.2.1 *Interface arm types* (issue #8415).
//
// WHAT THE SPEC SAYS (v0.376, §31.2.1, verbatim):
//
//   "**Interface arm types.** An interface named in an arm is a filter: the
//   arm takes exactly the throwables whose class implements it. It does not
//   type a binding. Every throwable is an instance of an `Exception`-derived
//   class (§31.1), and nothing narrower is known of one matched through an
//   interface, so a binding arm over an interface binds `name` at `Exception`,
//   and an interface listed in a binding alternative counts as `Exception` in
//   the nearest-common-base computation: `var f: IFailure` and `var ex:
//   IOException | IRetryable` each bind an `Exception`. The binding therefore
//   reads `Message`, is an argument where an `Exception` is expected, and
//   chains as a cause (§31.4), whatever interface selected it. The interface's
//   own members are reached by a type test inside the arm: `var r := ex as
//   IRetryable;` gives a nullable borrow at the interface type and leaves `ex`
//   an `Exception`. The guard form `var ex: Exception when ex is IRetryable`
//   instead retypes the binding for the arm (§12.7), which then sees the
//   interface's members and no longer the `Exception` surface."
//
// THE DEFECT: the compiler typed the binding at the INTERFACE — so `f.Message`
// was refused ("no member `Message` on interface `IFailure`"), `f` was
// refused where an `Exception` was expected, and `f` could not chain as a
// cause. The interface is a FILTER; it does not type a binding.
//
// WHAT THE ROWS BELOW PIN:
//
//   * the binding is an `Exception` — it reads `Message`, it is an argument
//     where an `Exception` is expected, it chains as a cause (§31.4), and the
//     interface's own members are reached by `as` inside the arm;
//   * the same holds in the shapes the rule must not break: after an `await`,
//     in a nested `try`, inside a generic method, and with a `finally` and a
//     bare re-raise;
//   * a multi-type ALTERNATIVE listing an interface binds an `Exception` too
//     ("an interface listed in a binding alternative counts as `Exception` in
//     the nearest-common-base computation");
//   * and the one program the spec makes INVALID: a call of an interface
//     member ON the binding — the binding is an `Exception`, and `Exception`
//     has no `ShouldRetry`.
//
// Every row is RED on the base (r30-c1 @ 8872d9a69): the base refuses the
// program outright ("no member `Message` on interface `IFailure`"), or — for
// the last row — refuses it with a DIFFERENT diagnostic, the one that names
// the interface instead of the `Exception` the binding now is.
//
// The oracle is the AOT path under the checked (ASan/LSan) oracle
// (`runAotChecked`): the family is an exception/disposal one, and the loop is
// 200 turns so a leak or a use-after-dispose in the arm cannot hide under
// the sanitizer's noise.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAotChecked;

namespace {

// Compile under the checked (ASan) oracle, expect no ERROR, and assert the
// program RUNS and prints `out`.
void expectRuns(const std::string& prog, const char* out) {
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(out));
}

}  // namespace

// The binding over an interface IS an `Exception`: it reads `Message`, it is
// an argument where an `Exception` is expected, it chains as a cause, and the
// interface's own members are reached by `as` inside the arm.
//
// The numbers: "bad digits".Length = 10, the wrapper's `CauseChain` holds
// the cause (1), and the `as` test finds the implementer (1) — 12 a turn,
// 200 turns.
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_binding_is_an_exception_spec_31_2_1) {
    expectRuns("module M; "
               "public interface IFailure "
               "  method ShouldRetry(): bool; "
               "end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "  public method ShouldRetry(): bool => true; "
               "end BadInput; "
               "public class C "
               "  public static method Report(ex: Exception) end Report; "
               "  public static method Main(): int "
               "    var n: int := 0; "
               "    for var i in 0..<200 do "
               "      try "
               "        throw new BadInput(\"bad digits\"); "
               "      catch "
               "        var f: IFailure => do "
               "          n := n + f.Message.Length; "
               "          C.Report(f); "
               "          using var w := new Exception(\"wrapped\", f); "
               "          n := n + w.CauseChain.Count; "
               "          var r := f as IFailure; "
               "          if r <> null then n := n + 1; end if; "
               "        end, "
               "      end try; "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "end C;",
               "2400\n");
}

// A multi-type ALTERNATIVE listing an interface binds an `Exception` too:
// "an interface listed in a binding alternative counts as `Exception` in the
// nearest-common-base computation" (§31.2.1).
//
// The class listed beside the interface IMPLEMENTS it, so the base's own
// nearest-common-base search folded the pair to the INTERFACE (`IFailure`)
// and refused `ex.Message` — which is what makes this row red on the base.
// A pair the base already folded to `Exception` would be green there, and a
// row that is green on the base pins nothing.
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_alternative_binds_an_exception_spec_31_2_1) {
    expectRuns("module M; "
               "public interface IFailure end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "end BadInput; "
               "public class C "
               "  public static method Main(): int "
               "    var n: int := 0; "
               "    for var i in 0..<200 do "
               "      try "
               "        throw new BadInput(\"bad digits\"); "
               "      catch "
               "        var ex: BadInput | IFailure => do "
               "          n := n + ex.Message.Length; "
               "        end, "
               "      end try; "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "end C;",
               "2000\n");
}

// The same binding, in an ASYNC method, the exception caught AFTER an
// `await` — the arm's frame is the state machine's, so the binding is read
// out of the heap frame.
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_binding_after_an_await_spec_31_2_1) {
    expectRuns("module M; "
               "import System.Threading; "
               "public interface IFailure end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "end BadInput; "
               "public class C "
               "  public static method Main(): int "
               "    var n: int := 0; "
               "    for var i in 0..<200 do "
               "      var t := C.Work(); "
               "      n := n + t.Result.Length; "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "  public static async method Work(): Task<string> "
               "    await Task.Delay(1); "
               "    try "
               "      throw new BadInput(\"bad digits\"); "
               "    catch "
               "      var f: IFailure => do "
               "        return $\"caught: {f.Message}\"; "
               "      end, "
               "    end try; "
               "  end Work; "
               "end C;",
               "3600\n");
}

// The same binding, in a NESTED `try`: the inner arm takes the exception and
// the outer arm is the fall-back.
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_binding_in_a_nested_try_spec_31_2_1) {
    expectRuns("module M; "
               "public interface IFailure end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "end BadInput; "
               "public class C "
               "  public static method Main(): int "
               "    var n: int := 0; "
               "    for var i in 0..<200 do "
               "      try "
               "        try "
               "          throw new BadInput(\"bad digits\"); "
               "        catch "
               "          var f: IFailure => do "
               "            n := n + f.Message.Length; "
               "          end, "
               "        end try; "
               "      catch "
               "        var g: Exception => do "
               "          n := n + g.Message.Length; "
               "        end, "
               "      end try; "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "end C;",
               "2000\n");
}

// The same binding, inside a GENERIC method — the arm is written in a generic
// body, where the rules read the weakest assumption the constraints
// establish (§3.6 rule 2).
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_binding_in_a_generic_method_spec_31_2_1) {
    expectRuns("module M; "
               "public interface IFailure end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "end BadInput; "
               "public class Classifier "
               "  public static method Classify<TEx>(action: () -> ()): string "
               "    where TEx: Exception "
               "    try "
               "      action(); "
               "      return \"no throw\"; "
               "    catch "
               "      var ex: IFailure => do "
               "        return $\"caught: {ex.Message}\"; "
               "      end, "
               "    end try; "
               "  end Classify; "
               "end Classifier; "
               "public class C "
               "  public static method Main(): int "
               "    var n: int := 0; "
               "    for var i in 0..<200 do "
               "      n := n + Classifier"
               ".Classify<BadInput>(lambda() => throw new BadInput(\"bad digits\"))"
               ".Length; "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "end C;",
               "3600\n");
}

// The same binding, with a `finally` and a bare re-raise (§31.2.4): the arm
// reads the binding and re-raises, and the outer arm receives the SAME
// exception at its `Exception` surface.
//
// The arm READS the binding (`f.Message`) before the re-raise: a row that
// re-raises without reading it would be green on the base as well (the base
// refuses only the READ), and a row that is green on the base pins nothing.
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_binding_with_finally_and_reraise_spec_31_2_1) {
    expectRuns("module M; "
               "public interface IFailure end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "end BadInput; "
               "public class C "
               "  public static method Main(): int "
               "    var n: int := 0; "
               "    for var i in 0..<200 do "
               "      try "
               "        try "
               "          throw new BadInput(\"bad digits\"); "
               "        catch "
               "          var f: IFailure => do "
               "            n := n + f.Message.Length; "
               "            throw; "
               "          end, "
               "        end try; "
               "      catch "
               "        var g: Exception => do "
               "          n := n + g.Message.Length; "
               "        end, "
               "      finally "
               "        n := n + 1; "
               "      end try; "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "end C;",
               "4200\n");
}

// The ONE program the spec makes invalid: an interface member called ON the
// binding. The binding is an `Exception` (§31.2.1), and `Exception` has no
// `ShouldRetry` — the interface's members are reached by `as` inside the arm
// ("The interface's own members are reached by a type test inside the arm").
//
// The base refused this program too, but with the INTERFACE's surface named
// ("no member `ShouldRetry` on interface `IRetryable`"); the row pins the
// diagnostic the spec's reading produces.
BEZEL_TEST(catch_interface_arm_binding_8415,
           interface_arm_binding_does_not_expose_the_interface_spec_31_2_1) {
    const std::string prog =
        "module M; "
        "public interface IRetryable "
        "  method ShouldRetry(): bool; "
        "end IRetryable; "
        "public class Busy: Exception, IRetryable "
        "  public constructor(msg: string) base(msg); end constructor; "
        "  public method ShouldRetry(): bool => true; "
        "end Busy; "
        "public class C "
        "  public static method Main(): int "
        "    try "
        "      throw new Busy(\"server busy\"); "
        "    catch "
        "      var r: IRetryable => Console.WriteLine(r.ShouldRetry()), "
        "    end try; "
        "    return 0; "
        "  end Main; "
        "end C;";
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "no member `ShouldRetry`"));
    // The diagnostic must name the `Exception` the binding now is — not the
    // interface (the base's reading).
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "on `Exception`"));
}
