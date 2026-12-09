// Codegen — #10458 / §14.1 *Monomorphization*, §14.2 *Interface conformance*,
// §11.2 *Generic members* (v0.361).
//
// THE DEFECT. A generic method that calls another generic method with a BOUND
// call, where the inner method's receiver type parameter is spelled `T` and
// the outer passes a constructed type over its own parameter
// (`Inner<G<F>, F>(g, f)` from `Outer<F>`), failed IR verification: "Function
// return type does not match operand type of return inst! ret ptr %11 i32".
// The same program with the inner method's parameters renamed (`Inner<F, E>`
// called from `Outer<T>`) compiles and prints the right value — a pure
// alpha-renaming of type parameters changed the behaviour (§14.1).
//
// THE CAUSE. The interface's own type parameters and the ENCLOSING method's
// type parameters share one name-keyed substitution map, so the interface's
// `T` was captured by the enclosing method's `T` (the receiver's own type
// parameter): the bound call's result was typed at the receiver's `ptr` while
// the enclosing return type was the erased `i32` placeholder.
//
// THE FIX. The interface's parameters bind POSITIONALLY, from the
// instantiation the BOUND names (§14.2), read in the enclosing declaration's
// scope where the bound's arguments are written — never by matching names
// against the enclosing method's map.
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
// return type does not match operand type of return inst! ret ptr %11 i32".
// The failing function is the specialisation of `Inner` instantiated from
// `Outer`'s ERASED template, with `E` erased to the i32 placeholder while the
// body returned the `ptr` result.
BEZEL_TEST(generic_iface_bound_spelling_10458, issue_10458_literal_repro_spec_14_1) {
    JitResult r = runAot(R"BZL(module M10458;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class G<X>: IGet<X>
  public method Get(x: X): X
    return x;
  end Get;
end G;
public class Prog
  static method Inner<T, E>(e: T, a: E): E where T: IGet<E>
    return e.Get(a);
  end Inner;
  static method Outer<F>(f: F): F
    var g := new G<F>();
    return Inner<G<F>, F>(g, f);
  end Outer;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(Outer<string>("z"));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "z\n");
    assertNoLeak(r);
}

// The alpha-renaming twin: the SAME program with the inner method's
// parameters renamed (`Inner<F, E>` called from `Outer<T>`) must print the
// SAME value — §14.1: a pure alpha-renaming of type parameters changes
// nothing. MEASURED pre-fix (r30-c1 9004d5144): the `Inner<T, E>` half of
// this program failed IR verification, so the row was red.
BEZEL_TEST(generic_iface_bound_spelling_10458, issue_10458_alpha_renaming_twin_spec_14_1) {
    JitResult r = runAot(R"BZL(module M10458b;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class G<X>: IGet<X>
  public method Get(x: X): X
    return x;
  end Get;
end G;
public class Prog
  static method Inner<T, E>(e: T, a: E): E where T: IGet<E>
    return e.Get(a);
  end Inner;
  static method Inner2<F, E>(e: F, a: E): E where F: IGet<E>
    return e.Get(a);
  end Inner2;
  static method Outer<F>(f: F): F
    var g := new G<F>();
    return Inner<G<F>, F>(g, f);
  end Outer;
  static method Outer2<T>(t: T): T
    var g := new G<T>();
    return Inner2<G<T>, T>(g, t);
  end Outer2;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(Outer<string>("z"));
        Console.WriteLine(Outer2<string>("y"));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "z\ny\n");
    assertNoLeak(r);
}
