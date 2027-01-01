// fix #11629, narrow #11620 (§15.4, v0.387): an element of a borrowing-family
// literal "that is a fresh producer of a class or interface type that is not
// trivial-dispose is rejected at the literal site, wherever the literal
// stands, a call argument included". A fresh producer is also "a `Task`-family
// or iterable-family call, whose result is owned without the marker".
//
// Every row compiled before the fix; the value leaked or the slot dangled.
// The admitting twins (a named source, a trivial-dispose element, an element
// that lends) are in the lane's corpus candidates.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// Whether `body`, the body of `Main`, is refused for a fresh `position` of a
// type spelled `type`.
bool refusedFresh(const std::string& body, const std::string& type,
                  const std::string& position = "element",
                  const std::string& asyncBody = "") {
    std::string text = R"(
module M;
interface INamed
  method Name(): string;
end INamed;
class Res: INamed
  public method Name(): string => "res";
  destructor
    Console.WriteLine("gone");
  end;
end Res;
class Holder
  public constructor(xs: Array<Res>)
    Console.WriteLine(xs.Count);
  end constructor;
  public property this[xs: Array<Res>]: int
    get => xs.Count;
  end;
end Holder;
class Program
  static method Make(): owned INamed => new Res();
  static method Rows(): IEnumerable<int>
    yield return 1;
  end Rows;
  static method Total(xs: Array<Res>): int => xs.Count;
  static method Names(xs: Array<INamed>): int => xs.Count;
  static method Flag(): bool => true;
  static async method Load(): OwningTask<Res> => new Res();
  static async method Loaded(): Task
    BODY_ASYNC
  end Loaded;
  public static method Main()
    using var named := new Res();
    var ints: Array<int> := [1, 2];
)" + body + R"(
  end Main;
end Program;
)";
    text.replace(text.find("BODY_ASYNC"), 10, asyncBody);
    const auto r = runAot(text);
    const std::string subject =
        "collection-literal " + position + " is a fresh producer of the ";
    const std::string named = "type `" + type + "`";
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, subject.c_str()) &&
           diagnosticMessageContains(r, named.c_str());
}

}  // namespace

// The issue's three programs, and the other positions of a literal.
BEZEL_TEST(borrowing_literal_fresh_11629, interface_value_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh("using var q: Array<INamed> := [Make()];", "INamed"));
    BEZEL_EXPECT_TRUE(refusedFresh("using var q: Array<INamed> := [(if Flag() then named else Make())];", "INamed"));
    BEZEL_EXPECT_TRUE(refusedFresh("using var q: Dictionary<string, INamed> := [\"a\": Make()];", "INamed", "value"));
    BEZEL_EXPECT_TRUE(refusedFresh("Console.WriteLine(Names([Make()]));", "INamed"));
}

BEZEL_TEST(borrowing_literal_fresh_11629, task_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh("using var q: Array<Task> := [Task.Delay(1)];", "Task"));
    BEZEL_EXPECT_TRUE(refusedFresh(
        "var f: () -> Task := lambda() => Task.Delay(1); using var q: Array<Task> := [f()];",
        "Task"));
}

BEZEL_TEST(borrowing_literal_fresh_11629, iterator_and_query_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh("using var q: Array<IEnumerable<int>> := [Rows()];",
                                   "IEnumerable<int>"));
    BEZEL_EXPECT_TRUE(refusedFresh(
        "using var q: Array<IEnumerable<int>> := [ints.Where(lambda(x) => x > 1)];",
        "IEnumerable<int>"));
}

// A built-in class that is not trivial-dispose (§37.8).
BEZEL_TEST(borrowing_literal_fresh_11629, builtin_class_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh(
        "using var q: Array<CancellationTokenSource> := [new CancellationTokenSource()];",
        "CancellationTokenSource"));
}

// #11620: "wherever the literal stands, a call argument included".
BEZEL_TEST(borrowing_literal_fresh_11629, every_position_of_the_literal_15_4) {
    for (const char* body : {
             "Console.WriteLine(Total([new Res()]));",
             "using var h := new Holder([new Res()]);",
             "using var h := new Holder([named]); Console.WriteLine(h[[new Res()]]);",
             "var f: (Array<Res>) -> int := lambda(a) => a.Count; Console.WriteLine(f([new Res()]));",
             "var a: Array<Res> := [named]; a := [new Res()];",
             "using var a: Array<Array<Res>> := [[named], [new Res()]];",
             "using var a: OwningArray<Array<Res>> := [[new Res()]];"})
        BEZEL_EXPECT_TRUE(refusedFresh(body, "Res"));
}

// A built-in element type without type arguments at a function value's parameter.
BEZEL_TEST(borrowing_literal_fresh_11629, function_value_argument_of_a_builtin_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh(
        "var f: (Array<Task>) -> int := lambda(a) => a.Count; Console.WriteLine(f([Task.Delay(1)]));",
        "Task"));
    BEZEL_EXPECT_TRUE(refusedFresh(
        "var f: (Array<CancellationTokenSource>) -> int := lambda(a) => a.Count;"
        " Console.WriteLine(f([new CancellationTokenSource()]));",
        "CancellationTokenSource"));
}

BEZEL_TEST(borrowing_literal_fresh_11629, coalescing_assignment_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh("var a: Array<Res>? := null; a ??= [new Res()];", "Res"));
    BEZEL_EXPECT_TRUE(refusedFresh("var a: Dictionary<int, Res>? := null; a ??= [1: new Res()];",
                                   "Res", "value"));
}

BEZEL_TEST(borrowing_literal_fresh_11629, return_in_a_lambda_block_15_4) {
    BEZEL_EXPECT_TRUE(refusedFresh(
        "var f: () -> owned Array<Res> := lambda() => do return [new Res()]; end;", "Res"));
    BEZEL_EXPECT_TRUE(refusedFresh(
        "var f: () -> OwningTask<Array<Res>> := async lambda() => do return [new Res()]; end;",
        "Res"));
}

// "an `await` that gives an owned value (§30.5), as in `[await Load()]` over
// `Load(): OwningTask<Item>`" is a fresh producer (§15.4, v0.388).
BEZEL_TEST(borrowing_literal_fresh_11629, awaited_owned_result_15_4) {
    for (const char* body : {
             "using var a: Array<Res> := [await Load()];",
             "Console.WriteLine(Total([await Load()]));",
             "using var t := Load(); using var a: Set<Res> := [await t];"})
        BEZEL_EXPECT_TRUE(refusedFresh("", "Res", "element", body));
}

// A literal at a parameter of an imported declaration, and an imported call that
// mints as the element.
BEZEL_TEST(borrowing_literal_fresh_11629, imported_declaration_15_4) {
    const std::string lib = R"(
module Lib;
public class Res
  public constructor() end constructor;
  destructor
    Console.WriteLine("gone");
  end;
end Res;
public class Holder
  public constructor(xs: Array<Res>)
    Console.WriteLine(xs.Count);
  end constructor;
end Holder;
public class Lib
  public static method Total(xs: Array<Res>): int => xs.Count;
  public method Count(xs: Dictionary<int, Res>): int => xs.Count;
  public static method Rows(): IEnumerable<int>
    yield return 1;
  end Rows;
  public static async method Wait(): Task
    await Task.Delay(0);
  end Wait;
  public static method All(): owned OwningArray<Res> => new OwningArray<Res>();
end Lib;
)";
    for (const char* body : {
             "Console.WriteLine(Lib.Total([new Res()]));",
             "using var h := new Holder([new Res()]);",
             "using var l := new Lib(); Console.WriteLine(l.Count([1: new Res()]));",
             "using var a: Array<IEnumerable<int>> := [Lib.Rows()];",
             "using var a: Array<Task> := [Lib.Wait()];",
             "using var a: Array<OwningArray<Res>> := [Lib.All()];"}) {
        const std::string app = std::string("module App;\nimport Lib;\nclass Program\n"
                                            "  public static method Main()\n    ") +
                                body + "\n  end Main;\nend Program;\n";
        const auto r = bezel::test::runAotModules({{"Lib", lib}, {"App", app}}, "App");
        BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "is a fresh producer of the "));
    }
}

namespace {

// A program around `Program.Run(): int`, called fifty times. `Res.Live` counts
// the objects that are alive.
std::string overloadProgram(const std::string& declarations, const std::string& run) {
    return R"(
module M;
class Res
  public static Live: int := 0;
  public constructor() Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
end Res;
class Triv
  public constructor() end constructor;
end Triv;
)" + declarations + R"(
class Program
  static method Run(): int
    )" + run + R"(
  end Run;
  public static method Main()
    var n := 0;
    for var i in 0..<50 do n := n + Run(); end;
    Console.WriteLine($"{n} live {Res.Live}");
  end Main;
end Program;
)";
}

// The call selects the candidate that owns the element: one array per call, all
// disposed, no report under ASan and LSan.
bool selectsOwning(const std::string& declarations, const std::string& run) {
    const auto r = bezel::test::runAotChecked(overloadProgram(declarations, run));
    return r.ran && r.exitCode == 0 && r.stdoutText == "50 live 0\n";
}

// The call selects the candidate that borrows the element.
bool selectsBorrowing(const std::string& declarations, const std::string& run) {
    const auto r = runAot(overloadProgram(declarations, run));
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(
               r, "collection-literal element is a fresh producer of the ") &&
           diagnosticMessageContains(r, "type `Res`");
}

// `borrowing` is declared first, or `owning` is.
std::string twoMembers(const std::string& head, const std::string& tail,
                       const std::string& borrowing, const std::string& owning,
                       bool borrowingFirst) {
    return head + "\n" + (borrowingFirst ? borrowing + owning : owning + borrowing) +
           tail + "\n";
}

const char* const kLoadBorrowing =
    "  public static method Load(f: () -> owned Array<Res>, k: int): int => 100;\n";
const char* const kLoadOwning =
    "  public static method Load(f: () -> owned OwningArray<Res>, k: string): int\n"
    "    using var z := f();\n"
    "    return z.Count;\n"
    "  end Load;\n";
const char* const kInstanceBorrowing =
    "  public method Load(f: () -> owned Array<Res>, k: int): int => 100;\n";
const char* const kInstanceOwning =
    "  public method Load(f: () -> owned OwningArray<Res>, k: string): int\n"
    "    using var z := f();\n"
    "    return z.Count;\n"
    "  end Load;\n";
const char* const kNewBorrowing =
    "  public constructor(f: (int) -> owned Array<Res>, k: int) N := 100; end constructor;\n";
const char* const kNewOwning =
    "  public constructor(f: (int) -> owned OwningArray<Res>, k: string)\n"
    "    using var z := f(1);\n"
    "    N := z.Count;\n"
    "  end constructor;\n";

}  // namespace

// §22.6 *Lambda-literal arguments*, v0.388: "The lambda's parameters take the
// candidate's (substituted) parameter types", and its literal the candidate's
// return slot. The element is judged against the slot of the candidate that the
// call selects (§15.4), in either order of declaration.
BEZEL_TEST(borrowing_literal_fresh_11629, overloaded_method_22_6) {
    for (const bool borrowingFirst : {true, false}) {
        const std::string hp =
            twoMembers("class Hp", "end Hp;", kLoadBorrowing, kLoadOwning, borrowingFirst);
        BEZEL_EXPECT_TRUE(selectsOwning(hp, "return Hp.Load(lambda() => [new Res()], \"a\");"));
        BEZEL_EXPECT_TRUE(selectsOwning(
            hp, "return Hp.Load(k := \"a\", f := lambda() => [new Res()]);"));
        BEZEL_EXPECT_TRUE(selectsBorrowing(hp, "return Hp.Load(lambda() => [new Res()], 1);"));
        BEZEL_EXPECT_TRUE(selectsBorrowing(
            hp, "return Hp.Load(lambda() => do return [new Res()]; end, 1);"));
        const std::string oc =
            twoMembers("class Oc\n  public constructor() end constructor;", "end Oc;",
                       kInstanceBorrowing, kInstanceOwning, borrowingFirst);
        BEZEL_EXPECT_TRUE(selectsOwning(
            oc, "using var q := new Oc(); return q.Load(lambda() => [new Res()], \"a\");"));
        BEZEL_EXPECT_TRUE(selectsBorrowing(
            oc, "using var q := new Oc(); return q.Load(lambda() => [new Res()], 1);"));
    }
}

// The members of an extension block are an ordinary overload set (§26.5).
BEZEL_TEST(borrowing_literal_fresh_11629, overloaded_extension_member_22_6) {
    for (const bool borrowingFirst : {true, false}) {
        const std::string ext = twoMembers("extension Triv", "end;", kInstanceBorrowing,
                                           kInstanceOwning, borrowingFirst);
        BEZEL_EXPECT_TRUE(selectsOwning(
            ext, "using var t := new Triv(); return t.Load(lambda() => [new Res()], \"a\");"));
        BEZEL_EXPECT_TRUE(selectsBorrowing(
            ext, "using var t := new Triv(); return t.Load(lambda() => [new Res()], 1);"));
    }
}

// A block over a concrete instantiation (§26.4) or a built-in class binds no type
// parameter, so its members are ranked too.
BEZEL_TEST(borrowing_literal_fresh_11629, overloaded_member_of_a_closed_builtin_target_26_5) {
    const std::pair<const char*, const char*> targets[] = {
        {"Array<int>", "using var a: Array<int> := [1]; "},
        {"StringBuilder", "using var a := new StringBuilder(); "}};
    for (const auto& [target, receiver] : targets)
        for (const bool borrowingFirst : {true, false}) {
            const std::string ext =
                twoMembers("extension " + std::string(target), "end;", kInstanceBorrowing,
                           kInstanceOwning, borrowingFirst);
            const std::string call = receiver + std::string("return a.Load(lambda() => [new Res()], ");
            BEZEL_EXPECT_TRUE(selectsOwning(ext, call + "\"a\");"));
            BEZEL_EXPECT_TRUE(selectsBorrowing(ext, call + "1);"));
        }
}

BEZEL_TEST(borrowing_literal_fresh_11629, overloaded_constructor_22_6) {
    for (const bool borrowingFirst : {true, false}) {
        const std::string box = twoMembers("class Box\n  public N: int := 0;", "end Box;",
                                           kNewBorrowing, kNewOwning, borrowingFirst);
        BEZEL_EXPECT_TRUE(selectsOwning(
            box, "using var b := new Box(lambda(x) => [new Res()], \"a\"); return b.N;"));
        BEZEL_EXPECT_TRUE(selectsBorrowing(
            box, "using var b := new Box(lambda(x) => [new Res()], 1); return b.N;"));
    }
}
