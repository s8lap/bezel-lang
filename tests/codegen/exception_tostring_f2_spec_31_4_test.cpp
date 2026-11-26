// Milestone step 1 (spec-derived tests first) for ergonomics feature F2, #3302:
// `Exception.ToString()` (proposal 0113). EXPECTED RED on r30-c1.
//
// Spec: language spec §31.4 "Standard exception types" (the `ToString()`
// paragraph and the `Exception` surface listing), §31.2 (supersession is
// recorded in `SupersededChain`), §8.5 (the class default it replaces),
// §18.5 (a bare interpolation hole dispatches to `ToString()`), §33.3 (the
// uncaught report is NOT a call to `ToString()`), all at v0.360.
//
// The rendering's ARRANGEMENT is implementation-defined (§31.4: separators,
// line breaks, indentation, which chain first), so no row pins a layout. Each
// row asserts only what §31.4 requires a rendering to CONTAIN, to ORDER (a
// chain renders in that chain's own order) and to DISTINGUISH (a cause entry
// from a superseded entry), by having the Bezel program test its own
// rendering with `Contains` / `IndexOf` and print one line of 0/1 flags.
//
// Each row's expected stdout is the all-ones line the spec sentence implies;
// the premise counts (`chain-first=`, `superseded-count=` ...) print values
// the SPEC fixes (§31.4 snapshot chaining, §31.2 record-before-drop), so a row
// cannot pass by an empty chain.
//
// Rows are named for the §31.4 sentence they derive from; see the commit body
// for the sentence-to-row table, the per-row RED mode on r30-c1, and the open
// spec questions.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/wait.h>

#include "driver/Driver.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

std::string stripTrailingNewline(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

// Compile + run `program` through the real AOT driver; the program must run to
// completion (exit 0) and print exactly `expected` (trailing newline ignored).
void expectStdout(const std::string& program, const std::string& expected) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    const std::string got = stripTrailingNewline(r.stdoutText);
    if (got != expected) {
        bezel::test::currentTestFailed() = true;
        std::cout << "    stdout mismatch\n    expected: " << expected
                  << "\n    actual:   " << got << "\n";
        for (const auto& d : r.diagnostics.diagnostics())
            std::cout << "    diagnostic: " << d.message << "\n";
    }
}

// --- stderr capture for the §33.3 rows (runAot returns stdout only) ---------

static const std::filesystem::path& wtDirF2Tostring() {
    return wtScratchDir("wt-f2-tostring");
}

struct RunOutcome {
    bool compiled = false;
    int exitCode = -1;
    std::string stderrText;
};

RunOutcome compileAndRunCapturingStderr(const std::string& source) {
    auto dir = wtDirF2Tostring();
    std::string stem = unique_stem("bezel_f2_tostring");
    std::string src = (dir / (stem + ".bzl")).string();
    std::string exe = (dir / stem).string();
    std::string errf = (dir / (stem + ".stderr")).string();
    {
        std::ofstream out(src);
        out << source;
    }
    RunOutcome outcome;
    bezel::Driver driver;
    bezel::CompileResult r = driver.compileFile(src, exe);
    if (r.success) {
        outcome.compiled = true;
        std::string cmd = exe + " > /dev/null 2> " + errf;
        int status = std::system(cmd.c_str());
        if (status != -1 && WIFEXITED(status)) outcome.exitCode = WEXITSTATUS(status);
        std::ifstream in(errf);
        outcome.stderrText.assign(std::istreambuf_iterator<char>(in),
                                  std::istreambuf_iterator<char>());
    }
    std::remove(src.c_str());
    std::remove(exe.c_str());
    std::remove(errf.c_str());
    return outcome;
}

bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

int occurrences(const std::string& hay, const std::string& needle) {
    int n = 0;
    for (size_t p = hay.find(needle); p != std::string::npos;
         p = hay.find(needle, p + needle.size()))
        ++n;
    return n;
}

}  // namespace

// §31.4 (v0.360): "A conforming rendering contains: the receiver's qualified
// type name ...; the receiver's Message, when it is non-empty". The issue
// #3302 repro: a caught FormatException("bad digit"). The qualified name of a
// built-in exception is `System.<Name>` (stdlib §2.17: "whose module is
// `System`"; §8.5/§2.13 FullName rendering).
BEZEL_TEST(codegen_exc_tostring_f2, type_and_message_issue_3302_repro_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  private static method Report(ex: Exception)
    var s := ex.ToString();
    var t := s.Contains("System.FormatException");
    var m := s.Contains("bad digit");
    Console.WriteLine($"type={B(t)} message={B(m)}");
  end Report;

  public static method Main()
    try
      throw new FormatException("bad digit");
    catch
      var ex: FormatException => Report(ex)
    end try;
  end Main;
end Program;
)BZL",
                 "type=1 message=1");
}

// §18.5 / §8.5 / §31.4: a hole without a format spec formats via the value's
// ordinary ToString(), by virtual dispatch; for an Exception that is the
// declared override, so `$"{ex}"` is the same string as `ex.ToString()` and
// carries the Message (Guide 02: "the hole dispatches to Exception.ToString():
// qualified type name, message, both chains").
BEZEL_TEST(codegen_exc_tostring_f2, interpolation_hole_dispatches_to_exception_tostring_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  private static method Report(ex: Exception)
    var viaCall := ex.ToString();
    var viaHole := $"{ex}";
    var same := viaHole = viaCall;
    var m := viaHole.Contains("state is stale");
    Console.WriteLine($"same={B(same)} message={B(m)}");
  end Report;

  public static method Main()
    try
      throw new InvalidOperationException("state is stale");
    catch
      var ex: InvalidOperationException => Report(ex)
    end try;
  end Main;
end Program;
)BZL",
                 "same=1 message=1");
}

// §31.4: the override replaces §8.5's class default "for Exception and for
// every type deriving from it": a user class deriving from Exception (and one
// deriving from that class), with no ToString of its own, renders its module-
// path-qualified name (`Rows.AppError`) AND its Message, called through an
// Exception-typed borrow (virtual dispatch).
BEZEL_TEST(codegen_exc_tostring_f2, user_derived_exception_qualified_name_and_message_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class AppError: Exception
  public constructor(message: string)
    base(message);
  end constructor;
end AppError;

public class DeepError: AppError
  public constructor(message: string)
    base(message);
  end constructor;
end DeepError;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  private static method Report(label: string, ex: Exception)
    var s := ex.ToString();
    var t := s.Contains($"Rows.{label}");
    var m := s.Contains("disk full");
    Console.WriteLine($"{label}: type={B(t)} message={B(m)}");
  end Report;

  public static method Main()
    using var a := new AppError("disk full");
    using var d := new DeepError("disk full");
    Report("AppError", a);
    Report("DeepError", d);
  end Main;
end Program;
)BZL",
                 "AppError: type=1 message=1\nDeepError: type=1 message=1");
}

// §31.4: "The call is an ordinary borrow of the receiver, admissible on a
// caught exception, and its result is a string (§28.9) that may outlive the
// arm exactly as a copied Message may (§31.1)". The string is stored out of
// the catch arm and read after it.
BEZEL_TEST(codegen_exc_tostring_f2, result_may_outlive_the_arm_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var saved := "";
    try
      throw new ArgumentException("bad width");
    catch
      var ex: ArgumentException => do saved := ex.ToString(); end
    end try;
    var t := saved.Contains("System.ArgumentException");
    var m := saved.Contains("bad width");
    Console.WriteLine($"type={(if t then "1" else "0")} message={(if m then "1" else "0")}");
  end Main;
end Program;
)BZL",
                 "type=1 message=1");
}

// §31.4: the rendering contains "every entry of the receiver's CauseChain ...
// Each entry renders its ExceptionInfo's TypeName and its Message when that is
// non-empty". A (message, cause) exception renders its own type and message
// AND the cause's type and message.
BEZEL_TEST(codegen_exc_tostring_f2, cause_chain_entry_renders_type_and_message_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  public static method Main()
    using var cause := new FormatException("bad digit");
    using var outer := new InvalidOperationException("load failed", cause);
    var s := outer.ToString();
    var ot := s.Contains("System.InvalidOperationException");
    var om := s.Contains("load failed");
    var ct := s.Contains("System.FormatException");
    var cm := s.Contains("bad digit");
    Console.WriteLine($"outer-type={B(ot)} outer-message={B(om)} cause-type={B(ct)} cause-message={B(cm)}");
  end Main;
end Program;
)BZL",
                 "outer-type=1 outer-message=1 cause-type=1 cause-message=1");
}

// §31.4: every CauseChain entry is rendered "in that chain's order (outermost
// cause first)". A three-level chain top -> mid -> root: CauseChain is [mid,
// root] (§31.4: "outermost cause first, flattened"), so mid's message appears
// before root's in the rendering.
BEZEL_TEST(codegen_exc_tostring_f2, cause_chain_renders_in_chain_order_outermost_first_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  public static method Main()
    using var root := new FormatException("msg-root");
    using var mid := new InvalidOperationException("msg-mid", root);
    using var top := new Exception("msg-top", mid);
    var s := top.ToString();
    var im := s.IndexOf("msg-mid");
    var ir := s.IndexOf("msg-root");
    Console.WriteLine($"chain-first={top.CauseChain[0].Message} mid-found={B(im >= 0)} root-found={B(ir >= 0)} mid-before-root={B(im >= 0 and ir >= 0 and im < ir)}");
  end Main;
end Program;
)BZL",
                 "chain-first=msg-mid mid-found=1 root-found=1 mid-before-root=1");
}

// §31.4: "a derived class may override further, as any class may ... the
// override is not sealed", and the member is not pure (a derived override that
// composes user-declared state compiles). `base.ToString()` inside the
// override reaches Exception's own rendering: type name and Message.
BEZEL_TEST(codegen_exc_tostring_f2, derived_override_composes_with_base_rendering_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class WrappedError: Exception
  public constructor(message: string)
    base(message);
  end constructor;

  public override method ToString(): string => $"[{base.ToString()}]";
end WrappedError;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  public static method Main()
    using var w := new WrappedError("quota exceeded");
    var s := w.ToString();
    var open := s.StartsWith("[");
    var close := s.EndsWith("]");
    var t := s.Contains("Rows.WrappedError");
    var m := s.Contains("quota exceeded");
    Console.WriteLine($"wrapped={B(open and close)} type={B(t)} message={B(m)}");
  end Main;
end Program;
)BZL",
                 "wrapped=1 type=1 message=1");
}

// §31.4: the rendering contains "every entry of its SupersededChain ... Each
// entry renders its ExceptionInfo's TypeName and its Message". A throwing
// `when` guard (§31.2.1) supersedes the in-flight
// InvalidOperationException("sup-first") with FormatException("sup-second")
// (§31.2 record-before-drop): the superseding exception renders its own type
// and message AND the superseded one's.
BEZEL_TEST(codegen_exc_tostring_f2, superseded_chain_entry_renders_type_and_message_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  private static method Explode(): bool
    throw new FormatException("sup-second");
  end Explode;

  private static method Report(ex: Exception)
    var s := ex.ToString();
    var st := s.Contains("System.FormatException");
    var sm := s.Contains("sup-second");
    var ft := s.Contains("System.InvalidOperationException");
    var fm := s.Contains("sup-first");
    Console.WriteLine($"superseded-count={ex.SupersededChain.Count} own-type={B(st)} own-message={B(sm)} lost-type={B(ft)} lost-message={B(fm)}");
  end Report;

  public static method Main()
    try
      try
        throw new InvalidOperationException("sup-first");
      catch
        var inner: InvalidOperationException when Explode() => Console.WriteLine("not reached")
      end try;
    catch
      var outer: FormatException => Report(outer)
    end try;
  end Main;
end Program;
)BZL",
                 "superseded-count=1 own-type=1 own-message=1 lost-type=1 lost-message=1");
}

// §31.4: SupersededChain entries render "in that chain's order (earliest-
// superseded first)". Two supersessions (sup-first, then sup-A, both lost to
// ArgumentException sup-B) leave the chain [sup-first, sup-A] (§31.2:
// "supersession order, earliest first").
BEZEL_TEST(codegen_exc_tostring_f2, superseded_chain_renders_earliest_superseded_first_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  private static method FailA(): bool
    throw new FormatException("sup-A");
  end FailA;

  private static method FailB(): bool
    throw new ArgumentException("sup-B");
  end FailB;

  private static method Report(ex: Exception)
    var s := ex.ToString();
    var i0 := s.IndexOf("sup-first");
    var i1 := s.IndexOf("sup-A");
    Console.WriteLine($"count={ex.SupersededChain.Count} first={ex.SupersededChain[0].Message} second={ex.SupersededChain[1].Message} first-found={B(i0 >= 0)} A-found={B(i1 >= 0)} earliest-first={B(i0 >= 0 and i1 >= 0 and i0 < i1)}");
  end Report;

  public static method Main()
    try
      try
        try
          throw new InvalidOperationException("sup-first");
        catch
          var a: InvalidOperationException when FailA() => Console.WriteLine("not reached")
        end try;
      catch
        var b: FormatException when FailB() => Console.WriteLine("not reached")
      end try;
    catch
      var c: ArgumentException => Report(c)
    end try;
  end Main;
end Program;
)BZL",
                 "count=2 first=sup-first second=sup-A first-found=1 A-found=1 earliest-first=1");
}

// §31.4: "a non-empty CauseChain is distinguishable from a non-empty
// SupersededChain in the output, their orderings meaning different things".
// The same (type, message) entry, FormatException("same"), sits in one
// exception's CauseChain and in another's SupersededChain (the two carriers
// are otherwise both Exception("top")); the two renderings must differ.
BEZEL_TEST(codegen_exc_tostring_f2, cause_and_superseded_entries_are_distinguishable_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  // Renders the same (type, message) entry once as a cause and once as a superseded exception.
  private static method Fail(): bool
    throw new Exception("top");
  end Fail;

  public static method Main()
    using var lost := new FormatException("same");
    using var asCause := new Exception("top", lost);
    var causeText := asCause.ToString();
    var supText := "";
    try
      try
        throw new FormatException("same");
      catch
        var inner: FormatException when Fail() => Console.WriteLine("not reached")
      end try;
    catch
      var outer: Exception => do supText := outer.ToString(); end
    end try;
    Console.WriteLine($"causes={asCause.CauseChain.Count} differ={B(causeText <> supText)}");
  end Main;
end Program;
)BZL",
                 "causes=1 differ=1");
}

// §31.4: "every entry of its CauseChain ... and every entry of its
// SupersededChain ..., beside the causes rather than merged with them, the two
// chains being independent": an exception that carries BOTH chains renders the
// cause and the superseded entry, plus its own type and message.
BEZEL_TEST(codegen_exc_tostring_f2, both_chains_render_beside_each_other_spec_31_4) {
    expectStdout(R"BZL(
module Rows;

public class Program
  private static method B(c: bool): string => (if c then "1" else "0");

  private static method Fail(): bool
    using var cause := new FormatException("both-cause");
    throw new OverflowException("both-top", cause);
  end Fail;

  private static method Report(ex: Exception)
    var s := ex.ToString();
    var t := s.Contains("System.OverflowException");
    var top := s.Contains("both-top");
    var c := s.Contains("both-cause");
    var l := s.Contains("both-lost");
    Console.WriteLine($"causes={ex.CauseChain.Count} superseded={ex.SupersededChain.Count} type={B(t)} message={B(top)} cause={B(c)} lost={B(l)}");
  end Report;

  public static method Main()
    try
      try
        throw new InvalidOperationException("both-lost");
      catch
        var inner: InvalidOperationException when Fail() => Console.WriteLine("not reached")
      end try;
    catch
      var outer: OverflowException => Report(outer)
    end try;
  end Main;
end Program;
)BZL",
                 "causes=1 superseded=1 type=1 message=1 cause=1 lost=1");
}

// §33.3 / §31.4: the uncaught report's content is "the exception's type,
// message, stack trace, CauseChain, and SupersededChain" — "the list just
// given; it is not defined as a call to ToString()". An exception class that
// declares its OWN ToString() therefore does not change the report: the report
// still names the exception's type and message and carries none of the
// override's text. Exit code 70.
BEZEL_TEST(codegen_exc_tostring_f2, uncaught_report_ignores_a_user_tostring_override_spec_33_3) {
    auto o = compileAndRunCapturingStderr(R"BZL(
module Rows;

public class Boom: Exception
  public constructor(message: string)
    base(message);
  end constructor;

  public override method ToString(): string
    Console.WriteLine("OVERRIDE-INVOKED");
    return "OVERRIDE-TEXT";
  end ToString;
end Boom;

public class Program
  public static method Main()
    throw new Boom("report-message");
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 70);
    BEZEL_EXPECT_TRUE(contains(o.stderrText, "Boom"));
    // No `report-message` assert on purpose: an uncaught USER-derived
    // exception prints only its type name on r30-c1 even without a ToString
    // override (open #8548, campaign:builtin-call-admission), which is not
    // F2's to fix. The type name and the absence of the override text are
    // the F2-owned part of this row.
    BEZEL_EXPECT_FALSE(contains(o.stderrText, "OVERRIDE-TEXT"));
}

// CONTROL (green on r30-c1; one of this file's two named gtest controls,
// because stderr is not a channel a corpus `run` case can assert). §33.3: the
// report prints the exception's message and its CauseChain entries once each.
// A plausible wrong fix — routing the report through the new virtual
// ToString(), which itself renders the message and the chain — prints each
// twice (the issue's "double-print shape"). Exit code 70.
BEZEL_TEST(codegen_exc_tostring_f2, control_uncaught_report_prints_message_and_cause_once_spec_33_3) {
    auto o = compileAndRunCapturingStderr(R"BZL(
module Rows;

public class Program
  public static method Main()
    using var cause := new FormatException("uniq-inner");
    throw new InvalidOperationException("uniq-outer", cause);
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 70);
    BEZEL_EXPECT_EQ(occurrences(o.stderrText, "uniq-outer"), 1);
    BEZEL_EXPECT_EQ(occurrences(o.stderrText, "uniq-inner"), 1);
}
