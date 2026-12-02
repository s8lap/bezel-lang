// Sema — #10063 / #10052, §14.2 *Interface conformance*, §22.6 *Overloading*,
// §27.6 (v0.361). Follow-ups of #10039.
//
// #10063: a call through a bare type parameter bounded by an interface that
// EXTENDS another did not see the inherited interface's same-name overload
// (the bound's own hierarchy walk followed class bases only). §14.2: "Inside
// the generic body, T's surface includes IFoo's members"; an interface's
// members include those of the interfaces it extends.
//
// #10052: a §27.6 method REFERENCE through a bare type parameter resolved over
// the FIRST bound's overloads only. §27.6: the reference considers the same
// candidate set as the call.
//
// ORACLE. `runAot`; exact stdout and exit code.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {
void ran(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const char* kImpl =
    "public class Impl: IA, IB "
    "  public constructor() end constructor; "
    "  public method Get(n: int): int return n + 1; end Get; "
    "  public method Get(s: string): string return s + \"!\"; end Get; "
    "end Impl; ";

std::string prog(const std::string& ifaces, const std::string& where,
                 const std::string& body) {
    return "module M10063; " + ifaces + kImpl +
           "public class Prog "
           "  static method D<T>(e: T): string " + where + " " + body +
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D<Impl>(a)); "
           "  end Main; "
           "end Prog;";
}
const char* kExtends =
    "public interface IA  method Get(n: int): int;  end IA; "
    "public interface IB: IA  method Get(s: string): string;  end IB; ";
const char* kTwo =
    "public interface IA  method Get(n: int): int;  end IA; "
    "public interface IB  method Get(s: string): string;  end IB; ";
}  // namespace

// §14.2, §11.4, §22.6: the issue's repro; `e.Get(1)` reaches IA.Get through IB.
// MEASURED pre-fix: REJECTED, §5.1 argument diagnostic.
BEZEL_TEST(constraint_bound_extends_10063, call_reaches_inherited_interface_overload_spec_14_2) {
    ran(runAot(prog(kExtends, "where T: IB",
                    "return e.Get(\"x\") + e.Get(1).ToString();")),
        "x!2\n");
}

// §7.5 rule 2: the `?.` spelling resolves the same way.
BEZEL_TEST(constraint_bound_extends_10063, nullcond_call_reaches_inherited_overload_spec_7_5) {
    ran(runAot(prog(kExtends, "where T: IB",
                    "return (e?.Get(1) ?? 0).ToString();")),
        "2\n");
}

// §27.6, §14.2: the issue's repro; the reference's target type selects the
// overload declared by the SECOND bound. SEMA-only: lowering a method
// reference through a bare type parameter is a separate codegen gap (it is
// refused for a single bound too), so the sema verdict is pinned here.
// MEASURED pre-fix: REJECTED, §5.1 initializer diagnostic.
namespace {
bool semaErrors(const std::string& src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) return true;
    return false;
}
}  // namespace

BEZEL_TEST(methodref_second_bound_10052, target_selects_second_bound_overload_spec_27_6) {
    BEZEL_EXPECT_FALSE(semaErrors(prog(kTwo, "where T: IA, IB",
        "var f: (string) -> string := e.Get; "
        "var g: (int) -> int := e.Get; "
        "return f(\"x\") + g(1).ToString();")));
}

// §27.6 with an extended interface bound (both defects at once).
BEZEL_TEST(methodref_second_bound_10052, target_selects_inherited_overload_spec_27_6) {
    BEZEL_EXPECT_FALSE(semaErrors(prog(kExtends, "where T: IB",
        "var g: (int) -> int := e.Get; "
        "var f: (string) -> string := e.Get; "
        "return f(\"x\") + g(1).ToString();")));
}
