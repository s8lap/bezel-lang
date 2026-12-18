// Regression tests for issue #10613 — §11.1 / §11.2: a class implementing a
// DERIVED generic interface at TWO instantiations, one of them at a nullable
// VALUE type.
//
// `public interface IDer<U>: IGet<U>` extends the generic interface `IGet<T>`,
// and `public class DImpl: IDer<int?>, IDer<string?>` implements the DERIVED
// one at TWO concrete instantiations. The member inherited through the
// derived interface (`IGet<U>.Get`) is witnessed per instantiation
// (§11.1, §11.2 *Generic members*, positional substitution): `DImpl.Get(x:
// int?): int?` at `U := int?` and `DImpl.Get(x: string?): string?` at
// `U := string?`.
//
// The itable builder (LlvmBackend_Setup.cpp's Pass D) compares the interface
// member's ERASED template ABI (`IGet<T>.Get` → `(ptr this, i32) -> i32`)
// with the implementation's concrete ABI (`{i8, i32}` at `int?`, `ptr` at
// `string?`) and emits a §11.2 nullability-widening thunk when they differ.
// The #4918 escape proves that a bare `T` whose substitution is a nullable
// VALUE type is the §14.1 generic-erasure case (the call-site rebuild in
// emitMethodCall handles it), so no thunk is emitted — but it resolved the
// interface's type parameter only when the implementing class reached the
// interface at exactly ONE concrete instantiation. With TWO, the escape did
// not fire, the §11.2 rule then mistook the erased `T` for a widening, and
// the widening thunk returned the implementation's `{i8, i32}` carrier from
// an `i32` function:
//
//     Function return type does not match operand type of return inst!
//       ret { i8, i32 } %nw.ret
//      i32bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// The class did not even have to be used: declaring it was enough to fail.
//
// fix #10613: the escape now resolves the interface's type ARGUMENTS per
// INSTANTIATION — the per-instantiation table of #5115 names its own
// substitution, and each candidate argument list is proved on its own (the
// carrier check rejects the candidates that do not belong to the witness), so
// each instantiation's slot carries that instantiation's own substituted
// signature.
//
// spec §11.1 (interface implementation), §11.2 *Generic members* (positional
// substitution), §14.1 (monomorphization), v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code, it printed EXACTLY the expected
// output, and neither AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ── The issue's own repro, verbatim ────────────────────────────────────────
// The class is only DECLARED (never used) and the program prints `ok`.
//
// FAIL-WITHOUT (base `r30-c1`): "bezelc: codegen error: IR verification
// failed (malformed IR emitted; see report above)" —
// "Function return type does not match operand type of return inst!".
//
// PASS-WITH: "ok".
BEZEL_TEST(iface_derived_generic_multi_inst_nullable_10613,
           issue_repro_derived_iface_two_inst_11_1_11_2) {
    const JitResult r = runAot(R"BZ(
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
  method Name(): string;
end IDer;
public class DImpl: IDer<int?>, IDer<string?>
  public method Get(x: int?): int?
    return x;
  end Get;
  public method Get(x: string?): string?
    return x;
  end Get;
  public method Name(): string
    return "d";
  end Name;
end DImpl;
public class Prog
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Prog;
)BZ");
    ranAndPrinted(r, "ok\n");
}

// ── The same shape USED: every dispatch path ───────────────────────────────
// Each instantiation's witness runs through its OWN interface view — the
// BASE interface at `int?` and at `string?`, the DERIVED interface at
// `int?` and at `string?` — and through the class itself. The witness of
// `IGet<int?>.Get` is `DImpl.Get(x: int?): int?` (the `{i8, i32}` carrier)
// and the witness of `IGet<string?>.Get` is `DImpl.Get(x: string?):
// string?` (a pointer); a table that carried the other instantiation's
// witness would read the argument at the wrong width.
//
// FAIL-WITHOUT (base): the IR verification failure above.
//
// PASS-WITH: 5 / s / 7 / t / 9 / u / d.
BEZEL_TEST(iface_derived_generic_multi_inst_nullable_10613,
           derived_impl_dispatched_through_each_view_11_1_11_2) {
    const JitResult r = runAot(R"BZ(
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
  method Name(): string;
end IDer;
public class DImpl: IDer<int?>, IDer<string?>
  public constructor() end constructor;
  public method Get(x: int?): int?
    return x;
  end Get;
  public method Get(x: string?): string?
    return x;
  end Get;
  public method Name(): string
    return "d";
  end Name;
end DImpl;
public class Prog
  public static method Main()
    using var d := new DImpl();
    var gi: IGet<int?> := d;
    Console.WriteLine(gi.Get(5) ?? -1);
    var gs: IGet<string?> := d;
    Console.WriteLine(gs.Get("s") ?? "<null>");
    var di: IDer<int?> := d;
    Console.WriteLine(di.Get(7) ?? -1);
    var ds: IDer<string?> := d;
    Console.WriteLine(ds.Get("t") ?? "<null>");
    Console.WriteLine(d.Get(9) ?? -1);
    Console.WriteLine(d.Get("u") ?? "<null>");
    Console.WriteLine(di.Name());
  end Main;
end Prog;
)BZ");
    ranAndPrinted(r, "5\ns\n7\nt\n9\nu\nd\n");
}

// ── THREE instantiations, one of them a nullable value ─────────────────────
// The rule is per instantiation, so a THIRD instantiation must not change the
// other two: `int?` (the `{i8, i32}` carrier), `long?` (the `{i8, i64}`
// carrier) and `string?` (a pointer) are three different substituted
// signatures.
//
// FAIL-WITHOUT (base): the IR verification failure above.
//
// PASS-WITH: 5 / 7 / s / 9.
BEZEL_TEST(iface_derived_generic_multi_inst_nullable_10613,
           derived_impl_three_instantiations_11_1_11_2) {
    const JitResult r = runAot(R"BZ(
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
  method Name(): string;
end IDer;
public class DImpl: IDer<int?>, IDer<long?>, IDer<string?>
  public constructor() end constructor;
  public method Get(x: int?): int?
    return x;
  end Get;
  public method Get(x: long?): long?
    return x;
  end Get;
  public method Get(x: string?): string?
    return x;
  end Get;
  public method Name(): string
    return "d";
  end Name;
end DImpl;
public class Prog
  public static method Main()
    using var d := new DImpl();
    var gi: IGet<int?> := d;
    Console.WriteLine(gi.Get(5) ?? -1);
    var gl: IGet<long?> := d;
    Console.WriteLine(gl.Get(7) ?? -1);
    var gs: IGet<string?> := d;
    Console.WriteLine(gs.Get("s") ?? "<null>");
    var di: IDer<long?> := d;
    Console.WriteLine(di.Get(9) ?? -1);
  end Main;
end Prog;
)BZ");
    ranAndPrinted(r, "5\n7\ns\n9\n");
}

// ── The leak leg ───────────────────────────────────────────────────────────
// The dispatch run 200 times, so LeakSanitizer has a signal (a one-shot leak
// can hide under the sanitizer's noise). The object is a heap object, so
// every iteration's instance must be released at scope end, and the STRING
// instantiation's witness runs 200 times too (a `string?` argument crossing
// the itable at the wrong width is a read of the wrong bytes).
//
// FAIL-WITHOUT (base): the IR verification failure above.
//
// PASS-WITH: 200 iterations, the values are right every time, and
// LeakSanitizer counts nothing.
BEZEL_TEST(iface_derived_generic_multi_inst_nullable_10613,
           derived_impl_string_dispatch_no_leak_11_1_11_2) {
    const JitResult r = runAotChecked(R"BZ(
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
  method Name(): string;
end IDer;
public class DImpl: IDer<int?>, IDer<string?>
  public constructor() end constructor;
  public method Get(x: int?): int?
    return x;
  end Get;
  public method Get(x: string?): string?
    return x;
  end Get;
  public method Name(): string
    return "d";
  end Name;
end DImpl;
public class Prog
  public static method Main(): int
    var last: string := "";
    for var i in 0..<200 do
      using var d := new DImpl();
      var gi: IGet<int?> := d;
      var gs: IGet<string?> := d;
      var di: IDer<string?> := d;
      last := gs.Get("s") ?? "<null>";
      last := di.Name();
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Prog;
)BZ");
    ranAndPrinted(r, "d\n");
    assertNoLeak(r);
}

// ── A GENERIC class implementing them ──────────────────────────────────────
// The generic class carries its own type parameter, and the two
// instantiations of the derived interface are still two instantiations: the
// per-instantiation tables of the SPECIALIZED class must carry the concrete
// ABI as well.
//
// FAIL-WITHOUT (base): the IR verification failure above.
//
// PASS-WITH: 5 / s / t / g.
BEZEL_TEST(iface_derived_generic_multi_inst_nullable_10613,
           generic_class_implementing_two_instantiations_11_1_11_2) {
    const JitResult r = runAot(R"BZ(
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
  method Name(): string;
end IDer;
public class Gen<X>: IDer<int?>, IDer<string?>
  public constructor() end constructor;
  public method Get(x: int?): int?
    return x;
  end Get;
  public method Get(x: string?): string?
    return x;
  end Get;
  public method Name(): string
    return "g";
  end Name;
  public method Tag(): X
    return default(X);
  end Tag;
end Gen;
public class Prog
  public static method Main()
    using var g := new Gen<int>();
    var gi: IGet<int?> := g;
    Console.WriteLine(gi.Get(5) ?? -1);
    var gs: IGet<string?> := g;
    Console.WriteLine(gs.Get("s") ?? "<null>");
    var di: IDer<string?> := g;
    Console.WriteLine(di.Get("t") ?? "<null>");
    Console.WriteLine(di.Name());
  end Main;
end Prog;
)BZ");
    ranAndPrinted(r, "5\ns\nt\ng\n");
}
