// fix-forward #10152 (the review's F2) — across a module boundary, a §3.4
// PascalCase ALIAS in an extension head's argument position is a BARE
// IDENTIFIER, so it BINDS and the program is REFUSED.
//
// §26.4 *Type-parameter binding* (v0.363): "each bare single-segment
// non-nullable identifier introduces a fresh block-level type parameter —
// always, shadowing any same-named type in scope (the compiler warns on such
// shadowing; a §3.4 reserved name there — `extension IEnumerable<String>` —
// declares a type parameter that §3.4 rejects at the declaration, so write the
// keyword, `extension IEnumerable<string>`)". So `String` in a head argument
// position is NOT a keyword spelling and does not name a concrete
// instantiation: the position binds, the extended type's own parameter (`V`)
// stands, and the body is REFUSED (§5.1: a type parameter converts only to
// `Object` and to the bounds its constraints guarantee).
//
// The first fix of #10152 read the alias as a CONCRETE instantiation (it
// asked `primitiveFromName`, which maps the §3.4 aliases too), so this
// program COMPILED and RAN across the module boundary too (printing
// "hello") — a silent acceptance inversion of a program §26.4 requires to be
// rejected.
//
// The oracle is `runAotModules` (fork-isolated Driver::compileFile per module
// + clang link + native exec).

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The library: the generic class the importer's block extends.
std::string library() {
    return "module L2;\n"
           "public class Pair<K, V>\n"
           "  public a: K;\n"
           "  public b: V;\n"
           "  public constructor(x: K, y: V) a := x; b := y; end;\n"
           "end Pair;\n";
}

// The importer: the extension block whose head's second argument is `head`.
std::string importer(const std::string& head) {
    return "module A;\nimport System;\nimport L2;\n"
           "extension Pair<K, " + head + ">\n"
           "  public method F(): string => this.b;\n"
           "end;\n"
           "class C\n"
           "  public static method Main(): int\n"
           "    using var p := new Pair<string, string>(\"a\", \"hello\");\n"
           "    Console.WriteLine(p.F());\n"
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

JitResult xmod(const std::string& head) {
    return bezel::test::runAotModules(
        {ModuleSource{"L2", library()}, ModuleSource{"A", importer(head)}},
        "A");
}

}  // namespace

// The §3.4 alias in the head's argument position: the position binds, so the
// member keeps the extended type's own parameter and the body is REFUSED.
// RED on the fix-forward's parent commit: there the alias was read as a
// concrete instantiation, the program compiled and ran, and printed "hello".
BEZEL_TEST(xmod_extension_reserved_head_alias_10152,
           reserved_alias_head_argument_is_refused_spec_26_4) {
    const JitResult r = xmod("String");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "is not implicitly convertible to the target type"));
}
