// Issue #11583 — a lambda stored in a field, or returned, could capture a record
// that borrows from a parameter, though not the parameter itself. The parameter's
// object was freed and the lambda read it.
//
// §39.1, provenance clause 1: a lambda contributes, for "a captured local or
// parameter of a value type that holds borrows", "the sources of the borrows it
// carries"; clause 6 reads a function-typed local as the lambda it holds. The sink
// rule then refuses a function value with a source in a field, "in any collection"
// or at a `return`.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& member) {
    return R"(module M;
import System.Threading;
public class C(n: int)
  public N: int := n;
  public method Get(): int => N;
end C;
public record R(S: C, K: int);
public choice Q A(v: C), B; end Q;
public class H
  public F: (() -> int)? := null;
  public owned L: Array<() -> int> := new Array<() -> int>();
  )" + member + R"(
end H;
public class Program
  public static method Main(): int => 0;
end Program;
)";
}

std::string stored(const std::string& parameter, const std::string& local,
                   const std::string& value) {
    return program("public method Set(o: " + parameter + ") " + local +
                   " F := lambda(): int => " + value + "; end Set;");
}

constexpr char kParameter[] =
    "a plain (borrowing) parameter — its source is this call";

}  // namespace

BEZEL_TEST(closure_captures_parameter_holder_11583,
           field_store_of_a_captured_holder_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"record", stored("C", "var r := new R(o, 1);", "r.S.N")},
             {"record parameter", stored("R", "", "o.S.N")},
             {"copy of it", stored("R", "var r := o;", "r.S.N")},
             {"choice", stored("C", "var q := Q.A(o);",
                               "(case q of A(v) => v.N, B => 0)")},
             {"span", stored("Array<int>", "var s := o.AsSpan();", "s[0]")},
             {"token", stored("CancellationTokenSource", "var t := o.Token;",
                              "(if t.IsCancellationRequested then 1 else 0)")}},
            kParameter),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"class alias", stored("C", "var a := o;", "a.N")}},
                   "captures `a`, an alias of the plain (borrowing) parameter `o`"),
        std::string());
}

BEZEL_TEST(closure_captures_parameter_holder_11583,
           return_of_a_captured_holder_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"record",
                     program("public method Mk(o: C): () -> int var r := new R(o, 1); "
                             "return lambda(): int => r.S.N; end Mk;")},
                    {"record parameter",
                     program("public method Mk(o: R): () -> int "
                             "return lambda(): int => o.S.N; end Mk;")}},
                   kParameter),
        std::string());
}

BEZEL_TEST(closure_captures_parameter_holder_11583,
           function_local_carries_its_lambda_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field", program("public method Set(o: C) var g := lambda(): int => o.N; "
                               "F := g; end Set;")},
             {"field, record",
              program("public method Set(o: C) var r := new R(o, 1); "
                      "var g := lambda(): int => r.S.N; F := g; end Set;")},
             {"collection",
              program("public method Set(o: C) var g := lambda(): int => o.N; "
                      "L.Add(g); end Set;")}},
            kParameter),
        std::string());
}

BEZEL_TEST(closure_captures_parameter_holder_11583,
           no_collection_stores_a_captured_parameter_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field collection",
              program("public method Set(o: C) L.Add(lambda(): int => o.N); end Set;")},
             {"local collection",
              program("public method Set(o: C) var xs := new Array<() -> int>(); "
                      "xs.Add(lambda(): int => o.N); end Set;")},
             {"method reference",
              program("public method Set(o: C) L.Add(o.Get); end Set;")},
             {"indexer",
              program("public method Set(o: C) L[0] := lambda(): int => o.N; "
                      "end Set;")}},
            kParameter),
        std::string());
}

BEZEL_TEST(closure_captures_parameter_holder_11583,
           type_parameter_capture_is_judged_per_instantiation_spec_36_5) {
    const auto at = [](const std::string& site) {
        return R"(module M;
public class C public N: int := 5; end C;
public choice Opt<T> Some(V: T), None; end Opt;
public class Keep<T>
  public F: (() -> bool)? := null;
  public method Put(o: Opt<T>) F := lambda(): bool => (case o of Some(v) => true, None => false); end Put;
end Keep;
public class Outer<U> public owned K: Keep<U> := new Keep<U>(); end Outer;
public class Program
  public static method Main(): int
    using var plain := new Outer<int>();
    using var x := new )" + site + R"(();
    return 0;
  end Main;
end Program;
)";
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"named", at("Keep<C>")}, {"through another type", at("Outer<C>")}},
                   "at this instantiation, a closure formed in `Keep.Put` keeps a "
                   "borrow past the call"),
        std::string());
}
