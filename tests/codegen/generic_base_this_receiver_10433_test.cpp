// Codegen — #10433 / §14.1 *Generic declarations*, §12 *Inheritance and
// Dispatch*, §23 *Properties and Indexers*, §22.6 (v0.361).
//
// THE DEFECT. A property or a method of a PARTLY CONCRETE or PERMUTED generic
// BASE, read through `this` inside the DERIVED class, was read at the ERASED
// (T → i32 placeholder) layout, so the value was wrong: `class D<A>:
// Base<string, A>` with `public property Xv: P => this.x` printed `0` for
// `this.Xv` inside `D`'s own method while the SAME read from the caller
// (`d.Xv`) printed `fixed`; `class Der<A, B>: Base<B, A>` printed a pointer
// fragment (`2473904`) for `this.Yv` and `0` for `this.GetX()`.
//
// THE CAUSE. `this` carries no exprType (§18.5 — sema attaches none), so the
// ancestor walk that binds the BASE's type parameters has to start from the
// RECEIVER'S CLASS. The two sites that do that walk recovered it from
// `currentFn_` (the function the body is lowered INTO) or from the body's own
// owner. When a generic method body is INLINED into a caller
// (`emitInlineGenericMethod` lowers it into the caller's function), the
// `currentFn_` reverse-lookup names the CALLER's class and the body's own
// owner names the PROPERTY's declaring class — neither is the receiver's
// class, whose BASE CLAUSE is what names the ancestor's instantiation (§14.1).
// The walk therefore found no path to the ancestor, no substitution was
// installed, and the inherited member was read at the erased layout.
//
// THE FIX. The class of the METHOD whose body is being lowered — the
// receiver's static type — is recovered (`currentSpecMethodSymbol_->parent`,
// set by both `buildSpecializedMethodFn` and `emitInlineGenericMethod`) and is
// the class the ancestor walk starts from. The base's parameters still bind
// POSITIONALLY, from the base clause's arguments, with the receiver class's own
// parameters resolved through the active substitution — never by matching
// names.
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

// The issue's literal repro 1 — a PARTLY CONCRETE base clause
// (`class D<A>: Base<string, A>`). MEASURED pre-fix (r30-c1): "fixed" / "7" /
// "0" — the third line, `d.G()` (the inherited property read through `this`
// inside the derived class), was read at the erased layout and printed 0,
// while the same property read from the caller printed "fixed".
BEZEL_TEST(generic_base_this_receiver_10433, issue_10433_partly_concrete_base_spec_14_1) {
    JitResult r = runAot(R"BZL(module M10433;
public class Base<P, Q>
  public x: P;
  public y: Q;
  public constructor(a: P, b: Q) x := a; y := b; end;
  public property Xv: P => this.x;
  public method GetY(): Q => this.y;
end Base;
public class D<A>: Base<string, A>
  public constructor(a: A) base("fixed", a); end;
  public method G(): string => this.Xv;
end D;
public class C
  public static method Main(): int
    for var i in 0..<200 do
      if i = 199 then
        using var d := new D<int>(7);
        Console.WriteLine(d.Xv);
        Console.WriteLine(d.GetY());
        Console.WriteLine(d.G());
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "fixed\n7\nfixed\n");
    assertNoLeak(r);
}

// The issue's literal repro 2 — a PERMUTED base clause
// (`class Der<A, B>: Base<B, A>`). MEASURED pre-fix (r30-c1): a pointer
// fragment ("2473904") for `d.G()` (the inherited property read through
// `this`), "0" for `d.H()` (the inherited METHOD read through `this`), then
// the correct "4" / "hello" for the same two members read from the caller.
BEZEL_TEST(generic_base_this_receiver_10433, issue_10433_permuted_base_spec_14_1) {
    JitResult r = runAot(R"BZL(module M10433b;
public class Base<P, Q>
  public x: P;
  public y: Q;
  public constructor(a: P, b: Q) x := a; y := b; end;
  public property Yv: Q => this.y;
  public method GetX(): P => this.x;
end Base;
public class Der<A, B>: Base<B, A>
  public constructor(a: A, b: B) base(b, a); end;
  public method G(): string => $"{this.Yv}";
  public method H(): string => $"{this.GetX()}";
end Der;
public class C
  public static method Main(): int
    for var i in 0..<200 do
      if i = 199 then
        using var d := new Der<int, string>(4, "hello");
        Console.WriteLine(d.G());
        Console.WriteLine(d.H());
        Console.WriteLine(d.Yv);
        Console.WriteLine(d.GetX());
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "4\nhello\n4\nhello\n");
    assertNoLeak(r);
}
