// Codegen — #10457 / §14.2 *Interface conformance*, §11.1, §11.2 *Generic
// members*, §14.1 (v0.361).
//
// THE DEFECT. A closed bound `where E: IGet<string>` over a class that lists
// the generic interface at TWO instantiations (`class C3: IGet<string>,
// IGet<int>` — legal per §11.1: the members are overload-distinguishable) still
// failed IR verification at the bound call `e.Get("x")`: the interface's `T`
// was never bound, so the call was typed at the erased `T` (i32) while the
// witness `C3.Get(x: string): string` returns a `ptr` — "Function return type
// does not match operand type of return inst! ret i32 %8 ptr".
//
// THE #10079 fix (bindBoundReceiverIfaceInst10079) binds the interface's
// parameters from the receiver's instantiation and DELIBERATELY BAILED when
// the receiver implements the interface at more than one instantiation — the
// receiver's base clauses cannot say which of them the bound call runs.
//
// THE FIX. The BOUND names the instantiation (§14.2: the bound puts IFoo's
// members on T's surface, and the bound's arguments ARE the instantiation), so
// the interface's parameters bind from the bound's arguments — read in the
// enclosing declaration's scope, where they are written — and the itable
// dispatch selects that instantiation's itab (bz_itable_lookup_inst), not the
// class's first instantiation of the interface.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, no leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// MEASURED pre-fix (r30-c1 9004d5144): IR verification failed — "Function
// return type does not match operand type of return inst! ret i32 %8 ptr".
// The bound names `IGet<string>`, so `e.Get("x")` is `IGet<string>.Get` and
// runs `C3.Get(x: string)` → "x!".
BEZEL_TEST(generic_iface_bound_multi_inst_10457, issue_10457_literal_repro_spec_14_2) {
    JitResult r = runAot(R"BZL(module M10457;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class C3: IGet<string>, IGet<int>
  public method Get(x: string): string
    return x + "!";
  end Get;
  public method Get(x: int): int
    return x + 1;
  end Get;
end C3;
public class Prog
  static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(DS<C3>(new C3()));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// The `?.` twin (`e?.Get("x")` over `E?`, §7.5) — the same bound, the same
// instantiation, the same witness. MEASURED pre-fix (r30-c1 9004d5144): IR
// verification failed.
BEZEL_TEST(generic_iface_bound_multi_inst_10457, issue_10457_null_conditional_twin_spec_7_5) {
    JitResult r = runAot(R"BZL(module M10457b;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class C3: IGet<string>, IGet<int>
  public method Get(x: string): string
    return x + "!";
  end Get;
  public method Get(x: int): int
    return x + 1;
  end Get;
end C3;
public class Prog
  static method DS<E>(e: E?): string where E: IGet<string>
    return e?.Get("x") ?? "none";
  end DS;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(DS<C3>(new C3()));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}
