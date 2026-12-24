// #11357 (§14.1 / §12.8 / §5.1 / §3.6 rule 2, v0.376): an argument of a
// `base(...)` chain call into a GENERIC base class was not checked against the
// formal it binds. §14.1 reads a declared type at the INSTANTIATION it is
// written for, so `class E<V>: VB<V>` instantiates `VB` at `V` and `VB`'s
// `constructor(a: T)` reads its formal as `V` here; §5.1 lists no conversion
// from a `string` to the type parameter `V`, and §3.6 rule 2 checks a generic
// body under the weakest assumption its constraints establish — so the
// DECLARATION is what is wrong, and it is refused there, once.
//
// MEASURED on staging `r30-c1` at d74ba724b: the program compiled with no
// diagnostic and printed 2475120 — the `int` field read out of the bytes of
// the string that was passed. The same argument at a `this(...)` chain, at a
// `new VB<V>(...)` inside a generic body and at a generic method call
// `M(x: T)` were ALREADY refused with the same §5.1 message; the `base(...)`
// call was the only one of the four that went unchecked.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The generic base, the derived class whose constructor chains to it, and
// the program that constructs the derived class.
std::string prog(const std::string& baseCall, const std::string& instantiates) {
    return "module M; import System; "
           "public class VB<T> "
           "  public v: T; "
           "  public constructor(a: T) v := a; end constructor; "
           "end VB; "
           "public class E<V>: VB<V> "
           "  public constructor() " + baseCall + "; end constructor; "
           "end E; "
           "public class Program "
           "  public static method Main(): int "
           "    using var e := new E<" + instantiates + ">(); "
           "    Console.WriteLine($\"{e.v}\"); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const bezel::test::JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// RED WITHOUT THE FIX: the string is bound to a `V` formal, and the program
// reads the `int` field out of the string's bytes.
BEZEL_TEST(chain_base_generic_arg,
           base_call_string_at_type_param_refused_11357_spec_5_1) {
    const auto r = runAot(prog("base(\"didx\")", "int"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "to `base(...)` constructor chain call in `E`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not implicitly convert to the type parameter `V`"));
}

// RED WITHOUT THE FIX: an `int` literal is bound to a `V` formal — §5.1's
// constant narrowing reaches an INTEGER type, and a type parameter is not
// one, so the declaration is wrong there too. The `this(...)` twin, the
// `new VB<V>(...)` in a generic body and the generic method call `M(x: T)`
// are refused for the same reason today.
BEZEL_TEST(chain_base_generic_arg,
           base_call_int_at_type_param_refused_11357_spec_5_1) {
    const auto r = runAot(prog("base(1)", "int"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "to `base(...)` constructor chain call in `E`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not implicitly convert to the type parameter `V`"));
}

// A BOUNDARY CONTROL: the argument IS a `V`-typed value, so it is the §5.1
// identity row and the call is admitted. RED under a fix that refuses every
// `base(...)` call into a generic base.
BEZEL_TEST(chain_base_generic_arg,
           base_call_type_param_value_admitted_11357_spec_5_1) {
    const auto r = runAot(
        "module M; import System; "
        "public class VB<T> "
        "  public v: T; "
        "  public constructor(a: T) v := a; end constructor; "
        "end VB; "
        "public class E<V>: VB<V> "
        "  public constructor(k: V) base(k); end constructor; "
        "end E; "
        "public class Program "
        "  public static method Main(): int "
        "    using var e := new E<int>(7); "
        "    Console.WriteLine($\"{e.v}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// A BOUNDARY CONTROL: the same admitted `base(...)` chain crossed 200 times
// under the checked oracle (ASan + LeakSanitizer) — the value each chain
// carries is read, and nothing leaks. RED under a fix that refuses the call,
// and under a fix that leaves the chain's argument unbound.
BEZEL_TEST(chain_base_generic_arg,
           base_call_type_param_value_200x_no_leak_11357_spec_5_1) {
    const auto r = runAotChecked(
        "module M; import System; "
        "public class VB<T> "
        "  public v: T; "
        "  public constructor(a: T) v := a; end constructor; "
        "end VB; "
        "public class E<V>: VB<V> "
        "  public constructor(k: V) base(k); end constructor; "
        "end E; "
        "public class Program "
        "  public static method Main(): int "
        "    var n := 0; "
        "    var i := 0; "
        "    while i < 200 do "
        "      using var e := new E<int>(i); "
        "      n := n + e.v; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(n); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
    assertNoLeak(r);
}
