// Spec-derived tests for ergonomics feature F3 (#8414), MILESTONE STEP 1:
// the built-in failure marker `IFailure` and the `IFailure` conformances of
// the landed failure types.
//
// THESE ROWS ARE EXPECTED RED until the implementation lands (milestone step
// 3).  Every row's expected value comes from a spec sentence cited at the row,
// never from what the compiler does.  Implementation lanes must leave this
// file unmodified except to fix a demonstrated test bug.
//
// DOCUMENTS (the revision of each is in its header):
//   spec  = docs/Bezel_Language_Spec.md, v0.360
//           §31.4  "The failure marker" (sec-the-failure-marker) and
//                  "Who may conform"
//           §31.2.1 arm patterns, "Interface arm types"
//           §31.2.3 catch ordering, §31.2.5 deliberate suppression
//           §31.2   try/catch/finally (supersession), §33.3 exit code
//           §30.9   a task's fault, §14.2 interface conformance / constraints
//   stdlib = docs/Bezel_Standard_Library.md, v0.360
//           §1 "The failure marker" (sec-failure-signal-rule)
//           §2.17 the marking table, §6.1 TimeoutException, §6.9 channel
//           exceptions, §7.5 IO exception types, §2.15 SerializationException
//
// THE ORACLE.  Every row runs a real program through the AOT path (`runAot`)
// and asserts the program's STDOUT and EXIT STATUS; a reject row asserts the
// diagnostic's LOCATION (the spec says "a compile error at the declaration"),
// that the failure is not the pre-feature "unresolved type name", and that
// the text mentions `IFailure` (a substring; the wording is not spec-stated).
//
// KNOWN NON-DISCRIMINATING LEG.  The `IOException` leg of
// `spec_31_2_1_type_parameter_arm_bounded_by_exception_and_the_marker` does
// not discriminate until #9382 is fixed (a built-in class type argument is
// not checked against an interface bound today, so that leg compiles whether
// or not `IOException` is marked).  The leg is still correct per stdlib §7.5.
//
// NOT ROWS (see the commit body / handback for the reasons):
//   * `DomainFailedException` and the domain-join carriage of the marker
//     (§30.14, stdlib §6.8): not a landed type, tracked by #8442/#8418.
//   * `Console.ReadKey` at end of input (stdlib §2.1): needs stdin.
//   * the unreachable-arm warning for an arm covered by an interface arm
//     (§31.2.3): tracked by #8410.

#include <string>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// A program that must RUN and print exactly `want`, exiting with `code`.
void expectOut(const std::string& src, const std::string& want, int code = 0) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, code);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}

// 1-based line of the first occurrence of `needle` in `src`, or -1.
int lineOf(const std::string& src, const std::string& needle) {
    auto pos = src.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < pos; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

std::string diagText(const JitResult& r) {
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics()) all += d.message + "\n";
    return all;
}

// A program the spec says is a compile error AT the line holding `needle`,
// and whose failure is not the pre-feature `unresolved type name `IFailure``
// (a compiler that does not know the name rejects EVERY use of it; that is
// not the rule under test).
void expectRejectedAt(const std::string& src, const std::string& needle,
                      bool requireMarkerName = true) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    const std::string text = diagText(r);
    const int line = lineOf(src, needle);
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(text.find("prog.bzl:" + std::to_string(line) + ":") !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("unresolved type name `IFailure`") ==
                      std::string::npos);
    // The spec states no wording, so only the marker's NAME is required: a
    // rejection of a declaration that lists, or a bound that names, `IFailure`
    // is about `IFailure`; a rejection for another reason is not this rule.
// `requireMarkerName` is false only for the one row whose rule (§31.2.1, an
// arm's type parameter needs an Exception-derived class bound) is not about
// the marker, so its diagnostic need not name it.
    if (requireMarkerName)
        BEZEL_EXPECT_TRUE(text.find("IFailure") != std::string::npos);
}

}  // namespace

// ===========================================================================
// 1. WHAT `IFailure` IS (spec §31.4, v0.360)
// ===========================================================================

// The issue's own repro, spec §31.4: "User code chooses per class: `class
// ConfigError(message: string): Exception(message), IFailure` declares an
// `IFailure`-marked class"; an `IFailure` arm "takes every `IFailure`-marked
// exception"; "It is available without import" (this program has no import).
// Spec: prints `failure`.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_example_user_class_listing_the_marker_is_taken) {
    expectOut(R"BZL(module P1;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Main()
    try
      throw new ConfigError("bad");
    catch
      IFailure => Console.WriteLine("failure"),
    end try;
  end Main;
end Program;
)BZL", "failure\n");
}

// §31.4: "a class deriving from one that implements it implements it too
// (§14.2 rule 1), so the marker is inherited and cannot be shed" — a child
// and a grandchild that list nothing.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_marker_is_inherited_and_cannot_be_shed) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class MissingSetting(message: string): ConfigError(message)
end MissingSetting;

public class MissingPort(message: string): MissingSetting(message)
end MissingPort;

public class Program
  public static method Main()
    try
      throw new MissingSetting("no host");
    catch
      IFailure => Console.WriteLine("child is a failure")
    end;
    try
      throw new MissingPort("no port");
    catch
      IFailure => Console.WriteLine("grandchild is a failure")
    end;
  end Main;
end Program;
)BZL", "child is a failure\ngrandchild is a failure\n");
}

// §31.4: "a class that does not implement `IFailure` makes no statement" and
// an `IFailure` arm "lets every other exception ... pass".  An unlisted user
// class passes the arm and reaches the outer handler.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_unlisted_user_class_makes_no_statement) {
    expectOut(R"BZL(module M;

public class AppError(message: string): Exception(message)
end AppError;

public class Program
  public static method Main()
    try
      try
        throw new AppError("bad state");
      catch
        IFailure => Console.WriteLine("taken as a failure")
      end;
    catch
      AppError => Console.WriteLine("unmarked passed")
    end;
  end Main;
end Program;
)BZL", "unmarked passed\n");
}

// §31.4: "No built-in type implements `IFailure`" (stdlib §2.17 row "No
// statement": ArgumentException, ArgumentNullException, OverflowException,
// DivideByZeroException, InvalidOperationException, NotImplementedException,
// NullReferenceException, IndexOutOfRangeException, ... and `Exception`
// itself).  Each passes an `IFailure` arm.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_no_builtin_type_implements_the_marker) {
    expectOut(R"BZL(module M;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new Exception("plain"); end if;
    if kind = 2 then throw new ArgumentException("arg"); end if;
    if kind = 3 then throw new ArgumentNullException("null arg"); end if;
    if kind = 4 then throw new InvalidOperationException("state"); end if;
    if kind = 5 then throw new NotImplementedException("later"); end if;
    if kind = 6 then throw new OverflowException("overflow"); end if;
    if kind = 7 then throw new DivideByZeroException("zero"); end if;
    if kind = 8 then throw new NullReferenceException("null"); end if;
    if kind = 9 then throw new IndexOutOfRangeException("index"); end if;
    throw new FormatException("format");
  end Raise;

  public static method Probe(kind: int)
    try
      try
        Program.Raise(kind);
      catch
        IFailure => Console.WriteLine($"{kind}: taken")
      end;
    catch
      Exception => Console.WriteLine($"{kind}: passed")
    end;
  end Probe;

  public static method Main()
    for var kind in 1..10 do
      Program.Probe(kind);
    end for;
  end Main;
end Program;
)BZL",
              "1: passed\n2: passed\n3: passed\n4: passed\n5: passed\n"
              "6: passed\n7: passed\n8: passed\n9: passed\n10: passed\n");
}

// §31.4 (and stdlib §1, §2.17: "`FormatException` ... not marked"): the
// `FormatException` that `int.Parse` raises on text that does not parse passes
// an `IFailure` arm.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_format_exception_from_parse_passes_an_ifailure_arm) {
    expectOut(R"BZL(module M;

public class Program
  public static method Main()
    try
      try
        _ := int.Parse("12x");
      catch
        IFailure => Console.WriteLine("taken as a failure")
      end;
    catch
      FormatException => Console.WriteLine("format passed")
    end;
  end Main;
end Program;
)BZL", "format passed\n");
}

// §31.4: "`OperationCanceledException` reports cancellation ... no class in
// its tree implements `IFailure`, and an `IFailure` arm never takes it", and
// a class under it that does not list the marker is admitted.  Both the
// built-in and a user subclass pass the arm.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_cancellation_passes_an_ifailure_arm) {
    expectOut(R"BZL(module M;

public class Halt(message: string): OperationCanceledException(message)
end Halt;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new OperationCanceledException("stop"); end if;
    throw new Halt("halt");
  end Raise;

  public static method Probe(kind: int)
    try
      try
        Program.Raise(kind);
      catch
        IFailure => Console.WriteLine($"{kind}: taken as a failure")
      end;
    catch
      OperationCanceledException => Console.WriteLine($"{kind}: cancellation passed")
    end;
  end Probe;

  public static method Main()
    Program.Probe(1);
    Program.Probe(2);
  end Main;
end Program;
)BZL", "1: cancellation passed\n2: cancellation passed\n");
}

// §31.4 "Who may conform": "Every other `Exception`-derived class may list
// it, whatever its base: a class deriving from `InvalidOperationException`,
// from `FormatException` or from a class of the program's own is
// `IFailure`-marked where its author says so, and an arm naming its base
// still takes it."
BEZEL_TEST(ifailure_marker_8414, spec_31_4_marked_subclass_of_a_builtin_base_is_marked_and_the_base_arm_still_takes_it) {
    expectOut(R"BZL(module M;

public class StaleOrder(message: string): InvalidOperationException(message), IFailure
end StaleOrder;

public class BadDocument(message: string): FormatException(message), IFailure
end BadDocument;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new StaleOrder("stale"); end if;
    throw new BadDocument("bad doc");
  end Raise;

  public static method ByMarker(kind: int)
    try
      Program.Raise(kind);
    catch
      IFailure => Console.WriteLine($"{kind}: marker arm")
    end;
  end ByMarker;

  public static method ByBase(kind: int)
    try
      Program.Raise(kind);
    catch
      InvalidOperationException => Console.WriteLine($"{kind}: base arm"),
      FormatException => Console.WriteLine($"{kind}: base arm")
    end;
  end ByBase;

  public static method Main()
    Program.ByMarker(1);
    Program.ByMarker(2);
    Program.ByBase(1);
    Program.ByBase(2);
  end Main;
end Program;
)BZL", "1: marker arm\n2: marker arm\n1: base arm\n2: base arm\n");
}

// §31.4: "An interface may extend `IFailure`; both restrictions then bind its
// implementers" — an `Exception`-derived class implementing an interface that
// extends `IFailure` is `IFailure`-marked.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_interface_extending_the_marker_marks_its_implementers) {
    expectOut(R"BZL(module M;

public interface ITransient: IFailure
end ITransient;

public class Brownout: Exception, ITransient
end Brownout;

public class Program
  public static method Main()
    try
      throw new Brownout();
    catch
      IFailure => Console.WriteLine("failure")
    end;
  end Main;
end Program;
)BZL", "failure\n");
}

// §31.4: "an `IFailure` arm takes every `IFailure`-marked exception and lets
// every other exception, cancellation included, pass (§31.2.3)": with a
// later bare `Exception` arm, a marked exception goes to the first arm and an
// unmarked one and cancellation go to the second.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_marker_arm_before_a_catch_all_splits_marked_from_the_rest) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new ConfigError("config"); end if;
    if kind = 2 then throw new InvalidOperationException("state"); end if;
    throw new OperationCanceledException("stop");
  end Raise;

  public static method Probe(kind: int)
    try
      Program.Raise(kind);
    catch
      IFailure => Console.WriteLine($"{kind}: failure"),
      Exception => Console.WriteLine($"{kind}: rest")
    end;
  end Probe;

  public static method Main()
    for var kind in 1..3 do
      Program.Probe(kind);
    end for;
  end Main;
end Program;
)BZL", "1: failure\n2: rest\n3: rest\n");
}

// §31.2.5: "To suppress only what the environment or a peer raised, name the
// marker — `IFailure => ()` — and every other exception, cancellation
// included, still propagates (§31.4)."
BEZEL_TEST(ifailure_marker_8414, spec_31_2_5_marker_arm_with_unit_body_suppresses_failures_only) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Run(kind: int)
    try
      if kind = 1 then throw new ConfigError("config"); end if;
      if kind = 2 then throw new InvalidOperationException("state"); end if;
      throw new OperationCanceledException("stop");
    catch
      IFailure => ()
    end;
  end Run;

  public static method Main()
    Program.Run(1);
    Console.WriteLine("failure suppressed");
    try
      Program.Run(2);
    catch
      InvalidOperationException => Console.WriteLine("unmarked propagated")
    end;
    try
      Program.Run(3);
    catch
      OperationCanceledException => Console.WriteLine("cancellation propagated")
    end;
  end Main;
end Program;
)BZL", "failure suppressed\nunmarked propagated\ncancellation propagated\n");
}

// §31.2.1: a type test reaches an interface from the `Exception` a handler
// holds ("`var r := ex as IRetryable;` gives a nullable borrow at the
// interface type"; "`when ex is IRetryable`"), and §12.7's `is`: a marked
// exception is an `IFailure`, an unmarked one is not.  `IFailure` here is the
// interface of §31.4.
BEZEL_TEST(ifailure_marker_8414, spec_31_2_1_is_and_as_tests_on_a_caught_exception_read_the_marker) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new ConfigError("config"); end if;
    throw new InvalidOperationException("state");
  end Raise;

  public static method Probe(kind: int)
    try
      Program.Raise(kind);
    catch
      var ex: Exception => do
        var r := ex as IFailure;
        Console.WriteLine($"{kind}: is={ex is IFailure} as-non-null={r <> null}");
      end
    end;
  end Probe;

  public static method Main()
    Program.Probe(1);
    Program.Probe(2);
  end Main;
end Program;
)BZL", "1: is=True as-non-null=True\n2: is=False as-non-null=False\n");
}

// §31.2.1: the guard form `var ex: Exception when ex is IRetryable` — the
// marker selects through a guard as it does through an arm type.
BEZEL_TEST(ifailure_marker_8414, spec_31_2_1_guard_testing_the_marker_selects_a_marked_exception) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new ConfigError("config"); end if;
    throw new InvalidOperationException("state");
  end Raise;

  public static method Probe(kind: int)
    try
      Program.Raise(kind);
    catch
      var ex: Exception when ex is IFailure => Console.WriteLine($"{kind}: guarded failure"),
      var other: Exception => Console.WriteLine($"{kind}: rest")
    end;
  end Probe;

  public static method Main()
    Program.Probe(1);
    Program.Probe(2);
  end Main;
end Program;
)BZL", "1: guarded failure\n2: rest\n");
}

// §31.2.1: "A type parameter used as an arm type keeps its class bound ...:
// `where TEx: Exception, IFailure`, never the interface alone."  The bound
// admits an `IFailure`-marked user class and (stdlib §7.5) an `IOException`.
BEZEL_TEST(ifailure_marker_8414, spec_31_2_1_type_parameter_arm_bounded_by_exception_and_the_marker) {
    expectOut(R"BZL(module M;

import System.IO;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Check
  public static method Fails<TEx>(body: () -> ()): bool
      where TEx: Exception, IFailure
    try
      body();
    catch
      TEx => return true;
    end;
    return false;
  end Fails;
end Check;

public class Program
  public static method RaiseConfig()
    throw new ConfigError("config");
  end RaiseConfig;

  public static method RaiseIo()
    throw new IOException("io");
  end RaiseIo;

  public static method Noop()
  end Noop;

  public static method Main()
    Console.WriteLine(Check.Fails<ConfigError>(lambda() => Program.RaiseConfig()));
    Console.WriteLine(Check.Fails<IOException>(lambda() => Program.RaiseIo()));
  end Main;
end Program;
)BZL", "True\nTrue\n");
}

// §14.2 (a type argument must satisfy its constraints) with §31.4 ("a class
// that does not implement `IFailure` makes no statement"): a user class that
// does not list the marker does not satisfy `where TEx: Exception, IFailure`,
// so the instantiation is a compile error at the call that names it.
BEZEL_TEST(ifailure_marker_8414, spec_14_2_unmarked_class_does_not_satisfy_the_marker_bound) {
    expectRejectedAt(R"BZL(module M;

public class AppError(message: string): Exception(message)
end AppError;

public class Check
  public static method Fails<TEx>(body: () -> ()): bool
      where TEx: Exception, IFailure
    try
      body();
    catch
      TEx => return true;
    end;
    return false;
  end Fails;
end Check;

public class Program
  public static method Noop()
  end Noop;

  public static method Main()
    var hit := Check.Fails<AppError>(lambda() => Program.Noop());
    Console.WriteLine(hit);
  end Main;
end Program;
)BZL", "Check.Fails<AppError>");
}

// §31.2.1: "A type parameter used as an arm type keeps its class bound:
// `where TEx: Exception, IFailure`, never the interface alone" — a parameter
// bounded by `IFailure` alone has no `Exception`-derived class bound, a
// compile error at the arm.
BEZEL_TEST(ifailure_marker_8414, spec_31_2_1_type_parameter_arm_bounded_by_the_marker_alone_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public class Check
  public static method Fails<TEx>(body: () -> ()): bool
      where TEx: IFailure
    try
      body();
    catch
      TEx => return true;
    end;
    return false;
  end Fails;
end Check;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "TEx => return true;", false);
}

// §30.9 with §31.2.3: "a task's fault ... [is] the same for an
// `IFailure`-marked exception", and an `IFailure` arm around an `await` takes
// a marked fault.
BEZEL_TEST(ifailure_marker_8414, spec_30_9_task_faulted_with_a_marked_exception_is_taken_at_the_await) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static async method Load(kind: int): Task<int>
    await Task.Delay(1);
    if kind = 1 then
      throw new ConfigError("bad reply");
    end if;
    return kind;
  end Load;

  public static async method Main(): Task
    using var t := Program.Load(1);
    try
      var n := await t;
      Console.WriteLine(n);
    catch
      IFailure => Console.WriteLine("failure at the await")
    end;
  end Main;
end Program;
)BZL", "failure at the await\n");
}

// §31.4: "Nothing else reads it. ... the reports of §32.8 and §33.3 are the
// same for an `IFailure`-marked exception" as for any other.  §33.3: an
// uncaught exception "produces exit code 70".
BEZEL_TEST(ifailure_marker_8414, spec_31_4_uncaught_marked_exception_exits_70_like_any_other) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Main()
    Console.WriteLine("before");
    throw new ConfigError("never caught");
  end Main;
end Program;
)BZL", "before\n", 70);
}

// §31.4: supersession "[is] the same for an `IFailure`-marked exception"; §31.2:
// an exception from a `finally` supersedes the in-flight one and records it in
// `SupersededChain`.  The replacement is the marked one and carries one
// superseded entry.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_marked_exception_from_a_finally_supersedes_an_unmarked_one) {
    expectOut(R"BZL(module M;

public class ConfigError(message: string): Exception(message), IFailure
end ConfigError;

public class Program
  public static method Main()
    try
      try
        throw new InvalidOperationException("the bug");
      finally
        throw new ConfigError("cleanup failed");
      end try;
    catch
      var ex: Exception => Console.WriteLine($"{ex.Message}: {ex is IFailure}: {ex.SupersededChain.Count}")
    end try;
  end Main;
end Program;
)BZL", "cleanup failed: True: 1\n");
}

// spec §2.3 (always-available names table, row "Standard exception types":
// "the failure marker `IFailure` ... whose module is `System` ... Shadowable:
// Yes"): "every other always-available name may be shadowed by local
// declarations ..., [and] the always-available one [is reached] by its
// module's qualified name (`System.Exception`; ...)".  A program declaring its
// own `IFailure` therefore gets ITS interface for the bare name, and
// `System.IFailure` is the built-in marker.  `IOException` is marked with the
// built-in one (stdlib §7.5), so the bare-name arm does not take it; a class
// listing the user's interface is not built-in-marked, so the qualified arm
// does not take it.  Spec: prints `builtin user other`.
BEZEL_TEST(ifailure_marker_8414, spec_2_3_user_declared_ifailure_shadows_the_builtin_and_system_ifailure_reaches_it) {
    expectOut(R"BZL(module M;

import System.IO;

public interface IFailure
end IFailure;

public class Mine(message: string): Exception(message), IFailure
end Mine;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new IOException("io"); end if;
    if kind = 2 then throw new Mine("mine"); end if;
    throw new InvalidOperationException("other");
  end Raise;

  public static method Main()
    for var kind in 1..3 do
      try
        Program.Raise(kind);
      catch
        System.IFailure => Console.Write("builtin "),
        IFailure => Console.Write("user "),
        Exception => Console.Write("other ")
      end;
    end for;
    Console.WriteLine("");
  end Main;
end Program;
)BZL", "builtin user other \n");
}

// ===========================================================================
// 2. WHO MAY CONFORM (spec §31.4 "Who may conform", v0.360).  The rejections
//    are also tracked by #8416; they are rows here because §31.4 states
//    them.
// ===========================================================================

// "a record ... that lists `IFailure` ... is a compile error at the
// declaration".
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_record_listing_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public record Reading(Value: int): IFailure;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public record Reading");
}

// "an enum".
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_enum_listing_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public enum Level: IFailure
  Low, High;
end Level;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public enum Level");
}

// "a choice".
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_choice_listing_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public choice Outcome: IFailure
  Ok,
  Failed(code: int);
end Outcome;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public choice Outcome");
}

// "a class outside the `Exception` family that lists `IFailure`".
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_class_outside_the_exception_family_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public class Reading: IFailure
end Reading;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public class Reading");
}

// "or an interface extending it" — a record implementing an interface that
// extends `IFailure` ("both restrictions then bind its implementers").
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_record_implementing_an_interface_extending_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public interface ITransient: IFailure
end ITransient;

public record Reading(Value: int): ITransient;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public record Reading");
}

// The same restriction for a class outside the `Exception` family
// implementing an interface that extends `IFailure`.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_non_exception_class_implementing_an_interface_extending_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public interface ITransient: IFailure
end ITransient;

public class Reading: ITransient
end Reading;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public class Reading");
}

// "a class with `OperationCanceledException` in its base chain may not
// implement it: listing `IFailure` ... on such a class is a compile error at
// the declaration" — the direct subclass.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_class_under_cancellation_listing_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public class Shutdown: OperationCanceledException, IFailure
end Shutdown;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public class Shutdown");
}

// The same, through a user base deriving from `OperationCanceledException`
// ("in its base chain").
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_class_whose_user_base_derives_from_cancellation_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public class Halt(message: string): OperationCanceledException(message)
end Halt;

public class RetryableHalt(message: string): Halt(message), IFailure
end RetryableHalt;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public class RetryableHalt");
}

// "listing `IFailure`, or an interface extending it" — under
// `OperationCanceledException` via the interface.
BEZEL_TEST(ifailure_marker_8414, spec_31_4_who_may_conform_class_under_cancellation_implementing_an_interface_extending_the_marker_is_rejected) {
    expectRejectedAt(R"BZL(module M;

public interface ITransient: IFailure
end ITransient;

public class Shutdown(message: string): OperationCanceledException(message), ITransient
end Shutdown;

public class Program
  public static method Main()
  end Main;
end Program;
)BZL", "public class Shutdown");
}

// ===========================================================================
// 3. THE LIBRARY CONFORMANCES (stdlib §1 "The failure marker", §2.17 table,
//    v0.360): "The `IFailure`-marked classes this document declares are
//    `IOException` and the classes deriving from it (§7.5),
//    `TimeoutException` (§6.1), `ChannelClosedException` and
//    `ChannelFullException` (§6.9)".  Each row throws the class (its
//    constructor surface is `Exception`'s three, spec §31.4) and the arm
//    takes it by the marker alone.
// ===========================================================================

#define IFAILURE_LIBRARY_ROW(NAME, IMPORT, CLASS, SECTION)                      \
    BEZEL_TEST(ifailure_marker_8414, NAME) {                                    \
        /* stdlib SECTION: CLASS is IFailure-marked */                          \
        expectOut(std::string("module M;\n\nimport ") + IMPORT +                \
                      ";\n\npublic class Program\n"                             \
                      "  public static method Main()\n"                         \
                      "    try\n"                                               \
                      "      throw new " CLASS "(\"m\");\n"                     \
                      "    catch\n"                                             \
                      "      IFailure => Console.WriteLine(\"failure\")\n"       \
                      "    end;\n"                                              \
                      "  end Main;\n"                                           \
                      "end Program;\n",                                         \
                  "failure\n");                                                 \
    }

IFAILURE_LIBRARY_ROW(stdlib_7_5_io_exception_is_marked, "System.IO", "IOException", "§7.5")
IFAILURE_LIBRARY_ROW(stdlib_7_5_file_not_found_exception_is_marked, "System.IO", "FileNotFoundException", "§7.5")
IFAILURE_LIBRARY_ROW(stdlib_7_5_directory_not_found_exception_is_marked, "System.IO", "DirectoryNotFoundException", "§7.5")
IFAILURE_LIBRARY_ROW(stdlib_7_5_end_of_stream_exception_is_marked, "System.IO", "EndOfStreamException", "§7.5")
IFAILURE_LIBRARY_ROW(stdlib_7_5_path_too_long_exception_is_marked, "System.IO", "PathTooLongException", "§7.5")
IFAILURE_LIBRARY_ROW(stdlib_6_1_timeout_exception_is_marked, "System.Threading", "TimeoutException", "§6.1")
IFAILURE_LIBRARY_ROW(stdlib_6_9_channel_closed_exception_is_marked, "System.Threading", "ChannelClosedException", "§6.9")
IFAILURE_LIBRARY_ROW(stdlib_6_9_channel_full_exception_is_marked, "System.Threading", "ChannelFullException", "§6.9")

// stdlib §7.5: the IO family "derives from `IOException`, which ... implements
// `IFailure`, so every member of the family is `IFailure`-marked", and an
// `IOException` arm still takes every member (the marker is added, not
// substituted).  Each member is raised twice: once under an `IFailure` arm
// and once under an `IOException` arm; both must take it.
BEZEL_TEST(ifailure_marker_8414, stdlib_7_5_io_family_is_taken_by_the_marker_arm_and_by_the_io_exception_arm) {
    expectOut(R"BZL(module M;

import System.IO;

public class Program
  public static method Raise(kind: int)
    if kind = 1 then throw new FileNotFoundException("a"); end if;
    if kind = 2 then throw new DirectoryNotFoundException("b"); end if;
    if kind = 3 then throw new EndOfStreamException("c"); end if;
    throw new PathTooLongException("d");
  end Raise;

  public static method Main()
    for var kind in 1..4 do
      try
        Program.Raise(kind);
      catch
        IFailure => Console.Write($"{kind}:marker ")
      end;
      try
        Program.Raise(kind);
      catch
        IOException => Console.Write("io ")
      end;
    end for;
    Console.WriteLine("");
  end Main;
end Program;
)BZL", "1:marker io 2:marker io 3:marker io 4:marker io \n");
}

// stdlib §6.9 (producer): `Send` on a closed channel raises
// `ChannelClosedException`, `IFailure`-marked ("the other end closed the
// channel").
BEZEL_TEST(ifailure_marker_8414, stdlib_6_9_send_on_a_closed_channel_raises_a_marked_exception) {
    expectOut(R"BZL(module M;

import System.Threading;

public sealed class Job
  public Id: int;
  public constructor(id: int) Id := id; end constructor;
end Job;

public class Program
  public static method Main()
    using var ch := new Channel<Job>();
    using var snd := ch.NewSender();
    ch.Close();
    try
      snd.Send(new Job(1));
    catch
      var f: IFailure => Console.WriteLine(f is ChannelClosedException)
    end;
  end Main;
end Program;
)BZL", "True\n");
}

// stdlib §6.9 (producer): synchronous `Send` on a full bounded channel raises
// `ChannelFullException`, `IFailure`-marked ("let its buffer fill").
BEZEL_TEST(ifailure_marker_8414, stdlib_6_9_send_on_a_full_channel_raises_a_marked_exception) {
    expectOut(R"BZL(module M;

import System.Threading;

public sealed class Job
  public Id: int;
  public constructor(id: int) Id := id; end constructor;
end Job;

public class Program
  public static method Main()
    using var ch := new Channel<Job>(1);
    using var snd := ch.NewSender();
    snd.Send(new Job(1));
    try
      snd.Send(new Job(2));
    catch
      var f: IFailure => Console.WriteLine(f is ChannelFullException)
    end;
  end Main;
end Program;
)BZL", "True\n");
}

// stdlib §1: "A program marks its own classes by the same test" and a class
// deriving from a marked library class "needs no listing" (§31.4 inheritance):
// a user class under `IOException` is marked without listing the marker.
BEZEL_TEST(ifailure_marker_8414, stdlib_7_5_user_class_under_io_exception_is_marked_without_listing) {
    expectOut(R"BZL(module M;

import System.IO;

public class SpoolError(message: string): IOException(message)
end SpoolError;

public class Program
  public static method Main()
    try
      throw new SpoolError("spool full");
    catch
      IFailure => Console.WriteLine("marked")
    end;
  end Main;
end Program;
)BZL", "marked\n");
}

// ===========================================================================
// 4. THE LIBRARY CLASSES THAT STATE NOTHING (stdlib §1, §2.17 row "No
//    statement": "text that does not parse and a document that does not
//    deserialize may be a user's typing or the program's own constant
//    (`FormatException`, `SerializationException`); ... (`ArgumentException`,
//    `InvalidOperationException`, `KeyNotFoundException`,
//    `OverflowException`)").  Each passes an `IFailure` arm.
// ===========================================================================

BEZEL_TEST(ifailure_marker_8414, stdlib_4_8_key_not_found_exception_passes_an_ifailure_arm) {
    expectOut(R"BZL(module M;

public class Program
  public static method Main()
    using var d := new Dictionary<string, int>();
    try
      try
        _ := d["missing"];
      catch
        IFailure => Console.WriteLine("taken as a failure")
      end;
    catch
      KeyNotFoundException => Console.WriteLine("missing key passed")
    end;
  end Main;
end Program;
)BZL", "missing key passed\n");
}

BEZEL_TEST(ifailure_marker_8414, stdlib_1_invalid_operation_from_first_on_empty_passes_an_ifailure_arm) {
    expectOut(R"BZL(module M;

public class Program
  public static method Main()
    using var xs := new Array<int>();
    try
      try
        _ := xs.First();
      catch
        IFailure => Console.WriteLine("taken as a failure")
      end;
    catch
      InvalidOperationException => Console.WriteLine("empty collection passed")
    end;
  end Main;
end Program;
)BZL", "empty collection passed\n");
}

BEZEL_TEST(ifailure_marker_8414, stdlib_2_17_overflow_from_arithmetic_passes_an_ifailure_arm) {
    expectOut(R"BZL(module M;

public class Program
  public static method Add(a: int, b: int): int => a + b;

  public static method Main()
    try
      try
        Console.WriteLine(Program.Add(int.MaxValue, 1));
      catch
        IFailure => Console.WriteLine("taken as a failure")
      end;
    catch
      OverflowException => Console.WriteLine("overflow passed")
    end;
  end Main;
end Program;
)BZL", "overflow passed\n");
}

BEZEL_TEST(ifailure_marker_8414, stdlib_2_17_contract_violation_passes_an_ifailure_arm) {
    expectOut(R"BZL(module M;

public class Port
  public static method Check(n: int): int
    requires(n > 0)

    return n;
  end Check;
end Port;

public class Program
  public static method Main()
    try
      try
        var zero := 0;
        _ := Port.Check(zero);
      catch
        IFailure => Console.WriteLine("taken as a failure")
      end;
    catch
      ContractViolationException => Console.WriteLine("violation passed")
    end;
  end Main;
end Program;
)BZL", "violation passed\n");
}
