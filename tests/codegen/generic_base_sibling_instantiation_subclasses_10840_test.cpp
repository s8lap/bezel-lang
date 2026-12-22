// Regression test for issue #10840 — a NON-generic subclass of ONE
// instantiation of a generic base (`class BoxS: Box<string>`) was taken as a
// dispatch candidate of a receiver typed at ANOTHER instantiation
// (`Box<double>`), so a module with two such subclasses that override the same
// virtual member failed LLVM's verifier ("SIToFP source must be integer or
// integer vector", "ret double ..." in a function returning ptr, "GEP base
// pointer is not a vector" on a record) and the program never compiled.
//
// THE RULE. §12.1 (v0.363): an override runs for receivers of its OWN class;
// §14.1: a generic class instantiates its base with CONCRETE type arguments, so
// `BoxS: Box<string>` is a `Box<string>` and is NOT a `Box<double>`; §12.9: a
// receiver's dynamic type is an instantiation of its static type.
//
// THE DEFECT. emitVirtualGenericDispatch (src/codegen/LlvmBackend_Calls2.cpp)
// enumerates candidate classes by declaration (`isSubclassOf`). Only a GENERIC
// link below the static type went through deriveDescendantGenericSubst, whose
// #10813 check drops a class pinned to a different instantiation; a
// NON-generic subclass skipped it, so BoxS's override was specialized under
// the CALL SITE's substitution (`BoxS$Take$spec(ptr, double)`) while its body
// is written over `string`.
//
// Related: #10813 (the generic-link twin), #10788, #10817.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Compiled, the sanitizer leg really ran, exited 0, printed EXACTLY the
// expected output, no AddressSanitizer report.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

}  // namespace

// THE MINIMISED REPRO: two non-generic subclasses of two instantiations of one
// generic base, each overriding the same virtual member.
//
// FAIL-WITHOUT (base r30-c1): "SIToFP source must be integer or integer
// vector ... sitofp ptr @.bz.str to double" -> "IR verification failed".
// PASS-WITH: each receiver runs its OWN override, with its own parameter type.
BEZEL_TEST(generic_base_sibling_instantiation_subclasses_10840,
           two_instantiations_two_overrides_each_runs_its_own_12_1_14_1) {
    ranAndPrinted(runAotChecked(R"(
module M;
import System;
public class Box<T>
  public virtual method Take(v: T): string
    return "base";
  end Take;
  public method Run(v: T): string
    return this.Take(v);
  end Run;
end Box;
public class BoxD: Box<double>
  public override method Take(v: double): string
    return "d";
  end Take;
end BoxD;
public class BoxS: Box<string>
  public override method Take(v: string): string
    return "s:" + v;
  end Take;
end BoxS;
public class Program
  public static method Main(): int
    var d := new BoxD();
    var s := new BoxS();
    Console.WriteLine(d.Run(1.5));
    Console.WriteLine(s.Run("x"));
    return 0;
  end Main;
end Program;
)"), "d\ns:x\n");
}

// THE ISSUE'S OWN SHAPE (rev-m129 §8): FIVE subclasses of one generic base in
// one module — Box<int>, Box<long>, Box<double>, Box<string>, Box<Pt> — each
// with a protected override (§12.1, v0.365: a `private` base member is no
// override target). Every one must run its own body.
//
// FAIL-WITHOUT: the same IR verification failure ("GEP base pointer is not a
// vector ... %record.Pt").
// PASS-WITH: int, long, double, string:x, rec.
BEZEL_TEST(generic_base_sibling_instantiation_subclasses_10840,
           five_instantiations_five_protected_overrides_12_1_14_1_13_1) {
    ranAndPrinted(runAotChecked(R"(
module M;
import System;

public record Pt(X: int, Y: int)
end Pt;

public class Box<T>
  protected virtual method Take(v: T): string
    return "base";
  end Take;
  public method Run(v: T): string
    return this.Take(v);
  end Run;
end Box;

public class BoxI: Box<int>
  protected override method Take(v: int): string
    return "int";
  end Take;
end BoxI;

public class BoxL: Box<long>
  protected override method Take(v: long): string
    return "long";
  end Take;
end BoxL;

public class BoxD: Box<double>
  protected override method Take(v: double): string
    return "double";
  end Take;
end BoxD;

public class BoxS: Box<string>
  protected override method Take(v: string): string
    return "string:" + v;
  end Take;
end BoxS;

public class BoxR: Box<Pt>
  protected override method Take(v: Pt): string
    return "rec";
  end Take;
end BoxR;

public class Program
  public static method Main(): int
    var bi := new BoxI();
    var bl := new BoxL();
    var bd := new BoxD();
    var bs := new BoxS();
    var br := new BoxR();
    Console.WriteLine(bi.Run(1));
    Console.WriteLine(bl.Run(2L));
    Console.WriteLine(bd.Run(1.5));
    Console.WriteLine(bs.Run("x"));
    Console.WriteLine(br.Run(new Pt(1, 2)));
    return 0;
  end Main;
end Program;
)"), "int\nlong\ndouble\nstring:x\nrec\n");
}
