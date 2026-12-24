// Issues #11139, #11138, #11136, #11137, #11135, #10954, #11226 — one check says
// who may dispose, in every body.
//
// §28.6 *Who may call `Dispose()`* (v0.369): "`Dispose()` may be called only
// through an owned reference", and "The check is structural and decidable". It
// names no body form, and §2.8.2 gives an imported class the rules of a local
// one. The check ran on block bodies only, did not look at an imported owning
// collection, and did not know a `using var` that views a borrow (§28.10).

#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

struct Row {
    std::string label, source, needle;
};

// Empty when `r` is a refusal with exactly one error, one that carries
// `needle`.
std::string whyNotRefused(const JitResult& r, const std::string& needle) {
    std::string messages;
    int errors = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        ++errors;
        messages += d.message + " | ";
    }
    if (errors == 1 && messages.find(needle) != std::string::npos) return "";
    return errors ? messages : "accepted";
}

// Prints a failure's detail, which BEZEL_EXPECT_EQ does not.
std::string shown(const std::string& failures) {
    if (!failures.empty()) std::cout << "    " << failures << "\n";
    return failures;
}

std::string notRefused(const std::vector<Row>& rows) {
    std::string out;
    for (const Row& row : rows)
        if (const auto why = whyNotRefused(runAot(row.source), row.needle);
            !why.empty())
            out += row.label + " -> " + why + "; ";
    return shown(out);
}

constexpr char kField[] = "cannot call `Dispose()` through a field read";
constexpr char kGetter[] = "cannot call `Dispose()` on a getter result";
constexpr char kCollection[] =
    "cannot call `Dispose` on a borrowed owning collection";

// The declarations of I and C.
const std::string kLibrary =
    "public class I "
    "  public Id: int := 7; "
    "  destructor Console.WriteLine(\"drop\"); end destructor; "
    "end I; "
    "public class C "
    "  public owned F: I := new I(); "
    "  public owned L: OwningArray<I> := [new I()]; "
    "  public property G: I => this.F; "
    "end C; ";

// `decls` follow I and C; `body` is Main's, with an instance `c` of C.
std::string program(const std::string& decls, const std::string& body) {
    return "module M; import System.Threading.Tasks; " + kLibrary + decls +
           "public class Program "
           "  public static method Main(): int "
           "    using var c := new C(); " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// #11139: each body that no block-body dataflow walks. The base accepted all of
// them, and the owner disposed the value a second time.
BEZEL_TEST(dispose_receiver_every_body_11139,
           expression_bodies_and_lambdas_are_checked_spec_28_6) {
    const auto inX = [](const std::string& member) {
        return program("public class X " + member + " end X; ", "");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"method", inX("public static method M(o: C): () => "
                            "o.F.Dispose();"), kField},
             {"method, collection",
              inX("public static method M(o: C): () => o.L.Dispose();"),
              kCollection},
             {"method, getter",
              inX("public static method M(o: C): () => o.G?.Dispose();"),
              kGetter},
             {"method, parameter",
              inX("public static method M(p: I): () => p.Dispose();"),
              "cannot call `Dispose()` on parameter `p`"},
             {"lambda",
              inX("public static method M(o: C) "
                  "  var f := lambda() => o.F.Dispose(); f(); end M;"),
              kField},
             {"extension",
              program("extension C public method Kill(): () => "
                      "this.F.Dispose(); end extension; ", ""),
              kField},
             {"base argument",
              program("public class R "
                      "  public static method Run(f: () -> ()): int f(); "
                      "    return 1; end Run; "
                      "end R; "
                      "public class B "
                      "  public constructor(n: int) end constructor; "
                      "end B; "
                      "public class X(o: C): "
                      "    B(R.Run(lambda() => o.F.Dispose())) end X; ",
                      ""),
              kField},
             {"getter block",
              inX("public H: C; "
                  "public constructor(h: C) this.H := h; end constructor; "
                  "public property P: int get => do "
                  "  this.H.L.Dispose(); return 1; end; end P;"),
              kCollection}}),
        "");
}

// #11139: §23.3 — the parameter of a plain `set` "takes a borrow of the
// property's declared type". The base disposed the assigned value, and its owner
// disposed it again. `set(owned)` owns the value.
BEZEL_TEST(dispose_receiver_every_body_11139,
           the_value_of_a_plain_setter_is_a_borrow_spec_23_3) {
    constexpr char kValue[] =
        "cannot call `Dispose()` on `value`: the parameter of a `set`";
    const auto setter = [](const std::string& type, const std::string& body) {
        return program("public class X "
                       "  public property P: " + type +
                       "    set => " + body + "; end P; "
                       "end X; ", "");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"collection", setter("OwningArray<I>", "value.Dispose()"),
              kValue},
             {"class", setter("I", "value.Dispose()"), kValue},
             {"class, ?.", setter("I?", "do value?.Dispose(); end"), kValue}}),
        "");
}

// #11139: §37.3 names the `x!.Dispose()` spelling, and `x!` is classified as
// `x` is (§17.8). The base refused the block bodies, and disposed the field and
// the `using var` twice elsewhere. `Moved` and `Set` are the boundary: §37.3
// also admits "a `move` result" and an `owned` parameter, which the value of a
// `set(owned)` is.
BEZEL_TEST(dispose_receiver_every_body_11139,
           an_owned_collection_behind_a_bang_is_disposed_once_spec_37_3) {
    const std::string x =
        "public class X "
        "  public owned F: OwningArray<I>? := [new I()]; "
        "  public static method Block(owned p: OwningArray<I>?) "
        "    if 1 = 1 then p!.Dispose(); end; end Block; "
        "  public static method Twice(owned p: OwningArray<I>?) "
        "    p!!.Dispose(); end Twice; "
        "  public static method Expr(owned p: OwningArray<I>?): () => "
        "    p!.Dispose(); "
        "  public static method Moved(owned p: OwningArray<I>?): () => "
        "    (move p)!.Dispose(); "
        "  public property Set: OwningArray<I>? get => this.F; "
        "    set(owned) => value!.Dispose(); end Set; "
        "  public method Field(): () => this.F!.Dispose(); "
        "  public property Get: int get => do "
        "    using var z: OwningArray<I>? := [new I()]; z!.Dispose(); "
        "    return 1; end; end Get; "
        "end X; ";
    std::string bad;
    for (const std::string use :
         {"X.Block([new I()]);", "X.Twice([new I()]);", "X.Expr([new I()]);",
          "X.Moved([new I()]);", "x.Set := [new I()];", "x.Field();",
          "_ := x.Get;"}) {
        const auto r = runAotChecked(
            program(x, "using var x := new X(); " + use +
                           " Console.WriteLine(\"end\"); "));
        const std::string field = use == "x.Field();" ? "" : "drop\n";
        if (r.exitCode != 0 ||
            r.stdoutText != "drop\nend\n" + field + "drop\ndrop\n")
            bad += use + " -> " + whyNotRefused(r, "?") + r.stdoutText + "; ";
    }
    BEZEL_EXPECT_EQ(shown(bad), "");
}

// #11138: §36.4 — a `??` over two owned arms is owned, and §37.3 admits "an
// unbound owned temporary". The base refused it as a borrow.
BEZEL_TEST(dispose_receiver_every_body_11139,
           a_join_of_owned_collections_is_disposed_once_spec_36_4) {
    const auto r = runAotChecked(
        program("public class X "
                "  public static method Make(): owned OwningArray<I> => "
                "    [new I()]; "
                "  public static method Q(): owned OwningArray<I>? => "
                "    [new I()]; "
                "  public static method Block() "
                "    (X.Q() ?? X.Make())?.Dispose(); "
                "  end Block; "
                "end X; ",
                "X.Block(); Console.WriteLine(\"end\"); "));
    BEZEL_EXPECT_EQ(shown(whyNotRefused(r, "?")), "accepted");
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "drop\nend\ndrop\ndrop\n");
}

// #11139: §37.3 admits both, and the base disposed the collection twice. Until
// the lowering clears the slot behind `?.`, and the parameter that a `case` in
// a lambda moves, a refusal is the safe answer.
BEZEL_TEST(dispose_receiver_every_body_11139,
           an_unsupported_disposal_is_refused_not_miscompiled_spec_37_3) {
    const auto inX = [](const std::string& member) {
        return program("public class X " + member + " end X; ", "");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field behind ?.",
              inX("public owned A: OwningArray<I> := [new I()]; "
                  "public method M(o: X?): () => o?.A!.Dispose();"),
              "read through `?.`"},
             {"case in a lambda",
              inX("public static method M() "
                  "  var f := lambda(owned p: OwningArray<I>, k: int): () => "
                  "    (case k of 1 => move p, _ => move p).Dispose(); "
                  "  f([new I()], 1); end M;"),
              "the compiler does not support it yet"},
             {"one name moved in a case, the other in an if",
              inX("public static method M() "
                  "  var f := lambda(owned q: OwningArray<I>?, "
                  "                  owned p: OwningArray<I>, k: int): () => "
                  "    ((case k of 1 => move q, _ => move q) ?? "
                  "     (if k = 1 then move p else move p)).Dispose(); "
                  "  f([new I()], [new I()], 1); end M;"),
              "the compiler does not support it yet"}}),
        "");
}

// #11138: a `DisposeAsync()` whose task is stored. §28.6 checks the call,
// "awaited or not".
BEZEL_TEST(dispose_receiver_every_body_11139,
           stored_dispose_async_task_is_checked_spec_28_6) {
    const auto inM = [](const std::string& body) {
        return program("public class A: IAsyncDisposable "
                       "  public async method DisposeAsync(): Task "
                       "    await Task.Delay(1); "
                       "  end DisposeAsync; "
                       "end A; "
                       "public class H "
                       "  public owned T: A := new A(); "
                       "end H; "
                       "public class X "
                       "  public static async method M(o: H, p: A): Task " +
                           body + "await t; end M; end X; ",
                       "");
    };
    constexpr char kAlias[] = "cannot call `Dispose()` on `b`: it is a borrow";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field", inM("var t := o.T.DisposeAsync(); "), kField},
             {"alias of a parameter",
              inM("var b := p; var t := b.DisposeAsync(); "), kAlias},
             {"alias of an owned local, as an argument",
              inM("var a := new A(); var b := a; "
                  "var t := Task.WhenAll(b.DisposeAsync()); "),
              kAlias}}),
        "");
}

// #11136: §2.8.2 — the same program in two modules has the same verdict.
BEZEL_TEST(dispose_receiver_every_body_11139,
           owning_collection_of_an_imported_class_is_checked_spec_2_8_2) {
    std::string bad;
    for (const std::string call : {"c.L.Dispose();", "c.L?.Dispose();"}) {
        const auto r = runAotModulesChecked(
            {ModuleSource{"Lib", "module Lib; " + kLibrary},
             ModuleSource{"App",
                          "module App; import Lib; "
                          "public class Program "
                          "  public static method Main(): int "
                          "    using var c := new C(); " +
                              call +
                              "    return 0; "
                              "  end Main; "
                              "end Program;"}},
            "App");
        if (const auto why = whyNotRefused(r, kCollection); !why.empty())
            bad += call + " -> " + why + "; ";
    }
    BEZEL_EXPECT_EQ(shown(bad), "");
}

// #11137: §28.10 — a `using var` initialized from a borrow "does not assume a
// disposal obligation".
BEZEL_TEST(dispose_receiver_every_body_11139,
           using_var_over_a_borrow_may_not_be_disposed_spec_28_10) {
    constexpr char kPin[] =
        "cannot call `Dispose()` on `x`: it is a borrow (an alias) of";
    const auto inMain = [](const std::string& body) {
        return program("", body);
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"collection field", inMain("using var x := c.L; x.Dispose(); "),
              kPin},
             {"collection field, ?.",
              inMain("using var x := c.L; x?.Dispose(); "), kPin},
             {"declared type",
              inMain("using var x: OwningArray<I> := c.L; x.Dispose(); "),
              kPin},
             {"getter", inMain("using var x := c.G; x.Dispose(); "), kPin},
             {"element", inMain("using var x := c.L[0]; x.Dispose(); "),
              kPin}}),
        "");
}

// #10954: §17.4 — the result of `as` is a borrow "regardless of whether `x` is
// owned or borrowed". §17.15 — a binding atom's "value, type, and ownership
// classification are the body's".
BEZEL_TEST(dispose_receiver_every_body_11139,
           cast_or_binding_atom_does_not_hide_a_borrow_spec_17_4) {
    constexpr char kCast[] = "cannot call `Dispose()` on the result of `as`";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"as, field", program("", "(c.F as I)?.Dispose(); "), kCast},
             {"as, getter", program("", "(c.G as I)?.Dispose(); "), kCast},
             {"as, owned temporary",
              program("", "(new I() as I)?.Dispose(); "), kCast},
             {"atom, field", program("", "(var q := 1; c.F).Dispose(); "),
              kField},
             {"atom, getter", program("", "(var q := 1; c.G).Dispose(); "),
              kGetter},
             {"atom, its binding",
              program("", "(var q := c.F; q).Dispose(); "),
              "is an unmarked read of `q`"},
             {"atom, owned local",
              program("", "var a := new I(); (var q := 1; a).Dispose(); "),
              "is an unmarked read of `a`"}}),
        "");
}

// #11139: §36.3 — "`var y := x;`, `y := x;`: a plain alias binding is a borrow
// of `x`". Only the dataflow knew it, and no dataflow walks these bodies: the
// base disposed the owner's collection in each, and the owner did so again.
BEZEL_TEST(dispose_receiver_every_body_11139,
           an_alias_of_a_borrow_is_a_borrow_without_a_dataflow_spec_36_3) {
    constexpr char kView[] =
        "cannot call `Dispose()` on `z`: it is a borrow (an alias) of a value "
        "this scope does not own";
    const auto getter = [](const std::string& body) {
        return program("public class X "
                       "  public H: C; "
                       "  public constructor(h: C) this.H := h; "
                       "  end constructor; "
                       "  public property P: int get => do " + body +
                           " return 1; end; end P; "
                           "end X; ",
                       "");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"getter, var", getter("var z := this.H.L; z.Dispose();"), kView},
             {"getter, const", getter("const z := this.H.L; z.Dispose();"),
              kView},
             {"getter, join",
              getter("var z := (if 1 = 1 then this.H.L else this.H.L); "
                     "z.Dispose();"),
              kView},
             {"block lambda in an expression body",
              program("public class R "
                      "  public static method Run(f: () -> ()): int f(); "
                      "    return 1; end Run; "
                      "end R; "
                      "public class X "
                      "  public static method M(o: OwningArray<I>): int => "
                      "    R.Run(lambda() => do var z := o; z.Dispose(); end); "
                      "end X; ", ""),
              kView}}),
        "");
}

// #11226: the caller receives the value of an `out owned` parameter (§22.3).
// §37.3 does not list the callee's slot among the receivers, and "No other
// operand is admitted" to `move` (§38.4). The base accepted all three, and the
// caller then read a disposed value.
BEZEL_TEST(dispose_receiver_every_body_11139,
           the_slot_of_an_out_owned_parameter_is_the_callers_spec_37_3) {
    const auto make = [](const std::string& use) {
        return program("public class X "
                       "  public static method Take(owned i: I) end Take; "
                       "  public static method Make(out owned r: I) "
                       "    r := new I(); " + use + " end Make; "
                       "end X; ", "");
    };
    const std::string slot = " the `out owned` parameter `r`";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"Dispose", make("r.Dispose();"),
              "cannot call `Dispose()` on" + slot},
             {"discard", make("_ := r;"), "cannot discard" + slot},
             {"move", make("Take(move r);"), "cannot `move`" + slot}}),
        "");
}
