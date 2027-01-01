// Issues #10699, #9358, #5518, #8756 — a closure that captures an object could be
// stored in a slot of a collection or of an inline array, and called through that
// slot after the object's disposal.
//
// §39.1, the sink rule (v0.390): "While its source set is non-empty, a function value
// may not be stored in a field, in any collection, in a property or indexer"; its
// *Function-typed holders* list "any collection slot" and "an inline-array slot".
// §40.1: a plain function-typed parameter may not be "stored into any collection, a
// local one included".
//
// Issue #10941 — `Add` of an event was judged as that of a collection. §40.1, form 4:
// the handler is a `scoped` argument, and `this` bounds it.
#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

using Programs = std::vector<std::pair<std::string, std::string>>;

const std::string kSource =
    "and a function value with a source may not be stored in any collection";

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class C
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
end C;
public record W(V: C);
public choice O E, Has(owned c: C); end O;
public class K
  public owned L: Array<() -> int> := new Array<() -> int>();
  public static method One(): int => 1;
  public static method Go(p: C, owned op: C, ref r: int, owned o: O, call: () -> int)
    using var d := new C(5);
    using var fs := new Array<() -> int>();
    using var ds := new Dictionary<int, () -> int>();
    var slots: [2]() -> int := [K.One, K.One];
    )" + body + R"(
  end Go;
  public static method Main() => ();
end K;
)";
}

// One program for each of `bodies`, which is its own label.
Programs programs(const std::vector<std::string>& bodies) {
    Programs out;
    for (const std::string& body : bodies) out.emplace_back(body, program(body));
    return out;
}

}  // namespace

BEZEL_TEST(function_value_slot_10699, every_store_refuses_a_source_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "fs.Add(lambda() => d.N);",
                "fs.Insert(0, lambda() => d.N);",
                "fs.Add(K.One); fs[0] := lambda() => d.N;",
                "using var a: Array<() -> int> := [K.One, lambda() => d.N];",
                "using var a := new Array<() -> int>(2, lambda() => d.N);",
                "ds.Add(1, lambda() => d.N);",
                "ds[1] := lambda() => d.N;",
                "var g := ds.GetOrAdd(1, lambda(k: int): () -> int => d.Get);",
                "using var a: Dictionary<int, () -> int> := [1: lambda() => d.N];",
                "using var a := new Stack<() -> int>(); a.Push(lambda() => d.N);",
                "using var a := new Queue<() -> int>(); a.Enqueue(lambda() => d.N);",
                "using var a := new LinkedList<() -> int>(); a.AddLast(lambda() => d.N);",
                "var a: IList<() -> int> := fs; a.Add(lambda() => d.N);",
                "var a: Array<() -> int>? := fs; a?.Add(lambda() => d.N);",
                "slots[0] := lambda() => d.N;",
                "var a: [2]() -> int := [K.One, lambda() => d.N];",
                "var put := lambda() => do fs.Add(lambda() => d.N); end; put();",
            }),
            kSource),
        std::string{});
}

BEZEL_TEST(function_value_slot_10699, every_source_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "fs.Add(d.Get);",
                "fs.Add(lambda() => op.N);",
                "fs.Add(lambda() => r);",
                "using var a: Array<() -> int> := [lambda() => p.N];",
                "using var a: Array<() -> int> := [p.Get];",
                "var q := p; using var a: Array<() -> int> := [lambda() => q.N];",
                "var w := new W(d); fs.Add(lambda() => w.V.N);",
                "var f := lambda() => d.N; fs.Add(f);",
                "var f := lambda() => d.N; var g := lambda() => f(); fs.Add(g);",
                "var f := K.One; if d.N > 1 then f := d.Get; end; fs.Add(f);",
                "fs.Add((if p.N > 1 then K.One else d.Get));",
                "var f := (if p.N > 1 then lambda(): int => p.N else K.One); "
                "using var a: Array<() -> int> := [f];",
                "var f := K.One; for var j in 0..<2 do slots[0] := f; f := d.Get; end;",
                "var f := lambda(): int => (case d.N of 1 => 2, _ => 3); "
                "using var a: Array<() -> int> := [f];",
                "var h: (() -> int)? := null; "
                "using var a: Array<() -> int> := [h ?? d.Get];",
                "fs.AsSpan().Fill(d.Get);",
                "var f := lambda(): () -> int => d.Get; fs.Add(f());",
                "case move o of Has(c) => do using var a := new Array<() -> int>(); "
                "a.Add(lambda() => c.N); end, E => () end;",
                "try K.One(); catch x: Exception => do "
                "fs.Add(lambda() => x.Message.Length); end; end try;",
            }),
            kSource),
        std::string{});
}

BEZEL_TEST(function_value_slot_10699, plain_function_parameter_is_refused_spec_40_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "fs.Add(call);",
                "using var a: Array<() -> int> := [call];",
                "var a: IList<() -> int> := fs; a.Add(call);",
                "var a: Array<() -> int>? := fs; a?.Add(call);",
                "var a: [1]() -> int := [call];",
                "const f := call; using var a: Array<() -> int> := [f];",
                "var h: (() -> int)? := null; "
                "using var a: Array<() -> int> := [h ?? call];",
                "fs.AsSpan().Fill(call);",
            }),
            "may not be stored into a collection — a function-typed holder admits "
            "only a capture-free value"),
        std::string{});
}

BEZEL_TEST(function_value_slot_10699,
           event_handler_over_the_receiver_is_admitted_10941_spec_40_1) {
    const auto wired = [](const std::string& wire) {
        return R"(module M;
import System;
public class P
  private _v: int := 0;
  private owned readonly _ev: EventSource<int> := new EventSource<int>();
  private method Bump(by: int) _v := _v + by; end Bump;
  public method Wire()
    )" + wire + R"(
  end Wire;
  public method Go(): int _ev.Raise(2); return _v; end Go;
end P;
public class Program
  public static method Main()
    using var p := new P();
    p.Wire();
    Console.WriteLine(p.Go());
  end Main;
end Program;
)";
    };
    BEZEL_EXPECT_EQ(
        bezel::test::wrongRuns(
            {{"lambda", wired("this._ev.Add(lambda(x) => this.Bump(x));"), "2\n"},
             {"method reference", wired("_ev.Add(this.Bump);"), "2\n"}}),
        std::string{});
}
