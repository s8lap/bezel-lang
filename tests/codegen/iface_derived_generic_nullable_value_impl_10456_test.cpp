// Regression tests for issue #10456 — §11.1 / §11.2: a class implementing a
// DERIVED generic interface at a nullable VALUE type.
//
// `public interface IDer<U>: IGet<U>` extends the generic interface `IGet<T>`,
// and `public class DImpl: IDer<int?>` implements the DERIVED one at the
// nullable value type `int?`. The member inherited through the derived
// interface (`IGet<U>.Get`, at `U := int?`) is `DImpl.Get(x: int?): int?`
// under positional substitution (§11.1, §11.2 *Generic members*).
//
// The itable builder compared the interface member's ERASED template ABI
// (`IGet<T>.Get` → `(ptr this, i32) -> i32`) with the implementation's
// concrete ABI (`{i8, i32}`), and — because the #4918 escape resolved the
// interface's type parameter only through the implementing class's OWN base
// clause (`DImpl`'s clause names `IDer`, not `IGet`) — took the mismatch for
// a §11.2 nullability widening and emitted a widening thunk that returned the
// `{i8, i32}` carrier from an `i32` function: bezelc: IR verification failed
// ("Function return type does not match operand type of return inst!"). The
// class did not even have to be used: declaring it was enough to fail.
//
// spec §11.1 (interface implementation), §11.2 *Generic members*
// (positional substitution), §14.1 (monomorphization), v0.361.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

void expectPrints10456(const std::string& src, const std::string& expected) {
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// per §11.1 / §11.2 (v0.361), fix #10456 — the issue's repro verbatim: the
// class is only DECLARED (never used) and the program prints `ok`.
BEZEL_TEST(iface_derived_generic_nullable_value_impl_10456,
           issue_repro_derived_iface_int_nullable_11_1_11_2) {
    expectPrints10456(
        "module M; "
        "public interface IGet<T> "
        "  method Get(x: T): T; "
        "end IGet; "
        "public interface IDer<U>: IGet<U> "
        "  method Name(): string; "
        "end IDer; "
        "public class DImpl: IDer<int?> "
        "  public method Get(x: int?): int? "
        "    return x; "
        "  end Get; "
        "  public method Name(): string "
        "    return \"d\"; "
        "  end Name; "
        "end DImpl; "
        "public class Prog "
        "  public static method Main() "
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end Prog;",
        "ok\n");
}

// per §11.1 / §11.2 (v0.361), fix #10456 — the same shape USED: the
// implementation reached through the BASE interface type `IGet<int?>`, whose
// member is the inherited one at the derived interface's substitution. The
// null argument exercises the nullable carrier end to end.
BEZEL_TEST(iface_derived_generic_nullable_value_impl_10456,
           derived_impl_dispatched_through_base_iface_11_1_11_2) {
    expectPrints10456(
        "module M; "
        "public interface IGet<T> "
        "  method Get(x: T): T; "
        "end IGet; "
        "public interface IDer<U>: IGet<U> "
        "  method Name(): string; "
        "end IDer; "
        "public class DImpl: IDer<int?> "
        "  public constructor() end constructor; "
        "  public method Get(x: int?): int? "
        "    return x; "
        "  end Get; "
        "  public method Name(): string "
        "    return \"d\"; "
        "  end Name; "
        "end DImpl; "
        "public class Prog "
        "  public static method Main() "
        "    using var d := new DImpl(); "
        "    var i: IGet<int?> := d; "
        "    Console.WriteLine(i.Get(5) ?? -1); "
        "    Console.WriteLine(i.Get(null) ?? -1); "
        "  end Main; "
        "end Prog;",
        "5\n-1\n");
}
