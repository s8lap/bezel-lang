// Codegen — #10612 / §11.1 *Generic interfaces*, §11.2 *Generic members*,
// §14.2 *Interface conformance* (v0.361).
//
// THE DEFECT. A RECORD (a value kind) that implements ONE generic interface at
// TWO instantiations (`record R(K: int): IA<Item>, IA<string>` — legal per
// §11.1: "A generic interface may be listed at two or more instantiations …
// The class still declares one member set, and §11.2's matching rule is
// applied once per obligation, each under its own instantiation's
// substitution") ran the FIRST instantiation's witness for a call through the
// SECOND one: the `IA<string>` view of the record answered 3 — the `Item`
// witness reading the string as an `Item` — where §11.2 requires 403.
//
// TWO PATHS, ONE DEFECT. The upcast (`var b: IA<string> := new R(3)`) reads
// the BOX itable, which held ONE witness per interface method; the bound call
// (`where E: IA<string>`, §14.2) reads the value receiver's OWN member, and
// the witness lookup read the interface's parameters through the
// implementor's FIRST instantiation. Each instantiation's obligation has its own
// witness, so both must select the witness of the instantiation the call is
// read at.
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

// The issue's literal repro: the record upcast to `IA<string>` and read
// through it. MEASURED pre-fix (r30-c1 8f64bfe5a): printed 3.
BEZEL_TEST(generic_iface_record_multi_inst_witness_10612,
           issue_10612_literal_repro_spec_11_1) {
    JitResult r = runAot(R"BZL(module M10612;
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
    for var i in 0..<200 do
      if i = 199 then
        var b: IA<string> := new R(3);
        Console.WriteLine(b.Get("abcd"));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "403\n");
    assertNoLeak(r);
}

// The bound spelling of the same call (§14.2: the bound names the
// instantiation the member is read at). MEASURED pre-fix (r30-c1 8f64bfe5a):
// printed 3 — the `Item` witness under the `IA<string>` bound.
BEZEL_TEST(generic_iface_record_multi_inst_witness_10612,
           bound_call_reads_the_bound_instantiation_spec_14_2) {
    JitResult r = runAot(R"BZL(module M10612b;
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
    return e.Get("abcd");
  end D;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(D<R>(new R(3)));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "403\n");
    assertNoLeak(r);
}

// The type parameter bounded by the interface at TWO instantiations: each call
// is read at its own bound, so each reaches its own witness. MEASURED pre-fix
// (r30-c1 8f64bfe5a): printed "3,10" — the string call ran the `Item` witness
// while the `Item` call reached its own.
BEZEL_TEST(generic_iface_record_multi_inst_witness_10612,
           two_bounds_each_call_reads_its_own_spec_14_2) {
    JitResult r = runAot(R"BZL(module M10612c;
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
  static method D2<E>(e: E): string where E: IA<Item>, IA<string>
    using var it := new Item(7);
    return e.Get("abcd").ToString() + "," + e.Get(it).ToString();
  end D2;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(D2<R>(new R(3)));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "403,10\n");
    assertNoLeak(r);
}

// The instantiations in the other order, and the bound naming the SECOND one:
// the witness of THAT instantiation. MEASURED pre-fix (r30-c1 8f64bfe5a): the
// program died under ASan (SEGV in the allocator — the `Item` witness read the
// `Item` argument as a string).
BEZEL_TEST(generic_iface_record_multi_inst_witness_10612,
           second_instantiation_bound_reaches_its_witness_spec_11_1) {
    JitResult r = runAot(R"BZL(module M10612d;
public class Item
  public readonly N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public interface IA<T>  method Get(v: T): int;  end IA;
public record R(K: int): IA<string>, IA<Item>
  public method Get(v: Item): int return v.N + K; end Get;
  public method Get(v: string): int return v.Length * 100 + K; end Get;
end R;
public class Prog
  static method D3<E>(e: E): int where E: IA<Item>
    using var it := new Item(7);
    return e.Get(it);
  end D3;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(D3<R>(new R(3)));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "10\n");
    assertNoLeak(r);
}

// The generic member shape (`Get(v: T): T`): the witness's own return type is
// the instantiation's. MEASURED pre-fix (r30-c1 8f64bfe5a): IR verification
// failed — "Function return type does not match operand type of return inst",
// "add ptr, i32" — the `int` witness's body under the `string` witness's
// signature.
BEZEL_TEST(generic_iface_record_multi_inst_witness_10612,
           generic_member_bound_reaches_its_witness_spec_11_2) {
    JitResult r = runAot(R"BZL(module M10612e;
public interface IA<T>  method Get(v: T): T;  end IA;
public record R(K: int): IA<int>, IA<string>
  public method Get(v: int): int return v + K; end Get;
  public method Get(v: string): string return v + K.ToString(); end Get;
end R;
public class Prog
  static method D4<E>(e: E): string where E: IA<string>
    return e.Get("ab");
  end D4;
  public static method Main()
    for var i in 0..<200 do
      if i = 199 then
        Console.WriteLine(D4<R>(new R(3)));
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "ab3\n");
    assertNoLeak(r);
}
