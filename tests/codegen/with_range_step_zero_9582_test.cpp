// Pin tests for issue #9582: a `with` over a range could give it a step of
// zero, which a range expression rejects.
//
// Spec §16.4 (v0.368): "A `with` over a range (§9.5) makes the same check on a
// `Step` it replaces: `r with(Step := 0)` is a compile error at the `with`
// expression, and a computed zero raises `OverflowException` there." §9.5 says
// the same of the compiler-intrinsic `Range<T>`.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <sstream>
#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {
// The source lines of the zero-step compile errors of `src`, as "5 7 9 ";
// "<ran>" when the program compiled. The AOT harness hands back the compiler's
// whole report, one `<path>/prog.bzl:LINE:COL: text` line per error.
std::string zeroStepErrorLines9582(const std::string& src) {
    auto r = runAot(src);
    if (r.ran) return "<ran>";
    std::string report;
    for (const auto& d : r.diagnostics.diagnostics()) report += d.message + "\n";
    std::istringstream in(report);
    std::string line;
    std::string lines;
    while (std::getline(in, line)) {
        if (line.find("sets a range's `Step` to zero is a compile error") ==
            std::string::npos) {
            continue;
        }
        const auto at = line.find("prog.bzl:");
        if (at == std::string::npos) continue;
        const auto from = at + std::string("prog.bzl:").size();
        lines += line.substr(from, line.find(':', from) - from) + " ";
    }
    return lines;
}
}  // namespace

// A literal, a folded expression, a `const` and a `-0` over an open-ended
// range.
BEZEL_TEST(with_range_step_zero_9582, constant_zero_is_a_compile_error_spec_16_4) {
    BEZEL_EXPECT_EQ(zeroStepErrorLines9582(R"BZL(module M;
public class Program
  public static method Main(): int
    var r := 0..<10;
    var a := r with(Step := 0);
    const Z: long := 0L;
    var b := r with(Step := 2 - 2);
    var c := r with(Step := Z);
    var d := (3..) with(Step := -0, Start := 1);
    return 0;
  end Main;
end Program;
)BZL"),
                    "5 7 8 9 ");
}

// The source's type is a type parameter: each instantiation as a range is
// checked, through a chain of generics and through a class's parameter.
BEZEL_TEST(with_range_step_zero_9582,
           constant_zero_is_a_compile_error_at_a_generic_instantiation_spec_16_4) {
    BEZEL_EXPECT_EQ(zeroStepErrorLines9582(R"BZL(module M;
public class Box<T>
  public static method Flat(x: T): T => x with(Step := 0);
end Box;
public class Program
  private static method G<T>(x: T): T => x with(Step := 1 - 1);
  private static method F<T>(x: T): T => G<T>(x);
  public static method Main(): int
    var r := F(0..<10);
    var q := Box<Range<int>>.Flat(0..<10);
    return 0;
  end Main;
end Program;
)BZL"),
                    "9 10 ");
}

// Values known only at run time, of `int`, `long`, `uint` and `byte` type,
// over a closed, an open-ended and a `char` range and in a generic method.
// Every replacement is evaluated before the check.
BEZEL_TEST(with_range_step_zero_9582, computed_zero_raises_overflow_spec_16_4) {
    auto r = runAotChecked(R"BZL(
module M;
public class Program
  private static method Zero(): int
    Console.Write("z ");
    return 0;
  end Zero;
  private static method End(): int
    Console.Write("e ");
    return 7;
  end End;
  private static method Stepped<T>(x: T, n: int): T => x with(Step := n);
  public static method Main(): int
    var r := 0..<10;
    var open := 3..;
    var chars := 'a'..'e';
    var n: long := 0L;
    var u: uint := 0;
    var b: byte := 0;
    try
      var t := r with(Step := Zero(), End := End());
      Console.WriteLine($"made {t.Step}");
    catch
      var x: OverflowException => Console.WriteLine("OVF");
    end try;
    try
      var t := open with(Step := n);
      Console.WriteLine($"made {t.Step}");
    catch
      var x: OverflowException => Console.WriteLine("OVF");
    end try;
    try
      var t := chars with(Step := u);
      Console.WriteLine($"made {t.Step}");
    catch
      var x: OverflowException => Console.WriteLine("OVF");
    end try;
    try
      var t := r with(IsEndInclusive := true, Step := b);
      Console.WriteLine($"made {t.Step}");
    catch
      var x: OverflowException => Console.WriteLine("OVF");
    end try;
    try
      var t := Stepped(r, Zero());
      Console.WriteLine($"made {t.Step}");
    catch
      var x: OverflowException => Console.WriteLine("OVF");
    end try;
    Console.WriteLine($"{Stepped(r, 3).Step} {(open with(Step := 2)).Step}");
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "z e OVF\nOVF\nOVF\nOVF\nz OVF\n3 2\n");
}
