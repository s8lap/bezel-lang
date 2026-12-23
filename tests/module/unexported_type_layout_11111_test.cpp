// Rows for #11111: the interface of an artifact carries the types that the
// layout of an exported type needs, exported or not (spec §2.8.2, v0.369: "It
// must be sufficient for a consumer, given only the artifact"; a layout depends on
// "structure the public surface does not show — private fields").
//
// ── THE BUG ────────────────────────────────────────────────────────────────
//
// The interface named the type of a private field and did not describe it when
// the module does not export it. The importer laid the field out as a 4-byte
// placeholder, so every later field was at a wrong offset and an object that the
// importer allocated was too small: wrong values, or a corrupted heap.
//
// ── ORACLE ─────────────────────────────────────────────────────────────────
//
// `runAotModules`: separately compiled modules linked into one program, exact
// stdout. That the types stay invisible to the importer's source is a corpus
// matter: the base rejects those programs too.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "driver/Driver.hpp"
#include "module/ModuleLoader.hpp"
#include "sema/SemaContext.hpp"
#include "support/Diagnostic.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

using test::runAotModules;

void expectPrints11111(const std::string& lib, const std::string& appDecls,
                       const std::string& body, const std::string& expected) {
    auto r = runAotModules(
        {{"Lib11111", "module Lib11111; import System; " + lib},
         {"App11111", "module App11111; import Lib11111; import System; " +
                          appDecls +
                          "public class C11111 public static method Main(): int " +
                          body + " return 0; end Main; end C11111;"}},
        "App11111");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// `decls`, and a class H11111 with a private field `field` before a public one.
void expectFieldAfter11111(const std::string& decls, const std::string& field,
                           const std::string& read, const std::string& shown) {
    expectPrints11111(decls + "public class H11111 private " + field +
                          "; public Z: int := 77; "
                          "public method Get(): string => " + read +
                          "; end H11111;",
                      "",
                      "using var h := new H11111(); "
                      "Console.WriteLine(h.Z); Console.WriteLine(h.Get());",
                      "77\n" + shown + "\n");
}

}  // namespace

// §2.8.2: the issue's repro, a record.
BEZEL_TEST(unexported_type_layout_11111, private_field_of_internal_record_spec_2_8_2) {
    expectFieldAfter11111("record Foo(X: int, Name: string); ",
                          "_g: Foo := new Foo(9, \"in\")", "_g.Name", "in");
}

// What a carried type refers to is carried in turn.
BEZEL_TEST(unexported_type_layout_11111, carried_type_refers_to_another_spec_2_8_2) {
    expectFieldAfter11111("record Bar<T>(A: T, S: string); "
                          "record Foo(X: int, B: Bar<long>); ",
                          "_g: Foo := new Foo(9, new Bar<long>(1, \"z\"))",
                          "_g.B.S", "z");
}

// A class is one pointer wide, not four bytes.
BEZEL_TEST(unexported_type_layout_11111, private_field_of_internal_class_spec_2_8_2) {
    expectFieldAfter11111("class Kk public N: int := 3; end Kk; ",
                          "owned _g: Kk := new Kk()", "_g.N.ToString()", "3");
}

// §11.6: a private nested type.
BEZEL_TEST(unexported_type_layout_11111, private_nested_type_spec_11_6) {
    expectPrints11111("public class H11111 "
                      "  private _g: Foo := new Foo(9, \"in\"); "
                      "  private record Foo(X: int, Name: string); "
                      "  public Z: int := 77; "
                      "end H11111;",
                      "",
                      "using var h := new H11111(); Console.WriteLine(h.Z);",
                      "77\n");
}

// §2.8.3 rule 3: the library's own `Result` is not the standard library's.
BEZEL_TEST(unexported_type_layout_11111, internal_type_named_like_a_prelude_type_spec_2_8_3) {
    expectFieldAfter11111("record Result(X: long, Y: long, S: string); ",
                          "_g: Result := new Result(1, 2, \"s\")", "_g.S", "s");
}

// §12: the fields of a derived class follow those of the imported base.
BEZEL_TEST(unexported_type_layout_11111, derived_class_in_the_importer_spec_12_1) {
    expectPrints11111("record Foo(X: int, Name: string); "
                      "public class H11111 "
                      "  private _g: Foo := new Foo(9, \"in\"); "
                      "  public Z: int := 77; "
                      "  public virtual method G(): string => _g.Name; "
                      "end H11111;",
                      "public class K11111: H11111 "
                      "  public W: string := \"w\"; "
                      "  public override method G(): string => \"k\" + base.G(); "
                      "end K11111; ",
                      "using var h := new K11111(); "
                      "Console.WriteLine($\"{h.Z} {h.W} {h.G()}\");",
                      "77 w kin\n");
}

// §9.1: a copy of a record copies what its private components hold.
BEZEL_TEST(unexported_type_layout_11111, copies_of_a_public_record_spec_9_1) {
    expectPrints11111("record Foo(X: int, Name: string); "
                      "public record R11111 "
                      "  public A: int; "
                      "  private _f: Foo; "
                      "  public constructor(a: int, s: string) "
                      "    A := a; _f := new Foo(a, s); "
                      "  end constructor; "
                      "  public method N(): string => _f.Name; "
                      "end R11111;",
                      "",
                      "var t := 0; "
                      "for var i in 1..200 do "
                      "  var a := new R11111(i, \"x\" + i.ToString()); "
                      "  var b := a; "
                      "  var c := b with(A := 3); "
                      "  t := t + c.N().Length + b.A; "
                      "end for; "
                      "Console.WriteLine(t);",
                      "20792\n");
}

// §2.8.2: an artifact that refers to a type which its module no longer has is
// rejected "with a diagnostic naming the artifact and recommending its
// recompilation".
BEZEL_TEST(unexported_type_layout_11111, reference_to_a_removed_type_spec_2_8_2) {
    const std::string stem =
        (wtScratchDir("wt-11111") / unique_stem("m")).string();
    const auto compile = [](const std::string& source, const std::string& path,
                            const std::vector<std::string>& depPaths) {
        const std::string src = path + ".bzl";
        std::ofstream(src) << source;
        std::vector<Dependency> deps;
        for (const std::string& p : depPaths) {
            Dependency d;
            d.metadataPath = p;
            d.objectPath = p;
            deps.push_back(d);
        }
        Driver driver;
        const bool ok = driver.compileObject(src, path, deps).success;
        std::remove(src.c_str());
        return ok;
    };
    const std::string old = stem + "_old.o", now = stem + "_new.o",
                      mid = stem + "_mid.o";
    BEZEL_EXPECT_TRUE(compile("module LibA11111; public record Foo(X: int);",
                              old, {}));
    BEZEL_EXPECT_TRUE(compile("module LibA11111; public record Bar(X: int);",
                              now, {}));
    BEZEL_EXPECT_TRUE(
        compile("module Mid11111; import LibA11111; public class R "
                "  public static method Mk(): Foo => new Foo(5); end R;",
                mid, {old}));
    DiagnosticEngine diags;
    sema::SemaContext ctx(diags);
    std::string diag;
    BEZEL_EXPECT_FALSE(loadDependencies({mid, now}, ctx, &diag));
    BEZEL_EXPECT_TRUE(diag.find("'" + mid + "'") != std::string::npos);
    BEZEL_EXPECT_TRUE(diag.find("`Foo`") != std::string::npos);
    BEZEL_EXPECT_TRUE(diag.find("recompile") != std::string::npos);
    for (const std::string& p : {old, now, mid}) std::remove(p.c_str());
}

}  // namespace bezel::module
