// Regression test for issue #10814 — a generic class's STATIC member reached
// through an EXPLICIT INSTANTIATION (`Client<R>.Run(b, r)`) made bezelc
// SEGFAULT while compiling the program, whenever the class hierarchy carried
// a §12.1 WIDENED OVERRIDE.
//
// THE RULE (§22.12, §14.1, §12.1; v0.363): a generic type's static members
// are reached with explicit type arguments (`Client<R>.Run(...)`), and each
// instantiation is monomorphized at those arguments (§14.1). §12.1 admits an
// override that widens a parameter: the base declares `M(x: T)`, the override
// declares `M(x: T?)`. The dispatch must run the override's body with the
// argument's VALUE (§7.2's tagged nullable record), never with the erased
// placeholder.
//
// THE DEFECT. The base's erased TEMPLATE body (the `i32`-placeholder copy of
// `Client<K>.Run` that every generic class member also gets) dispatches
// `b.M(x)` on a generic receiver. The dispatch builds the widened override's
// specialization with the argument it has — the ERASED `i32` placeholder of
// the erased template — while the override's own body reads that parameter as
// the tagged `{ i8, %record.R }` carrier (§7.2). The specialization's
// signature and its body therefore disagreed, and the compiler CRASHED inside
// the body: `CreateExtractValue` on a non-aggregate (`i32`) —
//
//     #0 llvm::Value::setName
//     #1 llvm::ExtractValueInst::ExtractValueInst
//     #3 llvm::IRBuilderBase::CreateExtractValue
//     #4 bezel::codegen::Emitter::nullablePrimHasValue
//     #5 bezel::codegen::Emitter::lowerExprInner
//
// MEASURED on r30-c1 (the base this lane branched from): `bezelc` exits 139
// (SIGSEGV) on the issue's own repro; the same program compiles and prints
// "dnm" with the fix.
//
// THE FIX (src/codegen/LlvmBackend_Calls2.cpp, `emitVirtualGenericDispatch`'s
// branch builder). A branch whose argument CANNOT be adapted to the widened
// formal's carrier is not built: its specialization would have a signature its
// own body does not read, so the branch is refused and the dispatch declines
// (the fallback it already takes when a candidate cannot be specialized,
// #5124). The MONOMORPHIZED call site is unaffected — there the argument
// carries the concrete payload and the wrap applies — so the program runs the
// override's body with the record's own value.
//
// ORACLE. `runAotChecked` (generated-code ASan + LeakSanitizer). The program
// is leak-clean: the record and the instance it creates are released at their
// scope ends, so the strict oracle holds.
//
// Cite: spec §12.1 (the override's parameter-nullability widening), §7.2
// (nullable value types / the tagged nullable record), §14.1 (generic
// declarations and instantiation), §22.12 (static members of a generic type),
// §28.9 (reclamation), v0.363.
// Related: #10784 (the widened override of a generic class's virtual member),
// #10796 (the vtable-side widening thunk of the same family), #10788 (the
// vtable path's widened-override argument, a separate open defect).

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

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires, and
// the compile-crash report the harness writes when the forked compiler died.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: the COMPILER did not crash, the sanitizer leg
// really ran (a toolchain SKIP fails the row instead of passing it silently),
// it exited normally with the program's own exit code, it printed EXACTLY the
// expected output, and no AddressSanitizer report fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    // The base's outcome was a COMPILER CRASH, isolated by the harness as a
    // compile CRASH (the program never ran). Name it, so a regression reads as
    // "the compiler crashed" and not as a generic failure.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("compiler CRASHED") ==
                      std::string::npos);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

}  // namespace

// THE ISSUE'S OWN REPRO: a generic class's STATIC member reached through an
// explicit instantiation, in a hierarchy that carries a §12.1 widened
// override.
//
// FAIL-WITHOUT (base r30-c1): the COMPILER SEGFAULTS (exit 139) — the
// widened override's specialization is built with the erased `i32`
// placeholder and its body extracts the carrier's tag field from it.
//
// PASS-WITH: "dnm" — the widened override ran, with the record's own Name
// ("nm") behind the "d" prefix.
BEZEL_TEST(generic_static_member_widened_override_dispatch_10814,
           issue_repro_generic_static_member_explicit_instantiation_12_1_14_1) {
    ranAndPrinted(runAotChecked(R"(
module M;
record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.Name;
  end M;
end E;
public class Client<K>
  public static method Run(b: VB<K>, x: K): string
    return b.M(x);
  end Run;
end Client;
public class Program
  public static method Main(): int
    var b: VB<R> := new E<int>();
    var r := new R("nm", 3);
    Console.WriteLine(Client<R>.Run(b, r));
    return 0;
  end Main;
end Program;
)"), "dnm\n");
}

// THE SAME SHAPE, OVER 200 ITERATIONS: the widened override's body runs for
// every receiver, so the value is the sum of the 200 answers' lengths ("dnm"
// is three characters — 600 in all), and the strict oracle (generated-code
// ASan + LeakSanitizer) checks that the fix's own generated code neither
// leaks nor misreads memory.
//
// FAIL-WITHOUT: the same COMPILER SEGFAULT (the erased template's dispatch
// crashes before the program is ever compiled).
//
// PASS-WITH: 600.
BEZEL_TEST(generic_static_member_widened_override_dispatch_10814,
           two_hundred_calls_through_the_widened_override_are_leak_clean_12_1_14_1_28_9) {
    ranAndPrinted(runAotChecked(R"(
module M;
record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.Name;
  end M;
end E;
public class Client<K>
  public static method Run(b: VB<K>, x: K): string
    return b.M(x);
  end Run;
end Client;
public class Program
  public static method Main(): int
    var i := 0;
    var n := 0;
    while i < 200 do
      var b: VB<R> := new E<int>();
      var r := new R("nm", i);
      n := n + Client<R>.Run(b, r).Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "600\n");
}
