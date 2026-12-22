// Spec-derived regression tests for issue #10753: a closure stores an owned
// value in a captured local.
//
// §28.3 *Captured owned bindings* (v0.365): "Inside a closure, storing an owned
// value — any owned production (*Producers* above), a marked transfer, an
// `out owned` result — in a captured local or parameter is a compile error
// whatever the local's state: the obligation would arise where no body-local
// liveness can see it, as the consume above would end one." The remedy "is to
// return the value from the closure under an `owned` return type and store it in
// the declaring body", or to "store it in an `owned` field of a captured object".
//
// Every row compiled on the base, and the stored value was never disposed (16 B
// per call under ASan for an `Item`).
//
// per §28.3, §6.6, §30.5 (v0.365)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// `body` is the body of `Work`, `members` are further methods beside it.
std::string program(const std::string& body, const std::string& members = "") {
    return std::string(R"(
module M;
import System;
import System.Collections;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
  public static method operator +(a: Item, b: Item): owned Item => new Item(a.V + b.V);
end Item;
public class Program
  public static method Fill(out owned x: Item?) x := new Item(7); end Fill;
  public static method Make(k: int): owned Item => new Item(k);
  public static async method MakeAsync(): OwningTask<Item>
    return new Item(1);
  end MakeAsync;
)") + members + "  public static method Work(k: int): int\n" + body + R"(
    return k;
  end Work;
  public static method Main(): int => Program.Work(1);
end Program;
)";
}

void expectRejected(const std::string& src, const char* name) {
    const auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, (std::string("cannot store an owned value in captured `") + name +
            "` inside a closure")
               .c_str()));
}

// `store` is the closure's body; `last` is only ever null in `Work`.
std::string storeInLast(const std::string& store) {
    return program("    var last: Item? := null;\n    var g := lambda() => do " +
                   store + " end;\n    g();\n");
}

}  // namespace

// ROW 1 — a fresh instance: a construction, a call's `owned` result, a
// standard-library member that returns one, a conditional whose arms are owned,
// and an operator's `owned` result (§6.6).
BEZEL_TEST(captured_local_owned_store_10753,
           owned_production_stored_in_captured_local_spec_28_3) {
    expectRejected(storeInLast("last := new Item(k);"), "last");
    expectRejected(storeInLast("last := Program.Make(k);"), "last");
    expectRejected(
        storeInLast("last := (if k > 2 then new Item(1) else new Item(2));"),
        "last");
    expectRejected(storeInLast("last ??= new Item(k);"), "last");
    expectRejected(program(R"(
    var a: Array<string>? := null;
    var g := lambda() => do a := "a,b".Split(','); end;
    g();)"), "a");
    expectRejected(program(R"(
    var one := new Item(1);
    var sum: Item := one;
    var g := lambda() => do sum += one; end;
    g();)"), "sum");
}

// ROW 2 — a collection literal at a reference-typed local (§15.4).
BEZEL_TEST(captured_local_owned_store_10753,
           collection_literal_stored_in_captured_local_spec_28_3) {
    expectRejected(program(R"(
    var a: Array<int>? := null;
    var g := lambda() => do a := [1, 2]; end;
    g();)"), "a");
}

// ROW 3 — a marked transfer of the closure's own local.
BEZEL_TEST(captured_local_owned_store_10753,
           marked_transfer_stored_in_captured_local_spec_28_3) {
    expectRejected(storeInLast("var t := new Item(k); last := move t;"),
                   "last");
}

// ROW 4 — an `out owned` result, of a user method and of a collection's.
BEZEL_TEST(captured_local_owned_store_10753,
           out_owned_result_stored_in_captured_local_spec_28_3) {
    expectRejected(storeInLast("Program.Fill(out last);"), "last");
    expectRejected(program(R"(
    using var st := new OwningStack<Item>();
    st.Push(new Item(k));
    var last: Item? := null;
    var g := lambda() => do var ok := st.TryPop(out last); end;
    g();)"), "last");
}

// ROW 5 — a captured parameter, of the method and of an enclosing lambda.
BEZEL_TEST(captured_local_owned_store_10753,
           owned_value_stored_in_captured_parameter_spec_28_3) {
    expectRejected(program("", R"(
  public static method Param(p: Item?)
    var f := lambda() => do p := new Item(1); end;
    f();
  end Param;
)"), "p");
    expectRejected(program(R"(
    var g := lambda(p: Item?) => do
      var h := lambda() => do p := new Item(1); end;
      h();
    end;
    g(null);)"), "p");
}

// ROW 6 — the store is in a closure nested in the capturing one.
BEZEL_TEST(captured_local_owned_store_10753,
           owned_value_stored_from_nested_closure_spec_28_3) {
    expectRejected(
        storeInLast("var h := lambda() => do last := new Item(k); end; h();"),
        "last");
}

// ROW 7 — an `await` that transfers the task's result (§30.5 Pattern B) is an
// owned production in an async closure.
BEZEL_TEST(captured_local_owned_store_10753,
           awaited_owned_result_stored_in_captured_local_spec_28_3) {
    expectRejected(program("", R"(
  public static async method Async(): Task<int>
    var last: Item? := null;
    var f := async lambda(): Task<int> => do last := await Program.MakeAsync(); return 1; end;
    var r := await f();
    return r;
  end Async;
)"), "last");
}
