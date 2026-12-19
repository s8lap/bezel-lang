// Codegen — #10800 / §27.6 *Method references*, §14.2 *Interface
// conformance*, §11.1 *Generic interfaces*, §11.2 *Generic members*
// (v0.363).
//
// THE DEFECT. A §27.6 method REFERENCE to a generic interface member, over a
// receiver bound at TWO instantiations, ran the FIRST instantiation's witness
// — while the CALL of the same shape ran the right one.
//
// §27.6 (v0.363): the receiver-qualified reference forms "the member resolved
// on the value exactly as the call `v.Scaled()` is" (§26.5) — so a reference
// and a call over the same receiver resolve the SAME member, at the SAME
// instantiation.
//
// TWO SHAPES, TWO CAUSES.
//
//   * A VALUE-shaped receiver (a record) over a BOUND type parameter
//     (`where E: IA<string>`): the reference devirtualises to the receiver
//     type's own WITNESS (§12.4 — the value kinds are sealed and dispatch
//     statically), and the witness lookup read the interface's parameters
//     through the implementor's FIRST instantiation. §11.2 gives each
//     instantiation its own obligation and its own witness.
//
//   * A CLASS or INTERFACE-typed receiver: the reference dispatches through
//     the receiver's ITABLE, and the thunk read the SHARED `td$IA` entry —
//     whose slot holds the FIRST instantiation's witness — where the CALL
//     selects the instantiation's own itab.
//
// MEASURED pre-fix (r30-c1 7e55e40d1): the reference read the `Item` witness
// in every shape below — the string read as an `Item` — where the call of the
// same shape read the `string` witness. Each row below forms the reference
// 200 times and SUMS the results, so the wrong witness shows as 600 where the
// right one is 80600 (200 × 403) — the loop is the leak-amplification the
// sanitizer oracle needs, and the sum makes the mismatch unmissable.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, exit code, no leak.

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

// The issue's literal repro: the §27.6 reference over a RECORD receiver bound
// at `IA<string>`. MEASURED pre-fix (r30-c1 7e55e40d1): summed 600 — the
// `Item` witness, where §11.2 requires the `IA<string>` one (80600).
BEZEL_TEST(generic_iface_method_reference_multi_inst_witness_10800,
           method_reference_over_bound_record_receiver_spec_27_6) {
    JitResult r = runAot(R"BZL(module M10800;
public class Item
  public readonly N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public interface IA<T>  method Get(v: T): int;  end IA;
public record R(K: int): IA<Item>, IA<string>
  public method Get(v: Item): int return v.N + K; end Get;
  public method Get(v: string): int return v.Length * 100 + K; end Get;
end R;
public class Prog
  static method D<E>(e: E): int where E: IA<string>
    var total := 0;
    for var i in 0..<200 do
      var f := e.Get;
      total := total + f("abcd");
    end for;
    return total;
  end D;
  public static method Main()
    Console.WriteLine(D<R>(new R(3)));
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "80600\n");
    assertNoLeak(r);
}

// The same reference formed INSIDE A CALL'S ARGUMENTS (`Apply(e.Get, "abcd")`)
// — the shape where the enclosing call's callee is a DIFFERENT symbol, so the
// call site's own bound says nothing about this member. MEASURED pre-fix
// (r30-c1 7e55e40d1): summed 600.
BEZEL_TEST(generic_iface_method_reference_multi_inst_witness_10800,
           method_reference_in_call_arguments_spec_27_6) {
    JitResult r = runAot(R"BZL(module M10800b;
public class Item
  public readonly N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public interface IA<T>  method Get(v: T): int;  end IA;
public record R(K: int): IA<Item>, IA<string>
  public method Get(v: Item): int return v.N + K; end Get;
  public method Get(v: string): int return v.Length * 100 + K; end Get;
end R;
public class Prog
  static method Apply(f: (string) -> int, s: string): int
    return f(s);
  end Apply;
  static method D<E>(e: E): int where E: IA<string>
    var total := 0;
    for var i in 0..<200 do
      total := total + Apply(e.Get, "abcd");
    end for;
    return total;
  end D;
  public static method Main()
    Console.WriteLine(D<R>(new R(3)));
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "80600\n");
    assertNoLeak(r);
}

// The CLASS receiver twin: a class is not a value kind, so the reference
// dispatches through the receiver's ITABLE — and the shared `td$IA` entry
// holds the FIRST instantiation's witness. The CALL of the same shape
// selects the instantiation's own itab (§11.1 / §11.2). MEASURED pre-fix
// (r30-c1 7e55e40d1): summed 600.
BEZEL_TEST(generic_iface_method_reference_multi_inst_witness_10800,
           method_reference_over_bound_class_receiver_spec_27_6) {
    JitResult r = runAot(R"BZL(module M10800c;
public class Item
  public readonly N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public interface IA<T>  method Get(v: T): int;  end IA;
public class C: IA<Item>, IA<string>
  public method Get(v: Item): int return v.N + 3; end Get;
  public method Get(v: string): int return v.Length * 100 + 3; end Get;
end C;
public class Prog
  static method D<E>(e: E): int where E: IA<string>
    var total := 0;
    for var i in 0..<200 do
      var f := e.Get;
      total := total + f("abcd");
    end for;
    return total;
  end D;
  public static method Main()
    Console.WriteLine(D<C>(new C()));
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "80600\n");
    assertNoLeak(r);
}

// The INTERFACE-typed receiver: the reference's receiver is typed at the
// interface itself (`var b: IA<string>`), so the instantiation is the
// receiver's own — and the thunk still read the shared `td$IA` entry. The
// CALL of the same shape read the `string` witness. MEASURED pre-fix
// (r30-c1 7e55e40d1): summed 600.
BEZEL_TEST(generic_iface_method_reference_multi_inst_witness_10800,
           method_reference_over_interface_typed_receiver_spec_27_6) {
    JitResult r = runAot(R"BZL(module M10800d;
public class Item
  public readonly N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public interface IA<T>  method Get(v: T): int;  end IA;
public record R(K: int): IA<Item>, IA<string>
  public method Get(v: Item): int return v.N + K; end Get;
  public method Get(v: string): int return v.Length * 100 + K; end Get;
end R;
public class Prog
  public static method Main()
    var b: IA<string> := new R(3);
    var total := 0;
    for var i in 0..<200 do
      var f := b.Get;
      total := total + f("abcd");
    end for;
    Console.WriteLine(total);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "80600\n");
    assertNoLeak(r);
}
